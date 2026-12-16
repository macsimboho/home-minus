/* Home+ native: first run: the service has to be running and elevated (root) before Home+ can list apps. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "home.h"

/* Control Center: TV settings + accounts */
/* ------------------------------------------------------------------ first run */

void setup_check(void) { net_get_json("/api/status", TAG_STATUS, 0, 0); }

/* The screen for the current setup step: plain words, no SSH or service names. */
static void setup_screen(void)
{
    const char *title, *body;
    switch (S.setup) {
    case SETUP_NO_HBC:
        title = T("Homebrew Channel Needed");
        body = T("Home Max runs on rooted LG TVs with the Homebrew Channel installed.\nInstall it, then try again.");
        break;
    case SETUP_DENIED:
        title = T("Couldn\xE2\x80\x99t Get Permission");
        body = T("The Homebrew Channel didn\xE2\x80\x99t give Home Max the access it needs.\nCheck that your TV is rooted and the Homebrew Channel is up to date.");
        break;
    case SETUP_FAILED:
        title = T("Home Max Couldn\xE2\x80\x99t Start");
        body = T("Part of Home Max that runs in the background didn\xE2\x80\x99t respond.\nRestarting the TV usually fixes this.");
        break;
    case SETUP_OLD:
        title = T("Uninstall the Old Home+");
        body = T("This Home Max has a new app ID, and the one it replaces is still installed.\n"
                 "Uninstall the old one, com.github.pbalazaar.homeplus, then try again.\n"
                 "Not with its Remove Home+: that deletes your settings and sign-ins.");
        break;
    case SETUP_REMOVING:
        title = T("Removing Home Max\xE2\x80\xA6");
        body = T("Turning off the Home button takeover and clearing Home Max\xE2\x80\x99s settings.");
        break;
    default:
        title = T("Setting Up Home Max");
        body = T("Getting Home Max ready. The first time takes a few seconds.");
    }
    sheet_open(title);
    sheet_body(body);
    S.sheet.locked = 1;
    if (S.setup == SETUP_NO_HBC || S.setup == SETUP_DENIED || S.setup == SETUP_FAILED || S.setup == SETUP_OLD)
        sheet_add(T("Try Again"), ACT_SETUP_RETRY, 0, 0);
}

void setup_set(int state)
{
    int changed = state != S.setup;
    S.setup = state;
    if (state == SETUP_DONE) {
        if (S.sheet.open && S.sheet.locked) sheet_dismiss();
        return;
    }
    /* "Setting up" steps share one screen: only redraw it when the words change */
    int working = state == SETUP_STARTING || state == SETUP_ELEVATING || state == SETUP_RESTARTING;
    if (changed && !(working && S.sheet.open && S.sheet.locked && S.sheet.n == 0)) setup_screen();
}

void set_home_mode(const char *mode, int asked)
{
    char body[96];
    snprintf(body, sizeof body, "{\"mode\":\"%s\"%s%s}", mode, asked ? ",\"asked\":true" : "",
             S.onboarded ? "" : ",\"onboarded\":false"); /* the welcome steps' Home question: they aren't done yet */
    net_post("/api/home", body, TAG_HOME_SET);
    snprintf(S.home_mode, sizeof S.home_mode, "%s", mode);
}

void on_status(Result *r)
{
    if (S.setup == SETUP_DONE || S.setup == SETUP_REMOVING) return;
    cJSON *o = r->status == 200 ? cJSON_Parse(r->body) : NULL;
    if (!o) {
        /* nothing answered: start the service (luna starts it on demand) and look again */
        if (S.setup != SETUP_CHECK) S.clock_ready = 1;
        if (S.setup_tries++ < 12) {
            net_wake_service();
            S.setup_retry = SDL_GetTicks() + 2000;
            if (S.setup != SETUP_RESTARTING) setup_set(SETUP_STARTING);
        } else {
            setup_set(SETUP_FAILED);
        }
        return;
    }
    if (strcmp(jstr(o, "id"), SERVICE_ID)) { /* another service on our port: the old Home+'s (it says no id) */
        cJSON_Delete(o);
        setup_set(SETUP_OLD);
        return;
    }
    int elevated = cJSON_IsTrue(cJSON_GetObjectItem(o, "elevated"));
    snprintf(S.svc_version, sizeof S.svc_version, "%s", jstr(o, "version"));
    S.svc_elevated = elevated;
    S.home_asked = cJSON_IsTrue(cJSON_GetObjectItem(o, "homeAsked"));
    S.tmdb_configured = cJSON_IsTrue(cJSON_GetObjectItem(o, "tmdbConfigured"));
    cJSON *oled = cJSON_GetObjectItem(o, "oled");
    S.is_oled = oled ? cJSON_IsTrue(oled) : 1;
    cJSON *ob = cJSON_GetObjectItem(o, "onboarded");
    S.onboarded = ob ? cJSON_IsTrue(ob) : S.home_asked;
    cJSON *deps = cJSON_GetObjectItem(o, "deps");
    S.dep_input_hook = deps ? cJSON_IsTrue(cJSON_GetObjectItem(deps, "inputHook")) : 1;
    S.dep_home_chooser = deps ? cJSON_IsTrue(cJSON_GetObjectItem(deps, "homeChooser")) : 1;
    S.deps_installing = deps && cJSON_IsTrue(cJSON_GetObjectItem(deps, "installing"));
    char language[16]; /* the one the service is in: the file it wrote may be older than this start */
    snprintf(language, sizeof language, "%s", jstr(o, "language"));
    cJSON *c24j = cJSON_GetObjectItem(o, "clock24");
    int has_c24 = c24j != NULL, c24 = has_c24 ? cJSON_IsTrue(c24j) : 1;
    cJSON_Delete(o);
    language_use(language);
    if (!has_c24) c24 = 1;
    if (c24 != S.clock24) S.clock24 = c24, S.clock_min = -1;
    S.clock_ready = 1;
    if (elevated) {
        setup_set(SETUP_DONE);
        request_data();
        if (!S.onboarded) {
            S.welcome = WELCOME_HELLO;
            welcome_page(0);
        }
        return;
    }
    if (S.setup == SETUP_RESTARTING && S.setup_tries++ < 6) {
        S.setup_retry = SDL_GetTicks() + 1500; /* still the old, unelevated process: give it a moment */
        return;
    }
    if (S.elevate_tries++ < 2) {
        setup_set(SETUP_ELEVATING);
        net_luna(HBC_ELEVATE, "{\"id\":\"" SERVICE_ID "\"}", TAG_ELEVATE);
    } else {
        setup_set(SETUP_DENIED);
    }
}

void on_elevate(Result *r)
{
    if (r->status == 200) {
        /* elevated: the running process is still unprivileged, so restart it */
        S.setup_tries = 0;
        setup_set(SETUP_RESTARTING);
        net_post("/api/restart", "{}", TAG_RESTART);
        S.setup_retry = SDL_GetTicks() + 1500;
        return;
    }
    const char *out = r->body ? r->body : "";
    fprintf(stderr, "homeplus: elevateService: %s\n", out);
    if (contains_ci(out, "does not exist") || contains_ci(out, "unknown service") || contains_ci(out, "not found") ||
        contains_ci(out, "luna-send: not found") || !*out)
        setup_set(SETUP_NO_HBC);
    else
        setup_set(SETUP_DENIED);
}

/* in another language: the set-up screen on show, made again (not while Home+ is being removed) */
void setup_again(void)
{
    if (S.setup != SETUP_DONE && S.setup != SETUP_REMOVING && S.sheet.open && S.sheet.locked) setup_screen();
}

void setup_retry_now(void)
{
    S.setup_tries = S.elevate_tries = S.wake_tries = 0;
    S.setup = SETUP_CHECK;
    setup_screen();
    setup_check();
}

/* ------------------------------------------------------------------ welcome */

/* The first time Home+ opens, once it's set up: a few choices, a sheet each, then a tip or two. Each can be
 * changed later in Settings. Only the steps this TV has a use for: the remote's buttons need Home+'s key filter
 * or LG Input Hook. */
static int welcome_wanted(int step)
{
    switch (step) {
    case WELCOME_LANGUAGE: return S.language_offer_tag[0] && !S.language_offer_done;
    case WELCOME_DEPS: return !S.dep_input_hook || !S.dep_home_chooser;
    case WELCOME_KEYS: return S.settings_key_available || !S.dep_input_hook;
    default: return 1;
    }
}

/* the step on show (S.welcome), on row index: also how a choice on it shows its new value (settings_again) */
void welcome_page(int index)
{
    switch (S.welcome) {
    case WELCOME_HELLO:
        sheet_open(T("Welcome to Home Max"));
        sheet_body(T("A few quick choices to set up your TV.\nYou can change any of them later in Settings."));
        sheet_add(T("Get Started"), ACT_WELCOME_NEXT, 0, 0);
        sheet_add(T("Skip"), ACT_WELCOME_SKIP, 0, 0);
        break;
    case WELCOME_LANGUAGE:
        if (!S.language_offer_tag[0]) { welcome_next(); return; }
        language_offer_fill();
        break;
    case WELCOME_DEPS: {
        char body[512];
        sheet_open(T("Recommended Add-ons"));
        if (S.deps_installing) {
            text_fmt(body, sizeof body, T("Downloading and installing %s from Homebrew Channel repository\xE2\x80\xA6"),
                     S.deps_current[0] ? S.deps_current : T("add-ons"));
            sheet_body(body);
            sheet_add(T("Installing Add-ons\xE2\x80\xA6"), ACT_NONE, 0, 0);
            S.sheet.it[S.sheet.n - 1].disabled = 1;
            sheet_add(T("Skip"), ACT_WELCOME_NEXT, 0, 0);
        } else {
            text_fmt(body, sizeof body,
                     T("Home Chooser cleanly assigns the Home button; LG Input Hook lets Settings and Input buttons work everywhere.\n"
                       "Home Chooser: %s  \xC2\xB7  LG Input Hook: %s"),
                     S.dep_home_chooser ? T("Installed") : T("Missing"),
                     S.dep_input_hook ? T("Installed") : T("Missing"));
            sheet_body(body);
            if (S.deps_error[0]) sheet_body(S.deps_error);
            if (!S.dep_home_chooser || !S.dep_input_hook)
                sheet_add(T("Download & Install"), ACT_DEPS_INSTALL, 0, 0);
            sheet_add(!S.dep_home_chooser || !S.dep_input_hook ? T("Skip") : T("Continue"), ACT_WELCOME_NEXT, 0, 0);
        }
        break;
    }
    case WELCOME_HOME:
        sheet_open(T("Use Home Max as Your Home Screen?"));
        if (!strcmp(S.home_mode, "chooser")) /* Home Chooser sets what the Home button opens: Use Home Max asks it */
            sheet_body(T("Home Chooser sets what the Home button opens. It will ask\nyou to confirm Home Max, and you can change it there any time."));
        else
            sheet_body(T("The Home button will open Home Max instead of LG\xE2\x80\x99s home screen.\nYou can change this any time in Settings."));
        sheet_add(T("Use Home Max"), ACT_HOME_YES, 0, 0);
        sheet_add(T("Not Now"), ACT_HOME_NO, 0, 0);
        break;
    case WELCOME_KEYS:
        sheet_open(T("Remote Buttons"));
        S.sheet.wide = 1; /* (a name and its value: before the rows, whose room it is) */
        if (!S.dep_input_hook) {
            sheet_body(T("LG Input Hook is missing. Remapping Settings and Input buttons is disabled until it is installed."));
            settings_row(T("Settings Button"), T("Needs LG Input Hook"), ACT_DEPS_INSTALL, 0, 0, 0);
            S.sheet.it[S.sheet.n - 1].disabled = 1;
            settings_row(T("Input Button"), T("Needs LG Input Hook"), ACT_DEPS_INSTALL, 0, 0, 0);
            S.sheet.it[S.sheet.n - 1].disabled = 1;
            sheet_add(T("Download & Install"), ACT_DEPS_INSTALL, 0, 0);
        } else {
            sheet_body(T("The Settings and Input buttons can open Home Max\xE2\x80\x99s\nControl Center and inputs, over other apps too."));
            settings_row(T("Settings Button"), S.settings_key ? T("Control Center") : T("LG Quick Settings"), ACT_SETTINGS_KEY, 0, 0, 0);
            settings_row(T("Input Button"), S.input_key ? T("Home Max Inputs") : T("LG Input Picker"), ACT_INPUT_KEY, 0, 0, 0);
        }
        sheet_add(T("Continue"), ACT_WELCOME_NEXT, 0, 0);
        break;
    case WELCOME_ACCOUNTS: {
        sheet_open(T("Continue Watching"));
        S.sheet.wide = 1;
        sheet_body(T("Sign in, and what you\xE2\x80\x99re watching shows in the Top Shelf\n"
                     "when you focus the app in the top row. With a TMDB key,\nstreaming apps show what\xE2\x80\x99s popular on them."));
        int stremio = S.rail_stremio || S.src_connected[SRC_STREMIO];
        if (stremio || stremio_installed())
            settings_row("Stremio", stremio ? T("Signed In") : T("Sign In"), stremio ? ACT_NONE : ACT_MEDIA_LINK, SRC_STREMIO, 0, 0);
        settings_row("Trakt", S.trakt_connected ? T("Connected") : S.trakt_configured ? T("Connect") : T("Add Keys"),
                     S.trakt_connected ? ACT_NONE : S.trakt_configured ? ACT_TRAKT_LINK : ACT_KEYS, 0, 0, 0);
        for (int src = SRC_JELLYFIN; src < SRC_COUNT; src++)
            if (S.src_connected[src] || source_installed(src))
                settings_row(SRC_NAME[src], S.src_connected[src] ? T("Connected") : T("Connect"),
                             S.src_connected[src] ? ACT_NONE : ACT_MEDIA_LINK, src, 0, 0);
        settings_row("TMDB", S.tmdb_configured ? T("Added") : T("Add Key"), ACT_KEYS, 0, 0, 0);
        sheet_add(T("Continue"), ACT_WELCOME_NEXT, 0, 0);
        break;
    }
    case WELCOME_TILES:
        sheet_open(T("App Tiles"));
        sheet_body(T("Pick a look for your apps: the tiles behind change as you go."));
        for (int l = LOOK_DEFAULT; l <= LOOK_TINTED; l++) sheet_add_choice(T(LOOK_NAME[l]), ACT_ICON_LOOK, l, NULL, S.icon_look == l);
        sheet_add(T("Continue"), ACT_WELCOME_NEXT, 0, 0);
        break;
    default:
        S.welcome = WELCOME_DONE;
        sheet_open(T("You\xE2\x80\x99re All Set"));
        sheet_body(T("Hold OK on an app for its options: move, hide or delete it.\n"
                     "Press Up, then OK, for the Control Center and Settings."));
        sheet_add(T("Start Using Home Max"), ACT_WELCOME_SKIP, 0, 0);
    }
    S.sheet.page = PAGE_WELCOME;
    S.sheet.locked = 1; /* Back doesn't close it: each step has its way on */
    S.sheet.index = index > 0 && index < S.sheet.n ? index : 0;
}

void welcome_next(void)
{
    do S.welcome++;
    while (S.welcome < WELCOME_DONE && !welcome_wanted(S.welcome));
    welcome_page(0);
}

/* done, or skipped: it isn't shown again */
void welcome_finish(void)
{
    S.onboarded = 1;
    S.language_offer_done = 1; /* (skipping welcome doesn't immediately pop up the draft notice) */
    net_post("/api/home", "{\"onboarded\":true}", 0);
    sheet_dismiss();
}

void deps_open_prompt(void)
{
    int p = S.sheet.split && !S.sheet.side ? PAGE_HOME : (S.sheet.parent ? S.sheet.parent : PAGE_HOME);
    int pi = S.sheet.split && !S.sheet.side ? S.sheet.index : S.sheet.parent_index;
    char body[512];
    sheet_open(T("Install Missing Add-ons"));
    S.sheet.wide = 1;
    S.sheet.parent = p;
    S.sheet.parent_index = pi;
    if (S.deps_installing) {
        text_fmt(body, sizeof body, T("Downloading and installing %s from Homebrew Channel repository\xE2\x80\xA6"),
                 S.deps_current[0] ? S.deps_current : T("add-ons"));
        sheet_body(body);
        sheet_add(T("Installing Add-ons\xE2\x80\xA6"), ACT_NONE, 0, 0);
        S.sheet.it[S.sheet.n - 1].disabled = 1;
        sheet_add(T("Cancel"), ACT_UP, 0, 0);
        return;
    }
    text_fmt(body, sizeof body,
             T("Home Chooser: %s  \xC2\xB7  LG Input Hook: %s\n"
               "Install Home Chooser and LG Input Hook from Homebrew Channel."),
             S.dep_home_chooser ? T("Installed") : T("Missing"),
             S.dep_input_hook ? T("Installed") : T("Missing"));
    sheet_body(body);
    if (S.deps_error[0]) sheet_body(S.deps_error);
    if (!S.dep_home_chooser || !S.dep_input_hook)
        sheet_add(T("Download & Install"), ACT_DEPS_INSTALL, 1, 0);
    sheet_add(T("Cancel"), ACT_UP, 0, 0);
}

void deps_start_install(const char *only_id)
{
    S.deps_installing = 1;
    S.deps_error[0] = 0;
    S.deps_poll = SDL_GetTicks() + 1000;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "action", "install");
    if (only_id && only_id[0]) cJSON_AddStringToObject(o, "id", only_id);
    char *body = cJSON_PrintUnformatted(o);
    net_post("/api/deps", body, TAG_DEPS_INSTALL);
    free(body);
    cJSON_Delete(o);
    if (S.sheet.open && S.sheet.page == PAGE_WELCOME) welcome_page(0);
    else if (S.sheet.open) deps_open_prompt();
}

void on_deps(Result *r)
{
    cJSON *o = r->status == 200 && r->body ? cJSON_Parse(r->body) : NULL;
    if (!o) {
        S.deps_installing = 0;
        S.deps_poll = 0;
        return;
    }
    int had_hook = S.dep_input_hook, had_chooser = S.dep_home_chooser;
    S.dep_input_hook = cJSON_IsTrue(cJSON_GetObjectItem(o, "inputHook"));
    S.dep_home_chooser = cJSON_IsTrue(cJSON_GetObjectItem(o, "homeChooser"));
    S.deps_installing = cJSON_IsTrue(cJSON_GetObjectItem(o, "installing"));
    text_fmt(S.deps_current, sizeof S.deps_current, "%s", jstr(o, "current"));
    text_fmt(S.deps_error, sizeof S.deps_error, "%s", jstr(o, "error"));
    cJSON_Delete(o);
    if (S.deps_installing) {
        S.deps_poll = SDL_GetTicks() + 1200;
        if (S.sheet.open && S.sheet.page == PAGE_WELCOME && S.welcome == WELCOME_DEPS) welcome_page(0);
        else if (S.sheet.open && !S.sheet.page) deps_open_prompt();
        return;
    }
    S.deps_poll = 0;
    if (S.deps_error[0]) toast(S.deps_error, 5000);
    if (S.dep_input_hook != had_hook || S.dep_home_chooser != had_chooser) {
        net_get_json("/api/home", TAG_HOME, 0, 0);
        net_get_json("/api/apps", TAG_APPS, 0, 0);
        if (!S.deps_error[0] && S.dep_input_hook && S.dep_home_chooser)
            toast(T("Add-ons installed"), 3000);
    }
    if (S.sheet.open && S.sheet.page == PAGE_WELCOME) {
        if (!S.deps_error[0] && S.dep_input_hook && S.dep_home_chooser && S.welcome == WELCOME_DEPS) welcome_next();
        else welcome_page(0);
    } else if (S.sheet.open && !S.sheet.page) {
        deps_open_prompt();
    } else if (S.sheet.open && (S.sheet.page == PAGE_HOME || (S.sheet.page == PAGE_MAIN && S.sheet.cat_page[S.sheet.cat] == PAGE_HOME))) {
        settings_page(PAGE_HOME, S.sheet.index);
    }
}

void deps_tick(void)
{
    if (S.deps_installing && S.deps_poll && SDL_GetTicks() >= S.deps_poll) {
        S.deps_poll = 0;
        net_get_json("/api/deps", TAG_DEPS, 0, 0);
    }
}
