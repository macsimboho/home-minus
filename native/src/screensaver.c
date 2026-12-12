/* Home+ native: procedural & photo screensavers, phone QR uploader, and weather top-bar data. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "home.h"

void saver_init(void)
{
    if (!S.saver_mode) S.saver_mode = SAVER_MYSTIFY;
    S.saver_fade = 1.0f;
}

int saver_active(void)
{
    int m = S.saver_mode ? S.saver_mode : SAVER_MYSTIFY;
    return m != SAVER_OFF && m != SAVER_BLACK;
}

void saver_set_mode(const char *mode)
{
    if (!mode || !*mode) return;
    if (!strcmp(mode, "mystify")) S.saver_mode = SAVER_MYSTIFY;
    else if (!strcmp(mode, "aurora")) S.saver_mode = SAVER_AURORA;
    else if (!strcmp(mode, "geometry")) S.saver_mode = SAVER_GEOMETRY;
    else if (!strcmp(mode, "custom")) S.saver_mode = SAVER_CUSTOM;
    else if (!strcmp(mode, "black")) S.saver_mode = SAVER_BLACK;
    else if (!strcmp(mode, "off")) S.saver_mode = SAVER_OFF;
}

const char *saver_label(int mode)
{
    switch (mode) {
    case SAVER_AURORA: return T("Aurora");
    case SAVER_GEOMETRY: return T("Geometry");
    case SAVER_CUSTOM: return T("Custom Photos");
    case SAVER_BLACK: return T("Black Screen");
    case SAVER_OFF: return T("Off");
    default: return T("Mystify");
    }
}

static void request_photo(int idx, int slot)
{
    if (idx < 0 || idx >= S.nsaver_files) return;
    char path[160];
    snprintf(path, sizeof path, "/api/screensavers/file/%s", S.saver_files[idx]);
    S.saver_loading = 1;
    net_get_image(path, TAG_SCREENSAVER_IMG, slot, ++S.saver_gen, 0, W, H, PRIO_SOON);
}

static void free_photos(void)
{
    tex_free(&S.saver_tex[0]);
    tex_free(&S.saver_tex[1]);
    S.saver_loading = 0;
    S.saver_gen++;
}

void saver_parse_list(const char *json)
{
    cJSON *o = json ? cJSON_Parse(json) : NULL;
    if (!o) return;
    cJSON *files = cJSON_GetObjectItem(o, "files");
    S.nsaver_files = 0;
    cJSON *it;
    cJSON_ArrayForEach(it, files) {
        if (S.nsaver_files >= 24) break;
        if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
            snprintf(S.saver_files[S.nsaver_files++], sizeof S.saver_files[0], "%s", it->valuestring);
        }
    }
    int count = S.nsaver_files;
    cJSON_Delete(o);
    if (S.saver_idx >= S.nsaver_files) S.saver_idx = 0;
    wp_sync_tex();
    /* Update screensaver QR sheet if open */
    if (S.sheet.open && S.sheet.page == PAGE_SCREENSAVER) {
        char body[256];
        text_fmt(body, sizeof body, T("Scan this with your phone to upload screensaver photos.\nPhotos saved on TV: %d"), count);
        sheet_body(body);
    } else if (S.sheet.open && S.sheet.page == PAGE_WALLPAPER) {
        wp_open_picker();
    }
}

void on_screensaver_img(Result *r)
{
    S.saver_loading = 0;
    if (r->generation != S.saver_gen || !r->rgba) return;
    int slot = r->index & 1;
    tex_free(&S.saver_tex[slot]);
    S.saver_tex[slot] = r_tex(r->rgba, r->w, r->h);
    S.saver_w[slot] = r->w;
    S.saver_h[slot] = r->h;
    if (!S.saver_tex[S.saver_cur]) {
        S.saver_cur = slot;
        S.saver_fade = 1.0f;
        S.saver_switch_at = SDL_GetTicks() + 18000;
    } else if (slot != S.saver_cur) {
        S.saver_cur = slot;
        S.saver_fade = 0.0f;
        S.saver_switch_at = SDL_GetTicks() + 18000;
    }
}

void saver_update(float dt, int *anim)
{
    saver_init();
    int on = S.idle_stage == 2 && saver_active();
    approach(&S.saver_a, on ? 1.0f : 0.0f, on ? 1.2f : 8.0f, dt, anim);
    if (S.saver_a > 0.004f) {
        S.saver_time += dt;
        *anim = 1;
        if (S.saver_mode == SAVER_CUSTOM && S.nsaver_files > 0) {
            if (!S.saver_tex[S.saver_cur] && !S.saver_loading) {
                request_photo(S.saver_idx, S.saver_cur);
            } else if (S.nsaver_files > 1 && S.saver_switch_at && SDL_GetTicks() >= S.saver_switch_at && !S.saver_loading) {
                S.saver_idx = (S.saver_idx + 1) % S.nsaver_files;
                request_photo(S.saver_idx, S.saver_cur ^ 1);
            }
            if (S.saver_fade < 1.0f) {
                S.saver_fade = fminf(1.0f, S.saver_fade + dt * 0.65f);
            }
        }
    } else if (!on && (S.saver_tex[0] || S.saver_tex[1])) {
        free_photos();
    }
}

static void draw_photo(Tex *t, int tw, int th, float drift, Uint8 alpha)
{
    if (!t || !tw || !th || !alpha) return;
    float s = fmaxf((float)W / tw, (float)H / th) * 1.06f;
    float dw = tw * s, dh = th * s;
    float px = (W - dw) * 0.5f + sinf(drift * 0.23f) * (dw - W) * 0.35f;
    float py = (H - dh) * 0.5f + cosf(drift * 0.19f) * (dh - H) * 0.35f;
    r_image(t, px, py, dw, dh, 255, 255, 255, alpha, 0);
}

void draw_screensaver(void)
{
    if (S.saver_a <= 0.004f) return;
    Uint8 a = (Uint8)(S.saver_a * 255);
    r_fill(0, 0, 0, a);
    if (S.saver_mode == SAVER_CUSTOM && S.nsaver_files > 0 && S.saver_tex[S.saver_cur]) {
        int prev = S.saver_cur ^ 1;
        if (S.saver_fade < 0.996f && S.saver_tex[prev]) {
            draw_photo(S.saver_tex[prev], S.saver_w[prev], S.saver_h[prev], S.saver_time - 3.0f, a);
        }
        draw_photo(S.saver_tex[S.saver_cur], S.saver_w[S.saver_cur], S.saver_h[S.saver_cur], S.saver_time, (Uint8)(a * S.saver_fade));
        r_fill(0, 0, 0, (Uint8)(35 * S.saver_a));
    } else {
        int m = S.saver_mode == SAVER_CUSTOM ? SAVER_AURORA : S.saver_mode;
        r_screensaver(m, S.saver_time, S.saver_a);
    }
    if (S.clock_tex) {
        float cx = SAFE_X + 18 + sinf(S.saver_time * 0.07f) * 14.0f;
        float cy = H - SAFE_Y - S.clock_h - 8 + cosf(S.saver_time * 0.05f) * 10.0f;
        draw_text(S.clock_tex, S.clock_w, S.clock_h, cx, cy, (Uint8)(145 * S.saver_a));
    }
}

void saver_open_qr(void)
{
    sheet_open(T("Screensaver Photos"));
    char body[256];
    text_fmt(body, sizeof body, T("Starting upload server\xE2\x80\xA6"));
    sheet_body(body);
    S.qr_gen++;
    S.sheet_qr_s = 360;
    S.sheet.page = PAGE_SCREENSAVER;
    S.sheet.parent = S.at_page ? S.at_page : PAGE_DISPLAY;
    S.sheet.parent_index = S.at_index;
    sheet_add(T("Done"), ACT_UP, 0, 0);
    net_post("/api/screensavers/open", "{}", TAG_SCREENSAVER_OPEN);
}

void saver_close_qr(void)
{
    net_post("/api/screensavers/close", "{}", 0);
    net_get_json("/api/screensavers", TAG_SCREENSAVERS, 0, 0);
}

void on_screensaver_open(Result *r)
{
    if (!S.sheet.open || S.sheet.page != PAGE_SCREENSAVER) return;
    cJSON *o = r->status == 200 && r->body ? cJSON_Parse(r->body) : NULL;
    if (!o || !cJSON_IsTrue(cJSON_GetObjectItem(o, "open"))) {
        const char *why = o ? jstr(o, "errorText") : "";
        sheet_body(why[0] ? why : T("Couldn\xE2\x80\x99t start the upload server."));
        cJSON_Delete(o);
        return;
    }
    int count = (int)jnum(o, "count");
    char url[256];
    snprintf(url, sizeof url, "%s", jstr(o, "url"));
    cJSON_Delete(o);
    char body[512];
    text_fmt(body, sizeof body, T("Scan this with your phone to upload photos.\n%s\nPhotos saved on TV: %d"), url, count);
    sheet_body(body);
    S.qr_gen++;
    net_get_image("/api/screensavers/qr", TAG_QR, 0, S.qr_gen, 0, 0, 0, PRIO_NOW);
}

int weather_shown(void)
{
    return !S.weather_off && S.weather_ok && S.weather_tex;
}

void weather_rebuild(void)
{
    tex_free(&S.weather_tex);
    if (!S.weather_ok || S.weather_off) return;
    char buf[96];
    if (S.weather_city[0]) snprintf(buf, sizeof buf, "%+d\xC2\xB0 %s", S.weather_temp, S.weather_city);
    else snprintf(buf, sizeof buf, "%+d\xC2\xB0", S.weather_temp);
    S.weather_tex = text_render(S.f_medium, 22, buf, 220, &S.weather_w, &S.weather_h);
}

void on_weather(Result *r)
{
    cJSON *o = r->status == 200 && r->body ? cJSON_Parse(r->body) : NULL;
    if (!o) return;
    if (cJSON_IsTrue(cJSON_GetObjectItem(o, "available"))) {
        S.weather_ok = 1;
        S.weather_temp = (int)jnum(o, "tempC");
        S.weather_feels = (int)jnum(o, "feelsLikeC");
        S.weather_hum = (int)jnum(o, "humidity");
        S.weather_wind = (int)jnum(o, "windKmh");
        cJSON *tmin = cJSON_GetObjectItem(o, "todayMin"), *tmax = cJSON_GetObjectItem(o, "todayMax");
        S.weather_tmin = tmin && cJSON_IsNumber(tmin) ? (int)tmin->valuedouble : S.weather_temp;
        S.weather_tmax = tmax && cJSON_IsNumber(tmax) ? (int)tmax->valuedouble : S.weather_temp;
        cJSON *d1min = cJSON_GetObjectItem(o, "tomorrowMin"), *d1max = cJSON_GetObjectItem(o, "tomorrowMax");
        S.weather_has_d1 = d1min && d1max && cJSON_IsNumber(d1min) && cJSON_IsNumber(d1max);
        S.weather_d1min = S.weather_has_d1 ? (int)d1min->valuedouble : 0;
        S.weather_d1max = S.weather_has_d1 ? (int)d1max->valuedouble : 0;
        snprintf(S.weather_kind, sizeof S.weather_kind, "%s", jstr(o, "kind"));
        snprintf(S.weather_city, sizeof S.weather_city, "%s", jstr(o, "city"));
        snprintf(S.weather_cond, sizeof S.weather_cond, "%s", jstr(o, "condition"));
        snprintf(S.weather_d1cond, sizeof S.weather_d1cond, "%s", jstr(o, "tomorrowCond"));
        S.weather_rest[0] = 0;
        cJSON *slots = cJSON_GetObjectItem(o, "slots"), *it;
        cJSON_ArrayForEach(it, slots) {
            const char *tm = jstr(it, "time");
            cJSON *tp = cJSON_GetObjectItem(it, "tempC");
            if (!tm[0] || !tp || !cJSON_IsNumber(tp)) continue;
            size_t len = strlen(S.weather_rest);
            if (len + 24 >= sizeof S.weather_rest) break;
            snprintf(S.weather_rest + len, sizeof S.weather_rest - len, "%s%s %+d\xC2\xB0",
                     len ? "  \xC2\xB7  " : "", tm, (int)tp->valuedouble);
        }
        weather_rebuild();
        if (S.sheet.open && S.sheet.page == PAGE_WEATHER) weather_open_sheet();
        else if (S.sheet.open && S.sheet.page == PAGE_WEATHER_QR) weather_open_sheet();
    }
    cJSON_Delete(o);
}

void weather_open_sheet(void)
{
    if (!S.weather_ok) return;
    int was_same = S.sheet.open && S.sheet.page == PAGE_WEATHER;
    int idx = was_same ? S.sheet.index : 0;
    sheet_open(S.weather_city[0] ? S.weather_city : T("Weather"));
    char l1[240], l2[260], l3[200], body[768];
    text_fmt(l1, sizeof l1, T("Now: %+d\xC2\xB0 (feels %+d\xC2\xB0) \xC2\xB7 %s \xC2\xB7 Wind %d km/h \xC2\xB7 Humidity %d%%"),
             S.weather_temp, S.weather_feels, S.weather_cond[0] ? S.weather_cond : T("Cloudy"), S.weather_wind, S.weather_hum);
    if (S.weather_rest[0]) text_fmt(l2, sizeof l2, T("Rest of today: %s"), S.weather_rest);
    else text_fmt(l2, sizeof l2, T("Today: %+d\xC2\xB0 .. %+d\xC2\xB0"), S.weather_tmin, S.weather_tmax);
    if (S.weather_has_d1)
        text_fmt(l3, sizeof l3, T("Tomorrow: %+d\xC2\xB0 .. %+d\xC2\xB0 \xC2\xB7 %s"),
                 S.weather_d1min, S.weather_d1max, S.weather_d1cond[0] ? S.weather_d1cond : T("Cloudy"));
    else l3[0] = 0;
    if (l3[0]) text_fmt(body, sizeof body, "%s\n%s\n%s", l1, l2, l3);
    else text_fmt(body, sizeof body, "%s\n%s", l1, l2);
    sheet_body(body);
    S.sheet.page = PAGE_WEATHER;
    S.sheet.wide = 1;
    sheet_add(T("Change Location"), ACT_WEATHER_QR, 0, 0);
    sheet_add(T("Refresh"), ACT_WEATHER_REFRESH, 0, 0);
    sheet_add(T("Done"), ACT_CANCEL, 0, 0);
    if (idx >= 0 && idx < S.sheet.n) S.sheet.index = idx;
}

void weather_open_qr(void)
{
    int from_weather = S.sheet.open && S.sheet.page == PAGE_WEATHER;
    int parent = from_weather ? PAGE_WEATHER : (S.at_page ? S.at_page : 0);
    int p_idx = from_weather ? 0 : S.at_index;
    sheet_open(T("Weather Location"));
    sheet_body(T("Starting search page\xE2\x80\xA6"));
    S.qr_gen++;
    S.sheet_qr_s = 360;
    S.sheet.page = PAGE_WEATHER_QR;
    S.sheet.parent = parent;
    S.sheet.parent_index = p_idx;
    sheet_add(T("Done"), ACT_UP, 0, 0);
    net_post("/api/weather/open", "{}", TAG_WEATHER_OPEN);
}

void weather_close_qr(void)
{
    net_post("/api/weather/close", "{}", 0);
    net_get_json("/api/weather", TAG_WEATHER, 0, 0);
}

void on_weather_open(Result *r)
{
    if (!S.sheet.open || S.sheet.page != PAGE_WEATHER_QR) return;
    cJSON *o = r->status == 200 && r->body ? cJSON_Parse(r->body) : NULL;
    if (!o || !cJSON_IsTrue(cJSON_GetObjectItem(o, "open"))) {
        const char *why = o ? jstr(o, "errorText") : "";
        sheet_body(why[0] ? why : T("Couldn\xE2\x80\x99t start the location page."));
        cJSON_Delete(o);
        return;
    }
    char url[256], city[64];
    snprintf(url, sizeof url, "%s", jstr(o, "url"));
    snprintf(city, sizeof city, "%s", jstr(o, "city"));
    cJSON_Delete(o);
    char body[512];
    text_fmt(body, sizeof body, T("Scan this with your phone to pick your city.\nCurrent: %s\n%s"), city[0] ? city : "-", url);
    sheet_body(body);
    S.qr_gen++;
    net_get_image("/api/weather/qr", TAG_QR, 0, S.qr_gen, 0, 0, 0, PRIO_NOW);
}

void sysinfo_open(void)
{
    int was_same = S.sheet.open && S.sheet.page == PAGE_SYSINFO;
    int idx = was_same ? S.sheet.index : 0;
    int parent = was_same ? S.sheet.parent : (S.at_page ? S.at_page : PAGE_ABOUT);
    int p_idx = was_same ? S.sheet.parent_index : S.at_index;
    sheet_open(T("System Status"));
    sheet_body(T("Checking TV status\xE2\x80\xA6"));
    S.sheet.page = PAGE_SYSINFO;
    S.sheet.parent = parent;
    S.sheet.parent_index = p_idx;
    S.sheet.wide = 1;
    sheet_add(T("Free Memory"), ACT_SYSINFO_CLEAR, 0, 0);
    sheet_add(T("Refresh"), ACT_SYSINFO, 0, 0);
    sheet_add(T("Done"), ACT_UP, 0, 0);
    if (idx >= 0 && idx < S.sheet.n) S.sheet.index = idx;
    net_get_json("/api/sysinfo", TAG_SYSINFO, 0, 0);
}

void on_sysinfo(Result *r)
{
    if (!S.sheet.open || S.sheet.page != PAGE_SYSINFO) return;
    cJSON *o = r->status == 200 && r->body ? cJSON_Parse(r->body) : NULL;
    if (!o) {
        sheet_body(T("Couldn\xE2\x80\x99t read system status."));
        return;
    }
    const char *model = jstr(o, "model");
    const char *ip = jstr(o, "ip");
    const char *uptime = jstr(o, "uptime");
    int avail = (int)jnum(o, "availMb");
    int total = (int)jnum(o, "totalMb");
    int swap_u = (int)jnum(o, "swapUsedMb");
    int swap_t = (int)jnum(o, "swapTotalMb");
    cJSON *df = cJSON_GetObjectItem(o, "diskFreeMb");
    cJSON *dt = cJSON_GetObjectItem(o, "diskTotalMb");
    int has_disk = df && dt && cJSON_IsNumber(df) && cJSON_IsNumber(dt);
    int d_free = has_disk ? (int)df->valuedouble : 0;
    int d_tot = has_disk ? (int)dt->valuedouble : 0;

    char l1[192], l2[192], l3[128], l4[128], body[640];
    text_fmt(l1, sizeof l1, T("Model: %s  \xC2\xB7  IP: %s"), model[0] ? model : "-", ip[0] ? ip : "-");
    text_fmt(l2, sizeof l2, T("Free RAM: %d / %d MB  \xC2\xB7  Swap: %d / %d MB"), avail, total, swap_u, swap_t);
    if (has_disk) text_fmt(l3, sizeof l3, T("Storage Free: %d / %d MB"), d_free, d_tot);
    else l3[0] = 0;
    text_fmt(l4, sizeof l4, T("Uptime: %s"), uptime[0] ? uptime : "-");
    if (l3[0]) text_fmt(body, sizeof body, "%s\n%s\n%s\n%s", l1, l2, l3, l4);
    else text_fmt(body, sizeof body, "%s\n%s\n%s", l1, l2, l4);
    cJSON_Delete(o);
    sheet_body(body);
}
