/* Home+ native: Settings, like tvOS's: its pages listed on the left, the one on show on the right. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "home.h"

/* ---- Settings: each row shows its current value under its name's line on what it does; OK or Left
 * and Right change it, › opens another sheet, and Back goes back to the list of pages. */

#define SWATCH_PITCH 50

static int cc_preview_page(void)
{
    return S.sheet.split && (S.sheet.page == PAGE_CC ||
           (S.sheet.side && S.sheet.cat >= 0 && S.sheet.cat < S.sheet.ncat && S.sheet.cat_page[S.sheet.cat] == PAGE_CC));
}

/* The room a row leaves its name and the line under it: its width, less its margins, what draw_row puts on its right
 * (its value and arrows, a tick, the colours) and a gap. A Settings page's rows step with Left and Right (stepper). */
static int row_room(const SheetItem *it, int stepper)
{
    static int arrow, tick;
    if (!arrow) arrow = text_width(S.f_semi, 34, "\xE2\x80\xBA"), tick = text_width(S.f_medium, SHEET_BUTTON_PX, "\xE2\x9C\x93");
    int w = S.sheet.split ? (SPLIT_W - SPLIT_SIDE - 2 * PAD - (cc_preview_page() ? 374 : 0)) : (S.sheet.wide ? 900 : SHEET_W) - 2 * PAD, right = 0;
    if (it->swatches) {
        right = SWATCH_D + (NTINTS - 1) * SWATCH_PITCH + 6; /* (the ring round the one that's on) */
    } else if (it->toggle) {
        right = SWITCH_W;
    } else if (it->check) {
        right = tick;
    } else {
        if (stepper && it->val) right = 2 * arrow + 32;
        else if (it->chevron) right = arrow + (it->val ? 14 : 0);
        if (it->val) right += it->vw;
    }
    return w - 2 * 36 - (right ? right + 24 : 0);
}

void settings_row(const char *label, const char *value, Action act, int arg, int chevron, int destructive)
{
    if (S.sheet.n >= MAX_SHEET) return;
    SheetItem row = { 0 }; /* (its value first: its name has the room that leaves) */
    row.chevron = chevron;
    if (value && *value) row.val = text_render(S.f_medium, SHEET_BUTTON_PX, value, 380, &row.vw, &row.vh);
    int room = row_room(&row, S.sheet.split && settings_steps(act));
    sheet_add_w(label, act, arg, destructive, room < 600 ? room : 600);
    SheetItem *it = &S.sheet.it[S.sheet.n - 1];
    it->chevron = chevron;
    it->val = row.val, it->vw = row.vw, it->vh = row.vh;
}

static const char *minutes(Uint32 ms, Uint32 dflt, char *buf, size_t cap)
{
    if (ms == IDLE_NEVER) return T("Never");
    text_fmt(buf, cap, T("%d min"), (int)((ms ? ms : dflt) / 60000));
    return buf;
}

/* Settings' pages, in the list on the left: each with its glyph and a line on what's in it */
static const struct { int page; const char *name, *about; int icon; } CATS[] = {
    { PAGE_HOME, TN("Remote"), TN("What the Home, Settings and Input buttons open."), ICON_REMOTE },
    { PAGE_DISPLAY, TN("Display & OLED"), TN("Wallpaper, screensaver and screen idle timers."), ICON_BRIGHTNESS },
    { PAGE_ICONS, TN("App Tiles"), TN("How every app\xE2\x80\x99s tile looks."), ICON_TILES },
    { PAGE_CC, TN("Control Center"), TN("Choose which controls appear in the Control Center."), ICON_CONTROLS },
    { PAGE_GENERAL, TN("General"), TN("Sounds, widgets, Top Shelf and hidden apps."), ICON_SETTINGS },
    { PAGE_ACCESS, TN("Accessibility"), TN("Less motion, and less see-through glass."), ICON_ACCESS },
    { PAGE_ACCOUNTS, TN("Accounts"), TN("Continue Watching, and what\xE2\x80\x99s popular on your apps."), ICON_PERSON },
    { PAGE_SYSTEM, TN("System & Memory"), TN("RAM optimization, background services and time sync."), ICON_RAM },
    { PAGE_TV, TN("TV Settings"), TN("LG\xE2\x80\x99s own settings."), ICON_TV },
    { PAGE_ABOUT, TN("About"), TN("Updates, info and removing Home Max."), ICON_INFO },
};
#define NCATS ((int)(sizeof CATS / sizeof CATS[0]))

/* the pages this TV has a use for */
static int cat_shown(int page)
{
    if (page == PAGE_CC) return 1;
    if (page == PAGE_TV) return S.nsettings > 0;
    return 1;
}

static void cats_build(void)
{
    static Tex *cache[MAX_CATS];
    static int cw[MAX_CATS], ch[MAX_CATS];
    static unsigned seen;
    static int was_oled = -1, was_tv = -1;
    int has_tv = S.nsettings > 0;
    if (lang_stale(&seen) || was_oled != S.is_oled || was_tv != has_tv) {
        for (int i = 0; i < MAX_CATS; i++) tex_free(&cache[i]);
        was_oled = S.is_oled;
        was_tv = has_tv;
    }
    S.sheet.ncat = 0;
    for (int i = 0; i < NCATS && S.sheet.ncat < MAX_CATS; i++) {
        if (!cat_shown(CATS[i].page)) continue;
        int c = S.sheet.ncat++;
        S.sheet.cat_page[c] = CATS[i].page;
        S.sheet.cat_icon[c] = CATS[i].icon;
        if (!cache[c]) {
            const char *override = (CATS[i].page == PAGE_DISPLAY && !S.is_oled) ? T("Display") : NULL;
            cache[c] = override
                ? text_render(S.f_medium, 29, override, SPLIT_SIDE - PAD - PAD / 2 - 76 - 24, &cw[c], &ch[c])
                : text_render(S.f_medium, 29, T(CATS[i].name), SPLIT_SIDE - PAD - PAD / 2 - 76 - 24, &cw[c], &ch[c]);
        }
        S.sheet.cat_tex[c] = cache[c];
        S.sheet.cat_w[c] = cw[c];
        S.sheet.cat_h[c] = ch[c];
    }
}

/* where a page is in the list on the left (-1: not one of them) */
static int cat_of(int page)
{
    for (int c = 0; c < S.sheet.ncat; c++)
        if (S.sheet.cat_page[c] == page) return c;
    return -1;
}

/* Left/Right swatches use input.c; all other rows use OK for toggles or dropdown choice menus so Left always returns to categories. */
int settings_steps(Action act)
{
    (void)act;
    return 0;
}

/* a line on what the last row does, under its name */
static void settings_desc(const char *text)
{
    if (!S.sheet.n) return;
    SheetItem *it = &S.sheet.it[S.sheet.n - 1];
    int room = row_room(it, S.sheet.split && settings_steps(it->act));
    tex_free(&it->desc);
    it->desc = text_render(S.f_medium, SPLIT_DESC_PX, text, room < 760 ? room : 760, &it->dw, &it->dh);
}

static void row(const char *label, const char *value, Action act, int arg, int chevron, const char *desc)
{
    settings_row(label, value, act, arg, chevron, 0);
    if (desc) settings_desc(desc);
}

static void toggle_row(const char *label, int on, Action act, int arg, const char *desc)
{
    if (S.sheet.n >= MAX_SHEET) return;
    SheetItem tmp = { 0 };
    tmp.toggle = 1;
    int room = row_room(&tmp, 0);
    sheet_add_w(label, act, arg, 0, room < 600 ? room : 600);
    SheetItem *it = &S.sheet.it[S.sheet.n - 1];
    it->toggle = 1;
    it->on = !!on;
    if (desc) settings_desc(desc);
}

static const char *cc_autoclose_label(int sec, char *buf, size_t cap)
{
    if (sec <= 0) return T("Off");
    if (sec < 60) text_fmt(buf, cap, T("%d sec"), sec);
    else text_fmt(buf, cap, T("%d min"), sec / 60);
    return buf;
}

static const char *yt_feed_label(int feed)
{
    static const char *const F[4] = {
        TN("For You & Subscriptions"), TN("For You"), TN("Subscriptions"), TN("Trending")
    };
    return T(F[(feed >= 0 && feed < 4) ? feed : 0]);
}

static int yt_accounts_index = 0;

void youtube_sheet(int index)
{
    if (S.sheet.split && !S.sheet.side)
        yt_accounts_index = S.sheet.index;
    else if (S.sheet.page == PAGE_ACCOUNTS)
        yt_accounts_index = S.sheet.index;
    sheet_open("YouTube");
    S.sheet.wide = 1;
    S.sheet.page = PAGE_YOUTUBE;
    S.sheet.parent = PAGE_ACCOUNTS;
    S.sheet.parent_index = yt_accounts_index;
    if (S.youtube_connected)
        sheet_add(T("Sign Out"), ACT_ACCOUNT_ASK, ACCOUNT_YOUTUBE, 1);
    else
        sheet_add(T("Connect YouTube"), S.youtube_configured ? ACT_YOUTUBE_LINK : ACT_KEYS, ACCOUNT_YOUTUBE, 0);
    row(T("YouTube Feed"), yt_feed_label(S.yt_feed), ACT_YT_FEED, 0, 1,
        T("Choose what appears in YouTube\xE2\x80\x99s Top Shelf."));
    toggle_row(T("Fallback to Trending"), !S.yt_fallback_off, ACT_YT_FALLBACK, 0,
        T("Show trending videos if your feed is unavailable or disconnected."));
    sheet_add(T("Done"), ACT_UP, 0, 0);
    if (index >= 0 && index < S.sheet.n) S.sheet.index = index;
}

/* Settings: its pages on the left, the one on show on the right. PAGE_MAIN is the list itself, with
 * focus on page index (shown on the right); any other page has focus on its row index. */
void settings_page(int page, int index)
{
    if (page == PAGE_WELCOME) { /* the welcome steps (setup.c): their choices are Settings' own */
        welcome_page(index);
        return;
    }
    if (page == PAGE_LANGUAGES) { /* Back from Report a Wrong Line returns to the Language list */
        language_list();
        S.sheet.parent = PAGE_GENERAL;
        S.sheet.parent_index = index;
        return;
    }
    if (page == PAGE_YOUTUBE) {
        youtube_sheet(index);
        return;
    }
    if (page == PAGE_INPUT_ICONS) {
        input_icons_sheet();
        if (index >= 0 && index < S.sheet.n) S.sheet.index = index;
        return;
    }
    char v[96], v2[96];
    int home_on = S.home_mode[0] && strcmp(S.home_mode, "off"), chooser = !strcmp(S.home_mode, "chooser");
    sheet_open(T("Settings"));
    S.sheet.split = 1; /* (before its rows: their room is a page's, row_room) */
    cats_build();
    int side = cat_of(page) < 0, cat = side ? index : cat_of(page);
    if (cat < 0 || cat >= S.sheet.ncat) cat = 0;
    page = S.sheet.cat_page[cat];
    S.sheet.cat = cat;
    S.sheet.page = page;
    if (side) index = 0;
    int languages = S.nlanguages > 1; /* (English and another: General has a Language row) */
    for (int i = 0; i < NCATS; i++) {
        if (CATS[i].page != page) continue;
        const char *about = page == PAGE_GENERAL && languages ? T("Language, widgets, Top Shelf and hidden apps.") : T(CATS[i].about);
        const char *pname = (page == PAGE_DISPLAY && !S.is_oled) ? T("Display") : T(CATS[i].name);
        S.sheet.ptitle = text_render(S.f_semi, SPLIT_TITLE_PX, pname, 900, &S.sheet.ptw, &S.sheet.pth);
        S.sheet.psub = text_render(S.f_medium, SHEET_BODY_PX, about, 1000, &S.sheet.psw, &S.sheet.psh);
    }
    switch (page) {
    case PAGE_HOME:
        if (chooser) { /* Home Chooser sets what the Home button opens: OK asks it to use Home Max */
            row(T("Home Button"), "Home Chooser", ACT_HOME_CHOOSER, 0, 0, T("Home Chooser sets what it opens. OK asks it to use Home Max."));
        } else {
            row(T("Home Button"), home_on ? T("Opens Home Max") : T("Opens LG Home"), ACT_HOME_TOGGLE, 0, 1,
                T("Home Max in place of LG\xE2\x80\x99s home screen, after apps too."));
            row(T("Default Home App"), S.default_home_enabled ? "Home Max" : T("LG Home"), ACT_DEFAULT_HOME, 0, 1,
                !S.default_home_available ? (S.default_home_reason[0] ? S.default_home_reason :
                T("Default Home Max isn\xE2\x80\x99t available on this TV.")) :
                T("Home Max as the TV\xE2\x80\x99s default Home app. LG Home stays available."));
            toggle_row(T("Open Home Max at Startup"), S.startup_enabled, ACT_STARTUP, 0,
                T("Open Home Max after the TV starts. Off leaves startup to the TV."));
            if (home_on && S.noflash_available && !S.default_home_enabled)
                toggle_row(T("No Flash"), S.noflash_active, ACT_HOME_MODE, 0,
                    T("LG\xE2\x80\x99s home screen never shows, not even for a moment."));
        }
        if (!S.dep_input_hook) {
            row(T("Settings Button"), T("Needs LG Input Hook"), ACT_DEPS_PROMPT, 0, 0, T("The Control Center, over other apps too."));
            S.sheet.it[S.sheet.n - 1].disabled = 1;
            row(T("Input Button"), T("Needs LG Input Hook"), ACT_DEPS_PROMPT, 0, 0, T("The Control Center\xE2\x80\x99s inputs, over other apps too."));
            S.sheet.it[S.sheet.n - 1].disabled = 1;
        } else if (S.settings_key_available) { /* Home Max's key filter or LG Input Hook catches the keys */
            row(T("Settings Button"), S.settings_key ? T("Control Center") : T("LG Quick Settings"), ACT_SETTINGS_KEY, 0, 1,
                T("The Control Center, over other apps too."));
            row(T("Input Button"), S.input_key ? T("Home Max Inputs") : T("LG Input Picker"), ACT_INPUT_KEY, 0, 1,
                T("The Control Center\xE2\x80\x99s inputs, over other apps too."));
        }
        if (!S.dep_input_hook || !S.dep_home_chooser)
            row(T("Install Missing Add-ons"), S.deps_installing ? T("Installing Add-ons\xE2\x80\xA6") : T("Download"), ACT_DEPS_PROMPT, 0, 1,
                T("Install Home Chooser and LG Input Hook from Homebrew Channel."));
        if (chooser && !S.settings_key_available && S.dep_input_hook) /* (on webOS 6 to 9 Home Max's key filter stays out of Home Chooser's list) */
            sheet_body(T("LG Input Hook from Homebrew Channel lets the Settings and\n"
                         "Input buttons open Home Max\xE2\x80\x99s Control Center (see the README)."));
        else if (!S.noflash_available && !S.settings_key_available && S.dep_input_hook)
            sheet_body(T("On this TV, LG Input Hook from Homebrew Channel opens Home Max\n"
                         "without LG\xE2\x80\x99s home screen showing first (see the README)."));
        if (0) (void)T("Install LG Input Hook in Home Max Settings \xE2\x86\x92 Remote.");
        break;
    case PAGE_DISPLAY: {
        char wpd[16];
        text_fmt(wpd, sizeof wpd, T("%d%%"), S.wp_dim);
        row(T("Home Wallpaper"), wp_label(S.wp_mode), ACT_WP_MODE, 0, 1,
            T("Background behind tiles: dark, colour gradient or custom photo."));
        row(T("Choose Wallpaper Photo"), S.wp_file, ACT_WP_PICK, 0, 1,
            T("Pick an uploaded photo for the home screen background."));
        row(T("Wallpaper Dim"), wpd, ACT_WP_DIM, 0, 1,
            T("Darkens the wallpaper so tiles and text stay legible."));
        row(T("Screensaver"), saver_label(S.saver_mode), ACT_SCREENSAVER, 0, 1,
            T("Shown when idle: geometric visuals, custom photos or black."));
        row(T("Screensaver Photos"), "", ACT_SCREENSAVER_QR, 0, 1,
            T("Upload your own photos from a phone using a QR code."));
        row(T("Dim After"), minutes(S.idle_dim_ms, IDLE_DIM_MS, v, sizeof v), ACT_DIM, 0, 1,
            T("With no key pressed, all but the focused tile dims."));
        row(T("Turn Off After"), minutes(S.idle_off_ms, IDLE_OFF_MS, v2, sizeof v2), ACT_OFF, 0, 1,
            T("Starts the screensaver, or turns the screen black. A key wakes it."));
        if (S.is_oled) toggle_row(T("Pixel Shift"), !S.orbit_off, ACT_ORBIT, 0, T("The picture moves a pixel every minute."));
        break;
    }
    case PAGE_ICONS: {
        static const char *const about[] = { TN("Each app\xE2\x80\x99s own colours."), TN("Each logo on a dark tile."),
                                             TN("Frosted glass, with white logos."), TN("Glass in a colour, with the logo in a pale tint of it.") };
        for (int l = LOOK_DEFAULT; l <= LOOK_TINTED; l++) {
            sheet_add(T(LOOK_NAME[l]), ACT_ICON_LOOK, l, 0);
            S.sheet.it[S.sheet.n - 1].check = S.icon_look == l;
            settings_desc(T(about[l]));
        }
        if (S.icon_look == LOOK_TINTED) {
            SheetItem row = { 0 };
            row.swatches = 1; /* (its name in the room the colours leave) */
            sheet_add_w(T(TINTS[S.icon_tint].name), ACT_ICON_TINT, 0, 0, row_room(&row, 0));
            S.sheet.it[S.sheet.n - 1].swatches = 1;
            settings_desc(T("Left and Right pick another colour."));
        }
        toggle_row(T("Standard YouTube Icon"), S.yt_std_icon, ACT_YT_STD_ICON, 0,
            T("Use the standard red YouTube icon for YouTube AdFree."));
        break;
    }
    case PAGE_CC:
        if (!S.cc.ncat) net_get_json("/api/control", TAG_CONTROL, 1, 0);
        if (S.settings_key_available && S.piccap) {
            toggle_row(T("Blur Over Video"), S.cc_blur_video, ACT_CC_BLUR_VIDEO, 0,
                T("Pauses PicCap while the Control Center is open."));
            sheet_body(T("Over other apps, the Control Center\xE2\x80\x99s glass blurs what\xE2\x80\x99s behind it.\n"
                         "The TV captures video for one app at a time, and PicCap has it:\n"
                         "Blur Over Video pauses PicCap while the Control Center is open,\n"
                         "so its glass can blur the video too."));
        }
        for (int i = 0; i < S.cc.ncat && S.sheet.n < MAX_SHEET - 4; i++) {
            if (!S.cc.cat[i].available || S.cc.cat[i].pinned) continue;
            toggle_row(S.cc.cat[i].title, S.cc.cat[i].placed, ACT_CC_TOGGLE, i, S.cc.cat[i].group);
        }
        for (int i = 0; i < S.cc.n && S.sheet.n < MAX_SHEET - 4; i++) {
            int cat = -1;
            for (int c = 0; c < S.cc.ncat; c++) if (!strcmp(S.cc.cat[c].id, S.cc.it[i].id)) { cat = c; break; }
            if (cat < 0 || !S.cc.cat[cat].sizes[1]) continue;
            char lbl[160];
            const char *cname = S.cc.it[i].name_s[0] ? S.cc.it[i].name_s : S.cc.it[i].title_s;
            text_fmt(lbl, sizeof lbl, T("Size: %s"), cname);
            row(lbl, cc_size_label(S.cc.it[i].units), ACT_CC_LAYOUT_SIZE, 0, 1, T("Change how much space this control takes."));
            copy_id(S.sheet.it[S.sheet.n - 1].id, S.cc.it[i].id);
        }
        {
            char acb[32];
            int sec = S.cc.auto_close_ready ? S.cc.auto_close_s : 60;
            row(T("Auto-Close"), cc_autoclose_label(sec, acb, sizeof acb), ACT_CC_AUTOCLOSE, 0, 1,
                T("Close Control Center after inactivity."));
        }
        row(T("Input Icons"), "", ACT_INPUT_ICONS, 0, 1, T("Assign console or TV icons to each input."));
        toggle_row(T("Show Input Device Info"), !S.input_device_off, ACT_INPUT_DEVICE_INFO, 0,
            T("Show detected device name after a dot in Inputs."));
        row(T("Reset Control Center"), "", ACT_CC_RESET, 0, 0, T("Restore the default quick controls."));
        break;
    case PAGE_GENERAL: {
        char kbsum[96];
        if (languages) { /* Automatic and what it gives, or the one picked: OK opens the list (language.c) */
            char now[256];
            int automatic = !strcmp(S.language_picked, "auto") || !S.language_picked[0];
            text_fmt(now, sizeof now, T("Follows the TV\xE2\x80\x99s language. Now: %s."), language_name(lang_tag()));
            row(T("Language"), automatic ? T("Automatic") : language_name(S.language_picked), ACT_LANGUAGES, 0, 1,
                automatic ? now : T("Home Max stays in this language, whatever the TV\xE2\x80\x99s is."));
        }
        row(T("Keyboard Layouts"), kb_layouts_summary(kbsum, sizeof kbsum), ACT_KB_LAYOUTS, 0, 1,
            T("Choose which layouts appear in the on-screen keyboard."));
        toggle_row(T("LG On-Screen Keyboard"), S.lg_keyboard, ACT_LG_KEYBOARD, 0,
            T("Use LG\xE2\x80\x99s built-in TV keyboard when typing in Search or renaming."));
        toggle_row(T("Sounds"), !S.sounds_off, ACT_SOUNDS, 0, T("A soft tick when focus moves."));
        row(T("Clock"), S.clock24 ? T("24-Hour") : T("12-Hour"), ACT_CLOCK, 0, 1, T("The clock at the top right."));
        toggle_row(T("Weather Widget"), !S.weather_off, ACT_WEATHER_PREF, 0,
            T("Show current temperature next to the clock."));
        row(T("Weather Location"), S.weather_city, ACT_WEATHER_QR, 0, 1,
            T("Search and choose your city for the forecast."));
        row(T("Top Shelf"), S.shelf_still ? T("Stays Still") : T("Turns Pages"), ACT_SHELF, 0, 1,
            T("A new title every 10 seconds, or only when you ask."));
        row(T("Top Shelf Details"), S.shelf_details == SHELF_DETAILS_OFF ? T("Off") :
            S.shelf_details == SHELF_DETAILS_COMPACT ? T("Compact") : T("Full"), ACT_SHELF_DETAILS, 0, 1,
            T("Off: open hint. Compact: genre and rating. Full: synopsis."));
        toggle_row(T("High-Quality Previews (720p)"), !S.yt_hd_off, ACT_YT_HD, 0,
            T("Load sharper 720p thumbnails for YouTube when available."));
        toggle_row(T("Calm Colours"), !S.vivid_covers, ACT_CALM, 0, T("Dark app backgrounds, so ambient lights stay calm."));
        if (S.nhidden) {
            snprintf(v, sizeof v, "%d", S.nhidden);
            row(T("Hidden Apps"), v, ACT_HIDDEN, 0, 1, T("Apps you\xE2\x80\x99ve hidden, to show them again."));
        }
        break;
    }
    case PAGE_SYSTEM:
        row(T("System Status"), "", ACT_SYSINFO, 0, 1, T("Free RAM, storage, IP address and TV uptime."));
        if (S.svc_elevated)
            toggle_row(T("Launch Home Max First at Boot"), !S.boot_first_off, ACT_BOOT_FIRST, 0,
                T("Runs Home Max service first in init.d and opens Home Max at startup (root)."));
        toggle_row(T("Free Stock Home RAM"), !S.suppress_off, ACT_SUPPRESS_HOME, 0,
            T("Closes hidden LG Home in background while Home Max is active."));
        toggle_row(T("System Trim"), !S.trim_off, ACT_TRIM_SYSTEM, 0,
            T("Stops LG preloader, telemetry and tunes swap (root)."));
        toggle_row(T("Disable AirPlay"), !S.bg_airplay, ACT_BG_AIRPLAY, 0,
            T("Stops background AirPlay and HomeKit daemons to free RAM (root)."));
        toggle_row(T("Disable Live TV Guide (EPG)"), S.bg_epg_off, ACT_BG_EPG, 0,
            T("Stops DVB channel guide and background tuner services to free RAM (root)."));
        toggle_row(T("Disable ThinQ IoT Client"), S.bg_iot_off, ACT_BG_IOT, 0,
            T("Stops LG ThinQ smart home background service to free RAM (root)."));
        row(T("Sync Network Time"), "", ACT_TIME_SYNC, 0, 0,
            T("Set the TV clock from the internet right now."));
        row(T("Restart Service"), "", ACT_SVC_RESTART, 0, 0, T("Restarts the background Home Max service."));
        break;
    case PAGE_ACCESS:
        toggle_row(T("Reduce Motion"), S.reduce_motion, ACT_REDUCE_MOTION, 0,
            T("Menus appear in place, without growing or sliding."));
        toggle_row(T("Reduce Transparency"), S.reduce_transparency, ACT_REDUCE_TRANSPARENCY, 0,
            T("Glass is less see-through, so text stands out."));
        break;
    case PAGE_ACCOUNTS:
        if (S.rail_stremio || stremio_installed())
            row("Stremio", S.rail_stremio ? T("Signed In") : T("Not Signed In"), S.rail_stremio ? ACT_ACCOUNT_ASK : ACT_MEDIA_LINK, SRC_STREMIO, 0,
                T("What you\xE2\x80\x99re partway through, with your Trakt progress."));
        if (S.origin_paired || app_by_id(STREMIO_ORIGIN_APP)) /* (paired, its titles play from their start too) */
            row("Stremio Origin", S.origin_paired ? T("Paired") : T("Not Paired"), S.origin_paired ? ACT_ACCOUNT_ASK : ACT_SO_PAIR,
                ACCOUNT_STREMIO_ORIGIN, 0, T("Play From Beginning, on a title in its Top Shelf."));
        row("Trakt", S.trakt_connected ? T("Connected") : S.trakt_configured ? T("Not Connected") : T("Not Set Up"),
            S.trakt_connected ? ACT_ACCOUNT_ASK : S.trakt_configured ? ACT_TRAKT_LINK : ACT_KEYS, SRC_COUNT, 0, /* SRC_COUNT: Trakt */
            T("Paused playback, in Stremio\xE2\x80\x99s Top Shelf."));
        for (int src = SRC_JELLYFIN; src < SRC_COUNT; src++)
            if (S.src_connected[src] || source_installed(src))
                row(SRC_NAME[src], S.src_connected[src] ? T("Connected") : T("Not Connected"),
                    S.src_connected[src] ? ACT_ACCOUNT_ASK : ACT_MEDIA_LINK, src, 0, T("What you\xE2\x80\x99re partway through on your server."));
        if (S.youtube_connected || app_by_id(YOUTUBE_APP)) /* opens YouTube account + feed settings sheet */
            row("YouTube", S.youtube_connected ? T("Connected") : S.youtube_configured ? T("Not Connected") : T("Not Set Up"),
                ACT_YOUTUBE_SHEET, ACCOUNT_YOUTUBE, 1,
                T("New videos from your subscriptions, in YouTube\xE2\x80\x99s Top Shelf."));
        row("TMDB", S.tmdb_configured ? T("Set Up") : T("Not Set Up"), ACT_KEYS, 0, 0, T("What\xE2\x80\x99s popular on your streaming apps."));
        sheet_body(T("Each app\xE2\x80\x99s Continue Watching, or what\xE2\x80\x99s popular on it,\nshows when you focus it in the top row."));
        break;
    case PAGE_TV:
        for (int i = 0; i < S.nsettings && S.sheet.n < MAX_SHEET - 1; i++) {
            settings_row(S.settings[i].label, "", ACT_LAUNCH_ID, 0, 1, 0);
            copy_id(S.sheet.it[S.sheet.n - 1].id, S.settings[i].id);
        }
        break;
    case PAGE_ABOUT: { /* (its notices are a sheet of their own, Acknowledgements: a page's words are SHEET_BODY_LINES lines at most) */
        char home[240], keys[240], about[800]; /* three lines: Home Max, the remote, the licence */
        const char *version = S.svc_version[0] ? S.svc_version : "\xE2\x80\x93";
        if (S.svc_elevated) text_fmt(home, sizeof home, T("Home Max %s, set up with Homebrew Channel"), version);
        else text_fmt(home, sizeof home, T("Home Max %s, not set up yet"), version);
        if (S.last_unknown_key) text_fmt(keys, sizeof keys, T("Last remote key Home Max ignored: %d"), S.last_unknown_key);
        else text_fmt(keys, sizeof keys, "%s", T("Every remote key so far is one Home Max knows."));
        text_fmt(about, sizeof about, "%s\n%s\n%s", home, keys, T("MIT licence \xC2\xB7 github.com/macsimboho/home-minus \xC2\xB7 Based on Home+"));
        sheet_body(about);
        settings_row(T("Check for Updates"), S.svc_version, ACT_UPDATE_CHECK, 0, 1, 0);
        settings_desc(T("Check for a newer Home Max release."));
        toggle_row(T("Automatic Update Checks"), S.updates_automatic, ACT_UPDATE_AUTO, 0,
            T("Check daily. Updates are installed in the Homebrew Channel."));
        /* for a phone: a QR code each (actions.c), Home Max's page and the form for a report from this TV */
        row(T("Home Max on GitHub"), "", ACT_ABOUT_CODE, 0, 1, T("The guide, the source and new releases, on your phone."));
        row(T("Compatibility Report"), "", ACT_ABOUT_CODE, 1, 1, T("Say how Home Max runs on this TV, from your phone."));
        row(T("Acknowledgements"), "", ACT_ABOUT_NOTICES, 0, 1, T("Notices for the services Home Max works with."));
        settings_row(T("Remove Home Max"), "", ACT_REMOVE_ASK, 0, 1, 1);
        settings_desc(T("Undoes everything Home Max set up, then uninstalls it."));
        break;
    }
    }
    S.sheet.side = side;
    S.sheet.cat = cat;
    S.sheet.page = side ? PAGE_MAIN : page;
    S.sheet.parent = side ? 0 : PAGE_MAIN; /* Back: from a page to the list, from the list out */
    S.sheet.parent_index = cat;
    /* back on the row it was on, already scrolled to it */
    int rows = split_rows();
    S.sheet.index = index > 0 && index < S.sheet.n ? index : 0;
    S.sheet.first = keep_in_view(0, S.sheet.index, rows, S.sheet.n, rows > 4);
    S.sheet.scroll = (float)S.sheet.first;
}

/* from the list on the left into the page on show (already built when the category was focused) */
void settings_enter(void)
{
    if (!S.sheet.split || !S.sheet.side || !S.sheet.n) return;
    int page = S.sheet.cat_page[S.sheet.cat];
    S.sheet.side = 0;
    S.sheet.page = page;
    S.sheet.parent = PAGE_MAIN;
    S.sheet.parent_index = S.sheet.cat;
    int idx = (page == PAGE_ICONS && S.icon_look < S.sheet.n) ? S.icon_look : 0;
    int rows = split_rows();
    S.sheet.index = idx;
    S.sheet.first = keep_in_view(0, S.sheet.index, rows, S.sheet.n, rows > 4);
    S.sheet.scroll = (float)S.sheet.first;
    if (page == PAGE_HOME) net_get_json("/api/home", TAG_HOME, 0, 0);
}

void settings_leave(void)
{
    if (!S.sheet.split || S.sheet.side) return;
    S.sheet.side = 1;
    S.sheet.page = PAGE_MAIN;
    S.sheet.parent = 0;
    S.sheet.parent_index = S.sheet.cat;
}

int settings_keydown(SDL_Keycode k)
{
    if (!S.sheet.split) return 0;
    if (S.sheet.side) {
        if (k == SDLK_UP && S.sheet.cat > 0) settings_page(PAGE_MAIN, S.sheet.cat - 1);
        else if (k == SDLK_DOWN && S.sheet.cat < S.sheet.ncat - 1) settings_page(PAGE_MAIN, S.sheet.cat + 1);
        else if (k == SDLK_RIGHT) settings_enter();
        else return k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT;
        return 1;
    }
    if (k != SDLK_LEFT && k != SDLK_RIGHT) return 0;
    SheetItem *it = &S.sheet.it[S.sheet.index];
    if (it->swatches) return 0; /* Tinted's colours: input.c */
    if (k == SDLK_LEFT) settings_leave();
    return 1;
}

void settings_open_choice(Action act, int arg, const char *id)
{
    (void)arg;
    const char *title = (S.sheet.open && S.sheet.index < S.sheet.n) ? "" : T("Choose");
    (void)title;
    S.choice_act = act;
    copy_id(S.choice_id, id ? id : "");
    int parent = S.at_page ? S.at_page : S.sheet.page;
    int pidx = S.at_index;
    const char *lbl = T("Settings");
    switch (act) {
    case ACT_HOME_TOGGLE: lbl = T("Home Button"); break;
    case ACT_DEFAULT_HOME: lbl = T("Default Home App"); break;
    case ACT_SETTINGS_KEY: lbl = T("Settings Button"); break;
    case ACT_INPUT_KEY: lbl = T("Input Button"); break;
    case ACT_WP_MODE: lbl = T("Home Wallpaper"); break;
    case ACT_WP_DIM: lbl = T("Wallpaper Dim"); break;
    case ACT_SCREENSAVER: lbl = T("Screensaver"); break;
    case ACT_DIM: lbl = T("Dim After"); break;
    case ACT_OFF: lbl = T("Turn Off After"); break;
    case ACT_CLOCK: lbl = T("Clock"); break;
    case ACT_SHELF: lbl = T("Top Shelf"); break;
    case ACT_SHELF_DETAILS: lbl = T("Top Shelf Details"); break;
    case ACT_YT_FEED: lbl = T("YouTube Feed"); break;
    case ACT_CC_AUTOCLOSE: lbl = T("Auto-Close"); break;
    case ACT_CC_LAYOUT_SIZE: lbl = T("Control Center"); break;
    default: break;
    }
    sheet_open(lbl);
    S.sheet.wide = 1;
    S.sheet.page = PAGE_CHOICE;
    S.sheet.parent = parent;
    S.sheet.parent_index = pidx;
    int pick_idx = -1;
    switch (act) {
    case ACT_HOME_TOGGLE: {
        int on = S.home_mode[0] && strcmp(S.home_mode, "off");
        sheet_add_choice(T("Opens Home Max"), ACT_CHOICE_PICK, 1, NULL, on);
        sheet_add_choice(T("Opens LG Home"), ACT_CHOICE_PICK, 0, NULL, !on);
        pick_idx = on ? 0 : 1;
        break;
    }
    case ACT_DEFAULT_HOME:
        sheet_add_choice("Home Max", ACT_CHOICE_PICK, 1, NULL, S.default_home_enabled);
        sheet_add_choice(T("LG Home"), ACT_CHOICE_PICK, 0, NULL, !S.default_home_enabled);
        pick_idx = S.default_home_enabled ? 0 : 1;
        break;
    case ACT_SETTINGS_KEY:
        sheet_add_choice(T("Control Center"), ACT_CHOICE_PICK, 1, NULL, S.settings_key);
        sheet_add_choice(T("LG Quick Settings"), ACT_CHOICE_PICK, 0, NULL, !S.settings_key);
        pick_idx = S.settings_key ? 0 : 1;
        break;
    case ACT_INPUT_KEY:
        sheet_add_choice(T("Home Max Inputs"), ACT_CHOICE_PICK, 1, NULL, S.input_key);
        sheet_add_choice(T("LG Input Picker"), ACT_CHOICE_PICK, 0, NULL, !S.input_key);
        pick_idx = S.input_key ? 0 : 1;
        break;
    case ACT_WP_MODE: {
        static const int modes[] = { WP_DEFAULT, WP_AURORA, WP_MIDNIGHT, WP_SUNSET, WP_PHOTO };
        for (int i = 0; i < 5; i++) {
            int on = S.wp_mode == modes[i];
            sheet_add_choice(wp_label(modes[i]), ACT_CHOICE_PICK, i, NULL, on);
            if (on) pick_idx = i;
        }
        break;
    }
    case ACT_WP_DIM: {
        static const int dims[] = { 0, 25, 45, 65 };
        for (int i = 0; i < 4; i++) {
            char b[16];
            text_fmt(b, sizeof b, T("%d%%"), dims[i]);
            int on = S.wp_dim == dims[i];
            sheet_add_choice(b, ACT_CHOICE_PICK, dims[i], NULL, on);
            if (on) pick_idx = i;
        }
        break;
    }
    case ACT_SCREENSAVER: {
        static const int modes[] = { SAVER_MYSTIFY, SAVER_AURORA, SAVER_GEOMETRY, SAVER_CUSTOM, SAVER_BLACK, SAVER_OFF };
        for (int i = 0; i < 6; i++) {
            int on = S.saver_mode == modes[i];
            sheet_add_choice(saver_label(modes[i]), ACT_CHOICE_PICK, i, NULL, on);
            if (on) pick_idx = i;
        }
        break;
    }
    case ACT_DIM:
    case ACT_OFF: {
        static const int dim[] = { 1, 2, 5, 10, -1 }, off[] = { 5, 10, 20, 30, 60, -1 };
        int is_dim = act == ACT_DIM, n = is_dim ? 5 : 6;
        const int *opt = is_dim ? dim : off;
        Uint32 cur = is_dim ? S.idle_dim_ms : S.idle_off_ms, dflt = is_dim ? IDLE_DIM_MS : IDLE_OFF_MS;
        int now = cur == IDLE_NEVER ? -1 : (int)((cur ? cur : dflt) / 60000);
        for (int i = 0; i < n; i++) {
            char b[32];
            int on = opt[i] == now;
            if (opt[i] < 0) snprintf(b, sizeof b, "%s", T("Never"));
            else text_fmt(b, sizeof b, T("%d min"), opt[i]);
            sheet_add_choice(b, ACT_CHOICE_PICK, opt[i], NULL, on);
            if (on) pick_idx = i;
        }
        break;
    }
    case ACT_CLOCK:
        sheet_add_choice(T("24-Hour"), ACT_CHOICE_PICK, 1, NULL, S.clock24);
        sheet_add_choice(T("12-Hour"), ACT_CHOICE_PICK, 0, NULL, !S.clock24);
        pick_idx = S.clock24 ? 0 : 1;
        break;
    case ACT_SHELF:
        sheet_add_choice(T("Turns Pages"), ACT_CHOICE_PICK, 0, NULL, !S.shelf_still);
        sheet_add_choice(T("Stays Still"), ACT_CHOICE_PICK, 1, NULL, S.shelf_still);
        pick_idx = S.shelf_still ? 1 : 0;
        break;
    case ACT_SHELF_DETAILS: {
        static const char *const names[3] = { TN("Off"), TN("Compact"), TN("Full") };
        for (int i = 0; i < 3; i++) {
            int on = S.shelf_details == i;
            sheet_add_choice(T(names[i]), ACT_CHOICE_PICK, i, NULL, on);
            if (on) pick_idx = i;
        }
        break;
    }
    case ACT_YT_FEED:
        for (int i = 0; i < 4; i++) {
            int on = S.yt_feed == i;
            sheet_add_choice(yt_feed_label(i), ACT_CHOICE_PICK, i, NULL, on);
            if (i < 3 && !S.youtube_connected) S.sheet.it[S.sheet.n - 1].disabled = 1;
            if (on) pick_idx = i;
        }
        break;
    case ACT_CC_AUTOCLOSE: {
        static const int secs[] = { 0, 15, 30, 60, 120, 300 };
        int cur = S.cc.auto_close_ready ? S.cc.auto_close_s : 60;
        for (int i = 0; i < 6; i++) {
            char b[32];
            int on = cur == secs[i];
            sheet_add_choice(cc_autoclose_label(secs[i], b, sizeof b), ACT_CHOICE_PICK, secs[i], NULL, on);
            if (on) pick_idx = i;
        }
        break;
    }
    case ACT_CC_LAYOUT_SIZE: {
        int idx = id && id[0] ? cc_find(id) : -1, cat = -1;
        for (int c = 0; idx >= 0 && c < S.cc.ncat; c++)
            if (!strcmp(S.cc.cat[c].id, id)) { cat = c; break; }
        if (idx >= 0 && cat >= 0) {
            const char *sz = S.cc.cat[cat].sizes;
            for (int k = 0; sz[k]; k++) {
                int u = (unsigned char)sz[k];
                int on = S.cc.it[idx].units == u;
                sheet_add_choice(cc_size_label(u), ACT_CHOICE_PICK, u, id, on);
                if (on) pick_idx = k;
            }
        }
        break;
    }
    default: break;
    }
    sheet_add(T("Cancel"), ACT_UP, 0, 0);
    if (pick_idx >= 0 && pick_idx < S.sheet.n) S.sheet.index = pick_idx;
}

int settings_open_page_row(const char *page_id, const char *row_id)
{
    static const struct { const char *str; int page; } MAP[] = {
        { "remote", PAGE_HOME }, { "display", PAGE_DISPLAY }, { "tiles", PAGE_ICONS },
        { "controlCenter", PAGE_CC }, { "general", PAGE_GENERAL }, { "accessibility", PAGE_ACCESS },
        { "accounts", PAGE_ACCOUNTS }, { "system", PAGE_SYSTEM }, { "tv", PAGE_TV }, { "about", PAGE_ABOUT }
    };
    if (!page_id) return 0;
    char pid[48];
    const char *colon = strchr(page_id, ':');
    int row_idx = 0;
    if (colon) {
        size_t len = (size_t)(colon - page_id);
        if (len >= sizeof pid) len = sizeof pid - 1;
        memcpy(pid, page_id, len);
        pid[len] = 0;
        row_idx = atoi(colon + 1);
    } else {
        snprintf(pid, sizeof pid, "%s", page_id);
        if (row_id && *row_id) row_idx = atoi(row_id);
    }
    int page = 0;
    for (size_t i = 0; i < sizeof MAP / sizeof MAP[0]; i++)
        if (!strcmp(MAP[i].str, pid)) { page = MAP[i].page; break; }
    if (!page) return 0;
    settings_page(page, row_idx);
    return 1;
}

/* The pointer over Settings (1: something OK acts on). Over the list, it shows that page; over a row,
 * focus goes there, into the page. Mirrors draw_split()'s layout. */
int settings_pointer(int mx, int my, int apply)
{
    float px = S.sheet.px, py = S.sheet.py;
    if (mx >= px + PAD && mx < px + SPLIT_SIDE - PAD / 2) {
        float top = py + PAD + S.sheet.th + 32;
        int c = (int)floorf((my - top) / (SPLIT_CAT + SPLIT_CAT_GAP));
        if (my < top || c < 0 || c >= S.sheet.ncat) return 0;
        if (apply && (!S.sheet.side || S.sheet.cat != c)) settings_page(PAGE_MAIN, c);
        return 1;
    }
    if (mx < S.sheet.lx || mx > S.sheet.lx + S.sheet.lw || my < S.sheet.ly) return 0;
    float step = SPLIT_ROW + SPLIT_GAP, r = (my - S.sheet.ly) / step + S.sheet.scroll;
    int i = (int)floorf(r), rows = split_rows();
    if (r - i > SPLIT_ROW / step || i < 0 || i >= S.sheet.n || (my - S.sheet.ly) / step >= rows) return 0;
    if (apply) {
        if (S.sheet.side) {
            S.sheet.side = 0;
            S.sheet.page = S.sheet.cat_page[S.sheet.cat];
            S.sheet.parent = PAGE_MAIN;
            S.sheet.parent_index = S.sheet.cat;
        }
        S.sheet.index = i;
    }
    return 1;
}

/* after changing a setting: its page again, on the same row */
void settings_again(void)
{
    if (!S.at_page) return;
    settings_page(S.at_page, S.at_index);
}

void settings_row_value(int idx, const char *val)
{
    if (!S.sheet.open || idx < 0 || idx >= S.sheet.n) { settings_again(); return; }
    SheetItem *it = &S.sheet.it[idx];
    tex_free(&it->val);
    if (val && *val) it->val = text_render(S.f_medium, SHEET_BUTTON_PX, val, 380, &it->vw, &it->vh);
    else it->vw = it->vh = 0;
}

void settings_tint_update(int idx, int tint_i)
{
    if (!S.sheet.open || idx < 0 || idx >= S.sheet.n || !S.sheet.it[idx].swatches) { settings_again(); return; }
    SheetItem *it = &S.sheet.it[idx];
    tex_free(&it->tex);
    int room = row_room(it, 0);
    it->tex = text_render(S.f_medium, SHEET_BUTTON_PX, T(TINTS[tint_i].name), room < 600 ? room : 600, &it->w, &it->h);
}

float swatch_x(float bx, float bw, int i)
{
    return bx + bw - 36 - SWATCH_D / 2.0f - (NTINTS - 1 - i) * SWATCH_PITCH;
}

/* the colour under the pointer on that row, or -1 */
int swatch_at(float mx)
{
    float bx = S.sheet.split ? S.sheet.lx : S.sheet.px + PAD, bw = S.sheet.split ? S.sheet.lw : S.sheet.pw - 2 * PAD;
    for (int i = 0; i < NTINTS; i++)
        if (fabsf(mx - swatch_x(bx, bw, i)) < SWATCH_PITCH / 2.0f) return i;
    return -1;
}

/* Tinted takes colour i: the tiles behind the sheet change, its row says the colour's name */
void icon_tint_set(int i)
{
    char body[48];
    int index = S.sheet.index;
    S.icon_tint = i;
    snprintf(body, sizeof body, "{\"iconTint\":\"%s\"}", TINTS[i].name);
    net_post("/api/prefs", body, 0);
    if (S.sheet.open && S.sheet.split && !S.sheet.side && S.sheet.cat_page[S.sheet.cat] == PAGE_ICONS)
        settings_tint_update(index, i);
    else
        settings_page(PAGE_ICONS, index);
}

void open_settings_sheet(void)
{
    settings_page(PAGE_MAIN, 0);
}
