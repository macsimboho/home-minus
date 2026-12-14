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

static unsigned weather_gen;

Tex *weather_glyph(const char *kind)
{
    static Tex *t[6];
    int idx = 2; /* cloud */
    if (!strcmp(kind, "sun")) idx = 0;
    else if (!strcmp(kind, "moon")) idx = 1;
    else if (!strcmp(kind, "rain")) idx = 3;
    else if (!strcmp(kind, "snow")) idx = 4;
    else if (!strcmp(kind, "storm")) idx = 5;
    if (!t[idx]) {
        static const int icons[6] = { ICON_W_SUN, ICON_W_MOON, ICON_W_CLOUD, ICON_W_RAIN, ICON_W_SNOW, ICON_W_STORM };
        t[idx] = gfx_icon(icons[idx], 64);
    }
    return t[idx];
}

void weather_color(const char *kind, Uint8 *r, Uint8 *g, Uint8 *b)
{
    *r = 216, *g = 224, *b = 236;
    if (!strcmp(kind, "sun")) *r = 255, *g = 208, *b = 72;
    else if (!strcmp(kind, "moon")) *r = 172, *g = 186, *b = 255;
    else if (!strcmp(kind, "rain")) *r = 100, *g = 192, *b = 255;
    else if (!strcmp(kind, "snow")) *r = 210, *g = 238, *b = 255;
    else if (!strcmp(kind, "storm")) *r = 255, *g = 195, *b = 68;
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
        snprintf(S.weather_d1kind, sizeof S.weather_d1kind, "%s", jstr(o, "tomorrowKind")[0] ? jstr(o, "tomorrowKind") : "cloud");
        S.weather_nslots = 0;
        cJSON *slots = cJSON_GetObjectItem(o, "slots"), *it;
        cJSON_ArrayForEach(it, slots) {
            if (S.weather_nslots >= 4) break;
            const char *tm = jstr(it, "time");
            cJSON *tp = cJSON_GetObjectItem(it, "tempC");
            if (!tm[0] || !tp || !cJSON_IsNumber(tp)) continue;
            int idx = S.weather_nslots++;
            snprintf(S.weather_slots[idx].time, sizeof S.weather_slots[idx].time, "%s", tm);
            S.weather_slots[idx].temp = (int)tp->valuedouble;
            snprintf(S.weather_slots[idx].kind, sizeof S.weather_slots[idx].kind, "%s",
                     jstr(it, "kind")[0] ? jstr(it, "kind") : S.weather_kind);
        }
        weather_gen++;
        weather_rebuild();
        if (S.sheet.open && S.sheet.page == PAGE_WEATHER) weather_open_sheet();
        else if (S.sheet.open && S.sheet.page == PAGE_WEATHER_QR) {
            if (S.sheet.parent == PAGE_WEATHER) weather_open_sheet();
            else {
                settings_page(S.sheet.parent ? S.sheet.parent : PAGE_GENERAL, S.sheet.parent_index);
                toast(T("Location updated"), 2500);
            }
        }
    }
    cJSON_Delete(o);
}

void weather_open_sheet(void)
{
    if (!S.weather_ok) return;
    int was_same = S.sheet.open && S.sheet.page == PAGE_WEATHER;
    int idx = was_same ? S.sheet.index : 0;
    sheet_open(S.weather_city[0] ? S.weather_city : T("Weather"));
    S.sheet.page = PAGE_WEATHER;
    S.sheet.wide = 1;
    sheet_add(T("Change Location"), ACT_WEATHER_QR, 0, 0);
    sheet_add(T("Refresh"), ACT_WEATHER_REFRESH, 0, 0);
    sheet_add(T("Done"), ACT_CANCEL, 0, 0);
    if (idx >= 0 && idx < S.sheet.n) S.sheet.index = idx;
}

void draw_weather_panel(float x, float y, float w, Uint8 ca)
{
    static Tex *t_temp, *t_cond, *t_m1, *t_m2, *t_tom, *t_tom_c, *t_tom_r;
    static Tex *t_st[4], *t_sv[4];
    static int wt, ht, wc, hc, wm1, hm1, wm2, hm2, wtom, htom, wtc, htc, wtr, htr;
    static int wst[4], hst[4], wsv[4], hsv[4];
    static unsigned built_gen, seen_lang;
    if (lang_stale(&seen_lang) || built_gen != weather_gen || !t_temp) {
        built_gen = weather_gen;
        tex_free(&t_temp); tex_free(&t_cond); tex_free(&t_m1); tex_free(&t_m2);
        tex_free(&t_tom); tex_free(&t_tom_c); tex_free(&t_tom_r);
        for (int i = 0; i < 4; i++) { tex_free(&t_st[i]); tex_free(&t_sv[i]); }
        char b[160];
        snprintf(b, sizeof b, "%+d\xC2\xB0", S.weather_temp);
        t_temp = text_render(S.f_bold, 54, b, 220, &wt, &ht);
        t_cond = text_render(S.f_semi, 24, S.weather_cond[0] ? S.weather_cond : T("Cloudy"), 300, &wc, &hc);
        text_fmt(b, sizeof b, T("Feels %+d\xC2\xB0  \xC2\xB7  Today %+d\xC2\xB0 .. %+d\xC2\xB0"), S.weather_feels, S.weather_tmin, S.weather_tmax);
        t_m1 = text_render(S.f_medium, 21, b, 430, &wm1, &hm1);
        text_fmt(b, sizeof b, T("Wind %d km/h  \xC2\xB7  Humidity %d%%"), S.weather_wind, S.weather_hum);
        t_m2 = text_render(S.f_medium, 21, b, 430, &wm2, &hm2);
        for (int i = 0; i < S.weather_nslots && i < 4; i++) {
            t_st[i] = text_render(S.f_medium, 20, S.weather_slots[i].time, 140, &wst[i], &hst[i]);
            snprintf(b, sizeof b, "%+d\xC2\xB0", S.weather_slots[i].temp);
            t_sv[i] = text_render(S.f_semi, 24, b, 140, &wsv[i], &hsv[i]);
        }
        t_tom = text_render(S.f_semi, 22, T("Tomorrow"), 180, &wtom, &htom);
        if (S.weather_has_d1) {
            t_tom_c = text_render(S.f_medium, 21, S.weather_d1cond[0] ? S.weather_d1cond : T("Cloudy"), 340, &wtc, &htc);
            snprintf(b, sizeof b, "%+d\xC2\xB0  ..  %+d\xC2\xB0", S.weather_d1min, S.weather_d1max);
            t_tom_r = text_render(S.f_semi, 22, b, 220, &wtr, &htr);
        }
    }
    /* Hero current weather card */
    float hero_h = 130.0f;
    r_shape(x, y, w, hero_h, 24, 16, 18, 26, (Uint8)(115 * ca / 255), 0, 1, 1);
    r_shape(x, y, w, hero_h, 24, 255, 255, 255, (Uint8)(26 * ca / 255), 1.0f, 1, 1);
    Uint8 cr, cg, cb;
    weather_color(S.weather_kind, &cr, &cg, &cb);
    Tex *hg = weather_glyph(S.weather_kind);
    if (hg) r_image(hg, x + 28, y + (hero_h - 68) / 2.0f, 68, 68, cr, cg, cb, ca, 0);
    float tx = x + 114;
    if (t_temp) draw_text(t_temp, wt, ht, tx, y + 20, ca);
    if (t_cond) draw_text(t_cond, wc, hc, tx + 2, y + 82, (Uint8)(TEXT_STATIC * ca / 255));
    if (t_m1) draw_text(t_m1, wm1, hm1, x + w - 28 - wm1, y + 36, (Uint8)(TEXT_STATIC * ca / 255));
    if (t_m2) draw_text(t_m2, wm2, hm2, x + w - 28 - wm2, y + 72, (Uint8)(TEXT_SECONDARY * ca / 255));

    /* Hourly slots strip */
    float row_y = y + hero_h + 14.0f, row_h = 116.0f;
    int n = S.weather_nslots;
    if (n > 0) {
        float gap = 12.0f, cw = (w - (n - 1) * gap) / n;
        for (int i = 0; i < n; i++) {
            float cx = x + i * (cw + gap);
            r_shape(cx, row_y, cw, row_h, 20, 16, 18, 26, (Uint8)(95 * ca / 255), 0, 1, 1);
            r_shape(cx, row_y, cw, row_h, 20, 255, 255, 255, (Uint8)(22 * ca / 255), 1.0f, 1, 1);
            if (t_st[i]) draw_text(t_st[i], wst[i], hst[i], cx + (cw - wst[i]) / 2.0f, row_y + 12, (Uint8)(TEXT_SECONDARY * ca / 255));
            Tex *sg = weather_glyph(S.weather_slots[i].kind);
            weather_color(S.weather_slots[i].kind, &cr, &cg, &cb);
            if (sg) r_image(sg, cx + (cw - 32) / 2.0f, row_y + 42, 32, 32, cr, cg, cb, ca, 0);
            if (t_sv[i]) draw_text(t_sv[i], wsv[i], hsv[i], cx + (cw - wsv[i]) / 2.0f, row_y + 80, ca);
        }
    } else {
        r_shape(x, row_y, w, row_h, 20, 16, 18, 26, (Uint8)(95 * ca / 255), 0, 1, 1);
        r_shape(x, row_y, w, row_h, 20, 255, 255, 255, (Uint8)(22 * ca / 255), 1.0f, 1, 1);
        if (t_m1) draw_text(t_m1, wm1, hm1, x + (w - wm1) / 2.0f, row_y + (row_h - hm1) / 2.0f, (Uint8)(TEXT_STATIC * ca / 255));
    }

    /* Tomorrow summary row */
    float tom_y = row_y + row_h + 14.0f, tom_h = 56.0f;
    r_shape(x, tom_y, w, tom_h, 18, 16, 18, 26, (Uint8)(95 * ca / 255), 0, 1, 1);
    r_shape(x, tom_y, w, tom_h, 18, 255, 255, 255, (Uint8)(22 * ca / 255), 1.0f, 1, 1);
    if (S.weather_has_d1) {
        weather_color(S.weather_d1kind, &cr, &cg, &cb);
        Tex *tg = weather_glyph(S.weather_d1kind);
        if (tg) r_image(tg, x + 22, tom_y + (tom_h - 30) / 2.0f, 30, 30, cr, cg, cb, ca, 0);
        if (t_tom) draw_text(t_tom, wtom, htom, x + 64, tom_y + (tom_h - htom) / 2.0f, ca);
        if (t_tom_c) draw_text(t_tom_c, wtc, htc, x + 64 + wtom + 18, tom_y + (tom_h - htc) / 2.0f, (Uint8)(TEXT_SECONDARY * ca / 255));
        if (t_tom_r) draw_text(t_tom_r, wtr, htr, x + w - 24 - wtr, tom_y + (tom_h - htr) / 2.0f, ca);
    }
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

static struct {
    int ok, avail, total, swap_u, swap_t, has_disk, d_free, d_tot;
    char model[64], ip[48], uptime[48];
    unsigned gen;
} sysinfo;

int sysinfo_ready(void) { return sysinfo.ok; }

void sysinfo_open(void)
{
    int was_same = S.sheet.open && S.sheet.page == PAGE_SYSINFO;
    int idx = was_same ? S.sheet.index : 0;
    int parent = was_same ? S.sheet.parent : (S.at_page ? S.at_page : PAGE_SYSTEM);
    int p_idx = was_same ? S.sheet.parent_index : S.at_index;
    sheet_open(T("System Status"));
    if (!was_same) sysinfo.ok = 0;
    if (!sysinfo.ok) sheet_body(T("Checking TV status\xE2\x80\xA6"));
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
    sheet_clear_body();
    if (!o) {
        sysinfo.ok = 0;
        sheet_body(T("Couldn\xE2\x80\x99t read system status."));
        return;
    }
    snprintf(sysinfo.model, sizeof sysinfo.model, "%s", jstr(o, "model"));
    snprintf(sysinfo.ip, sizeof sysinfo.ip, "%s", jstr(o, "ip"));
    snprintf(sysinfo.uptime, sizeof sysinfo.uptime, "%s", jstr(o, "uptime"));
    sysinfo.avail = (int)jnum(o, "availMb");
    sysinfo.total = (int)jnum(o, "totalMb");
    sysinfo.swap_u = (int)jnum(o, "swapUsedMb");
    sysinfo.swap_t = (int)jnum(o, "swapTotalMb");
    cJSON *df = cJSON_GetObjectItem(o, "diskFreeMb");
    cJSON *dt = cJSON_GetObjectItem(o, "diskTotalMb");
    sysinfo.has_disk = df && dt && cJSON_IsNumber(df) && cJSON_IsNumber(dt);
    sysinfo.d_free = sysinfo.has_disk ? (int)df->valuedouble : 0;
    sysinfo.d_tot = sysinfo.has_disk ? (int)dt->valuedouble : 0;
    cJSON_Delete(o);
    sysinfo.ok = 1;
    sysinfo.gen++;
}

static void bar_color(float ratio, int blue_base, Uint8 *r, Uint8 *g, Uint8 *b)
{
    if (ratio >= 0.88f) *r = 240, *g = 102, *b = 102;
    else if (ratio >= 0.70f) *r = 244, *g = 186, *b = 78;
    else if (blue_base) *r = 96, *g = 180, *b = 255;
    else *r = 88, *g = 208, *b = 138;
}

static void draw_sys_bar(float x, float y, float w, int icon, Tex *lbl, int wl, int hl, Tex *val, int wv, int hv,
                         float ratio, int blue_base, Uint8 ca)
{
    const float h = 62.0f;
    r_shape(x, y, w, h, 18, 16, 18, 26, (Uint8)(100 * ca / 255), 0, 1, 1);
    r_shape(x, y, w, h, 18, 255, 255, 255, (Uint8)(22 * ca / 255), 1.0f, 1, 1);
    Tex *ic = gfx_icon_cached(icon);
    if (ic) r_image(ic, x + 16, y + 12, 24, 24, 220, 226, 236, ca, 0);
    if (lbl) draw_text(lbl, wl, hl, x + 50, y + 11, (Uint8)(TEXT_STATIC * ca / 255));
    if (val) draw_text(val, wv, hv, x + w - 20 - wv, y + 12, (Uint8)(TEXT_SECONDARY * ca / 255));
    float bx = x + 50, bw = w - 70, by = y + 43, bh = 8.0f;
    r_shape(bx, by, bw, bh, 4, 255, 255, 255, (Uint8)(24 * ca / 255), 0, 1, 1);
    float rc = ratio < 0 ? 0 : ratio > 1 ? 1 : ratio;
    float fw = rc * bw;
    if (fw > 0.5f) {
        if (fw < bh) fw = bh;
        Uint8 cr, cg, cb;
        bar_color(rc, blue_base, &cr, &cg, &cb);
        r_shape(bx, by, fw, bh, 4, cr, cg, cb, ca, 0, 1, 1);
    }
}

void draw_sysinfo_panel(float x, float y, float w, Uint8 ca)
{
    static Tex *t_host, *t_up, *t_lbl[3], *t_val[3];
    static int wh, hh, wu, hu, wl[3], hl[3], wv[3], hv[3];
    static unsigned built_gen, seen_lang;
    float w1 = (w - 12.0f) * 0.60f, w2 = w - 12.0f - w1;
    if (lang_stale(&seen_lang) || built_gen != sysinfo.gen || !t_host) {
        built_gen = sysinfo.gen;
        tex_free(&t_host); tex_free(&t_up);
        for (int i = 0; i < 3; i++) { tex_free(&t_lbl[i]); tex_free(&t_val[i]); }
        char b[192];
        snprintf(b, sizeof b, "%s  \xC2\xB7  %s", sysinfo.model[0] ? sysinfo.model : "-", sysinfo.ip[0] ? sysinfo.ip : "-");
        t_host = text_render(S.f_medium, 20, b, (int)w1 - 68, &wh, &hh);
        text_fmt(b, sizeof b, T("Uptime: %s"), sysinfo.uptime[0] ? sysinfo.uptime : "-");
        t_up = text_render(S.f_medium, 20, b, (int)w2 - 68, &wu, &hu);

        t_lbl[0] = text_render(S.f_semi, 21, T("RAM"), 200, &wl[0], &hl[0]);
        text_fmt(b, sizeof b, T("%d / %d MB free"), sysinfo.avail, sysinfo.total);
        t_val[0] = text_render(S.f_medium, 20, b, 360, &wv[0], &hv[0]);

        t_lbl[1] = text_render(S.f_semi, 21, T("Swap"), 200, &wl[1], &hl[1]);
        if (sysinfo.swap_t > 0) text_fmt(b, sizeof b, T("%d / %d MB used"), sysinfo.swap_u, sysinfo.swap_t);
        else snprintf(b, sizeof b, "%s", T("Off"));
        t_val[1] = text_render(S.f_medium, 20, b, 360, &wv[1], &hv[1]);

        t_lbl[2] = text_render(S.f_semi, 21, T("Storage"), 200, &wl[2], &hl[2]);
        if (sysinfo.has_disk) text_fmt(b, sizeof b, T("%d / %d MB free"), sysinfo.d_free, sysinfo.d_tot);
        else snprintf(b, sizeof b, "%s", T("Not Available"));
        t_val[2] = text_render(S.f_medium, 20, b, 360, &wv[2], &hv[2]);
    }
    const float top_h = 54.0f;
    r_shape(x, y, w1, top_h, 18, 16, 18, 26, (Uint8)(100 * ca / 255), 0, 1, 1);
    r_shape(x, y, w1, top_h, 18, 255, 255, 255, (Uint8)(22 * ca / 255), 1.0f, 1, 1);
    Tex *tv = gfx_icon_cached(ICON_TV);
    if (tv) r_image(tv, x + 16, y + (top_h - 26) / 2.0f, 26, 26, 220, 226, 236, ca, 0);
    if (t_host) draw_text(t_host, wh, hh, x + 52, y + (top_h - hh) / 2.0f, (Uint8)(TEXT_STATIC * ca / 255));

    float x2 = x + w1 + 12.0f;
    r_shape(x2, y, w2, top_h, 18, 16, 18, 26, (Uint8)(100 * ca / 255), 0, 1, 1);
    r_shape(x2, y, w2, top_h, 18, 255, 255, 255, (Uint8)(22 * ca / 255), 1.0f, 1, 1);
    Tex *tm = gfx_icon_cached(ICON_TIMER);
    if (tm) r_image(tm, x2 + 16, y + (top_h - 26) / 2.0f, 26, 26, 220, 226, 236, ca, 0);
    if (t_up) draw_text(t_up, wu, hu, x2 + 52, y + (top_h - hu) / 2.0f, (Uint8)(TEXT_STATIC * ca / 255));

    float r_ram = sysinfo.total > 0 ? (float)(sysinfo.total - sysinfo.avail) / sysinfo.total : 0.0f;
    float r_swap = sysinfo.swap_t > 0 ? (float)sysinfo.swap_u / sysinfo.swap_t : 0.0f;
    float r_disk = sysinfo.has_disk && sysinfo.d_tot > 0 ? (float)(sysinfo.d_tot - sysinfo.d_free) / sysinfo.d_tot : 0.0f;
    float by = y + top_h + 12.0f;
    draw_sys_bar(x, by, w, ICON_RAM, t_lbl[0], wl[0], hl[0], t_val[0], wv[0], hv[0], r_ram, 0, ca);
    draw_sys_bar(x, by + 72.0f, w, ICON_CONTROLS, t_lbl[1], wl[1], hl[1], t_val[1], wv[1], hv[1], r_swap, 1, ca);
    draw_sys_bar(x, by + 144.0f, w, ICON_FOLDER, t_lbl[2], wl[2], hl[2], t_val[2], wv[2], hv[2], r_disk, 1, ca);
}
