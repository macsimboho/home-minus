/* Home+ native: the Control Center's lists (Picture Mode, Inputs) and its gallery (Add a Control). */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "home.h"
#include "stb_image.h"

static const struct { const char *key, *label, *file; int color; } INPUT_ICON_DEFS[] = {
    { "default",  TN("Default (HDMI / TV)"), NULL,                0 },
    { "xbox",     TN("Xbox"),               "in-xbox.png",       0 },
    { "ps-white", TN("PlayStation (White)"),"in-ps-white.png",   0 },
    { "ps-color", TN("PlayStation (Color)"),"in-ps-color.png",   1 },
    { "ps3",      TN("PlayStation 3"),      "in-ps3.png",        0 },
    { "ps4",      TN("PlayStation 4"),      "in-ps4.png",        0 },
    { "ps5",      TN("PlayStation 5"),      "in-ps5.png",        0 },
    { "switch",   TN("Nintendo Switch"),    "in-switch.png",     0 },
    { "wii",      TN("Wii"),                "in-wii.png",        0 },
    { "wiiu",     TN("Wii U"),              "in-wiiu.png",       0 },
    { "consoles", TN("Multi-Console"),      "in-consoles.png",   0 },
};
#define N_INPUT_ICONS ((int)(sizeof INPUT_ICON_DEFS / sizeof INPUT_ICON_DEFS[0]))

Tex *input_icon_tex(const char *icon, int *is_color)
{
    static Tex *cache[16];
    static int tried[16];
    if (is_color) *is_color = 0;
    if (!icon || !*icon) return NULL;
    int idx = -1;
    for (int i = 0; i < N_INPUT_ICONS; i++) {
        if (!strcmp(INPUT_ICON_DEFS[i].key, icon)) { idx = i; break; }
    }
    if (idx <= 0 || !INPUT_ICON_DEFS[idx].file) return NULL;
    if (is_color) *is_color = INPUT_ICON_DEFS[idx].color;
    if (tried[idx]) return cache[idx];
    tried[idx] = 1;
    char *base = SDL_GetBasePath();
    const char *b = base ? base : "./";
    static const char *const FMTS[] = { "%sqml/glyphs/%s", "%s../../qml/glyphs/%s" };
    for (int f = 0; f < 2 && !cache[idx]; f++) {
        char path[1024];
        snprintf(path, sizeof path, FMTS[f], b, INPUT_ICON_DEFS[idx].file);
        int w = 0, h = 0, n = 0;
        unsigned char *px = stbi_load(path, &w, &h, &n, 4);
        if (px) {
            cache[idx] = r_tex(px, w, h);
            stbi_image_free(px);
        }
    }
    if (base) SDL_free(base);
    return cache[idx];
}

const char *input_icon_for(const char *app_id)
{
    if (!app_id) return "default";
    for (int i = 0; i < S.ninput_icons; i++)
        if (!strcmp(S.input_icons[i].id, app_id) && S.input_icons[i].icon[0]) return S.input_icons[i].icon;
    for (int i = 0; i < S.cc.ninputs; i++)
        if (!strcmp(S.cc.inputs[i].app, app_id) && S.cc.inputs[i].icon[0]) return S.cc.inputs[i].icon;
    return "default";
}

const char *input_icon_label(const char *icon)
{
    if (icon) {
        for (int i = 0; i < N_INPUT_ICONS; i++)
            if (!strcmp(INPUT_ICON_DEFS[i].key, icon)) return T(INPUT_ICON_DEFS[i].label);
    }
    return T(INPUT_ICON_DEFS[0].label);
}

void input_icons_sheet(void)
{
    if (!S.cc.ninputs) net_get_json("/api/control", TAG_CONTROL, 1, 0);
    sheet_open(T("Input Icons"));
    S.sheet.wide = 1;
    S.sheet.page = PAGE_INPUT_ICONS;
    S.sheet.parent = PAGE_CC;
    S.sheet.parent_index = 0;
    sheet_body(T("Assign console or TV icons to each input."));
    for (int i = 0; i < S.cc.ninputs && S.sheet.n < MAX_SHEET - 1; i++) {
        const char *ik = input_icon_for(S.cc.inputs[i].app);
        settings_row(S.cc.inputs[i].name, input_icon_label(ik), ACT_INPUT_ICON_PICK, i, 1, 0);
        copy_id(S.sheet.it[S.sheet.n - 1].id, S.cc.inputs[i].app);
    }
    if (!S.cc.ninputs) sheet_body(T("No external inputs detected yet."));
    sheet_add(T("Done"), ACT_UP, 0, 0);
}

void input_icon_picker(const char *app_id)
{
    if (!app_id || !*app_id) return;
    int from_opts = S.sheet.open && S.sheet.page == PAGE_INPUT_OPTS;
    copy_id(S.edit_input_id, app_id);
    const char *title = app_id;
    for (int i = 0; i < S.cc.ninputs; i++)
        if (!strcmp(S.cc.inputs[i].app, app_id)) { title = S.cc.inputs[i].name; break; }
    const char *cur = input_icon_for(app_id);
    sheet_open(title);
    S.sheet.wide = 1;
    S.sheet.page = PAGE_CHOICE;
    S.sheet.parent = from_opts ? PAGE_INPUT_OPTS : PAGE_INPUT_ICONS;
    S.sheet.parent_index = from_opts ? 0 : S.at_index;
    for (int i = 0; i < N_INPUT_ICONS && S.sheet.n < MAX_SHEET - 1; i++) {
        sheet_add_choice(T(INPUT_ICON_DEFS[i].label), ACT_INPUT_ICON_SET, i, INPUT_ICON_DEFS[i].key, !strcmp(cur, INPUT_ICON_DEFS[i].key));
    }
    sheet_add(T("Cancel"), ACT_UP, 0, 0);
}

static const char *input_label_for(const char *app_id)
{
    for (int i = 0; i < S.ninput_labels; i++)
        if (!strcmp(S.input_labels[i].id, app_id) && S.input_labels[i].name[0]) return S.input_labels[i].name;
    return NULL;
}

void input_opts_sheet(int idx)
{
    if (idx < 0 || idx >= S.cc.ninputs) return;
    const char *app = S.cc.inputs[idx].app;
    copy_id(S.edit_input_id, app);
    sheet_open(S.cc.inputs[idx].name);
    S.sheet.page = PAGE_INPUT_OPTS;
    sheet_add_app(T("Rename"), ACT_INPUT_RENAME, app, 0);
    sheet_add_app(T("Choose Icon"), ACT_INPUT_ICON_PICK, app, 0);
    if (input_label_for(app)) sheet_add_app(T("Reset Name"), ACT_INPUT_RENAME_RESET, app, 0);
    sheet_add(T("Cancel"), ACT_CANCEL, 0, 0);
}

void input_label_set(const char *app_id, const char *name)
{
    if (!app_id || !*app_id) return;
    char clean[ID_LEN] = "";
    if (name && *name) {
        while (*name == ' ') name++;
        text_fmt(clean, sizeof clean, "%s", name);
        size_t len = strlen(clean);
        while (len > 0 && clean[len - 1] == ' ') clean[--len] = 0;
    }
    int at = -1;
    for (int i = 0; i < S.ninput_labels; i++)
        if (!strcmp(S.input_labels[i].id, app_id)) { at = i; break; }
    if (!clean[0]) {
        if (at >= 0) {
            for (int j = at; j + 1 < S.ninput_labels; j++) S.input_labels[j] = S.input_labels[j + 1];
            S.ninput_labels--;
        }
    } else if (at >= 0) {
        text_fmt(S.input_labels[at].name, sizeof S.input_labels[0].name, "%s", clean);
    } else if (S.ninput_labels < 12) {
        copy_id(S.input_labels[S.ninput_labels].id, app_id);
        text_fmt(S.input_labels[S.ninput_labels].name, sizeof S.input_labels[0].name, "%s", clean);
        S.ninput_labels++;
    }
    for (int i = 0; i < S.cc.ninputs; i++) {
        if (!strcmp(S.cc.inputs[i].app, app_id) && clean[0]) {
            text_fmt(S.cc.inputs[i].name, sizeof S.cc.inputs[0].name, "%s", clean);
        }
    }
    cJSON *o = cJSON_CreateObject(), *m = cJSON_AddObjectToObject(o, "inputLabels");
    for (int i = 0; i < S.ninput_labels; i++) cJSON_AddStringToObject(m, S.input_labels[i].id, S.input_labels[i].name);
    char *body = cJSON_PrintUnformatted(o);
    net_post("/api/prefs", body, 0);
    free(body);
    cJSON_Delete(o);
    if (S.cc.open && S.cc.list == 2) cc_list_texts();
    net_get_json("/api/control", TAG_CONTROL, 1, 0);
}

void input_icon_set(const char *app_id, const char *icon)
{
    if (!app_id || !*app_id) return;
    int from_opts = S.sheet.open && S.sheet.parent == PAGE_INPUT_OPTS;
    const char *val = (icon && *icon) ? icon : "default";
    int at = -1;
    for (int i = 0; i < S.ninput_icons; i++)
        if (!strcmp(S.input_icons[i].id, app_id)) { at = i; break; }
    if (!strcmp(val, "default")) {
        if (at >= 0) {
            for (int j = at; j + 1 < S.ninput_icons; j++) S.input_icons[j] = S.input_icons[j + 1];
            S.ninput_icons--;
        }
    } else if (at >= 0) {
        snprintf(S.input_icons[at].icon, sizeof S.input_icons[0].icon, "%s", val);
    } else if (S.ninput_icons < 12) {
        copy_id(S.input_icons[S.ninput_icons].id, app_id);
        snprintf(S.input_icons[S.ninput_icons].icon, sizeof S.input_icons[0].icon, "%s", val);
        S.ninput_icons++;
    }
    for (int i = 0; i < S.cc.ninputs; i++)
        if (!strcmp(S.cc.inputs[i].app, app_id)) snprintf(S.cc.inputs[i].icon, sizeof S.cc.inputs[0].icon, "%s", val);
    cJSON *o = cJSON_CreateObject(), *m = cJSON_AddObjectToObject(o, "inputIcons");
    for (int i = 0; i < S.ninput_icons; i++) cJSON_AddStringToObject(m, S.input_icons[i].id, S.input_icons[i].icon);
    char *body = cJSON_PrintUnformatted(o);
    net_post("/api/prefs", body, 0);
    free(body);
    cJSON_Delete(o);
    if (S.cc.open && S.cc.list == 2) cc_list_texts();
    net_get_json("/api/control", TAG_CONTROL, 1, 0);
    if (from_opts) sheet_dismiss();
    else input_icons_sheet();
}

/* A list control's list (Picture's modes, the inputs) opens in the Control Center's place, like
 * tvOS's: a picture mode applies there and then (and the tick moves); Back goes back. */
#define CC_LIST_ROWS 8

void cc_list_texts(void)
{
    int inputs = S.cc.list == 2;
    int lw = inputs ? IN_LIST_W : 4 * CC_U + 3 * CC_G;
    int title_px = inputs ? 28 : 24;
    int row_px = inputs ? IN_LIST_PX : CC_LIST_PX;
    int det_px = inputs ? IN_DETAIL_PX : CC_DETAIL_PX;
    tex_free(&S.cc.list_title);
    S.cc.list_title = text_render(S.f_semi, title_px, S.cc.list == 1 ? T("Picture Mode") : T("Inputs"), lw - 76, &S.cc.ltw,
                                   &S.cc.lth); /* (in the grid's place, as far from its ends as a row's words) */
    S.cc.list_n = S.cc.list == 1 ? S.cc.nmodes : S.cc.ninputs;
    if (S.cc.list_n > 24) S.cc.list_n = 24;
    for (int i = 0; i < 24; i++) {
        tex_free(&S.cc.list_row[i]);
        tex_free(&S.cc.list_val[i]);
        if (i >= S.cc.list_n) continue;
        const char *name = S.cc.list == 1 ? S.cc.modes[i].name : S.cc.inputs[i].name;
        int tick = S.cc.list == 1 ? i == S.cc.mode : S.cc.inputs[i].active;
        const char *val = tick ? "\xE2\x9C\x93" : S.cc.list == 1 || S.cc.inputs[i].plugged ? "" : T("Nothing Connected");
        int room = lw - 28 - 2 * 24 - (inputs ? 44 : 0) - (inputs ? 22 : 0);
        if (val[0]) {
            S.cc.list_val[i] = text_render(S.f_medium, tick ? row_px : det_px, val, 240, &S.cc.lvw[i], &S.cc.lvh[i]);
            room -= S.cc.lvw[i] + 16;
        }
        int max_row = inputs ? lw - 120 : 300;
        S.cc.list_row[i] = text_render(S.f_medium, row_px, name, room < max_row ? room : max_row, &S.cc.lrw[i], &S.cc.lrh[i]);
    }
}

/* The gallery's layout: each group's name, then its controls four to a row, buttons with their names
 * under them (as iOS 18's Add a Control shows them). Wider than the grid (its right edge the grid's),
 * so names read from the couch */
#define GAL_W 680
#define GAL_PAD 24
#define GAL_HEAD 66
#define GAL_GROUP 52    /* a group's name, near the top: room between it and its controls */
#define GAL_GROUP_TOP 6
#define GAL_BTN 72
#define GAL_ROW 144
#define GAL_NAME_PX 20
#define GAL_NAME_GAP 16 /* between neighbours' names: a longer one takes two lines */
static void cc_gallery_build(void)
{
    for (int i = 0; i < MAX_CAT; i++) tex_free(&S.cc.gal_label[i][0]), tex_free(&S.cc.gal_label[i][1]);
    for (int i = 0; i < 6; i++) tex_free(&S.cc.gal_head[i]);
    tex_free(&S.cc.list_title);
    S.cc.list_title = text_render(S.f_semi, 24, T("Add a Control"), GAL_W - 2 * GAL_PAD, &S.cc.ltw, &S.cc.lth);
    float cw = (GAL_W - 2 * GAL_PAD) / 4.0f, y = GAL_HEAD;
    const char *group = "";
    int col = 0;
    S.cc.gal_n = S.cc.gal_nhead = 0;
    for (int i = 0; i < S.cc.ncat; i++) { /* the catalogue is in its groups' order */
        const __typeof__(S.cc.cat[0]) *e = &S.cc.cat[i];
        if (!e->available || cc_find(e->id) >= 0) continue;
        if (strcmp(e->group, group) && S.cc.gal_nhead < 6) { /* a new group: its name, under the last one's controls */
            if (S.cc.gal_n) y += GAL_ROW;
            group = e->group;
            S.cc.gal_head[S.cc.gal_nhead] = text_render(S.f_semi, 22, group, GAL_W - 2 * GAL_PAD - 8, &S.cc.gal_hw[S.cc.gal_nhead],
                                                        &S.cc.gal_hh[S.cc.gal_nhead]);
            S.cc.gal_hy[S.cc.gal_nhead++] = y;
            y += GAL_GROUP;
            col = 0;
        } else if (col == 4) {
            y += GAL_ROW;
            col = 0;
        }
        int k = S.cc.gal_n++;
        S.cc.gal_cat[k] = i;
        S.cc.gal_x[k] = GAL_PAD + col * cw + (cw - GAL_BTN) / 2;
        S.cc.gal_y[k] = y;
        int room = (int)cw - GAL_NAME_GAP, w0, h0, split = -1, best = 1 << 30;
        Tex *t = text_render(S.f_medium, GAL_NAME_PX, e->title, 0, &w0, &h0);
        tex_free(&t);
        for (const char *sp = e->title; w0 > room && (sp = strchr(sp, ' ')); sp++) { /* two lines: the split whose longer line is shortest */
            char first[sizeof e->title];
            int w1, w2, h;
            text_fmt(first, sizeof first, "%.*s", (int)(sp - e->title), e->title);
            t = text_render(S.f_medium, GAL_NAME_PX, first, 0, &w1, &h), tex_free(&t);
            t = text_render(S.f_medium, GAL_NAME_PX, sp + 1, 0, &w2, &h), tex_free(&t);
            if ((w1 > w2 ? w1 : w2) < best) best = w1 > w2 ? w1 : w2, split = (int)(sp - e->title);
        }
        if (split >= 0) { /* "Dynamic" / "Tone Mapping" */
            char first[sizeof e->title];
            text_fmt(first, sizeof first, "%.*s", split, e->title);
            S.cc.gal_label[k][0] = text_render(S.f_medium, GAL_NAME_PX, first, room, &S.cc.gal_lw[k][0], &S.cc.gal_lh[k][0]);
            S.cc.gal_label[k][1] = text_render(S.f_medium, GAL_NAME_PX, e->title + split + 1, room, &S.cc.gal_lw[k][1], &S.cc.gal_lh[k][1]);
        } else {
            S.cc.gal_label[k][0] = text_render(S.f_medium, GAL_NAME_PX, e->title, room, &S.cc.gal_lw[k][0], &S.cc.gal_lh[k][0]);
        }
        col++;
    }
    S.cc.gal_h = (S.cc.gal_n ? y + GAL_ROW : GAL_HEAD + 60) + 4;
}

/* the gallery's control in direction (dx, dy) from the focused one: the nearest that way */
static void cc_gallery_move(int dx, int dy)
{
    int cur = S.cc.list_index, best = -1;
    float bd = 1e9f;
    for (int k = 0; k < S.cc.gal_n; k++) {
        float ax = S.cc.gal_x[k] - S.cc.gal_x[cur], ay = S.cc.gal_y[k] - S.cc.gal_y[cur];
        if (k == cur || (dx && ax * dx <= 1) || (dy && ay * dy <= 1)) continue;
        float d = dx ? fabsf(ax) + 2.5f * fabsf(ay) : fabsf(ay) + 2.5f * fabsf(ax);
        if (d < bd) bd = d, best = k;
    }
    if (best >= 0) S.cc.list_index = best;
}

void cc_list_open(int which)
{
    S.cc.list = S.cc.list_kind = which;
    S.cc.list_index = S.cc.list_first = 0;
    if (which == 3) {
        cc_gallery_build();
        return;
    }
    cc_list_texts();
    S.cc.list_index = 0;
    if (which == 1 && S.cc.mode >= 0) S.cc.list_index = S.cc.mode;
    else if (which == 2) {
        for (int i = 0; i < S.cc.ninputs; i++)
            if (S.cc.inputs[i].active) { S.cc.list_index = i; break; }
    }
    S.cc.list_first = S.cc.list_index >= CC_LIST_ROWS ? S.cc.list_index - CC_LIST_ROWS + 1 : 0;
}

void cc_list_key(SDL_Keycode k)
{
    if (S.cc.list == 3) { /* the gallery's buttons, in their grid */
        if (k == SDLK_LEFT) cc_gallery_move(-1, 0);
        else if (k == SDLK_RIGHT) cc_gallery_move(1, 0);
        else if (k == SDLK_UP) cc_gallery_move(0, -1);
        else if (k == SDLK_DOWN) cc_gallery_move(0, 1);
        else if (is_back(k)) S.cc.list = 0;
        return;
    }
    if (k == SDLK_UP && S.cc.list_index > 0) S.cc.list_index--;
    else if (k == SDLK_DOWN && S.cc.list_index < S.cc.list_n - 1) S.cc.list_index++;
    else if (is_back(k) && S.cc.list_only) cc_close();
    else if (is_back(k)) S.cc.list = 0;
    if (S.cc.list_index < S.cc.list_first) S.cc.list_first = S.cc.list_index;
    if (S.cc.list_index >= S.cc.list_first + CC_LIST_ROWS) S.cc.list_first = S.cc.list_index - CC_LIST_ROWS + 1;
}

void cc_list_ok(void)
{
    int i = S.cc.list_index;
    if (S.cc.list == 3) { /* add it: the gallery closes, and it has the focus */
        if (i < S.cc.gal_n) {
            S.cc.list = 0;
            cc_add(S.cc.gal_cat[i]);
        }
        return;
    }
    if (i < 0 || i >= S.cc.list_n) return;
    if (S.cc.list == 1) {
        char body[96];
        snprintf(body, sizeof body, "{\"action\":\"pictureMode\",\"value\":\"%s\"}", S.cc.modes[i].id);
        cc_post(body);
    } else {
        cc_close();
        launch(S.cc.inputs[i].app, NULL);
    }
}

/* A list control's list, in the Control Center's place: its name, then the choices (the one on
 * ticked; inputs with nothing behind them say so). in: how far in the panel is (cc_slide) */
void draw_cc_list(float a, float in)
{
    int inputs = S.cc.list_kind == 2;
    float w = inputs ? (float)IN_LIST_W : (float)(4 * CC_U + 3 * CC_G);
    float x = (inputs ? RIGHT - w : cc_grid_x()), y = cc_grid_y();
    x += cc_slide(in, x);
    int rows = S.cc.list_n < CC_LIST_ROWS ? S.cc.list_n : CC_LIST_ROWS;
    const float rh = inputs ? (float)IN_LIST_ROW_H : (float)CC_LIST_ROW_H;
    const float gap = inputs ? (float)IN_LIST_GAP : (float)CC_LIST_GAP;
    const float head = inputs ? (float)IN_LIST_HEAD : (float)CC_LIST_HEAD;
    float h = head + (rows ? rows * (rh + gap) - gap : 40) + (inputs ? 18 : 14);
    if (!S.reduce_motion) y -= 12 * (1 - a); /* it settles in */
    r_shadow(x, y, w, h, 34, 30, 12, 0.35f * a);
    cc_panel(x, y, w, h, 34, 0, a);
    Uint8 al = (Uint8)(255 * a);
    draw_text(S.cc.list_title, S.cc.ltw, S.cc.lth, x + (w - S.cc.ltw) / 2, y + (head - S.cc.lth) / 2 + 3, al);
    for (int r = 0; r < rows; r++) {
        int i = S.cc.list_first + r;
        if (i >= S.cc.list_n) break;
        float ry = y + head + r * (rh + gap), rx = x + 14, rw = w - 28;
        int f = i == S.cc.list_index;
        if (f) r_shape(rx, ry, rw, rh, rh / 2, 245, 245, 247, al, 0, 1, 1);
        else if (inputs) r_shape(rx, ry, rw, rh, rh / 2, 255, 255, 255, (Uint8)(14 * a), 0, 1, 1);
        if (inputs && f && S.ok_down && !S.ok_long) {
            float hp = (float)(SDL_GetTicks() - S.ok_down) / (float)(LONG_PRESS_MS - 250);
            if (hp > 1.0f) hp = 1.0f;
            if (hp > 0.02f) r_shape(rx + 28.0f, ry + rh - 5.0f, (rw - 56.0f) * hp, 3.0f, 1.5f, 10, 132, 255, al, 0, 1, 1);
        }
        Uint8 c = f ? 28 : 255, ra = (Uint8)(f ? al : TEXT_STATIC * al / 255);
        float text_x = rx + 24;
        if (inputs) {
            const char *ikey = S.cc.inputs[i].icon[0] ? S.cc.inputs[i].icon : input_icon_for(S.cc.inputs[i].app);
            int is_color = 0;
            Tex *gx = input_icon_tex(ikey, &is_color);
            if (!gx) {
                int ic = !strcmp(S.cc.inputs[i].app, "com.webos.app.livetv") ? ICON_TV : ICON_INPUT;
                gx = cc_glyph(ic, 0);
            }
            float is = 28.0f;
            if (gx) {
                if (is_color) r_image(gx, rx + 22, ry + (rh - is) / 2.0f, is, is, 255, 255, 255, al, 0);
                else r_image(gx, rx + 22, ry + (rh - is) / 2.0f, is, is, c, c, c,
                             (Uint8)((f || S.cc.inputs[i].plugged ? ra : TEXT_SECONDARY * al / 255)), 0);
            }
            text_x = rx + 62;
        }
        r_image(S.cc.list_row[i], text_x, ry + (rh - S.cc.lrh[i]) / 2, S.cc.lrw[i], S.cc.lrh[i], c, c, c, ra, 0);
        float right_x = rx + rw - 24;
        if (inputs) {
            int plug = S.cc.inputs[i].plugged;
            r_shape(right_x - 10, ry + (rh - 10) / 2.0f, 10, 10, 5,
                    plug ? 52 : (f ? 140 : 255), plug ? 199 : (f ? 140 : 255), plug ? 89 : (f ? 145 : 255),
                    (Uint8)((plug ? 255 : (f ? 110 : 50)) * a), 0, 1, 1);
            right_x -= 22;
        }
        if (S.cc.list_val[i]) /* the tick as its name; a detail dimmer */
            r_image(S.cc.list_val[i], right_x - S.cc.lvw[i], ry + (rh - S.cc.lvh[i]) / 2, S.cc.lvw[i], S.cc.lvh[i], c, c, c,
                    (!inputs || S.cc.inputs[i].active) ? ra : (Uint8)(TEXT_SECONDARY * al / 255), 0);
    }
}

/* The gallery, in the Control Center's place: its name, each group's name, and the controls on offer
 * as round buttons with their names under them; the focused one white, like the controls themselves */
void draw_cc_gallery(float a, float in)
{
    float x = RIGHT - GAL_W, y = cc_grid_y(), w = GAL_W, h = S.cc.gal_h;
    x += cc_slide(in, x);
    if (!S.reduce_motion) y -= 12 * (1 - a); /* it settles in */
    r_shadow(x, y, w, h, 34, 30, 12, 0.35f * a);
    cc_panel(x, y, w, h, 34, 0, a);
    Uint8 al = (Uint8)(255 * a);
    draw_text(S.cc.list_title, S.cc.ltw, S.cc.lth, x + (w - S.cc.ltw) / 2, y + (GAL_HEAD - S.cc.lth) / 2 + 3, al);
    for (int g = 0; g < S.cc.gal_nhead; g++) /* the group's name, small, on the left like iOS's */
        draw_text(S.cc.gal_head[g], S.cc.gal_hw[g], S.cc.gal_hh[g], x + GAL_PAD + 8, y + S.cc.gal_hy[g] + GAL_GROUP_TOP,
                  (Uint8)(TEXT_TERTIARY * al / 255));
    if (!S.cc.gal_n) { /* nothing left to add */
        static Tex *none;
        static int nw, nh;
        static unsigned seen; /* (made again in another language) */
        if (lang_stale(&seen)) tex_free(&none);
        if (!none) none = text_render(S.f_medium, 20, T("Every control this TV has is placed."), GAL_W - 2 * GAL_PAD, &nw, &nh);
        draw_text(none, nw, nh, x + (w - nw) / 2, y + GAL_HEAD + 14, (Uint8)(TEXT_SECONDARY * al / 255));
    }
    for (int k = 0; k < S.cc.gal_n; k++) {
        const __typeof__(S.cc.cat[0]) *e = &S.cc.cat[S.cc.gal_cat[k]];
        int f = k == S.cc.list_index;
        float bx = x + S.cc.gal_x[k], by = y + S.cc.gal_y[k], d = GAL_BTN * (f ? 1.08f : 1), ox = bx - (d - GAL_BTN) / 2, oy = by - (d - GAL_BTN) / 2;
        if (f) r_shadow(ox, oy, d, d, d / 2, 14, 6, 0.4f * a);
        cc_panel(ox, oy, d, d, d / 2, f, a);
        if (f) r_shape(ox, oy, d, d, d / 2, 245, 245, 247, al, 0, 1, 1);
        Uint8 c = f ? 28 : 255;
        float is = 32 * d / GAL_BTN;
        r_image(cc_glyph(e->icon, 0), ox + (d - is) / 2, oy + (d - is) / 2, is, is, c, c, c, al, 0);
        float ly = by + GAL_BTN + 8;
        for (int l = 0; l < 2 && S.cc.gal_label[k][l]; l++) {
            draw_text(S.cc.gal_label[k][l], S.cc.gal_lw[k][l], S.cc.gal_lh[k][l], bx + GAL_BTN / 2.0f - S.cc.gal_lw[k][l] / 2.0f, ly,
                      (Uint8)(f ? al : TEXT_STATIC * al / 255));
            ly += S.cc.gal_lh[k][l] - 2;
        }
    }
}
