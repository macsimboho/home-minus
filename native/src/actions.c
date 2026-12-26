/* Home+ native: what a sheet's buttons and Settings' rows do. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "home.h"

static void home_post(const char *body)
{
    if (S.home_pending) return;
    S.home_pending = 1;
    net_post("/api/home", body, TAG_HOME_SET);
}

static void home_mode(const char *mode, int welcome)
{
    if (S.home_pending) return;
    char body[96];
    snprintf(body, sizeof body, "{\"mode\":\"%s\",\"asked\":true%s}", mode,
             S.onboarded ? "" : ",\"onboarded\":false");
    S.home_welcome_next = welcome;
    home_post(body);
}

/* Home Chooser sets what the Home button opens: the service asks it to use Home+, and it asks the owner */
static void home_chooser(int welcome)
{
    if (S.home_pending) return;
    S.home_welcome_next = welcome;
    home_post(S.onboarded ? "{\"chooser\":true,\"asked\":true}" : "{\"chooser\":true,\"asked\":true,\"onboarded\":false}");
}

static int chooser(void) { return !strcmp(S.home_mode, "chooser"); }

static void toggle_row_set(int on)
{
    if (S.sheet.open && S.sheet.split && !S.sheet.side && S.sheet.index >= 0 && S.sheet.index < S.sheet.n &&
        S.sheet.it[S.sheet.index].toggle) {
        S.sheet.it[S.sheet.index].on = !!on;
        return;
    }
    settings_again();
}

void run_action(Action act, int arg, const char *id)
{
    App *a = item_app(S.focus);
    if (S.folder_view.open && S.folder_view.fi >= 0 && S.folder_view.fi < S.nfolders && S.folder_view.zone == 0) {
        Folder *f = &S.folders[S.folder_view.fi];
        if (S.folder_view.focus >= 0 && S.folder_view.focus < f->n) a = app_by_id(f->apps[S.folder_view.focus]);
    }
    App *chosen = act == ACT_DELETE_ASK || act == ACT_DELETE || act == ACT_UNHIDE || act == ACT_RECS ? app_by_id(id) : NULL; /* the button's app, now */
    if (!chosen && (act == ACT_DELETE_ASK || act == ACT_DELETE || act == ACT_UNHIDE)) {
        toast(T("That app is gone"), 3000);
        return;
    }
    switch (act) {
    case ACT_UPDATE_CHECK: updates_open(1); break;
    case ACT_UPDATE_AUTO: updates_action(act, arg); break;
    case ACT_UPDATE_KEEP: updates_keep(); break;
    case ACT_UPDATE_OPEN: updates_channel(); break;
    case ACT_CC_EDIT: /* the controls wobble; OK moves one, holding OK sizes or removes it */
        S.cc.editing = 1;
        S.cc.picked = -1;
        cc_pack();
        break;
    case ACT_CC_ADD:
        cc_add(arg);
        break;
    case ACT_CC_SIZE:
        if (S.cc.index < S.cc.n && arg >= 1 && arg <= 4) {
            CCItem *c = &S.cc.it[S.cc.index];
            const char size[2] = { (char)arg, 0 };
            if (!cc_fit(S.cc.index, size, cc_placed())) { /* it, or one after it, would leave the grid */
                cc_problem(T("No room for it at that size"));
                break;
            }
            char title[sizeof c->title_s];
            text_fmt(title, sizeof title, "%s", c->title_s);
            c->title_s[0] = 0; /* Large has a bigger name */
            cc_texts(c, title, "");
            cc_remember_size(c->id, arg);
            cc_save();
        }
        break;
    case ACT_CC_REMOVE:
        if (S.cc.index < S.cc.n) {
            CCItem *c = &S.cc.it[S.cc.index];
            tex_free(&c->title);
            tex_free(&c->value);
            memmove(c, c + 1, (size_t)(S.cc.n - S.cc.index - 1) * sizeof *c);
            S.cc.n--;
            cc_pack();
            if (S.cc.index >= S.cc.n) S.cc.index = S.cc.n ? S.cc.n - 1 : 0;
            cc_save();
        }
        break;
    case ACT_CC_RESET:
        cc_clear_saved_sizes();
        cc_post("{\"action\":\"reset\"}");
        if (S.at_page == PAGE_CC) toast(T("Control Center reset"), 2500);
        break;
    case ACT_CC_TOGGLE:
        if (arg >= 0 && arg < S.cc.ncat && !S.cc.cat[arg].pinned) {
            int idx = cc_find(S.cc.cat[arg].id);
            if (idx >= 0) {
                CCItem *c = &S.cc.it[idx];
                cc_remember_size(c->id, c->units);
                tex_free(&c->title);
                tex_free(&c->value);
                memmove(c, c + 1, (size_t)(S.cc.n - idx - 1) * sizeof *c);
                S.cc.n--;
                cc_pack();
                cc_save();
                S.cc.cat[arg].placed = 0;
            } else {
                cc_add(arg);
                if (cc_find(S.cc.cat[arg].id) >= 0) S.cc.cat[arg].placed = 1;
                else toast(T("No room in Control Center"), 3000);
            }
            settings_again();
        }
        break;
    case ACT_CC_LAYOUT_SIZE: {
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_CC_LAYOUT_SIZE, arg, id); break; }
        int idx = id && id[0] ? cc_find(id) : -1;
        if (idx >= 0 && arg >= 1 && arg <= 4) {
            CCItem *c = &S.cc.it[idx];
            const char try_sz[2] = { (char)arg, 0 };
            if (!cc_fit(idx, try_sz, cc_placed())) {
                toast(T("No room for it at that size"), 3000);
            } else {
                char title[sizeof c->title_s];
                text_fmt(title, sizeof title, "%s", c->title_s);
                c->title_s[0] = 0;
                cc_texts(c, title, c->value_s);
                cc_remember_size(c->id, arg);
                cc_save();
            }
        }
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_CC, S.sheet.parent_index);
        break;
    }
    case ACT_CC_AUTOCLOSE: {
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_CC_AUTOCLOSE, arg, id); break; }
        S.cc.auto_close_s = arg;
        S.cc.auto_close_ready = 1;
        char body[48];
        snprintf(body, sizeof body, "{\"ccAutoClose\":%d}", arg);
        net_post("/api/prefs", body, TAG_PREFS);
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_CC, S.sheet.parent_index);
        break;
    }
    case ACT_YOUTUBE_SHEET:
        youtube_sheet(0);
        break;
    case ACT_YT_FEED: {
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_YT_FEED, arg, id); break; }
        if (arg < 3 && !S.youtube_connected) {
            toast(T("Connect YouTube first"), 2500);
            break;
        }
        static const char *const FKEYS[] = { "fyp_subs", "fyp", "subs", "trending" };
        int nxt = (arg >= 0 && arg < 4) ? arg : 0;
        S.yt_feed = nxt;
        char body[48];
        snprintf(body, sizeof body, "{\"youtubeFeed\":\"%s\"}", FKEYS[nxt]);
        net_post("/api/prefs", body, TAG_PREFS);
        settings_page(PAGE_YOUTUBE, S.sheet.parent_index);
        break;
    }
    case ACT_YT_FALLBACK:
        S.yt_fallback_off = !S.yt_fallback_off;
        net_post("/api/prefs", S.yt_fallback_off ? "{\"youtubeFallback\":false}" : "{\"youtubeFallback\":true}", TAG_PREFS);
        toggle_row_set(!S.yt_fallback_off);
        break;
    case ACT_PLAY_START: /* (Stremio Origin's link can't say "from the start": only its receiver, paired, can) */
        if (a && is_stremio_origin(a) && !S.origin_paired) origin_offer(id);
        else if (a) resume_title(a, id, 1);
        break;
    case ACT_SO_PAIR: origin_pair(id); break; /* Stremio Origin (origin.c) */
    case ACT_SO_DIGIT: origin_type(); break;
    case ACT_SO_CANCEL: origin_cancel(); break;
    case ACT_SO_FORGET: origin_forget(); break;
    case ACT_RECS: /* the app's own recommendations in its Top Shelf, hidden or back */
        if (chosen) recs_toggle(chosen);
        break;
    case ACT_MOVE:
        if (S.folder_view.open) S.folder_view.moving = 1;
        else S.moving = 1;
        if (S.sheet.open) sheet_dismiss();
        break;
    case ACT_DELETE_ASK: { /* tvOS's question */
        char t[ID_LEN + 32];
        text_fmt(t, sizeof t, T("Delete \xE2\x80\x9C%s\xE2\x80\x9D?"), chosen->title);
        sheet_open(t);
        sheet_body(T("Deleting this app also deletes its data."));
        sheet_add_app(T("Delete"), ACT_DELETE, chosen->id, 1);
        sheet_add(T("Cancel"), ACT_CANCEL, 0, 0);
        S.sheet.index = 1; /* Cancel first, so a stray OK keeps the app */
        break;
    }
    case ACT_DELETE: {
        App *d = chosen;
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", d->id);
        char *body = cJSON_PrintUnformatted(o);
        net_post("/api/remove", body, TAG_DELETED);
        free(body);
        cJSON_Delete(o);
        d->deleted = 1; /* its tile goes now; the app list catches up once the TV has deleted it */
        for (int fi = 0; fi < S.nfolders; fi++) {
            Folder *f = &S.folders[fi];
            for (int j = 0; j < f->n; j++) {
                if (!strcmp(f->apps[j], d->id)) {
                    memmove(&f->apps[j], &f->apps[j + 1], (size_t)(f->n - j - 1) * ID_LEN);
                    f->n--;
                    break;
                }
            }
        }
        rebuild_items();
        char msg[ID_LEN + 32];
        text_fmt(msg, sizeof msg, T("Deleting %s\xE2\x80\xA6"), d->title);
        toast(msg, 3000);
        break;
    }
    case ACT_HIDE:
        if (a && S.nhidden < MAX_APPS) {
            char msg[200];
            text_fmt(msg, sizeof msg, T("%s is now in Hidden, at the end"), a->title);
            if (S.folder_view.open && S.folder_view.fi >= 0 && S.folder_view.fi < S.nfolders) {
                Folder *f = &S.folders[S.folder_view.fi];
                for (int j = 0; j < f->n; j++) {
                    if (!strcmp(f->apps[j], a->id)) {
                        memmove(&f->apps[j], &f->apps[j + 1], (size_t)(f->n - j - 1) * ID_LEN);
                        f->n--;
                        break;
                    }
                }
                folder_view_clamp();
            }
            copy_id(S.hidden[S.nhidden++], a->id);
            save_layout();
            rebuild_items();
            toast(msg, 3000);
        }
        break;
    case ACT_UNHIDE:
    case ACT_UNHIDE_ALL:
        for (int i = 0; i < S.nhidden; i++) {
            if (act == ACT_UNHIDE_ALL || !strcmp(S.hidden[i], chosen->id)) {
                memmove(&S.hidden[i], &S.hidden[i + 1], (S.nhidden - i - 1) * ID_LEN);
                S.nhidden--;
                i--;
            }
        }
        rebuild_items();
        save_layout();
        if (act == ACT_UNHIDE && S.nhidden > 0) {
            int p = S.sheet.parent, pi = S.sheet.parent_index, keep_idx = S.sheet.index;
            open_hidden_sheet();
            S.sheet.parent = p;
            S.sheet.parent_index = pi;
            if (S.sheet.n > 0) S.sheet.index = keep_idx < S.sheet.n ? keep_idx : S.sheet.n - 1;
        } else if (S.sheet.parent) {
            settings_page(S.sheet.parent, S.sheet.parent_index);
        } else {
            sheet_dismiss();
        }
        break;
    case ACT_HOME_MODE:
        if (!S.default_home_enabled && !S.home_pending) {
            home_mode(!strcmp(S.home_mode, "watch") ? "redirect" : "watch", 0);
            toggle_row_set(!S.noflash_active);
        }
        break;
    case ACT_DEFAULT_HOME:
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_DEFAULT_HOME, arg, id); break; }
        if (arg && !S.default_home_available) {
            toast(S.default_home_reason[0] ? S.default_home_reason : T("Default Home Max isn\xE2\x80\x99t available on this TV"), 6000);
            settings_page(S.sheet.parent ? S.sheet.parent : PAGE_HOME, S.sheet.parent_index);
            break;
        }
        home_post(arg ? "{\"defaultHome\":true}" : "{\"defaultHome\":false}");
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_HOME, S.sheet.parent_index);
        break;
    case ACT_STARTUP:
        if (!S.home_pending) {
            home_post(S.startup_enabled ? "{\"startupEnabled\":false}" : "{\"startupEnabled\":true}");
            toggle_row_set(!S.startup_enabled);
        }
        break;
    case ACT_SETUP_RETRY:
        setup_retry_now();
        break;
    case ACT_HOME_YES:
        if (chooser()) home_chooser(S.at_page == PAGE_WELCOME);
        else home_mode(S.noflash_available ? "redirect" : "watch", S.at_page == PAGE_WELCOME);
        break;
    case ACT_HOME_CHOOSER:
        home_chooser(0);
        break;
    case ACT_HOME_NO:
        home_mode("off", S.at_page == PAGE_WELCOME);
        break;
    case ACT_WELCOME_NEXT:
        welcome_next();
        break;
    case ACT_WELCOME_SKIP:
        welcome_finish();
        break;
    case ACT_DEPS_PROMPT:
        deps_open_prompt();
        break;
    case ACT_DEPS_INSTALL:
        deps_start_install(id);
        break;
    case ACT_SETTINGS_KEY:
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_SETTINGS_KEY, arg, id); break; }
        home_post(arg ? "{\"settingsKey\":true}" : "{\"settingsKey\":false}");
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_HOME, S.sheet.parent_index);
        break;
    case ACT_INPUT_KEY:
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_INPUT_KEY, arg, id); break; }
        home_post(arg ? "{\"inputKey\":true}" : "{\"inputKey\":false}");
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_HOME, S.sheet.parent_index);
        break;
    case ACT_HOME_TOGGLE: {
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_HOME_TOGGLE, arg, id); break; }
        home_mode(arg ? (S.noflash_available ? "redirect" : "watch") : "off", 0);
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_HOME, S.sheet.parent_index);
        break;
    }
    case ACT_CHOICE_PICK:
        run_action(S.choice_act, arg, id && id[0] ? id : S.choice_id);
        break;
    case ACT_REMOVE_ASK:
        sheet_open(T("Remove Home Max?"));
        sheet_body(T("This deletes Home Max\xE2\x80\x99s boot script, settings and sign-ins,\nturns off the Home button takeover and uninstalls Home Max."));
        sheet_add(T("Remove Home Max"), ACT_REMOVE, 0, 1);
        sheet_add(T("Cancel"), ACT_UP, 0, 0);
        S.sheet.index = 1; /* Cancel first, so a stray OK keeps Home Max */
        if (S.at_page) S.sheet.page = PAGE_CONFIRM, S.sheet.parent = S.at_page, S.sheet.parent_index = S.at_index;
        break;
    case ACT_REMOVE:
        setup_set(SETUP_REMOVING);
        net_post("/api/uninstall", "{}", TAG_UNINSTALL);
        break;
    case ACT_ABOUT_CODE: /* About, for a phone: a QR code for Home Max's page on GitHub (0) or the form for a compatibility report
                          * (1). The service draws those two and no other (service/about.js). Done and Back go back to the row */
        sheet_open(arg ? T("Compatibility Report") : T("Home Max on GitHub"));
        sheet_body(arg ? T("Scan this with your phone to say how Home Max runs on this TV.\n"
                           "The form is on GitHub, with your Home Max version filled in.\n"
                           "It needs a GitHub account.")
                       : T("Scan this with your phone, or go to\ngithub.com/macsimboho/home-minus"));
        S.qr_gen++;
        S.sheet_qr_s = arg ? 420 : 360; /* the form's address is the longer one: more modules, as big on a bigger card */
        net_get_image(arg ? "/api/about/qr/report" : "/api/about/qr/project", TAG_QR, 0, S.qr_gen, 0, 0, 0, PRIO_NOW);
        sheet_add(T("Done"), ACT_UP, 0, 0);
        if (S.at_page) S.sheet.page = PAGE_CONFIRM, S.sheet.parent = S.at_page, S.sheet.parent_index = S.at_index;
        break;
    case ACT_ABOUT_NOTICES: /* the notices About's own lines have no room for */
        sheet_open(T("Acknowledgements"));
        sheet_body(T("Not affiliated with LG, Apple, Google, Stremio, Trakt,\nJellyfin, Plex or Emby.\n"
                     "Uses the TMDB API but is not endorsed or certified by TMDB.\n"
                     "Streaming availability data from JustWatch.\n"
                     "Uses YouTube API Services: youtube.com/t/terms"));
        sheet_add(T("Done"), ACT_UP, 0, 0);
        if (S.at_page) S.sheet.page = PAGE_CONFIRM, S.sheet.parent = S.at_page, S.sheet.parent_index = S.at_index;
        break;
    case ACT_MEDIA_LINK: { /* the service gets a code (Jellyfin: after finding the server); Emby has none, so a phone signs in */
        if (arg == SRC_EMBY) {
            run_action(ACT_KEYS, arg, id);
            break;
        }
        char path[48];
        snprintf(path, sizeof path, "/api/%s/link", SRC_ID[arg]);
        char wait[200];
        if (arg == SRC_JELLYFIN) text_fmt(wait, sizeof wait, T("Looking for your Jellyfin server\xE2\x80\xA6"));
        else text_fmt(wait, sizeof wait, T("Asking %s for a code\xE2\x80\xA6"), SRC_NAME[arg]);
        toast(wait, 6000);
        net_post(path, "{}", TAG_MEDIA_LINK);
        S.media_poll_src = arg;
        if (S.at_page != PAGE_CONFIRM) settings_again();
        break;
    }
    case ACT_MEDIA_UNLINK: {
        char path[48];
        snprintf(path, sizeof path, "/api/%s/disconnect", SRC_ID[arg]);
        net_post(path, "{}", 0);
        S.src_connected[arg] = 0;
        if (arg == SRC_STREMIO) S.rail_stremio = 0;
        if (S.rail_source == arg) S.rail_source = SRC_NONE, rail_clear();
        if (S.at_page == PAGE_CONFIRM) settings_page(PAGE_ACCOUNTS, S.at_parent_index);
        else settings_again();
        break;
    }
    case ACT_TRAKT_LINK:
        toast(T("Asking Trakt for a code\xE2\x80\xA6"), 4000);
        net_post("/api/trakt/link", "{}", TAG_TRAKT_LINK);
        break;
    case ACT_TRAKT_UNLINK:
        net_post("/api/trakt/disconnect", "{}", 0);
        S.trakt_connected = 0;
        S.rail_sig[0] = 0;
        rail_request(SRC_STREMIO);
        toast(T("Trakt disconnected"), 3000);
        if (S.at_page == PAGE_CONFIRM) settings_page(PAGE_ACCOUNTS, S.at_parent_index);
        else settings_again();
        break;
    case ACT_YOUTUBE_LINK:
        toast(T("Asking Google for a code\xE2\x80\xA6"), 6000);
        net_post("/api/youtube/link", "{}", TAG_YOUTUBE_LINK);
        break;
    case ACT_YOUTUBE_UNLINK: /* (the service says YouTube's Top Shelf changed: the "featured" event) */
        net_post("/api/youtube/disconnect", "{}", 0);
        S.youtube_connected = 0;
        toast(T("YouTube disconnected"), 3000);
        if (S.at_page == PAGE_CONFIRM) settings_page(S.sheet.parent ? S.sheet.parent : PAGE_ACCOUNTS, S.at_parent_index);
        else settings_again();
        break;
    case ACT_ACCOUNT_ASK: { /* signing out (unpairing) asks first; Cancel and Back go back */
        char title[120];
        int origin = arg == ACCOUNT_STREMIO_ORIGIN;
        if (origin) text_fmt(title, sizeof title, T("Unpair Stremio Origin?"));
        else text_fmt(title, sizeof title, T("Sign Out of %s?"), arg == ACCOUNT_YOUTUBE ? "YouTube" : arg == SRC_COUNT ? "Trakt" : SRC_NAME[arg]);
        sheet_open(title);
        sheet_body(origin ? T("Its titles still play from where you left off.\nPlay From Beginning asks to pair again.")
                   : arg == ACCOUNT_YOUTUBE ? T("Your subscriptions leave YouTube\xE2\x80\x99s Top Shelf until you sign in again.")
                                            : T("Its Continue Watching leaves the Top Shelf until you sign in again."));
        if (origin) sheet_add(T("Unpair"), ACT_SO_FORGET, arg, 1);
        else sheet_add(T("Sign Out"), arg == ACCOUNT_YOUTUBE ? ACT_YOUTUBE_UNLINK : arg == SRC_COUNT ? ACT_TRAKT_UNLINK : ACT_MEDIA_UNLINK, arg, 1);
        sheet_add(T("Cancel"), ACT_UP, 0, 0);
        int from_yt = S.at_page == PAGE_YOUTUBE;
        S.sheet.index = 1; /* Cancel first, so a stray OK keeps the sign-in */
        S.sheet.page = PAGE_CONFIRM;
        S.sheet.parent = from_yt ? PAGE_YOUTUBE : PAGE_ACCOUNTS;
        S.sheet.parent_index = from_yt ? 0 : S.at_index;
        break;
    }
    case ACT_UP:
        if (S.at_page == PAGE_KEYS) keys_close();
        if (S.sheet.page == PAGE_SCREENSAVER) saver_close_qr();
        if (S.sheet.page == PAGE_WEATHER_QR) weather_close_qr();
        if (S.sheet.parent == PAGE_WEATHER) weather_open_sheet();
        else if (S.sheet.parent == PAGE_INPUT_OPTS) sheet_dismiss();
        else if (S.sheet.parent) settings_page(S.sheet.parent, S.sheet.parent_index);
        else if (S.sheet.page == PAGE_SEARCH_KB) search_open_sheet();
        else sheet_dismiss();
        break;
    case ACT_KEYS: /* TMDB's, Trakt's, YouTube's keys, Jellyfin's server address and Emby's sign-in, entered on a phone: the service opens a page for it, its link a QR code */
        S.keys_for = arg;
        net_post("/api/keys/open", arg == SRC_EMBY ? "{\"for\":\"emby\"}" : "{}", TAG_KEYS);
        if (S.at_page != PAGE_CONFIRM) settings_again();
        break;
    case ACT_ACCESSIBILITY:
        settings_page(PAGE_ACCESS, 0);
        break;
    case ACT_PAGE: /* a Settings page (App Tiles on the look that's on) */
        settings_page(arg, arg == PAGE_ICONS ? S.icon_look : 0);
        break;
    case ACT_HIDDEN: /* Back returns to its row */
        open_hidden_sheet();
        S.sheet.parent = S.at_page;
        S.sheet.parent_index = S.at_index;
        break;
    case ACT_LANGUAGES: /* the list of languages (language.c): Back returns to its row */
        language_list();
        S.sheet.parent = S.at_page;
        S.sheet.parent_index = S.at_index;
        break;
    case ACT_LANGUAGE: /* one picked there: back on the Language row, which says so */
        language_pick(id);
        settings_page(PAGE_GENERAL, S.at_parent_index);
        break;
    case ACT_LANGUAGE_OFFER: /* Use %s (1) or Keep English (0) on the one-time draft offer */
        language_offer_answer(arg);
        break;
    case ACT_LANGUAGE_REPORT: /* QR code for the translation correction form on GitHub (about.js) */
        sheet_open(T("Report a Wrong Line"));
        sheet_body(T("Scan this with your phone to report a wrong line in this translation.\n"
                     "The form is on GitHub, with the language and your Home Max version filled in.\n"
                     "It needs a GitHub account."));
        S.qr_gen++;
        S.sheet_qr_s = 420;
        net_get_image("/api/about/qr/translation", TAG_QR, 0, S.qr_gen, 0, 0, 0, PRIO_NOW);
        sheet_add(T("Done"), ACT_UP, 0, 0);
        S.sheet.page = PAGE_CONFIRM;
        S.sheet.parent = PAGE_LANGUAGES;
        S.sheet.parent_index = S.at_parent_index;
        break;
    case ACT_CLOCK:
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_CLOCK, arg, id); break; }
        S.clock24 = arg ? 1 : 0;
        S.clock_min = -1;
        net_post("/api/prefs", S.clock24 ? "{\"clock24\":true}" : "{\"clock24\":false}", 0);
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_GENERAL, S.sheet.parent_index);
        break;
    case ACT_DIM:
    case ACT_OFF: {
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(act, arg, id); break; }
        int is_dim = act == ACT_DIM;
        Uint32 ms = arg < 0 ? IDLE_NEVER : (Uint32)arg * 60000;
        if (is_dim) S.idle_dim_ms = ms;
        else S.idle_off_ms = ms;
        char body[48];
        snprintf(body, sizeof body, "{\"%s\":%d}", is_dim ? "dimMinutes" : "offMinutes", arg);
        net_post("/api/prefs", body, 0);
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_DISPLAY, S.sheet.parent_index);
        break;
    }
    case ACT_ICON_LOOK: { /* the tiles behind the sheet change as it's picked */
        static const char *const pref[] = { "default", "dark", "clear", "tinted" };
        char body[40];
        int was_tint = S.icon_look == LOOK_TINTED, is_tint = arg == LOOK_TINTED;
        S.icon_look = arg;
        snprintf(body, sizeof body, "{\"iconLook\":\"%s\"}", pref[arg]);
        net_post("/api/prefs", body, 0);
        if (!was_tint && !is_tint && S.sheet.open && S.sheet.split && !S.sheet.side && S.sheet.cat_page[S.sheet.cat] == PAGE_ICONS) {
            for (int l = LOOK_DEFAULT; l <= LOOK_TINTED && l < S.sheet.n; l++) S.sheet.it[l].check = (l == arg);
        } else {
            settings_again();
        }
        break;
    }
    case ACT_ICON_TINT: { /* OK steps to the next colour; a click picks the one under the pointer */
        int i = S.ptr_press && S.click_x >= 0 ? swatch_at((float)S.click_x) : -1;
        icon_tint_set(i >= 0 ? i : (S.icon_tint + 1) % NTINTS);
        break;
    }
    case ACT_SHELF:
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_SHELF, arg, id); break; }
        S.shelf_still = arg ? 1 : 0;
        net_post("/api/prefs", S.shelf_still ? "{\"shelfTurns\":false}" : "{\"shelfTurns\":true}", 0);
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_GENERAL, S.sheet.parent_index);
        break;
    case ACT_SHELF_DETAILS: {
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_SHELF_DETAILS, arg, id); break; }
        static const char *const pref[] = { "off", "compact", "full" };
        int next = (arg >= 0 && arg <= 2) ? arg : SHELF_DETAILS_FULL;
        char body[48];
        shelf_set_details(next);
        snprintf(body, sizeof body, "{\"topShelfDetails\":\"%s\"}", pref[next]);
        net_post("/api/prefs", body, TAG_PREFS);
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_GENERAL, S.sheet.parent_index);
        break;
    }
    case ACT_ORBIT:
        S.orbit_off = !S.orbit_off;
        net_post("/api/prefs", S.orbit_off ? "{\"pixelShift\":false}" : "{\"pixelShift\":true}", 0);
        toggle_row_set(!S.orbit_off);
        break;
    case ACT_CALM: /* covers are made from the icons: fetch them again to remake them */
        S.vivid_covers = !S.vivid_covers;
        net_post("/api/prefs", S.vivid_covers ? "{\"calmColours\":false}" : "{\"calmColours\":true}", 0);
        request_icons();
        toggle_row_set(!S.vivid_covers);
        break;
    case ACT_YT_HD:
        S.yt_hd_off = !S.yt_hd_off;
        net_post("/api/prefs", S.yt_hd_off ? "{\"ytHdThumb\":false}" : "{\"ytHdThumb\":true}", TAG_PREFS);
        toggle_row_set(!S.yt_hd_off);
        break;
    case ACT_REDUCE_MOTION:
    case ACT_REDUCE_TRANSPARENCY: {
        int *flag = act == ACT_REDUCE_MOTION ? &S.reduce_motion : &S.reduce_transparency;
        *flag = !*flag;
        char body[64];
        snprintf(body, sizeof body, "{\"%s\":%s}", act == ACT_REDUCE_MOTION ? "reduceMotion" : "reduceTransparency",
                 *flag ? "true" : "false");
        net_post("/api/prefs", body, 0);
        toggle_row_set(*flag);
        break;
    }
    case ACT_CC_BLUR_VIDEO:
        S.cc_blur_video = !S.cc_blur_video;
        net_post("/api/prefs", S.cc_blur_video ? "{\"ccBlurVideo\":true}" : "{\"ccBlurVideo\":false}", 0);
        toggle_row_set(S.cc_blur_video);
        break;
    case ACT_SOUNDS:
        S.sounds_off = !S.sounds_off;
        snd_enable(!S.sounds_off);
        net_post("/api/prefs", S.sounds_off ? "{\"sounds\":false}" : "{\"sounds\":true}", 0);
        toggle_row_set(!S.sounds_off);
        break;
    case ACT_SCREENSAVER: {
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_SCREENSAVER, arg, id); break; }
        static const int modes[] = { SAVER_MYSTIFY, SAVER_AURORA, SAVER_GEOMETRY, SAVER_CUSTOM, SAVER_BLACK, SAVER_OFF };
        static const char *const keys[] = { "mystify", "aurora", "geometry", "custom", "black", "off" };
        int nxt = (arg >= 0 && arg < 6) ? arg : 0;
        S.saver_mode = modes[nxt];
        char body[48];
        snprintf(body, sizeof body, "{\"screensaver\":\"%s\"}", keys[nxt]);
        net_post("/api/prefs", body, 0);
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_DISPLAY, S.sheet.parent_index);
        break;
    }
    case ACT_SCREENSAVER_QR:
        saver_open_qr();
        break;
    case ACT_WEATHER_PREF:
        S.weather_off = !S.weather_off;
        weather_rebuild();
        net_post("/api/prefs", S.weather_off ? "{\"weather\":false}" : "{\"weather\":true}", 0);
        toggle_row_set(!S.weather_off);
        break;
    case ACT_WEATHER_QR:
        weather_open_qr();
        break;
    case ACT_WEATHER_REFRESH:
        toast(T("Updating weather\xE2\x80\xA6"), 2500);
        net_post("/api/weather/refresh", "{}", TAG_WEATHER);
        break;
    case ACT_TIME_SYNC:
        toast(T("Syncing time\xE2\x80\xA6"), 2500);
        net_post("/api/time/sync", "{}", TAG_TIME_SYNC);
        break;
    case ACT_BOOT_FIRST:
        S.boot_first_off = !S.boot_first_off;
        net_post("/api/prefs", S.boot_first_off ? "{\"bootFirst\":false}" : "{\"bootFirst\":true}", 0);
        toggle_row_set(!S.boot_first_off);
        break;
    case ACT_SUPPRESS_HOME:
        S.suppress_off = !S.suppress_off;
        net_post("/api/prefs", S.suppress_off ? "{\"suppressStockHome\":false}" : "{\"suppressStockHome\":true}", 0);
        toggle_row_set(!S.suppress_off);
        break;
    case ACT_TRIM_SYSTEM:
        S.trim_off = !S.trim_off;
        net_post("/api/prefs", S.trim_off ? "{\"trimSystem\":false}" : "{\"trimSystem\":true}", 0);
        toggle_row_set(!S.trim_off);
        break;
    case ACT_BG_AIRPLAY:
        S.bg_airplay = !S.bg_airplay;
        net_post("/api/prefs", S.bg_airplay ? "{\"bgAirplay\":true}" : "{\"bgAirplay\":false}", 0);
        toggle_row_set(S.bg_airplay);
        break;
    case ACT_BG_EPG:
        S.bg_epg_off = !S.bg_epg_off;
        net_post("/api/prefs", S.bg_epg_off ? "{\"bgEpg\":false}" : "{\"bgEpg\":true}", 0);
        toggle_row_set(!S.bg_epg_off);
        break;
    case ACT_BG_IOT:
        S.bg_iot_off = !S.bg_iot_off;
        net_post("/api/prefs", S.bg_iot_off ? "{\"bgIot\":false}" : "{\"bgIot\":true}", 0);
        toggle_row_set(!S.bg_iot_off);
        break;
    case ACT_DIAG_LOG:
        S.diag_log = !S.diag_log;
        net_post("/api/prefs", S.diag_log ? "{\"diagLogging\":true}" : "{\"diagLogging\":false}", 0);
        toggle_row_set(S.diag_log);
        break;
    case ACT_SYSINFO:
        sysinfo_open();
        break;
    case ACT_SYSINFO_CLEAR:
        toast(T("Freeing memory\xE2\x80\xA6"), 2500);
        net_post("/api/sysinfo/clear", "{}", TAG_SYSINFO_CLEAR);
        break;
    case ACT_SVC_RESTART:
        toast(T("Restarting service\xE2\x80\xA6"), 4000);
        net_post("/api/service/restart", "{}", TAG_SVC_RESTART);
        break;
    case ACT_CANCEL:
        if (S.sheet.page == PAGE_SEARCH || S.sheet.page == PAGE_SEARCH_KB) search_close();
        break;
    case ACT_FOLDER_OPEN:
        if (S.sheet.open) sheet_dismiss();
        folder_open_sheet(arg);
        break;
    case ACT_FOLDER_ADD_APP:
        folder_add_app_sheet(arg);
        break;
    case ACT_FOLDER_MOVE:
        if (S.sheet.open) sheet_dismiss();
        if (arg >= 0 && arg < S.nfolders) {
            if (!S.folder_view.open || S.folder_view.fi != arg) folder_view_open(arg);
            if (S.folders[arg].n > 1) { S.folder_view.zone = 0; S.folder_view.moving = 1; }
        }
        break;
    case ACT_ADD_TO_FOLDER:
        folder_pick_app(id);
        break;
    case ACT_FOLDER_PUT:
        folder_put(arg, id);
        sheet_dismiss();
        break;
    case ACT_FOLDER_NEW:
        folder_new(id);
        sheet_dismiss();
        break;
    case ACT_FOLDER_REMOVE_APP:
        folder_remove_app(arg, id);
        break;
    case ACT_FOLDER_RENAME:
        folder_rename_sheet(arg);
        break;
    case ACT_FOLDER_SET_NAME:
        folder_set_name(arg, id);
        break;
    case ACT_FOLDER_DELETE:
        folder_delete(arg);
        break;
    case ACT_TVSTATUS_BT:
        tvstatus_bt_toggle(arg);
        break;
    case ACT_TVSTATUS_REFRESH:
        net_get_json("/api/tvstatus", TAG_TVSTATUS, 0, 0);
        break;
    case ACT_SEARCH_KB:
        search_open_kb();
        break;
    case ACT_SEARCH_QR:
        if (arg) { search_close(); search_open_sheet(); }
        else search_open_qr();
        break;
    case ACT_SEARCH_KEY:
        search_kb_activate(arg ? arg : S.sheet.it[S.sheet.index].kb_row);
        break;
    case ACT_SEARCH_CLEAR:
        S.search_q[0] = 0;
        search_run();
        if (S.sheet.page == PAGE_SEARCH_KB) search_open_kb();
        else search_open_sheet();
        break;
    case ACT_SEARCH_YOUTUBE:
        search_close();
        sheet_dismiss();
        if (id && id[0]) {
            cJSON *p = cJSON_CreateObject(), *tgt = cJSON_AddObjectToObject(p, "target");
            cJSON_AddStringToObject(tgt, "intent", "SearchContent");
            cJSON_AddStringToObject(tgt, "intentParam", id);
            char *ps = cJSON_PrintUnformatted(p);
            launch_app(YOUTUBE_APP, ps, NULL);
            free(ps);
            cJSON_Delete(p);
        }
        break;
    case ACT_WP_MODE: {
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_WP_MODE, arg, id); break; }
        static const char *const keys[] = { "default", "aurora", "midnight", "sunset", "photo" };
        int nxt = (arg >= 0 && arg < 5) ? arg : 0;
        wp_set_mode(keys[nxt]);
        char body[48];
        snprintf(body, sizeof body, "{\"wallpaper\":\"%s\"}", keys[nxt]);
        net_post("/api/prefs", body, 0);
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_DISPLAY, S.sheet.parent_index);
        break;
    }
    case ACT_WP_DIM: {
        if (S.at_page != PAGE_CHOICE) { settings_open_choice(ACT_WP_DIM, arg, id); break; }
        wp_set_dim(arg);
        char body[48];
        snprintf(body, sizeof body, "{\"wallpaperDim\":%d}", arg);
        net_post("/api/prefs", body, 0);
        settings_page(S.sheet.parent ? S.sheet.parent : PAGE_DISPLAY, S.sheet.parent_index);
        break;
    }
    case ACT_YT_STD_ICON:
        S.yt_std_icon = !S.yt_std_icon;
        net_post("/api/prefs", S.yt_std_icon ? "{\"youtubeStandardIcon\":true}" : "{\"youtubeStandardIcon\":false}", TAG_PREFS);
        if (S.sheet.open && S.sheet.split) toggle_row_set(S.yt_std_icon);
        break;
    case ACT_KB_LAYOUTS:
        kb_layouts_sheet();
        S.sheet.parent = S.at_page ? S.at_page : PAGE_GENERAL;
        S.sheet.parent_index = S.at_index;
        break;
    case ACT_KB_LAYOUT_TOGGLE:
        kb_layout_toggle(id);
        break;
    case ACT_KB_KEY:
        search_kb_activate(arg ? arg : S.sheet.it[S.sheet.index].kb_row);
        break;
    case ACT_KB_TEXT_SAVE:
        if (S.kb_done_act == ACT_APP_RENAME) {
            app_set_custom_title(S.kb_done_id, S.kb_text);
            sheet_dismiss();
        } else if (S.kb_done_act == ACT_INPUT_RENAME) {
            input_label_set(S.kb_done_id, S.kb_text);
            sheet_dismiss();
        } else if (S.kb_done_act == ACT_FOLDER_RENAME_CUSTOM) {
            folder_set_name(S.kb_done_arg, S.kb_text);
        } else {
            sheet_dismiss();
        }
        break;
    case ACT_KB_TEXT_CLEAR:
        S.kb_text[0] = 0;
        if (S.sheet.page == PAGE_SEARCH_KB) {
            S.search_q[0] = 0;
            search_run();
            search_open_kb();
        } else {
            kb_open_text(S.kb_title, S.kb_text, S.kb_done_act, S.kb_done_arg, S.kb_done_id);
        }
        break;
    case ACT_KB_SHOW_VKB:
        SDL_StopTextInput();
        SDL_StartTextInput();
        break;
    case ACT_LG_KEYBOARD:
        S.lg_keyboard = !S.lg_keyboard;
        net_post("/api/prefs", S.lg_keyboard ? "{\"lgKeyboard\":true}" : "{\"lgKeyboard\":false}", 0);
        toggle_row_set(S.lg_keyboard);
        break;
    case ACT_INPUT_RENAME:
        if (id && id[0]) {
            char cur[120] = "";
            for (int i = 0; i < S.ninput_labels; i++)
                if (!strcmp(S.input_labels[i].id, id)) { snprintf(cur, sizeof cur, "%s", S.input_labels[i].name); break; }
            if (!cur[0]) {
                for (int i = 0; i < S.cc.ninputs; i++) {
                    if (!strcmp(S.cc.inputs[i].app, id)) {
                        snprintf(cur, sizeof cur, "%s", S.cc.inputs[i].name);
                        char *sep = strstr(cur, " \xC2\xB7 ");
                        if (sep) *sep = 0;
                        break;
                    }
                }
            }
            kb_open_text(T("Rename Input"), cur, ACT_INPUT_RENAME, 0, id);
        }
        break;
    case ACT_INPUT_RENAME_RESET:
        input_label_set(id, "");
        break;
    case ACT_INPUT_DEVICE_INFO:
        S.input_device_off = !S.input_device_off;
        net_post("/api/prefs", S.input_device_off ? "{\"inputDeviceInfo\":false}" : "{\"inputDeviceInfo\":true}", TAG_PREFS);
        net_get_json("/api/control", TAG_CONTROL, 1, 0);
        toggle_row_set(!S.input_device_off);
        break;
    case ACT_INPUT_ICONS:
        input_icons_sheet();
        break;
    case ACT_INPUT_ICON_PICK:
        input_icon_picker(id);
        break;
    case ACT_INPUT_ICON_SET:
        input_icon_toggle(S.edit_input_id, id);
        break;
    case ACT_APP_RENAME:
        if (id && id[0]) {
            App *ta = app_by_id(id);
            kb_open_text(T("Rename App"), ta ? ta->title : "", ACT_APP_RENAME, 0, id);
        }
        break;
    case ACT_APP_RESET_NAME:
        app_set_custom_title(id, "");
        break;
    case ACT_FOLDER_RENAME_CUSTOM:
        if (arg >= 0 && arg < S.nfolders)
            kb_open_text(T("Rename Folder"), S.folders[arg].name, ACT_FOLDER_RENAME_CUSTOM, arg, "");
        break;
    case ACT_SEARCH_SETTING:
        search_open_setting(id);
        break;
    case ACT_WP_PICK:
        wp_open_picker();
        break;
    case ACT_WP_SELECT:
        wp_set_file(id);
        wp_set_mode("photo");
        {
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "wallpaper", "photo");
            cJSON_AddStringToObject(o, "wallpaperFile", id ? id : "");
            char *body = cJSON_PrintUnformatted(o);
            net_post("/api/prefs", body, 0);
            free(body);
            cJSON_Delete(o);
        }
        wp_open_picker();
        break;
    default: break;
    }
}
