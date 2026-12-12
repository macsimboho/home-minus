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
    /* Update screensaver QR sheet if open */
    if (S.sheet.open && S.sheet.page == PAGE_SCREENSAVER) {
        char body[256];
        text_fmt(body, sizeof body, T("Scan this with your phone to upload screensaver photos.\nPhotos saved on TV: %d"), count);
        sheet_body(body);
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
        snprintf(S.weather_kind, sizeof S.weather_kind, "%s", jstr(o, "kind"));
        snprintf(S.weather_city, sizeof S.weather_city, "%s", jstr(o, "city"));
        weather_rebuild();
    }
    cJSON_Delete(o);
}
