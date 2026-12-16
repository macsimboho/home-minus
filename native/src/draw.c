/* Home+ native: drawing what's shared: text, glass panels, tiles' faces, skeletons; the home screen itself. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "home.h"

/* ------------------------------------------------------------------ animation */

/* OLED protection: after a while without input the screen dims (all but the
 * focused tile, like tvOS), then fades to black and stops drawing. */

void update_clock(void)
{
    if (!S.clock_ready && SDL_GetTicks() < 1500) return;
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    int m = t->tm_hour * 60 + t->tm_min;
    if (m == S.clock_min && S.clock_tex) return;
    char buf[48];
    int h12 = t->tm_hour % 12 ? t->tm_hour % 12 : 12;
    if (S.clock24) snprintf(buf, sizeof buf, "%02d:%02d", t->tm_hour, t->tm_min);
    else text_fmt(buf, sizeof buf, "%d:%02d %s", h12, t->tm_min, t->tm_hour < 12 ? T("AM") : T("PM"));
    tex_free(&S.clock_tex);
    S.clock_tex = text_render(S.f_semi, HEADING_PX, buf, 0, &S.clock_w, &S.clock_h);
    S.clock_min = m;
}

/* The home screen's hints, made at start-up and again in another language. The Top Shelf's heading and hint are
 * its first ones only until titles come with their own (rail_fill): after that, they come again with its titles. */
void home_texts(void)
{
    if (!S.rail_says[0]) {
        char words[200];
        text_fmt(words, sizeof words, "%s \xC2\xB7 Stremio", T("Continue Watching"));
        tex_free(&S.heading_tex);
        S.heading_tex = text_render(S.f_semi, HEADING_PX, words, RAIL_TEXT_MAX_W, &S.hw, &S.hh);
        text_fmt(words, sizeof words, T("OK opens %s"), "Stremio");
        tex_free(&S.rail_hint);
        S.rail_hint = text_render(S.f_medium, HINT_PX, words, RAIL_TEXT_MAX_W, &S.rail_hint_w, &S.rail_hint_h);
    }
    static const char *const top_hints[TOP_COUNT] = {
        TN("OK opens Control Center"),
        TN("OK opens Inputs"),
        TN("OK opens TV Status"),
        TN("OK opens Weather"),
        TN("OK opens Search")
    };
    for (int i = 0; i < TOP_COUNT; i++) {
        tex_free(&S.top_hint[i]);
        S.top_hint[i] = text_render(S.f_medium, HINT_PX, T(top_hints[i]), RAIL_TEXT_MAX_W, &S.top_hw[i], &S.top_hh[i]);
    }
    tex_free(&S.inputs_pill_tex);
    S.inputs_pill_tex = text_render(S.f_medium, 22, T("Inputs"), 200, &S.inputs_pill_w, &S.inputs_pill_h);
    weather_rebuild();
    tex_free(&S.sub_tex);
    S.sub_tex = text_render(S.f_medium, HINT_PX, T("OK opens  \xC2\xB7  Hold for options"), RAIL_TEXT_MAX_W, &S.sw, &S.sh);
    tex_free(&S.sub_first_tex);
    S.sub_first_tex = text_render(S.f_medium, HINT_PX, T("OK opens  \xC2\xB7  Hold for options  \xC2\xB7  Back for Recents"), RAIL_TEXT_MAX_W,
                                  &S.sfw, &S.sfh); /* Back on the first app opens Recents */
}

/* ------------------------------------------------------------------ drawing */

void draw_text(Tex *t, int w, int h, float x, float y, Uint8 a)
{
    r_image(t, x, y, (float)w, (float)h, 255, 255, 255, a, 0);
}

/* offset of the focused element while it sways after focus lands */
void sway(float *dx, float *dy)
{
    float amp = S.sway_t < 1.6f ? 1 - S.sway_t / 1.6f : 0;
    amp *= amp;
    *dx = 3.0f * amp * sinf(S.sway_t * 2 * (float)M_PI / 1.1f);
    *dy = 1.5f * amp * sinf(S.sway_t * 2 * (float)M_PI / 0.9f + 1);
}

/* Liquid Glass (render.h): clear unless what's on it must stay legible. In the
 * backdrop pass glass can't sample itself, so a faint flat panel stands in. */
/* Glass, or with Reduce Transparency a solid dark panel (and a light wash when focused). */
void glass(const Glass *g)
{
    if (!S.reduce_transparency) {
        r_glass(g);
        return;
    }
    float a = g->alpha * (g->lens < 1 ? g->lens : 1);
    r_shape(g->x, g->y, g->w, g->h, g->radius, 38, 38, 44, (Uint8)(245 * a), 0, 1, 1);
    if (g->focus > 0.01f) r_shape(g->x, g->y, g->w, g->h, g->radius, 255, 255, 255, (Uint8)(60 * g->focus * a), 0, 1, 1);
    r_shape(g->x, g->y, g->w, g->h, g->radius, 255, 255, 255, (Uint8)(50 * a * (1 - g->flat)), 1.5f, 1, 1); /* a hairline edge */
}

/* A shadow under glass at full strength: only what shows around it (Reduce Transparency's panel lets a little through) */
void glass_shadow(float x, float y, float w, float h, float radius, float blur, float dy, float alpha)
{
    if (S.reduce_transparency) r_shadow(x, y, w, h, radius, blur, dy, alpha);
    else r_shadow_under(x, y, w, h, radius, blur, dy, alpha);
}

void panel(int backdrop, float x, float y, float w, float h, float radius, float legible, float focus, float alpha)
{
    if (alpha <= 0.004f) return;
    if (backdrop) {
        r_shape(x, y, w, h, radius, 255, 255, 255, (Uint8)(14 * alpha), 0, 1, 1);
        return;
    }
    int lit = focus > 0.01f; /* focused glass catches the moving light */
    Glass g = { x, y, w, h, radius, legible, 1.0f, lit ? S.light_x : -0.6f, lit ? S.light_y : -0.8f, focus, alpha, 0, 0, 0, 0 };
    glass(&g);
}

/* text is made when first shown: a big title is ~0.4 MB of GPU memory */
void ensure_label(App *a)
{
    if (a->label) return;
    char name[ID_LEN];
    short_title(a, name, sizeof name);
    a->label = text_render(S.f_medium, 26, name, TILE_W + 60, &a->lw, &a->lh);
}

void ensure_big(App *a)
{
    if (a->big) return;
    char name[ID_LEN];
    short_title(a, name, sizeof name);
    a->big = text_render(S.f_bold, 84, name, 1000, &a->bw, &a->bh);
}

/* a colour light enough to read on a dark tile: luminance 0.55 at least */
static void lift(const Uint8 *c, Uint8 *out)
{
    float l = (0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]) / 255, k = l < 0.55f ? 0.55f / fmaxf(l, 0.05f) : 1, v[3];
    for (int i = 0; i < 3; i++) v[i] = fminf(255, c[i] * k);
    float l2 = (0.299f * v[0] + 0.587f * v[1] + 0.114f * v[2]) / 255, w = l2 < 0.55f ? (0.55f - l2) / (1 - l2) : 0;
    for (int i = 0; i < 3; i++) out[i] = (Uint8)(v[i] + (255 - v[i]) * w + 0.5f); /* blue can't get there alone */
}

/* An app's tile and logo in the look Settings picks (Display & OLED -> App Tiles): the icon's own
 * colours; a dark tile with the logo in colour (a light icon's dark ink turned light, a white logo
 * on a coloured icon in that colour); or frosted glass with the logo in white (Clear) or, on glass
 * in a colour, in a pale tint of it (Tinted). lk: the logo's scale. 0 when there's no logo (its name or a placeholder
 * goes there). In the backdrop pass glass can't sample itself: a faint flat tile stands in. on_blur: how far it sits
 * on the blurred, dimmed picture (the grid's, Recents'), which its glass then shows as it is, not sharp and bright. */
static int draw_face(App *a, float x, float y, float w, float h, float rad, float lk, Uint8 alpha, float focus, int backdrop,
                     float on_blur)
{
    int look = S.icon_look, glassy = look == LOOK_CLEAR || look == LOOK_TINTED;
    const Uint8 *t = TINTS[S.icon_tint].rgb;
    float f = fminf(fmaxf(focus, 0), 1);
    Uint8 r, g, b;
    app_color(a, &r, &g, &b);
    if (look == LOOK_DARK) r = g = 14, b = 16; /* near black: the hairline keeps its shape */
    if (glassy && backdrop) {
        r_shape(x, y, w, h, rad, 255, 255, 255, (Uint8)(24 * alpha / 255), 0, 1, 1);
    } else if (glassy) {
        /* a dark tint keeps a white logo readable over a bright picture; focused, the glass lights up */
        int lit = focus > 0.01f, tinted = look == LOOK_TINTED;
        float k = 0.55f + 0.15f * f;
        Glass gl = { x, y, w, h, rad, 0.7f, 1.0f, lit ? S.light_x : -0.6f, lit ? S.light_y : -0.8f, focus, alpha / 255.0f,
                     (Uint8)(tinted ? t[0] * k : 0), (Uint8)(tinted ? t[1] * k : 0), (Uint8)(tinted ? t[2] * k : 0),
                     (Uint8)(tinted ? 150 : 46 - 26 * f), on_blur, on_blur * BLUR_DIM / 255.0f };
        glass(&gl);
    } else {
        r_shape(x, y, w, h, rad, r, g, b, alpha, 0, 1, 1);
        if (0.299f * r + 0.587f * g + 0.114f * b < 32) /* dark tiles keep their shape */
            r_shape(x, y, w, h, rad, 255, 255, 255, (Uint8)(26 * alpha / 255), 1.5f, 1, 1);
    }
    if (!a->logo_tex) return 0;
    if (glassy && backdrop) return 1; /* glass would refract its own logo, as a halo */
    float lw = a->logo_w * lk, lh = a->logo_h * lk, lx = x + (w - lw) / 2, ly = y + (h - lh) / 2, lr = a->logo_r * lk;
    if (look == LOOK_DEFAULT || (look == LOOK_DARK && lr > 0)) { /* a picture keeps its colours */
        r_image(a->logo_tex, lx, ly, lw, lh, 255, 255, 255, alpha, lr);
    } else if (look == LOOK_DARK) {
        Uint8 c[3];
        lift(a->col, c);
        LogoLook l = { 0, a->ink_ref, 0, 0, a->ink_tint, c[0], c[1], c[2] };
        r_logo(a->logo_tex, lx, ly, lw, lh, lr, &l, alpha);
    } else {
        Uint8 c[3] = { 255, 255, 255 };
        if (look == LOOK_TINTED)
            for (int i = 0; i < 3; i++) c[i] = (Uint8)(t[i] + (255 - t[i]) * (0.6f + 0.4f * f)); /* a pale tint, white focused */
        LogoLook shade = { 1, a->ink_ref, a->ink_span, lr > 0 ? 0 : 0.45f, 0, 0, 0, 0 };
        LogoLook l = { 1, a->ink_ref, a->ink_span, lr > 0 ? 0 : 0.45f, 0, c[0], c[1], c[2] };
        r_logo(a->logo_tex, lx, ly + 2 * lk, lw, lh, lr, &shade, (Uint8)(alpha * 0.3f)); /* lifts it off the glass */
        r_logo(a->logo_tex, lx, ly, lw, lh, lr, &l, (Uint8)(alpha * (0.92f + 0.08f * f)));
    }
    return 1;
}

/* A placeholder while something loads (a skeleton): a soft bar that a slow shimmer passes over. */
void draw_skeleton(float x, float y, float w, float h, float radius, float alpha)
{
    float wave = S.reduce_motion ? 0.5f : 0.5f + 0.5f * sinf(2 * (float)M_PI * (SDL_GetTicks() / 1400.0f - (x + 0.5f * y) / 1800.0f));
    r_shape(x, y, w, h, radius, 255, 255, 255, (Uint8)(255 * alpha * (0.08f + 0.08f * wave)), 0, 1, 1);
}

/* darkens where text sits: the bottom (dock), the left (titles), the top (top bar) */
void draw_scrims(Uint8 alpha)
{
    r_image(S.scrim_v, 0, H * 0.55f, W, H * 0.45f, 255, 255, 255, alpha, 0);
    r_image(S.scrim_h, 0, 0, 1150, H, 255, 255, 255, alpha, 0);
    r_image(S.scrim_top, 0, 0, W, 280, 255, 255, 255, alpha, 0);
}

/* An app's tile drawn large: the Top Shelf's big tile and the App Switcher's
 * cards. Its logo grows with it (up to 3.5x); a tile without one shows its name. */
void draw_big_tile(App *a, float x, float y, float w, float h, float radius, Uint8 alpha, int shadow, int backdrop, float on_blur)
{
    float k = fminf(fminf(w / TILE_W, h / TILE_H), 3.5f);
    if (shadow) r_shadow(x, y, w, h, radius, 40, 20, 0.45f * alpha / 255);
    if (draw_face(a, x, y, w, h, radius, k, alpha, 0, backdrop, on_blur)) return;
    ensure_big(a);
    if (!a->big) return;
    float f = fminf(fminf(1, w * 0.8f / a->bw), k / 2.5f), bw = a->bw * f, bh = a->bh * f;
    r_image(a->big, x + (w - bw) / 2, y + (h - bh) / 2, bw, bh, 255, 255, 255, alpha, 0);
}

/* The clock capsule, like tvOS 26's: the time, and at its end a circle (the Control
 * Center's glyph, where tvOS shows the profile picture). The whole capsule is the
 * button: focused, it lifts and turns into a white platter. With the Control Center
 * open, it's tvOS's header: the capsule's glass goes, the time stays on its own, and
 * the circle grows into the selected tab, solid white with the glyph dark. */
static void draw_clock(Uint8 alpha, int backdrop)
{
    if (!alpha) return;
    float o_cc = fminf(fmaxf(S.cc.t, 0), 1);
    /* Search button pill (leftmost in top bar) */
    if (o_cc < 0.99f) {
        float k = S.top_s[TOP_SEARCH], g = fminf(fmaxf(k, 0), 1), sc = 1 + 0.08f * k, sa = alpha / 255.0f * (1 - o_cc);
        float w0 = top_btn_w(TOP_SEARCH), pw = w0 * sc, ph = BAR * sc, cx = top_btn_x(TOP_SEARCH) + w0 / 2, cy = TOP_Y + BAR / 2.0f;
        if (k > 0.01f) { float dx, dy; sway(&dx, &dy); cx += dx * k; cy += dy * k; }
        float sx = cx - pw / 2, sy = cy - ph / 2;
        if (k > 0.01f && !backdrop) r_shadow(sx, sy, pw, ph, ph / 2, 16, 6, 0.35f * k * sa);
        panel(backdrop, sx, sy, pw, ph, ph / 2, 1, k, sa);
        if (g > 0.01f) r_shape(sx, sy, pw, ph, ph / 2, 245, 245, 247, (Uint8)(alpha * (1 - o_cc) * g), 0, 1, 1);
        Uint8 col = (Uint8)(255 - 227 * g);
        float is = S.top_w[TOP_SEARCH] * sc;
        if (S.top_tex[TOP_SEARCH])
            r_image(S.top_tex[TOP_SEARCH], cx - is / 2, cy - is / 2, is, is, col, col, (Uint8)(255 - 225 * g), (Uint8)(alpha * (1 - o_cc) * 0.92f), 0);
    }
    /* Weather widget pill */
    if (weather_shown() && o_cc < 0.99f) {
        float k = S.top_s[TOP_WEATHER], g = fminf(fmaxf(k, 0), 1), sc = 1 + 0.08f * k, wa = alpha / 255.0f * (1 - o_cc);
        float w0 = top_btn_w(TOP_WEATHER), pw = w0 * sc, ph = BAR * sc, cx = top_btn_x(TOP_WEATHER) + w0 / 2, cy = TOP_Y + BAR / 2.0f;
        if (k > 0.01f) {
            float dx, dy;
            sway(&dx, &dy);
            cx += dx * k;
            cy += dy * k;
        }
        float wx = cx - pw / 2, wy = cy - ph / 2;
        if (!backdrop) r_shadow(wx, wy, pw, ph, ph / 2, k > 0.01f ? 16 : 12, k > 0.01f ? 6 : 4, (0.22f + 0.13f * k) * wa);
        panel(backdrop, wx, wy, pw, ph, ph / 2, 1, k, wa);
        if (g > 0.01f) r_shape(wx, wy, pw, ph, ph / 2, 245, 245, 247, (Uint8)(alpha * (1 - o_cc) * g), 0, 1, 1);
        Uint8 dr, dg, db;
        weather_color(S.weather_kind, &dr, &dg, &db);
        Uint8 ir = (Uint8)(dr + (28 - dr) * g), ig = (Uint8)(dg + (28 - dg) * g), ib = (Uint8)(db + (30 - db) * g);
        Tex *wg = weather_glyph(S.weather_kind);
        float wis = 24 * sc;
        if (wg) r_image(wg, wx + 18 * sc, cy - wis / 2.0f, wis, wis, ir, ig, ib, (Uint8)(alpha * (1 - o_cc) * 0.96f), 0);
        Uint8 tc = (Uint8)(255 - 227 * g);
        r_image(S.weather_tex, wx + 50 * sc, cy - S.weather_h / 2.0f, (float)S.weather_w, (float)S.weather_h,
                tc, tc, (Uint8)(255 - 225 * g), (Uint8)(alpha * (1 - o_cc) * (TEXT_STATIC + (255 - TEXT_STATIC) * g) / 255), 0);
    }
    /* TV Status pill (USB / Bluetooth / Notifications) */
    if (tvstatus_shown() && o_cc < 0.99f) {
        float k = S.top_s[TOP_STATUS], g = fminf(fmaxf(k, 0), 1), sc = 1 + 0.08f * k, ba = alpha / 255.0f * (1 - o_cc);
        float w0 = top_btn_w(TOP_STATUS), pw = w0 * sc, ph = BAR * sc, cx = top_btn_x(TOP_STATUS) + w0 / 2, cy = TOP_Y + BAR / 2.0f;
        if (k > 0.01f) { float dx, dy; sway(&dx, &dy); cx += dx * k; cy += dy * k; }
        float x = cx - pw / 2, y = cy - ph / 2;
        if (k > 0.01f && !backdrop) r_shadow(x, y, pw, ph, ph / 2, 16, 6, 0.35f * k * ba);
        panel(backdrop, x, y, pw, ph, ph / 2, 1, k, ba);
        if (g > 0.01f) r_shape(x, y, pw, ph, ph / 2, 245, 245, 247, (Uint8)(alpha * (1 - o_cc) * g), 0, 1, 1);
        Uint8 col = (Uint8)(255 - 227 * g);
        float is = S.top_w[TOP_STATUS] * sc;
        float ix = S.status_pill_w > 0 ? x + 20 * sc : cx - is / 2;
        if (S.top_tex[TOP_STATUS])
            r_image(S.top_tex[TOP_STATUS], ix, cy - is / 2, is, is, col, col, (Uint8)(255 - 225 * g), (Uint8)(alpha * (1 - o_cc) * 0.92f), 0);
        if (S.notif_count > 0 || S.usb_count > 0) {
            Uint8 nr = S.notif_count > 0 ? 255 : 48, ng = S.notif_count > 0 ? 90 : 209, nb = S.notif_count > 0 ? 80 : 88;
            r_shape(ix + is - 5 * sc, cy - is / 2 - 2 * sc, 9 * sc, 9 * sc, 4.5f * sc, nr, ng, nb, (Uint8)(245 * (1 - o_cc) * alpha / 255.0f), 0, 1, 1);
        }
        if (S.status_pill_tex)
            r_image(S.status_pill_tex, ix + is + 10 * sc, cy - S.status_pill_h / 2.0f, (float)S.status_pill_w, (float)S.status_pill_h,
                    col, col, (Uint8)(255 - 225 * g), (Uint8)(alpha * (1 - o_cc) * (TEXT_STATIC + (255 - TEXT_STATIC) * g) / 255), 0);
    }
    /* Inputs switcher widget pill (left of Clock capsule) */
    if (o_cc < 0.99f) {
        float k = S.top_s[TOP_INPUTS], g = fminf(fmaxf(k, 0), 1), sc = 1 + 0.08f * k, ia = alpha / 255.0f * (1 - o_cc);
        float w0 = top_btn_w(TOP_INPUTS), pw = w0 * sc, ph = BAR * sc, cx = top_btn_x(TOP_INPUTS) + w0 / 2, cy = TOP_Y + BAR / 2.0f;
        if (k > 0.01f) {
            float dx, dy;
            sway(&dx, &dy);
            cx += dx * k;
            cy += dy * k;
        }
        float x = cx - pw / 2, y = cy - ph / 2;
        if (k > 0.01f && !backdrop) r_shadow(x, y, pw, ph, ph / 2, 16, 6, 0.35f * k * ia);
        panel(backdrop, x, y, pw, ph, ph / 2, 1, k, ia);
        if (g > 0.01f) r_shape(x, y, pw, ph, ph / 2, 245, 245, 247, (Uint8)(alpha * (1 - o_cc) * g), 0, 1, 1);
        Uint8 col = (Uint8)(255 - 227 * g);
        float is = S.top_w[TOP_INPUTS] * sc;
        if (S.top_tex[TOP_INPUTS])
            r_image(S.top_tex[TOP_INPUTS], x + 22 * sc, cy - is / 2, is, is, col, col, (Uint8)(255 - 225 * g), (Uint8)(alpha * (1 - o_cc) * 0.9f), 0);
        if (S.inputs_pill_tex)
            r_image(S.inputs_pill_tex, x + (22 + 28 + 10) * sc, cy - S.inputs_pill_h / 2.0f, (float)S.inputs_pill_w, (float)S.inputs_pill_h,
                    col, col, (Uint8)(255 - 225 * g), (Uint8)(alpha * (1 - o_cc) * (TEXT_STATIC + (255 - TEXT_STATIC) * g) / 255), 0);
    }
    /* Clock & Control Center capsule */
    float k = S.top_s[TOP_SETTINGS], g = fminf(fmaxf(k, 0), 1), sc = 1 + 0.08f * k;
    float w0 = top_btn_w(TOP_SETTINGS), pw = w0 * sc, ph = BAR * sc, cx = top_btn_x(TOP_SETTINGS) + w0 / 2, cy = TOP_Y + BAR / 2.0f;
    if (k > 0.01f) {
        float dx, dy;
        sway(&dx, &dy);
        cx += dx * k;
        cy += dy * k;
    }
    float x = cx - pw / 2, y = cy - ph / 2, o = fminf(fmaxf(S.cc.t, 0), 1) * (1 - g);
    if (k > 0.01f && !backdrop) r_shadow(x, y, pw, ph, ph / 2, 16, 6, 0.35f * k * alpha / 255.0f);
    panel(backdrop, x, y, pw, ph, ph / 2, 1, k, alpha / 255.0f * (1 - o));
    if (g > 0.01f) /* focused: an opaque white platter with dark contents, like the sheet buttons */
        r_shape(x, y, pw, ph, ph / 2, 245, 245, 247, (Uint8)(alpha * g), 0, 1, 1);
    Uint8 tc = (Uint8)(255 - 227 * g); /* the time stays its own size, so it stays sharp */
    if (S.clock_tex)
        r_image(S.clock_tex, x + 24 * sc, cy - S.clock_h / 2.0f, S.clock_w, S.clock_h, tc, tc, (Uint8)(255 - 225 * g),
                (Uint8)(alpha * (TEXT_STATIC + (255 - TEXT_STATIC) * g) / 255), 0);
    float dc = x + pw - 5 * sc - TOP_DOT * sc / 2; /* the circle's centre: it grows around it */
    float d = (TOP_DOT + (BAR + 2 - TOP_DOT) * o) * sc, ox = dc - d / 2, oy = cy - d / 2;
    if (o > 0.01f && !backdrop) r_shadow(ox, oy, d, d, d / 2, 14, 5, 0.3f * o * alpha / 255.0f);
    r_shape(ox, oy, d, d, d / 2, 255, 255, 255, (Uint8)(alpha * (0.16f * (1 - g) * (1 - o) + 0.97f * o)), 0, 1, 1);
    if (g > 0.01f) r_shape(ox, oy, d, d, d / 2, 0, 0, 0, (Uint8)(alpha * 0.07f * g), 0, 1, 1);
    float is = S.top_w[TOP_SETTINGS] * sc * (1 + 0.2f * o), gk = fmaxf(g, o);
    Uint8 gc = (Uint8)(255 - 227 * gk);
    r_image(S.top_tex[TOP_SETTINGS], ox + (d - is) / 2, oy + (d - is) / 2, is, is, gc, gc, (Uint8)(255 - 225 * gk),
            (Uint8)(alpha * (0.85f + 0.15f * gk)), 0);
}

/* item i's tile is on screen (draw_tile draws it) */
static int tile_on_screen(int i)
{
    float by = GRID_TOP + (i / COLS) * ROW_H + S.scroll;
    return !(by > H + 40 || by + ROW_H < -40);
}

/* App i is on show, or may be (what's over the grid shows apps too; the Top Shelf, its cover or tile):
 * something new of it redraws. */
int app_shown(int i)
{
    if (S.recents.t > 0.004f || S.sheet.open || S.ghost.on || S.cc.t > 0.004f || S.moving || S.pic_a < 1) return 1;
    const App *a = &S.apps[i];
    if (a == item_app(S.shelf_cur) || a == item_app(S.focus)) return 1;
    for (int k = 0; k < S.nitems; k++)
        if (S.items[k] == i) return tile_on_screen(k);
    return 0;
}

float hold_progress(void)
{
    if (!S.ok_down || S.ok_long || S.recents.open) return 0;
    if (S.sheet.open) {
        if (!S.sheet.split || S.sheet.side || S.sheet.index < 0 || S.sheet.index >= S.sheet.n ||
            !settings_row_can_hold(&S.sheet.it[S.sheet.index]))
            return 0;
    } else if (S.folder_view.open) {
        if (S.folder_view.moving || S.folder_view.zone != 0) return 0;
    } else if (S.moving || S.zone != ZONE_GRID || (!item_app(S.focus) && !item_folder(S.focus))) {
        return 0;
    }
    Sint32 held = (Sint32)(SDL_GetTicks() - S.ok_down) - 250;
    return held > 0 ? fminf(held / (float)(LONG_PRESS_MS - 250), 1.0f) : 0;
}

void draw_app_tile_face(App *a, float x, float y, float w, float h, float rad, float sc, float k, Uint8 alpha, int backdrop, float on_blur)
{
    if (k > 0.01f && !backdrop) glass_shadow(x, y, w, h, rad, 28, 16, 0.5f * k);
    if (draw_face(a, x, y, w, h, rad, sc, alpha, k, backdrop, on_blur)) {
    } else if (a->icon_state == 1) {
        float bw = w * 0.46f, bh = h * 0.15f;
        draw_skeleton(x + (w - bw) / 2, y + (h - bh) / 2, bw, bh, bh / 2, alpha / 255.0f);
    } else {
        ensure_label(a);
        if (a->label) {
            float lk = fminf(1, (w - 32) / a->lw), lw = a->lw * lk, lh = a->lh * lk;
            r_image(a->label, x + (w - lw) / 2, y + (h - lh) / 2, lw, lh, 255, 255, 255, (Uint8)(230 * alpha / 255), 0);
        }
    }
    if (k > 0.01f && !backdrop && (S.icon_look == LOOK_DEFAULT || S.icon_look == LOOK_DARK))
        r_sheen(x, y, w, h, rad, S.light_x, S.light_y, k);
}

void draw_move_badges(float x, float y, float w, float h, int can_l, int can_r, int can_u, int can_d)
{
    static Tex *arr[4];
    static int aw[4], ah[4];
    if (!arr[0]) {
        arr[0] = text_render(S.f_bold, 22, "\xE2\x86\x90", 0, &aw[0], &ah[0]);
        arr[1] = text_render(S.f_bold, 22, "\xE2\x86\x92", 0, &aw[1], &ah[1]);
        arr[2] = text_render(S.f_bold, 22, "\xE2\x86\x91", 0, &aw[2], &ah[2]);
        arr[3] = text_render(S.f_bold, 22, "\xE2\x86\x93", 0, &aw[3], &ah[3]);
    }
    float pulse = S.reduce_motion ? 1.0f : 0.78f + 0.22f * sinf(SDL_GetTicks() / 160.0f);
    Uint8 ba = (Uint8)(235 * pulse);
    float d = 34.0f;
    int can[4] = { can_l, can_r, can_u, can_d };
    float px[4] = { x - d * 0.55f, x + w - d * 0.45f, x + (w - d) / 2, x + (w - d) / 2 };
    float py[4] = { y + (h - d) / 2, y + (h - d) / 2, y - d * 0.55f, y + h - d * 0.45f };
    for (int s = 0; s < 4; s++) {
        if (!can[s] || !arr[s]) continue;
        r_shadow(px[s], py[s], d, d, d / 2, 10, 4, 0.35f * pulse);
        r_shape(px[s], py[s], d, d, d / 2, 245, 245, 247, ba, 0, 1, 1);
        r_image(arr[s], px[s] + (d - aw[s]) / 2, py[s] + (d - ah[s]) / 2 - 1, (float)aw[s], (float)ah[s], 28, 28, 30, ba, 0);
    }
}

void draw_moving_hint(int backdrop)
{
    static Tex *hint;
    static int hw, hh;
    static unsigned seen;
    if (lang_stale(&seen)) tex_free(&hint);
    if (!hint) hint = text_render(S.f_medium, HINT_PX, T("Arrows move it  \xC2\xB7  OK puts it down"), 1300, &hw, &hh);
    float pw = hw + 56, px = (W - pw) / 2;
    panel(backdrop, px, SAFE_Y, pw, BAR, BAR / 2, 1, 0, 1);
    draw_text(hint, hw, hh, px + 28, SAFE_Y + (BAR - hh) / 2.0f, TEXT_STATIC);
}

static void draw_tile(int i, int backdrop)
{
    App *a = item_app(i);
    Folder *fld = item_folder(i);
    float bx = LEFT + (i % COLS) * (TILE_W + GAP_X);
    float by = GRID_TOP + (i / COLS) * ROW_H + S.scroll;
    if (!tile_on_screen(i)) return;
    int focused = i == S.focus && S.zone == ZONE_GRID;
    int rail_sel = i == S.focus && S.zone == ZONE_RAIL;
    float k = a ? a->s : fld ? fld->s : S.special_s;
    float sc = 1 + (FOCUS_SCALE - 1) * k;
    int launching = S.launching && i == S.launch_item;
    if (launching) { /* opening: breathes a little below its focus size for 2 s, then holds */
        float lt = (SDL_GetTicks() - S.launch_at) / 1000.0f;
        k = 1;
        sc = lt < 2 ? FOCUS_SCALE - 0.015f + 0.015f * cosf(lt * 2 * (float)M_PI * 1.25f) : FOCUS_SCALE;
    }
    float w = TILE_W * sc, h = TILE_H * sc, rad = TILE_R * sc;
    if (i < COLS) /* the focused dock tile grows into its padding: keep its corners concentric with the dock */
        rad = TILE_R + (h - TILE_H) / 2 + 6 * k;
    float x = bx - (w - TILE_W) / 2, y = by - (h - TILE_H) / 2 - 6 * k;
    if (S.moving && focused && !S.reduce_motion) x += sinf(SDL_GetTicks() / 40.0f) * 2.0f; /* gentle wobble while moving */
    if (k > 0.01f) {
        float dx, dy;
        sway(&dx, &dy);
        x += dx * k;
        y += dy * k;
    }
    if (k > 0.01f && !backdrop && !a) r_shadow(x, y, w, h, rad, 28, 16, 0.5f * k);
    if (rail_sel && !backdrop) r_shadow(x, y, w, h, rad, 24, 10, 0.45f);
    if (!a && !fld) {
        static Tex *ht;
        static int hw, hh;
        static unsigned seen; /* (made again in another language) */
        r_shape(x, y, w, h, rad, 70, 70, 82, 34, 0, 1, 1);
        if (lang_stale(&seen)) tex_free(&ht);
        if (!ht) ht = text_render(S.f_semi, 28, T("\xE2\x80\xA2 \xE2\x80\xA2 \xE2\x80\xA2   Hidden"), TILE_W - 32, &hw, &hh);
        draw_text(ht, hw, hh, x + (w - hw) / 2, y + (h - hh) / 2, 205);
    } else if (fld) {
        folder_draw_tile(i, -(S.items[i] + 2), x, y, w, h, rad, k, backdrop);
    } else {
        draw_app_tile_face(a, x, y, w, h, rad, sc, rail_sel ? fmaxf(k, 0.65f) : k, 255, backdrop, S.scrolled);
    }
    if (rail_sel && !backdrop) r_shape(x, y, w, h, rad, 255, 255, 255, 235, 3.0f, 1, 1); /* browsing this tile's Top Shelf */
    if (S.moving && focused) r_shape(x, y, w, h, rad, 255, 255, 255, 220, 2.5f, 1, 1); /* the tile you're moving */
    if (S.moving && focused && !backdrop) { /* directional arrows showing free movement */
        draw_move_badges(x, y, w, h, i > 0, i + 1 < S.nitems && S.items[i + 1] != -1,
                         i >= COLS, i + COLS < S.nitems && S.items[i + COLS] != -1);
    }
    if (S.zone == ZONE_TOP && i == top_down_tile() && !backdrop) /* where Down from the top bar lands */
        r_shape(x, y, w, h, rad, 255, 255, 255, 128, 2.0f, 1, 1);
    if (focused && !backdrop && !S.folder_view.open) {
        float p = hold_progress();
        if (p > 0) { /* holding OK: a bar fills until the options open */
            float hw = w * 0.5f, hx = x + (w - hw) / 2, hy = y + h + 10;
            r_shape(hx, hy, hw, 4, 2, 255, 255, 255, 60, 0, 1, 1);
            r_shape(hx, hy, hw * p, 4, 2, 255, 255, 255, 230, 0, 1, 1);
        }
    }
    if ((a || fld) && k > 0.01f && !backdrop && (fld || i >= COLS || launching)) { /* like tvOS, top row apps have no names; folders show name on focus */
        if (a) ensure_label(a);
        else folder_rebuild_label(fld);
        float ly = i < COLS ? DOCK_Y + S.scroll + DOCK_H + 6 : by + TILE_H + 26; /* "Opening…" under the dock */
        Tex *lt = launching && S.launch_tex ? S.launch_tex : a ? a->label : fld->label;
        int lw = lt == (a ? a->label : NULL) ? a->lw : lt == (fld ? fld->label : NULL) ? fld->lw : S.launch_w;
        int lh = lt == (a ? a->label : NULL) ? a->lh : lt == (fld ? fld->label : NULL) ? fld->lh : S.launch_h;
        if (lt) draw_text(lt, lw, lh, bx + (TILE_W - lw) / 2, ly, (Uint8)(TEXT_STATIC * fminf(k, 1)));
    }
}

/* Everything below the overlays. backdrop: the copy the glass refracts. */
static void draw_scene(int backdrop)
{
    float t = S.scrolled, dock_y = DOCK_Y + S.scroll, dock_a = 1 - t;
    Uint8 shelf_a = (Uint8)(S.reduce_transparency ? 255 * dock_a : 255);
    /* The backdrop (what glass refracts, and what's blurred below the dock) keeps the
     * picture at full strength and never holds its own blur: blurring last frame's blur
     * smeared it wider every frame. */
    if (backdrop || t < 0.999f) draw_shelf_art(backdrop ? 255 : shelf_a, backdrop);
    if (!backdrop && (t >= 0.999f || (S.reduce_transparency && t > 0.004f))) {
        /* below the dock the picture stays, blurred and dimmed, so the apps stand out */
        Uint8 ba = (Uint8)(t >= 0.999f ? 255 : 255 * t);
        Uint8 bd = (Uint8)(t >= 0.999f ? BLUR_DIM : BLUR_DIM * t);
        r_backdrop_image(1, ba, bd);
    }
    /* the shelf's content leaves faster than the grid arrives, drifting up behind it */
    r_translate(0, 0.35f * S.scroll);
    draw_shelf_content((Uint8)(255 * fmaxf(0, 1 - 2.5f * t)), backdrop);
    r_translate(0, 0);
    /* Scrolling down, the dock's glass grows on the same spring to the screen's edges,
     * gently frosts and dims, and melts into the fullscreen blurred backdrop with no seam. */
    if (t < 0.999f) {
        float gx = DOCK_X * (1 - t), gy = DOCK_Y * (1 - t), gw = W - 2 * gx;
        float gb = (DOCK_Y + DOCK_H) * (1 - t) + H * t, gh = gb - gy;
        float rad = (TILE_R + PAD) * (1 - t);
        float sa = 0.3f * fmaxf(0, 1 - 4 * t);
        if (!backdrop && sa > 0.004f) glass_shadow(gx, gy, gw, gh, rad, 40, 14, sa);
        if (!backdrop) {
            if (S.reduce_transparency) {
                float ga = 1 - smooth01(0.65f, 1.0f, t);
                if (ga > 0.004f) {
                    Glass g = { gx, gy, gw, gh, rad, 1, 1, -0.6f, -0.8f, 0, ga, 0, 0, 0, 0, 0, 0, smooth01(0.40f, 0.96f, t) };
                    glass(&g);
                }
            } else {
                float leg = smooth01(0, 0.55f, t);
                float flat = smooth01(0.40f, 0.96f, t);
                Glass g = { gx, gy, gw, gh, rad, leg, 1.0f - flat, -0.6f, -0.8f, 0, 1,
                            0, 0, 0, 0, 0, (BLUR_DIM / 255.0f) * t, flat };
                glass(&g);
            }
        } else if (t <= 0.004f) {
            panel(backdrop, gx, gy, gw, gh, rad, 0, 0, 1);
        }
    }
    if (!backdrop && S.chevron_a > 0.004f && dock_a > 0.004f) { /* tvOS's chevron, 30 px above the dock */
        float cs = 56, cx = (W - cs) / 2, cy = dock_y - 30 - cs / 2;
        Uint8 ca = (Uint8)(S.chevron_a * dock_a * 255);
        r_image(S.chevron, cx, cy + 2, cs, cs, 0, 0, 0, (Uint8)(ca * 0.35f), 0); /* a soft shadow, for bright pictures */
        r_image(S.chevron, cx, cy, cs, cs, 255, 255, 255, (Uint8)(ca * 0.7f), 0);
    }
    int dimmed = !backdrop && S.dim > 0.004f, top = S.zone == ZONE_TOP;
    if (!(dimmed && top)) draw_clock((Uint8)(255 * (1 - S.scrolled)), backdrop);
    if (apps_loading()) /* the apps are on their way: placeholders in the dock */
        for (int c = 0; c < COLS; c++) draw_skeleton(LEFT + c * (TILE_W + GAP_X), GRID_TOP + S.scroll, TILE_W, TILE_H, TILE_R, 1);
    for (int i = 0; i < S.nitems; i++)
        if (i != S.focus) draw_tile(i, backdrop);
    if (dimmed) r_fill(0, 0, 0, (Uint8)(S.dim * 115)); /* OLED: idle dims all but what has focus */
    if (S.launching && !backdrop) { /* the rest steps back while the app opens */
        float d = ((Sint32)(SDL_GetTicks() - S.launch_at) - 250) / 200.0f;
        if (d > 0) r_fill(0, 0, 0, (Uint8)(77 * fminf(d, 1)));
    }
    if (S.focus < S.nitems) draw_tile(S.focus, backdrop);
    if (dimmed && top) draw_clock((Uint8)(255 * (1 - S.scrolled)), backdrop);
    if (S.moving) draw_moving_hint(backdrop);
}

/* Text in a room it may not fit, like tvOS's: what doesn't fit fades out at the room's edge,
 * and from `since` (0: never) it waits 2 s, then slides left to show the rest, a gap, then
 * the start again. Sets S.cc.marquee while it moves. */
void draw_marquee(Tex *t, int tw, int th, float x, float y, float room, Uint8 c, Uint8 a, Uint32 since)
{
    if (!t || !a) return;
    if (tw <= room) {
        r_image(t, x, y, tw, th, c, c, c, a, 0);
        return;
    }
    const float gap = 40, speed = 36, rest = 2.0f, fade = 16; /* px, px/s, s, px */
    float period = tw + gap, off = 0;
    if (since && !S.reduce_motion) {
        float cyc = rest + period / speed, ts = fmodf((SDL_GetTicks() - since) / 1000.0f, cyc);
        off = ts > rest ? (ts - rest) * speed : 0;
        S.cc.marquee = 1;
    }
    /* the strip is the text, a gap and the text again; [s0, s1] of it is drawn at x + s0 - off */
    for (int k = 0; k < 2; k++) {
        float base = k * period, s0 = fmaxf(off, base), s1 = fminf(off + room, base + tw);
        if (s1 <= s0) continue;
        /* the middle at full strength, the edges in thin slices that fade (the left one only
         * while the text has moved) */
        float lo = off > 0.5f ? off + fade : off, hi = off + room - fade;
        for (float u = s0; u < s1;) {
            float e = u < lo ? fminf(fminf(u + 2, lo), s1) : u < hi ? fminf(hi, s1) : fminf(u + 2, s1);
            float m = (u + e) / 2, f = m < lo ? (m - off) / fade : m > hi ? (off + room - m) / fade : 1;
            r_image_part(t, x + u - off, y, e - u, th, (u - base) / tw, (e - base) / tw, c, c, c, (Uint8)(a * fmaxf(0, fminf(1, f))));
            u = e;
        }
    }
}

static void draw_toast(void)
{
    float t = S.toast_t < 0 ? 0 : S.toast_t > 1 ? 1 : S.toast_t;
    if (!S.toast_tex || t < 0.01f) return;
    float tw = S.toast_w + 72, th = S.toast_h + 40, tx = (W - tw) / 2, ty = H - SAFE_Y - th + (1 - S.toast_t) * 40;
    r_shadow(tx, ty, tw, th, th / 2, 30, 12, 0.4f * t);
    Glass g = { tx, ty, tw, th, th / 2, 1, t, -0.6f, -0.8f, 0, t, 0, 0, 0, 0 };
    glass(&g);
    draw_text(S.toast_tex, S.toast_w, S.toast_h, (W - S.toast_w) / 2, ty + 20, (Uint8)(245 * t));
}

/* RDR2-style bottom-right keycap prompts: authentic LG remote shapes with 1-word action labels */
void draw_key_prompts(float right_x, float y, const int *keys, const char **labels, int count, float alpha, float hp)
{
    if (count <= 0 || alpha < 0.05f) return;
    static Tex *ok_tex, *hok_tex, *back_tex, *dpad_tex, *down_tex, *clock_tex;
    static int ok_w, ok_h, hok_w, hok_h, icons_ready;
    static struct { char txt[64]; Tex *tex; int w, h; } lcache[24];
    static int nlcache;
    static unsigned seen;
    if (lang_stale(&seen)) {
        tex_free(&ok_tex); tex_free(&hok_tex);
        for (int i = 0; i < nlcache; i++) tex_free(&lcache[i].tex);
        nlcache = 0;
    }
    if (!ok_tex) {
        ok_tex = text_render(S.f_bold, 16, T("OK"), 80, &ok_w, &ok_h);
        hok_tex = text_render(S.f_bold, 13, T("OK"), 80, &hok_w, &hok_h);
    }
    if (!icons_ready) {
        back_tex = gfx_icon(ICON_REM_BACK, 48);
        dpad_tex = gfx_icon(ICON_REM_DPAD, 48);
        down_tex = gfx_icon(ICON_REM_DOWN, 48);
        clock_tex = gfx_icon(ICON_MINI_CLOCK, 48);
        icons_ready = 1;
    }
    const float h = 44;
    float rx = right_x;
    for (int i = count - 1; i >= 0; i--) {
        const char *lbl = labels[i] ? labels[i] : "";
        Tex *lt = NULL;
        int lw = 0, lh = 0;
        for (int c = 0; c < nlcache; c++) {
            if (!strcmp(lcache[c].txt, lbl)) { lt = lcache[c].tex; lw = lcache[c].w; lh = lcache[c].h; break; }
        }
        if (!lt) {
            lt = text_render(S.f_medium, 21, lbl, 220, &lw, &lh);
            if (nlcache < 24) {
                snprintf(lcache[nlcache].txt, sizeof lcache[0].txt, "%s", lbl);
                lcache[nlcache].tex = lt; lcache[nlcache].w = lw; lcache[nlcache].h = lh;
                nlcache++;
            }
        }
        int k = keys[i];
        int is_hold = k == KEY_HOLD_OK;
        Tex *kt = is_hold ? hok_tex : k == KEY_OK ? ok_tex : k == KEY_BACK ? back_tex : k == KEY_DPAD ? dpad_tex : down_tex;
        int kw = is_hold ? hok_w : k == KEY_OK ? ok_w : k == KEY_BACK ? 22 : k == KEY_DPAD ? 24 : 20;
        int kh = is_hold ? hok_h : k == KEY_OK ? ok_h : k == KEY_BACK ? 22 : k == KEY_DPAD ? 24 : 20;
        float kbw = is_hold ? 30.0f : fmaxf(34.0f, kw + 16), kbh = is_hold ? 30.0f : 26.0f;
        float slot_w = is_hold ? 40.0f : kbw;
        float pad_l = is_hold ? 7.0f : 8.0f;
        float item_w = pad_l + slot_w + 10 + lw + 16;
        float ix = rx - item_w;
        r_shape(ix, y, item_w, h, h / 2, 16, 18, 26, (Uint8)(165 * alpha), 0, 1, 1);
        r_shape(ix, y, item_w, h, h / 2, 255, 255, 255, (Uint8)(38 * alpha), 1.0f, 1, 1);
        float sx = ix + pad_l, cy = y + h / 2.0f;
        float kx = sx + (slot_w - kbw) / 2.0f, ky = cy - kbh / 2.0f;
        if (is_hold) {
            float acx = sx + slot_w * 0.5f;
            Uint8 tr = hp > 0.02f ? (Uint8)(255 - 239 * hp) : 255;
            Uint8 tg = hp > 0.02f ? (Uint8)(255 - 23 * hp) : 255;
            Uint8 tb = hp > 0.02f ? (Uint8)(255 - 11 * hp) : 255;
            r_arc(acx, cy, 19.5f, 2.6f, 12.0f, 252.0f, 255, 255, 255, (Uint8)(90 * alpha));
            if (hp > 0.005f) r_arc(acx, cy, 19.5f, 2.8f, 12.0f, 252.0f * hp, 16, 232, 244, (Uint8)(245 * alpha));
            r_shape(kx, ky, kbw, kbh, kbw / 2.0f, 240, 242, 246, (Uint8)(235 * alpha), 0, 1, 1);
            if (kt) r_image(kt, kx + (kbw - kw) / 2.0f, ky + (kbh - kh) / 2.0f, (float)kw, (float)kh, 22, 24, 30, (Uint8)(250 * alpha), 0);
            float mcx = sx + slot_w - 13.0f, mcy = cy - 17.0f;
            r_shape(mcx - 1, mcy - 1, 18, 18, 9, 16, 18, 26, (Uint8)(245 * alpha), 0, 1, 1);
            if (clock_tex) r_image(clock_tex, mcx, mcy, 16, 16, tr, tg, tb, (Uint8)(245 * alpha), 0);
        } else {
            r_shape(kx, ky, kbw, kbh, 9, 240, 242, 246, (Uint8)(230 * alpha), 0, 1, 1);
            if (kt) r_image(kt, kx + (kbw - kw) / 2.0f, ky + (kbh - kh) / 2.0f, (float)kw, (float)kh, 22, 24, 30, (Uint8)(250 * alpha), 0);
        }
        if (lt) r_image(lt, sx + slot_w + 10, y + (h - lh) / 2.0f, (float)lw, (float)lh, 240, 242, 246, (Uint8)(220 * alpha), 0);
        rx = ix - 12;
    }
}

static void draw_prompts(void)
{
    if (S.sheet.open || S.recents.open || S.cc.t > 0.05f || S.saver_a > 0.05f || S.idle_stage >= 2 || S.launching) return;
    if (S.folder_view.open && S.folder_view.launching) return;
    int keys[3], count = 0;
    const char *labs[3];
    if (S.folder_view.open) {
        if (S.folder_view.moving) {
            keys[0] = KEY_DPAD; labs[0] = T("Move");
            keys[1] = KEY_OK;   labs[1] = T("Done");
            count = 2;
        } else if (S.folder_view.zone == 0 && S.folder_view.fi >= 0 && S.folder_view.fi < S.nfolders && S.folders[S.folder_view.fi].n > 0) {
            keys[0] = KEY_HOLD_OK; labs[0] = T("Options");
            keys[1] = KEY_OK;      labs[1] = T("OK");
            count = 2;
        } else {
            keys[0] = KEY_OK; labs[0] = T("Select");
            count = 1;
        }
    } else if (S.moving) {
        keys[0] = KEY_DPAD; labs[0] = T("Move");
        keys[1] = KEY_OK;   labs[1] = T("Done");
        count = 2;
    } else if (S.zone == ZONE_TOP || S.zone == ZONE_RAIL) {
        keys[0] = KEY_DOWN; labs[0] = T("Apps");
        keys[1] = KEY_OK;   labs[1] = S.zone == ZONE_TOP ? T("Select") : T("OK");
        count = 2;
    } else if (S.focus == 0 && (item_app(0) || item_folder(0))) {
        keys[0] = KEY_BACK;    labs[0] = T("Recents");
        keys[1] = KEY_HOLD_OK; labs[1] = T("Options");
        keys[2] = KEY_OK;      labs[2] = T("OK");
        count = 3;
    } else if (item_app(S.focus) || item_folder(S.focus)) {
        keys[0] = KEY_HOLD_OK; labs[0] = T("Options");
        keys[1] = KEY_OK;      labs[1] = T("OK");
        count = 2;
    }
    if (!count) return;
    float alpha = 1.0f - fminf(fmaxf(S.toast_t, 0), 1);
    draw_key_prompts(RIGHT, H - 54, keys, labs, count, alpha, hold_progress());
}

extern int homeplus_screenshot(const char *path);

/* What a backdrop holds: 0 the Top Shelf picture alone, what the dock and top bar refract (the icons
 * sit on the glass), and the blurred background below the dock; 1 the whole scene, what overlays refract */
static void backdrop_content(int which)
{
    if (which == 0) {
        draw_shelf_art(255, 1);
        return;
    }
    draw_scene(1);
    if (cc_dim() > 0.002f) r_fill(0, 0, 0, (Uint8)(255 * cc_dim())); /* (what the glass refracts steps back too) */
}

/* A backdrop is drawn (and blurred) only when what it holds would change: noted first, drawn if the
 * fingerprint differs. A sheet, Recents or the Control Center moving over a still scene, or the grid
 * under a picture that stays, no longer redraws and blurs both backdrops every frame. */
static void draw_backdrop(int which)
{
    r_backdrop_note();
    backdrop_content(which);
    if (r_backdrop_unchanged(which)) return;
    r_backdrop_begin(which);
    backdrop_content(which);
    r_backdrop_end();
}

/* Back from another app, the home screen comes into focus, as tvOS's does: its blurred, dimmed copy over it
 * clears. A gentle ease out (quadratic): a cubic one cleared most of it in its first fifth, and felt like a cut.
 * 1: in focus. */
static float back_in(void)
{
    if (!S.back_at) return 1;
    float t = (SDL_GetTicks() - S.back_at) / (float)BACK_MS;
    if (t >= 1) {
        S.back_at = 0;
        return 1;
    }
    return 1 - (1 - t) * (1 - t);
}

int render(float dt, const char *shot)
{
    perf_begin(dt);
    int anim = update(dt);
    perf_updated();
    float in = back_in();
    int opaque_saver = S.saver_a >= 0.996f && !shot;
    if (!opaque_saver) {
        draw_backdrop(0);
        perf_probe(PROBE_ART);
        if (S.sheet.open || S.folder_view.open || S.ghost.on || S.toast_t > 0.01f || S.recents.t > 0.004f || S.cc.t > 0.004f || in < 1) {
            /* overlays refract the whole scene (and it's what comes into focus) */
            draw_backdrop(1);
            perf_probe(PROBE_BACKDROP);
        }
    }

    r_frame_begin(8, 8, 11);
    perf_probe(PROBE_SCREEN);
    if (!opaque_saver) {
        r_use_backdrop(0);
        if (S.recents.t < 1) draw_scene(0); /* (open, Recents covers it) */
        perf_probe(PROBE_SCENE);
        r_use_backdrop(1);
        draw_switcher();
        draw_control_center();
        folder_view_draw();
        draw_ghost();
        draw_sheet();
        draw_prompts();
        draw_toast();
        if (in < 1) r_backdrop_image(1, (Uint8)(255 * (1 - in)), (Uint8)(BLUR_DIM * (1 - in)));
        if (S.black > 0.004f) r_fill(0, 0, 0, (Uint8)(S.black * 255)); /* OLED: idle fades to black */
    }
    draw_screensaver();
    perf_probe(PROBE_OVERLAYS);
    if (shot) homeplus_screenshot(shot);
    perf_drawn();
    r_present();
    perf_end();
    return anim;
}
