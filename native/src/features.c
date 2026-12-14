/* Home+ native: Folders, Home Wallpaper, Live USB/BT/Notifications Status, and Search. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "home.h"

/* ------------------------------------------------------------------ 1. Folders */

Folder *item_folder(int item)
{
    if (item < 0 || item >= S.nitems) return NULL;
    int v = S.items[item];
    if (v > -2) return NULL;
    int fi = -(v + 2);
    return fi >= 0 && fi < S.nfolders ? &S.folders[fi] : NULL;
}

int folder_has_app(const char *id)
{
    if (!id || !*id) return -1;
    for (int f = 0; f < S.nfolders; f++) {
        for (int j = 0; j < S.folders[f].n; j++) {
            if (!strcmp(S.folders[f].apps[j], id)) return f;
        }
    }
    return -1;
}

void folder_rebuild_label(Folder *f)
{
    if (!f) return;
    tex_free(&f->label);
    const char *name = f->name[0] ? f->name : T("Folder");
    f->label = text_render(S.f_medium, 26, name, TILE_W + 60, &f->lw, &f->lh);
}

void folders_parse(cJSON *layout)
{
    for (int f = 0; f < S.nfolders; f++) tex_free(&S.folders[f].label);
    memset(S.folders, 0, sizeof S.folders);
    S.nfolders = 0;
    cJSON *arr = layout ? cJSON_GetObjectItem(layout, "folders") : NULL;
    cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        if (S.nfolders >= MAX_FOLDERS) break;
        const char *id = jstr(it, "id");
        if (!id[0]) continue;
        Folder *f = &S.folders[S.nfolders++];
        snprintf(f->id, sizeof f->id, "%s", id);
        snprintf(f->name, sizeof f->name, "%s", jstr(it, "name")[0] ? jstr(it, "name") : T("Folder"));
        cJSON *apps = cJSON_GetObjectItem(it, "apps"), *a;
        cJSON_ArrayForEach(a, apps) {
            if (f->n >= 32) break;
            if (cJSON_IsString(a) && a->valuestring && a->valuestring[0]) {
                copy_id(f->apps[f->n++], a->valuestring);
            }
        }
        folder_rebuild_label(f);
    }
}

void folders_serialize(cJSON *layout)
{
    cJSON *arr = cJSON_AddArrayToObject(layout, "folders");
    for (int f = 0; f < S.nfolders; f++) {
        cJSON *obj = cJSON_CreateObject();
        cJSON_AddStringToObject(obj, "id", S.folders[f].id);
        cJSON_AddStringToObject(obj, "name", S.folders[f].name);
        cJSON *apps = cJSON_AddArrayToObject(obj, "apps");
        for (int j = 0; j < S.folders[f].n; j++) cJSON_AddItemToArray(apps, cJSON_CreateString(S.folders[f].apps[j]));
        cJSON_AddItemToArray(arr, obj);
    }
}

void folder_draw_tile(int item_i, int fi, float x, float y, float w, float h, float rad, float k, int backdrop)
{
    (void)item_i;
    if (fi < 0 || fi >= S.nfolders) return;
    Folder *f = &S.folders[fi];
    panel(backdrop, x, y, w, h, rad, 0.7f, k, 1.0f);
    if (!backdrop) {
        r_shape(x, y, w, h, rad, 20, 22, 28, (Uint8)(90 - 30 * fminf(fmaxf(k, 0), 1)), 0, 1, 1);
    }
    float pad_x = w * 0.14f, pad_y = h * 0.13f;
    float gap = w * 0.06f;
    float mw = (w - 2 * pad_x - gap) * 0.5f;
    float mh = (h - 2 * pad_y - gap) * 0.5f;
    float mrad = fmaxf(6.0f, rad * 0.35f);
    int drawn = 0;
    for (int j = 0; j < f->n && drawn < 4; j++) {
        App *a = app_by_id(f->apps[j]);
        if (!a || a->deleted) continue;
        int col = drawn % 2, row = drawn / 2;
        float mx = x + pad_x + col * (mw + gap);
        float my = y + pad_y + row * (mh + gap);
        Uint8 cr = 72, cg = 74, cb = 86;
        app_color(a, &cr, &cg, &cb);
        r_shape(mx, my, mw, mh, mrad, cr, cg, cb, 230, 0, 1, 1);
        if (a->logo_tex && !backdrop) {
            float sc = fminf((mw * 0.74f) / fmaxf(1.0f, a->logo_w), (mh * 0.74f) / fmaxf(1.0f, a->logo_h));
            float lw = a->logo_w * sc, lh = a->logo_h * sc;
            r_image(a->logo_tex, mx + (mw - lw) / 2.0f, my + (mh - lh) / 2.0f, lw, lh, 255, 255, 255, 245, a->logo_r * sc);
        }
        drawn++;
    }
    while (drawn < 4) {
        int col = drawn % 2, row = drawn / 2;
        float mx = x + pad_x + col * (mw + gap);
        float my = y + pad_y + row * (mh + gap);
        r_shape(mx, my, mw, mh, mrad, 255, 255, 255, 24, 0, 1, 1);
        drawn++;
    }
}

static const char *const FOLDER_PRESETS[] = {
    TN("Streaming"), TN("Games"), TN("Movies"), TN("Music"), TN("Media"), TN("System"), TN("Apps")
};

void folder_open_sheet(int fi)
{
    if (fi < 0 || fi >= S.nfolders) return;
    Folder *f = &S.folders[fi];
    sheet_open(f->name[0] ? f->name : T("Folder"));
    char body[128];
    text_fmt(body, sizeof body, T("%d apps in this folder"), f->n);
    sheet_body(body);
    S.sheet.page = PAGE_FOLDER;
    S.sheet.wide = 0;
    for (int j = 0; j < f->n && S.sheet.n < MAX_SHEET - 5; j++) {
        App *a = app_by_id(f->apps[j]);
        if (!a || a->deleted) continue;
        sheet_add_app(a->title, ACT_LAUNCH_ID, a->id, 0);
    }
    sheet_add(T("Move"), ACT_MOVE, 0, 0);
    if (f->n > 0) sheet_add(T("Remove App"), ACT_FOLDER_REMOVE_APP, fi, 0);
    sheet_add(T("Rename Folder"), ACT_FOLDER_RENAME, fi, 0);
    sheet_add(T("Delete Folder"), ACT_FOLDER_DELETE, fi, 1);
    sheet_add(T("Done"), ACT_CANCEL, 0, 0);
}

void folder_sheet_opts(int fi)
{
    if (fi < 0 || fi >= S.nfolders) return;
    Folder *f = &S.folders[fi];
    sheet_open(f->name[0] ? f->name : T("Folder"));
    S.sheet.page = PAGE_FOLDER_OPTS;
    S.sheet.parent_index = fi;
    sheet_add(T("Open"), ACT_FOLDER_OPEN, fi, 0);
    sheet_add(T("Move"), ACT_MOVE, 0, 0);
    sheet_add(T("Rename Folder"), ACT_FOLDER_RENAME, fi, 0);
    sheet_add(T("Delete Folder"), ACT_FOLDER_DELETE, fi, 1);
    sheet_add(T("Cancel"), ACT_CANCEL, 0, 0);
}

void folder_pick_app(const char *app_id)
{
    if (!app_id || !*app_id) return;
    sheet_open(T("Add to Folder"));
    sheet_body(T("Choose a folder or create a new one."));
    S.sheet.page = PAGE_FOLDER_PICK;
    for (int f = 0; f < S.nfolders && S.sheet.n < MAX_SHEET - 2; f++) {
        char lbl[96];
        text_fmt(lbl, sizeof lbl, "%s (%d)", S.folders[f].name, S.folders[f].n);
        int n = S.sheet.n;
        sheet_add(lbl, ACT_FOLDER_PUT, f, 0);
        if (S.sheet.n > n) copy_id(S.sheet.it[n].id, app_id);
    }
    if (S.nfolders < MAX_FOLDERS) {
        int n = S.sheet.n;
        sheet_add(T("New Folder"), ACT_FOLDER_NEW, 0, 0);
        if (S.sheet.n > n) copy_id(S.sheet.it[n].id, app_id);
    }
    sheet_add(T("Cancel"), ACT_CANCEL, 0, 0);
}

void folder_put(int fi, const char *app_id)
{
    if (fi < 0 || fi >= S.nfolders || !app_id || !*app_id) return;
    /* Remove from any previous folder first */
    for (int f = 0; f < S.nfolders; f++) {
        for (int j = 0; j < S.folders[f].n; j++) {
            if (!strcmp(S.folders[f].apps[j], app_id)) {
                memmove(&S.folders[f].apps[j], &S.folders[f].apps[j + 1], (size_t)(S.folders[f].n - j - 1) * ID_LEN);
                S.folders[f].n--;
                j--;
            }
        }
    }
    Folder *f = &S.folders[fi];
    if (f->n < 32) copy_id(f->apps[f->n++], app_id);
    rebuild_items();
    save_layout();
    char msg[128];
    text_fmt(msg, sizeof msg, T("Added to %s"), f->name);
    toast(msg, 2500);
}

void folder_new(const char *app_id)
{
    if (S.nfolders >= MAX_FOLDERS || !app_id || !*app_id) return;
    int fi = S.nfolders++;
    Folder *f = &S.folders[fi];
    memset(f, 0, sizeof *f);
    unsigned num = (unsigned)SDL_GetTicks() & 0xFFFFu;
    snprintf(f->id, sizeof f->id, "f%d_%u", fi + 1, num);
    text_fmt(f->name, sizeof f->name, T("Folder %d"), fi + 1);
    folder_rebuild_label(f);
    if (S.norder < MAX_APPS) snprintf(S.order[S.norder++], ID_LEN, "%s", f->id);
    folder_put(fi, app_id);
}

void folder_remove_app(int fi, const char *app_id)
{
    if (fi < 0 || fi >= S.nfolders) return;
    Folder *f = &S.folders[fi];
    if (!app_id || !*app_id) {
        /* Open removal picker sheet */
        sheet_open(T("Remove App"));
        for (int j = 0; j < f->n && S.sheet.n < MAX_SHEET - 1; j++) {
            App *a = app_by_id(f->apps[j]);
            int n = S.sheet.n;
            sheet_add(a ? a->title : f->apps[j], ACT_FOLDER_REMOVE_APP, fi, 0);
            if (S.sheet.n > n) copy_id(S.sheet.it[n].id, f->apps[j]);
        }
        sheet_add(T("Cancel"), ACT_FOLDER_OPEN, fi, 0);
        return;
    }
    for (int j = 0; j < f->n; j++) {
        if (!strcmp(f->apps[j], app_id)) {
            memmove(&f->apps[j], &f->apps[j + 1], (size_t)(f->n - j - 1) * ID_LEN);
            f->n--;
            break;
        }
    }
    rebuild_items();
    save_layout();
    folder_open_sheet(fi);
}

void folder_rename_sheet(int fi)
{
    if (fi < 0 || fi >= S.nfolders) return;
    sheet_open(T("Rename Folder"));
    S.sheet.page = PAGE_FOLDER_RENAME;
    int cnt = (int)(sizeof FOLDER_PRESETS / sizeof FOLDER_PRESETS[0]);
    for (int i = 0; i < cnt; i++) {
        int n = S.sheet.n;
        sheet_add(T(FOLDER_PRESETS[i]), ACT_FOLDER_SET_NAME, fi, 0);
        if (S.sheet.n > n) snprintf(S.sheet.it[n].id, sizeof S.sheet.it[n].id, "%s", FOLDER_PRESETS[i]);
    }
    sheet_add(T("Cancel"), ACT_FOLDER_OPEN, fi, 0);
}

void folder_set_name(int fi, const char *name)
{
    if (fi < 0 || fi >= S.nfolders || !name || !*name) return;
    snprintf(S.folders[fi].name, sizeof S.folders[fi].name, "%s", T(name));
    folder_rebuild_label(&S.folders[fi]);
    save_layout();
    folder_open_sheet(fi);
}

void folder_delete(int fi)
{
    if (fi < 0 || fi >= S.nfolders) return;
    tex_free(&S.folders[fi].label);
    if (fi + 1 < S.nfolders)
        memmove(&S.folders[fi], &S.folders[fi + 1], (size_t)(S.nfolders - fi - 1) * sizeof(Folder));
    S.nfolders--;
    rebuild_items();
    save_layout();
    sheet_dismiss();
    toast(T("Folder removed"), 2500);
}

/* ------------------------------------------------------------------ 2. Home Wallpaper */

void wp_set_mode(const char *mode)
{
    int prev = S.wp_mode;
    if (!mode || !*mode || !strcmp(mode, "default")) S.wp_mode = WP_DEFAULT;
    else if (!strcmp(mode, "aurora")) S.wp_mode = WP_AURORA;
    else if (!strcmp(mode, "midnight")) S.wp_mode = WP_MIDNIGHT;
    else if (!strcmp(mode, "sunset")) S.wp_mode = WP_SUNSET;
    else if (!strcmp(mode, "photo")) S.wp_mode = WP_PHOTO;
    if (prev != S.wp_mode && S.wp_mode != WP_PHOTO) {
        tex_free(&S.wp_tex);
        S.wp_loading = 0;
        S.wp_gen++;
    }
    if (S.wp_mode == WP_PHOTO) wp_sync_tex();
}

void wp_set_dim(int dim)
{
    if (dim == 0 || dim == 25 || dim == 45 || dim == 65) S.wp_dim = dim;
    else if (!S.wp_dim) S.wp_dim = 45;
}

void wp_set_file(const char *file)
{
    if (!file) file = "";
    if (strcmp(S.wp_file, file)) {
        snprintf(S.wp_file, sizeof S.wp_file, "%s", file);
        tex_free(&S.wp_tex);
        S.wp_loading = 0;
        S.wp_gen++;
    }
    if (S.wp_mode == WP_PHOTO) wp_sync_tex();
}

const char *wp_label(int mode)
{
    switch (mode) {
    case WP_AURORA: return T("Aurora");
    case WP_MIDNIGHT: return T("Midnight");
    case WP_SUNSET: return T("Sunset");
    case WP_PHOTO: return T("Custom Photo");
    default: return T("Default");
    }
}

void wp_sync_tex(void)
{
    if (S.wp_mode != WP_PHOTO || S.wp_tex || S.wp_loading || S.nsaver_files <= 0) return;
    const char *pick = S.saver_files[0];
    if (S.wp_file[0]) {
        for (int i = 0; i < S.nsaver_files; i++) {
            if (!strcmp(S.saver_files[i], S.wp_file)) { pick = S.saver_files[i]; break; }
        }
    }
    char path[160];
    snprintf(path, sizeof path, "/api/screensavers/file/%s", pick);
    S.wp_loading = 1;
    net_get_image(path, TAG_WALLPAPER_IMG, 0, ++S.wp_gen, 0, W, H, PRIO_SOON);
}

void on_wallpaper_img(Result *r)
{
    S.wp_loading = 0;
    if (r->generation != S.wp_gen || !r->rgba || S.wp_mode != WP_PHOTO) return;
    tex_free(&S.wp_tex);
    S.wp_tex = r_tex(r->rgba, r->w, r->h);
    S.wp_w = r->w;
    S.wp_h = r->h;
}

void wp_open_picker(void)
{
    sheet_open(T("Choose Wallpaper Photo"));
    S.sheet.page = PAGE_WALLPAPER;
    S.sheet.parent = S.at_page ? S.at_page : PAGE_DISPLAY;
    S.sheet.parent_index = S.at_index;
    if (S.nsaver_files <= 0) {
        sheet_body(T("No photos on TV yet.\nUpload photos first using Screensaver Photos."));
    } else {
        sheet_body(T("Pick one of your uploaded photos for the home screen."));
        const char *cur = S.wp_file[0] ? S.wp_file : S.saver_files[0];
        for (int i = 0; i < S.nsaver_files && S.sheet.n < MAX_SHEET - 2; i++) {
            sheet_add_choice(S.saver_files[i], ACT_WP_SELECT, i, S.saver_files[i], !strcmp(S.saver_files[i], cur));
        }
    }
    sheet_add(T("Upload Photos (QR)"), ACT_SCREENSAVER_QR, 0, 0);
    sheet_add(T("Done"), ACT_UP, 0, 0);
}

void wp_draw_bg(Uint8 alpha)
{
    if (!alpha || S.wp_mode == WP_DEFAULT) return;
    if (S.wp_mode == WP_PHOTO) {
        if (!S.wp_tex) { wp_sync_tex(); return; }
        r_cover(S.wp_tex, 0, 0, W, H, alpha, 0);
    } else {
        static Tex *gtex;
        if (!gtex) gtex = gfx_glow(256, 256);
        Uint8 br = 8, bg = 16, bb = 36;
        if (S.wp_mode == WP_MIDNIGHT) br = 9, bg = 13, bb = 28;
        else if (S.wp_mode == WP_SUNSET) br = 24, bg = 12, bb = 24;
        r_fill(br, bg, bb, alpha);
        if (S.wp_mode == WP_AURORA) {
            r_image(gtex, -220, -180, 1450, 950, 20, 185, 165, (Uint8)(alpha * 0.42f), 0);
            r_image(gtex, 680, 140, 1500, 1080, 95, 75, 220, (Uint8)(alpha * 0.36f), 0);
        } else if (S.wp_mode == WP_MIDNIGHT) {
            r_image(gtex, 250, -240, 1600, 1100, 50, 110, 240, (Uint8)(alpha * 0.36f), 0);
            r_image(gtex, -180, 260, 1200, 960, 80, 70, 210, (Uint8)(alpha * 0.25f), 0);
        } else {
            r_image(gtex, 420, -180, 1650, 1080, 235, 105, 65, (Uint8)(alpha * 0.40f), 0);
            r_image(gtex, -160, 200, 1400, 1040, 195, 45, 130, (Uint8)(alpha * 0.34f), 0);
        }
    }
    int dim_pct = S.wp_dim ? S.wp_dim : 0;
    if (dim_pct > 0) r_fill(0, 0, 0, (Uint8)(alpha * (dim_pct / 100.0f)));
}

/* ------------------------------------------------------------------ 3. TV Status (USB / Bluetooth / Notifications) */

typedef struct { char name[64], address[32]; int connected; } BtItem;
static BtItem bt_list[12];
static int bt_n;
static char usb_list[6][64];
static int usb_n;
static char notif_titles[6][96];
static int notif_n;

int tvstatus_shown(void)
{
    return 1;
}

void tvstatus_rebuild(void)
{
    tex_free(&S.status_pill_tex);
    char buf[64] = "";
    if (S.usb_count > 0 && S.bt_conn_count > 0)
        text_fmt(buf, sizeof buf, "USB · BT (%d)", S.bt_conn_count);
    else if (S.usb_count > 0)
        snprintf(buf, sizeof buf, "USB (%d)", S.usb_count);
    else if (S.bt_conn_count > 0)
        snprintf(buf, sizeof buf, "%s", S.bt_name[0] ? S.bt_name : "BT");
    else if (S.notif_count > 0)
        snprintf(buf, sizeof buf, "%d", S.notif_count);
    if (buf[0]) {
        S.status_pill_tex = text_render(S.f_medium, 21, buf, 160, &S.status_pill_w, &S.status_pill_h);
    } else {
        S.status_pill_w = S.status_pill_h = 0;
    }
}

static unsigned tvstatus_gen;

void on_tvstatus(Result *r)
{
    cJSON *o = r->status == 200 && r->body ? cJSON_Parse(r->body) : NULL;
    if (!o) return;
    cJSON *usb = cJSON_GetObjectItem(o, "usb"), *it;
    usb_n = 0;
    S.usb_name[0] = 0;
    cJSON_ArrayForEach(it, usb) {
        if (usb_n < 6) {
            snprintf(usb_list[usb_n], sizeof usb_list[0], "%s", jstr(it, "name"));
            if (!usb_n) snprintf(S.usb_name, sizeof S.usb_name, "%s", usb_list[0]);
            usb_n++;
        }
    }
    S.usb_count = usb_n;

    cJSON *bt = cJSON_GetObjectItem(o, "bt");
    bt_n = 0;
    S.bt_conn_count = 0;
    S.bt_name[0] = 0;
    cJSON_ArrayForEach(it, bt) {
        if (bt_n >= 12) break;
        BtItem *b = &bt_list[bt_n++];
        snprintf(b->name, sizeof b->name, "%s", jstr(it, "name"));
        snprintf(b->address, sizeof b->address, "%s", jstr(it, "address"));
        b->connected = cJSON_IsTrue(cJSON_GetObjectItem(it, "connected"));
        if (b->connected) {
            if (!S.bt_name[0]) snprintf(S.bt_name, sizeof S.bt_name, "%s", b->name);
            S.bt_conn_count++;
        }
    }
    S.bt_total = bt_n;

    cJSON *notifs = cJSON_GetObjectItem(o, "notifications");
    notif_n = 0;
    cJSON_ArrayForEach(it, notifs) {
        if (notif_n < 6) {
            snprintf(notif_titles[notif_n], sizeof notif_titles[0], "%s",
                     jstr(it, "title")[0] ? jstr(it, "title") : jstr(it, "message"));
            notif_n++;
        }
    }
    S.notif_count = (int)jnum(o, "notifCount");
    cJSON_Delete(o);
    tvstatus_gen++;
    tvstatus_rebuild();
    if (S.sheet.open && S.sheet.page == PAGE_TVSTATUS) tvstatus_open_sheet();
}

void on_bt_conn(Result *r)
{
    cJSON *o = r->status == 200 && r->body ? cJSON_Parse(r->body) : NULL;
    int ok = o && cJSON_IsTrue(cJSON_GetObjectItem(o, "returnValue"));
    cJSON_Delete(o);
    toast(ok ? T("Bluetooth updated") : T("Couldn\xE2\x80\x99t update Bluetooth"), 2500);
    net_get_json("/api/tvstatus", TAG_TVSTATUS, 0, 0);
}

void tvstatus_open_sheet(void)
{
    int was_same = S.sheet.open && S.sheet.page == PAGE_TVSTATUS;
    int idx = was_same ? S.sheet.index : 0;
    tvstatus_gen++;
    sheet_open(T("TV Status & Devices"));
    S.sheet.page = PAGE_TVSTATUS;
    S.sheet.wide = 1;
    if (S.usb_count > 0) {
        sheet_add_app(T("Open Media Player"), ACT_LAUNCH_ID, "com.webos.app.mediadiscovery", 0);
    }
    for (int i = 0; i < bt_n && i < 6 && S.sheet.n < MAX_SHEET - 3; i++) {
        char lbl[96];
        text_fmt(lbl, sizeof lbl, bt_list[i].connected ? T("Disconnect %s") : T("Connect %s"), bt_list[i].name);
        sheet_add(lbl, ACT_TVSTATUS_BT, i, 0);
        if (bt_list[i].connected && S.sheet.n > 0) S.sheet.it[S.sheet.n - 1].check = 1;
    }
    sheet_add_app(T("LG Notifications"), ACT_LAUNCH_ID, "com.webos.app.notificationcenter", 0);
    sheet_add(T("Refresh"), ACT_TVSTATUS_REFRESH, 0, 0);
    sheet_add(T("Done"), ACT_CANCEL, 0, 0);
    if (idx >= 0 && idx < S.sheet.n) S.sheet.index = idx;
    if (!was_same) net_get_json("/api/tvstatus", TAG_TVSTATUS, 0, 0);
}

void draw_tvstatus_panel(float x, float y, float w, Uint8 ca)
{
    static Tex *t_lbl[3], *t_val[3];
    static int wl[3], hl[3], wv[3], hv[3];
    static unsigned built_gen, seen_lang;
    const float gap = 12.0f, ch = 114.0f, cw = (w - 2.0f * gap) / 3.0f;
    if (lang_stale(&seen_lang) || built_gen != tvstatus_gen || !t_lbl[0]) {
        built_gen = tvstatus_gen;
        for (int i = 0; i < 3; i++) { tex_free(&t_lbl[i]); tex_free(&t_val[i]); }
        char b[128];
        t_lbl[0] = text_render(S.f_medium, 19, T("USB Storage"), (int)cw - 76, &wl[0], &hl[0]);
        if (S.usb_count > 1) text_fmt(b, sizeof b, "%s (%d)", S.usb_name[0] ? S.usb_name : "USB", S.usb_count);
        else if (S.usb_count == 1) snprintf(b, sizeof b, "%s", S.usb_name[0] ? S.usb_name : "USB");
        else snprintf(b, sizeof b, "%s", T("Not connected"));
        t_val[0] = text_render(S.f_semi, 22, b, (int)cw - 36, &wv[0], &hv[0]);

        t_lbl[1] = text_render(S.f_medium, 19, T("Bluetooth"), (int)cw - 76, &wl[1], &hl[1]);
        if (S.bt_conn_count > 0) snprintf(b, sizeof b, "%s", S.bt_name[0] ? S.bt_name : "Bluetooth");
        else if (S.bt_total > 0) text_fmt(b, sizeof b, T("%d paired"), S.bt_total);
        else snprintf(b, sizeof b, "%s", T("None"));
        t_val[1] = text_render(S.f_semi, 22, b, (int)cw - 36, &wv[1], &hv[1]);

        t_lbl[2] = text_render(S.f_medium, 19, T("Notifications"), (int)cw - 76, &wl[2], &hl[2]);
        if (S.notif_count > 0) text_fmt(b, sizeof b, T("%d active"), S.notif_count);
        else snprintf(b, sizeof b, "%s", T("None"));
        t_val[2] = text_render(S.f_semi, 22, b, (int)cw - 36, &wv[2], &hv[2]);
    }
    static const int icons[3] = { ICON_USB, ICON_BT, ICON_BELL };
    static const Uint8 col[3][3] = { { 88, 208, 138 }, { 96, 180, 255 }, { 244, 186, 78 } };
    int active[3] = { S.usb_count > 0, S.bt_conn_count > 0, S.notif_count > 0 };
    for (int i = 0; i < 3; i++) {
        float cx = x + i * (cw + gap);
        r_shape(cx, y, cw, ch, 20, 16, 18, 26, (Uint8)(100 * ca / 255), 0, 1, 1);
        r_shape(cx, y, cw, ch, 20, active[i] ? col[i][0] : 255, active[i] ? col[i][1] : 255,
                active[i] ? col[i][2] : 255, (Uint8)((active[i] ? 90 : 22) * ca / 255), 1.0f, 1, 1);
        Tex *ic = gfx_icon_cached(icons[i]);
        if (ic) r_image(ic, cx + 18, y + 18, 28, 28, active[i] ? col[i][0] : 220, active[i] ? col[i][1] : 224,
                        active[i] ? col[i][2] : 232, (Uint8)((active[i] ? 255 : 185) * ca / 255), 0);
        r_shape(cx + cw - 26, y + 26, 8, 8, 4, active[i] ? col[i][0] : 255, active[i] ? col[i][1] : 255,
                active[i] ? col[i][2] : 255, (Uint8)((active[i] ? 255 : 40) * ca / 255), 0, 1, 1);
        if (t_lbl[i]) draw_text(t_lbl[i], wl[i], hl[i], cx + 56, y + 21, (Uint8)(TEXT_SECONDARY * ca / 255));
        if (t_val[i]) draw_text(t_val[i], wv[i], hv[i], cx + 18, y + 66,
                                (Uint8)((active[i] ? TEXT_STATIC : TEXT_SECONDARY) * ca / 255));
    }
}

void tvstatus_bt_toggle(int idx)
{
    if (idx < 0 || idx >= bt_n) return;
    char body[128];
    snprintf(body, sizeof body, "{\"address\":\"%s\",\"connect\":%s}", bt_list[idx].address, bt_list[idx].connected ? "false" : "true");
    toast(bt_list[idx].connected ? T("Disconnecting\xE2\x80\xA6") : T("Connecting\xE2\x80\xA6"), 3000);
    net_post("/api/tvstatus/bt", body, TAG_BT_CONN);
}

/* ------------------------------------------------------------------ 4. Search (Remote Keyboard + Phone QR) */

typedef struct { char id[ID_LEN], title[120]; } SearchAppRes;
typedef struct { char title[140], meta[64]; } SearchTitleRes;
static SearchAppRes s_apps[10];
static int s_napps;
static SearchTitleRes s_titles[8];
static int s_ntitles;
static char search_url[256];
static int search_qr_open;

static const char *const KB_ROWS[3][10] = {
    { "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P" },
    { "A", "S", "D", "F", "G", "H", "J", "K", "L", "␣" },
    { "Z", "X", "C", "V", "B", "N", "M", "⌫", "Clr", "OK" }
};
static const int KB_COUNT[3] = { 10, 10, 10 };

static void url_encode(const char *src, char *dst, size_t cap)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 4 < cap; i++) {
        unsigned char c = (unsigned char)src[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            dst[j++] = (char)c;
        } else {
            dst[j++] = '%'; dst[j++] = hex[c >> 4]; dst[j++] = hex[c & 15];
        }
    }
    dst[j] = 0;
}

void search_run(void)
{
    char enc[240], path[280];
    url_encode(S.search_q, enc, sizeof enc);
    snprintf(path, sizeof path, "/api/search?q=%s", enc);
    net_get_json(path, TAG_SEARCH, 0, 0);
}

void search_open_sheet(void)
{
    int was_same = S.sheet.open && S.sheet.page == PAGE_SEARCH;
    int idx = was_same ? S.sheet.index : 0;
    sheet_open(T("Search"));
    S.sheet.page = PAGE_SEARCH;
    S.sheet.wide = 1;
    char body[384];
    if (search_qr_open && search_url[0]) {
        S.qr_gen++;
        S.sheet_qr_s = 300;
        if (S.search_q[0]) text_fmt(body, sizeof body, T("Query: \xE2\x80\x9C%s\xE2\x80\x9D\nPhone keyboard: %s"), S.search_q, search_url);
        else text_fmt(body, sizeof body, T("Scan with your phone to type faster:\n%s"), search_url);
        net_get_image("/api/search/qr", TAG_QR, 0, S.qr_gen, 0, 0, 0, PRIO_NOW);
    } else if (S.search_q[0]) {
        text_fmt(body, sizeof body, T("Results for \xE2\x80\x9C%s\xE2\x80\x9D"), S.search_q);
    } else {
        text_fmt(body, sizeof body, "%s", T("Search installed apps and movies/shows using remote keys or phone QR."));
    }
    sheet_body(body);
    sheet_add(T("Remote Keyboard"), ACT_SEARCH_KB, 0, 0);
    if (!search_qr_open) sheet_add(T("Phone Keyboard (QR)"), ACT_SEARCH_QR, 0, 0);
    if (S.search_q[0]) {
        for (int i = 0; i < s_napps && S.sheet.n < MAX_SHEET - 3; i++) {
            sheet_add_app(s_apps[i].title, ACT_LAUNCH_ID, s_apps[i].id, 0);
        }
        for (int i = 0; i < s_ntitles && S.sheet.n < MAX_SHEET - 3; i++) {
            char lbl[192];
            if (s_titles[i].meta[0]) snprintf(lbl, sizeof lbl, "%s (%s)", s_titles[i].title, s_titles[i].meta);
            else snprintf(lbl, sizeof lbl, "%s", s_titles[i].title);
            int n = S.sheet.n;
            sheet_add(lbl, ACT_SEARCH_YOUTUBE, 0, 0);
            if (S.sheet.n > n) snprintf(S.sheet.it[n].id, sizeof S.sheet.it[n].id, "%s", s_titles[i].title);
        }
        char yt[160];
        text_fmt(yt, sizeof yt, T("Search \xE2\x80\x9C%s\xE2\x80\x9D in YouTube"), S.search_q);
        int n = S.sheet.n;
        sheet_add(yt, ACT_SEARCH_YOUTUBE, 0, 0);
        if (S.sheet.n > n) snprintf(S.sheet.it[n].id, sizeof S.sheet.it[n].id, "%s", S.search_q);
        sheet_add(T("Clear"), ACT_SEARCH_CLEAR, 0, 0);
    }
    sheet_add(T("Done"), ACT_CANCEL, 0, 0);
    if (idx >= 0 && idx < S.sheet.n) S.sheet.index = idx;
}

void search_open_kb(void)
{
    int was_same = S.sheet.open && S.sheet.page == PAGE_SEARCH_KB;
    int idx = was_same ? S.sheet.index : 0;
    sheet_open(T("Search"));
    S.sheet.page = PAGE_SEARCH_KB;
    S.sheet.wide = 1;
    for (int r = 0; r < 3; r++) {
        if (S.sheet.n < MAX_SHEET) {
            SheetItem *it = &S.sheet.it[S.sheet.n++];
            memset(it, 0, sizeof *it);
            it->act = ACT_SEARCH_KEY;
            it->kb_row = r + 1;
        }
    }
    for (int i = 0; i < s_napps && S.sheet.n < MAX_SHEET - 3; i++) {
        sheet_add_app(s_apps[i].title, ACT_LAUNCH_ID, s_apps[i].id, 0);
    }
    if (S.search_q[0]) {
        for (int i = 0; i < s_ntitles && S.sheet.n < MAX_SHEET - 3; i++) {
            int n = S.sheet.n;
            sheet_add(s_titles[i].title, ACT_SEARCH_YOUTUBE, 0, 0);
            if (S.sheet.n > n) snprintf(S.sheet.it[n].id, sizeof S.sheet.it[n].id, "%s", s_titles[i].title);
        }
        char yt[160];
        text_fmt(yt, sizeof yt, T("Search \xE2\x80\x9C%s\xE2\x80\x9D in YouTube"), S.search_q);
        int n = S.sheet.n;
        sheet_add(yt, ACT_SEARCH_YOUTUBE, 0, 0);
        if (S.sheet.n > n) snprintf(S.sheet.it[n].id, sizeof S.sheet.it[n].id, "%s", S.search_q);
        sheet_add(T("Clear"), ACT_SEARCH_CLEAR, 0, 0);
    }
    sheet_add(T("Phone Keyboard (QR)"), ACT_SEARCH_QR, 0, 0);
    sheet_add(T("Done"), ACT_CANCEL, 0, 0);
    if (idx >= 0 && idx < S.sheet.n) S.sheet.index = idx;
}

void search_open_qr(void)
{
    search_qr_open = 1;
    search_open_sheet();
    net_post("/api/search/open", "{}", TAG_SEARCH_OPEN);
}

void search_close(void)
{
    if (search_qr_open) {
        search_qr_open = 0;
        search_url[0] = 0;
        net_post("/api/search/close", "{}", 0);
    }
}

void on_search_open(Result *r)
{
    cJSON *o = r->status == 200 && r->body ? cJSON_Parse(r->body) : NULL;
    if (!o || !cJSON_IsTrue(cJSON_GetObjectItem(o, "open"))) {
        cJSON_Delete(o);
        return;
    }
    snprintf(search_url, sizeof search_url, "%s", jstr(o, "url"));
    cJSON_Delete(o);
    if (S.sheet.open && S.sheet.page == PAGE_SEARCH) search_open_sheet();
}

void on_search(Result *r)
{
    cJSON *o = r->status == 200 && r->body ? cJSON_Parse(r->body) : NULL;
    if (!o) return;
    const char *q = jstr(o, "query");
    if (strcmp(q, S.search_q)) snprintf(S.search_q, sizeof S.search_q, "%s", q);
    cJSON *apps = cJSON_GetObjectItem(o, "apps"), *it;
    s_napps = 0;
    cJSON_ArrayForEach(it, apps) {
        if (s_napps >= 10) break;
        snprintf(s_apps[s_napps].id, sizeof s_apps[0].id, "%s", jstr(it, "id"));
        snprintf(s_apps[s_napps].title, sizeof s_apps[0].title, "%s", jstr(it, "title"));
        s_napps++;
    }
    cJSON *titles = cJSON_GetObjectItem(o, "titles");
    s_ntitles = 0;
    cJSON_ArrayForEach(it, titles) {
        if (s_ntitles >= 8) break;
        snprintf(s_titles[s_ntitles].title, sizeof s_titles[0].title, "%s", jstr(it, "title"));
        snprintf(s_titles[s_ntitles].meta, sizeof s_titles[0].meta, "%s", jstr(it, "meta"));
        s_ntitles++;
    }
    cJSON_Delete(o);
    if (S.sheet.open && S.sheet.page == PAGE_SEARCH_KB) search_open_kb();
    else if (S.sheet.open && S.sheet.page == PAGE_SEARCH) search_open_sheet();
}

int search_kb_key(SDL_Keycode k)
{
    if (!S.sheet.open || S.sheet.page != PAGE_SEARCH_KB) return 0;
    if (S.sheet.it[S.sheet.index].kb_row) {
        int r = S.sheet.it[S.sheet.index].kb_row - 1;
        int n = KB_COUNT[r];
        if (k == SDLK_LEFT) {
            if (S.search_kb_col > 0) S.search_kb_col--;
            return 1;
        }
        if (k == SDLK_RIGHT) {
            if (S.search_kb_col < n - 1) S.search_kb_col++;
            return 1;
        }
    }
    if (k == SDLK_BACKSPACE && S.search_q[0]) {
        size_t len = strlen(S.search_q);
        if (len > 0) S.search_q[len - 1] = 0;
        search_run();
        search_open_kb();
        return 1;
    }
    return 0;
}

void draw_search_kb(float bx, float y, float bw, int row, int focused, Uint8 a)
{
    int r = row - 1;
    if (r < 0 || r >= 3) return;
    static Tex *kt[3][10];
    static int kw_t[3][10], kh_t[3][10];
    int n = KB_COUNT[r];
    float gap = 8.0f;
    float kw = (bw - (n - 1) * gap) / n;
    for (int c = 0; c < n; c++) {
        float kx = bx + c * (kw + gap);
        int kf = focused && S.search_kb_col == c;
        if (kf) {
            r_shadow(kx, y, kw, SHEET_BH, 14, 14, 6, 0.4f * a / 255.0f);
            r_shape(kx, y, kw, SHEET_BH, 14, 245, 245, 247, a, 0, 1, 1);
        } else {
            r_shape(kx, y, kw, SHEET_BH, 14, 16, 18, 24, (Uint8)(110 * a / 255.0f), 0, 1, 1);
            r_shape(kx, y, kw, SHEET_BH, 14, 255, 255, 255, (Uint8)(22 * a / 255.0f), 0, 1, 1);
        }
        if (!kt[r][c]) kt[r][c] = text_render(S.f_semi, 24, KB_ROWS[r][c], (int)(kw - 6), &kw_t[r][c], &kh_t[r][c]);
        if (kt[r][c]) {
            Uint8 tc = kf ? 28 : 245;
            r_image(kt[r][c], kx + (kw - kw_t[r][c]) / 2.0f, y + (SHEET_BH - kh_t[r][c]) / 2.0f,
                    (float)kw_t[r][c], (float)kh_t[r][c], tc, tc, kf ? 30 : 250, a, 0);
        }
    }
}

int search_kb_at(int row, float bx, float bw, float mx)
{
    int r = row - 1;
    if (r < 0 || r >= 3) return -1;
    int n = KB_COUNT[r];
    float gap = 8.0f;
    float kw = (bw - (n - 1) * gap) / n;
    for (int c = 0; c < n; c++) {
        float kx = bx + c * (kw + gap);
        if (mx >= kx && mx <= kx + kw) return c;
    }
    return -1;
}

void search_kb_activate(int row)
{
    int r = row - 1;
    if (r < 0 || r >= 3) return;
    int col = S.search_kb_col;
    if (col < 0 || col >= KB_COUNT[r]) col = 0;
    const char *lbl = KB_ROWS[r][col];
    size_t len = strlen(S.search_q);
    if (!strcmp(lbl, "OK")) {
        search_open_sheet();
        return;
    } else if (!strcmp(lbl, "Clr")) {
        S.search_q[0] = 0;
        s_napps = s_ntitles = 0;
    } else if (!strcmp(lbl, "\xE2\x8C\xAB")) { /* Backspace */
        if (len > 0) S.search_q[len - 1] = 0;
    } else if (!strcmp(lbl, "\xE2\x90\xA3")) { /* Space */
        if (len + 1 < sizeof S.search_q) { S.search_q[len] = ' '; S.search_q[len + 1] = 0; }
    } else if (len + 1 < sizeof S.search_q) {
        char ch = lbl[0];
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + ('a' - 'A'));
        S.search_q[len] = ch;
        S.search_q[len + 1] = 0;
    }
    search_run();
    search_open_kb();
}

void draw_search_panel(float x, float y, float w, Uint8 ca)
{
    static Tex *t_q;
    static char last_q[sizeof S.search_q];
    static int wq, hq, last_empty = -1;
    static unsigned seen_lang;
    int is_empty = !S.search_q[0];
    if (lang_stale(&seen_lang) || last_empty != is_empty || strcmp(last_q, S.search_q) || !t_q) {
        tex_free(&t_q);
        snprintf(last_q, sizeof last_q, "%s", S.search_q);
        last_empty = is_empty;
        if (!is_empty) {
            char b[sizeof S.search_q + 4];
            snprintf(b, sizeof b, "%s_", S.search_q);
            t_q = text_render(S.f_semi, 24, b, (int)w - 84, &wq, &hq);
        } else {
            t_q = text_render(S.f_medium, 21, T("Use arrows + OK to type, or Down to open matching results."), (int)w - 84, &wq, &hq);
        }
    }
    const float bh = 60.0f;
    r_shape(x, y, w, bh, 18, 10, 12, 18, (Uint8)(125 * ca / 255), 0, 1, 1);
    r_shape(x, y, w, bh, 18, 255, 255, 255, (Uint8)(42 * ca / 255), 1.0f, 1, 1);
    Tex *ic = gfx_icon_cached(ICON_SEARCH);
    if (ic) r_image(ic, x + 20, y + (bh - 26) / 2.0f, 26, 26, 220, 226, 236, (Uint8)((is_empty ? 160 : 255) * ca / 255), 0);
    if (t_q) draw_text(t_q, wq, hq, x + 58, y + (bh - hq) / 2.0f, (Uint8)((is_empty ? TEXT_TERTIARY : TEXT_STATIC) * ca / 255));
}
