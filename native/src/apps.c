/* Home+ native: the apps: the list from the service, your layout (order, hidden), launching and closing them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "home.h"

/* ------------------------------------------------------------------ items & layout */

void rebuild_items(void)
{
    int used[MAX_APPS] = { 0 };
    int used_f[MAX_FOLDERS] = { 0 };
    S.nitems = 0;
    for (int o = 0; o < S.norder; o++) {
        int matched = 0;
        for (int f = 0; f < S.nfolders; f++) {
            if (!used_f[f] && !strcmp(S.folders[f].id, S.order[o])) {
                used_f[f] = 1;
                S.items[S.nitems++] = -2 - f;
                matched = 1;
                break;
            }
        }
        if (matched) continue;
        for (int i = 0; i < S.napps; i++) {
            if (!used[i] && !strcmp(S.apps[i].id, S.order[o])) {
                used[i] = 1;
                if (!is_hidden(S.apps[i].id) && !S.apps[i].deleted && folder_has_app(S.apps[i].id) < 0)
                    S.items[S.nitems++] = i;
            }
        }
    }
    for (int f = 0; f < S.nfolders; f++) if (!used_f[f]) S.items[S.nitems++] = -2 - f;
    for (int i = 0; i < S.napps; i++)
        if (!used[i] && !is_hidden(S.apps[i].id) && !S.apps[i].deleted && folder_has_app(S.apps[i].id) < 0)
            S.items[S.nitems++] = i;
    int any_hidden = 0;
    for (int i = 0; i < S.napps; i++) if (is_hidden(S.apps[i].id)) any_hidden = 1;
    if (any_hidden) S.items[S.nitems++] = -1;
    if (S.focus >= S.nitems) S.focus = S.nitems > 0 ? S.nitems - 1 : 0;
    folder_view_clamp();
}

void save_layout(void)
{
    /* order = what's on screen (apps + folders), then hidden apps */
    S.norder = 0;
    for (int i = 0; i < S.nitems; i++) {
        if (S.items[i] >= 0) copy_id(S.order[S.norder++], S.apps[S.items[i]].id);
        else if (S.items[i] <= -2) {
            Folder *f = item_folder(i);
            if (f) snprintf(S.order[S.norder++], ID_LEN, "%s", f->id);
        }
    }
    for (int i = 0; i < S.napps; i++) if (is_hidden(S.apps[i].id)) copy_id(S.order[S.norder++], S.apps[i].id);

    cJSON *o = cJSON_CreateObject(), *ord = cJSON_AddArrayToObject(o, "order"), *hid = cJSON_AddArrayToObject(o, "hidden");
    for (int i = 0; i < S.norder; i++) cJSON_AddItemToArray(ord, cJSON_CreateString(S.order[i]));
    for (int i = 0; i < S.nhidden; i++) cJSON_AddItemToArray(hid, cJSON_CreateString(S.hidden[i]));
    cJSON *lbls = cJSON_AddObjectToObject(o, "labels");
    for (int i = 0; i < S.nlabels; i++)
        if (S.label_ids[i][0] && S.label_vals[i][0])
            cJSON_AddStringToObject(lbls, S.label_ids[i], S.label_vals[i]);
    folders_serialize(o);
    char *body = cJSON_PrintUnformatted(o);
    net_post("/api/layout", body, 0);
    free(body);
    cJSON_Delete(o);
}

static void apply_custom_labels(void)
{
    for (int i = 0; i < S.napps; i++) {
        App *a = &S.apps[i];
        const char *ov = NULL;
        for (int k = 0; k < S.nlabels; k++) {
            if (!strcmp(S.label_ids[k], a->id) && S.label_vals[k][0]) { ov = S.label_vals[k]; break; }
        }
        char want_custom[ID_LEN], want_title[ID_LEN];
        snprintf(want_custom, sizeof want_custom, "%s", ov ? ov : "");
        snprintf(want_title, sizeof want_title, "%s", ov ? ov : a->raw_title);
        if (strcmp(a->custom_title, want_custom) || strcmp(a->title, want_title)) {
            snprintf(a->custom_title, sizeof a->custom_title, "%s", want_custom);
            snprintf(a->title, sizeof a->title, "%s", want_title);
            tex_free(&a->label);
            tex_free(&a->big);
        }
    }
}

void app_set_custom_title(const char *id, const char *name)
{
    if (!id || !*id) return;
    char clean[ID_LEN] = "";
    if (name && *name) {
        while (*name == ' ') name++;
        snprintf(clean, sizeof clean, "%s", name);
        size_t len = strlen(clean);
        while (len > 0 && clean[len - 1] == ' ') clean[--len] = 0;
    }
    int at = -1;
    for (int i = 0; i < S.nlabels; i++) if (!strcmp(S.label_ids[i], id)) { at = i; break; }
    if (!clean[0]) {
        if (at >= 0) {
            for (int j = at; j + 1 < S.nlabels; j++) {
                copy_id(S.label_ids[j], S.label_ids[j + 1]);
                copy_id(S.label_vals[j], S.label_vals[j + 1]);
            }
            S.nlabels--;
        }
    } else if (at >= 0) {
        copy_id(S.label_vals[at], clean);
    } else if (S.nlabels < MAX_APPS) {
        copy_id(S.label_ids[S.nlabels], id);
        copy_id(S.label_vals[S.nlabels], clean);
        S.nlabels++;
    }
    apply_custom_labels();
    save_layout();
}

void parse_layout(const char *json)
{
    cJSON *o = cJSON_Parse(json);
    if (!o) return;
    cJSON *v;
    S.norder = S.nhidden = S.nlabels = 0;
    cJSON_ArrayForEach(v, cJSON_GetObjectItem(o, "order"))
        if (cJSON_IsString(v) && S.norder < MAX_APPS) snprintf(S.order[S.norder++], ID_LEN, "%s", v->valuestring);
    cJSON_ArrayForEach(v, cJSON_GetObjectItem(o, "hidden"))
        if (cJSON_IsString(v) && S.nhidden < MAX_APPS) snprintf(S.hidden[S.nhidden++], ID_LEN, "%s", v->valuestring);
    cJSON *lbls = cJSON_GetObjectItem(o, "labels");
    if (cJSON_IsObject(lbls)) {
        cJSON *it;
        cJSON_ArrayForEach(it, lbls) {
            if (S.nlabels < MAX_APPS && it->string && cJSON_IsString(it) && it->valuestring[0]) {
                copy_id(S.label_ids[S.nlabels], it->string);
                copy_id(S.label_vals[S.nlabels], it->valuestring);
                S.nlabels++;
            }
        }
    }
    folders_parse(o);
    cJSON_Delete(o);
    S.layout_loaded = 1;
    if (S.napps) { /* the apps arrived first (the requests race): put them in this order now */
        apply_custom_labels();
        rebuild_items();
        S.shelf_cur = S.page_app = S.prev_app = -1;
    }
}

static void free_app(App *a)
{
    tex_free(&a->logo_tex);
    tex_free(&a->cover_tex);
    tex_free(&a->icon_tex);
    tex_free(&a->art_tex);
    tex_free(&a->label);
    tex_free(&a->big);
}

/* 0: no apps in it (not JSON, or none: webOS always has some), an answer as good as none */
int parse_apps(const char *json)
{
    cJSON *o = cJSON_Parse(json);
    cJSON *arr = cJSON_GetObjectItem(o, "apps"), *v;
    if (!cJSON_GetArraySize(arr)) {
        cJSON_Delete(o);
        return 0;
    }

    /* skip the rebuild when nothing changed: keeps textures and focus */
    char sig[4096] = "";
    cJSON_ArrayForEach(v, arr) {
        append(sig, sizeof sig, jstr(v, "id"));
        append(sig, sizeof sig, ":");
        append(sig, sizeof sig, jstr(v, "icon"));
        append(sig, sizeof sig, ",");
    }
    if (S.napps && !strcmp(sig, S.apps_sig)) {
        cJSON_Delete(o);
        return 1;
    }
    snprintf(S.apps_sig, sizeof S.apps_sig, "%s", sig);

    char keep[ID_LEN] = "";
    App *fa = item_app(S.focus);
    if (fa) snprintf(keep, sizeof keep, "%s", fa->id);

    /* the Top Shelf's picture stays until one from the new list covers it */
    for (int l = 0; l < 2; l++) {
        Pic *p = l ? &S.pic_top : &S.pic_under;
        if (p->kind == PIC_ART) pic_hold(p, &S.apps[p->i].art_tex, NULL);
        else if (p->kind == PIC_GLOW || p->kind == PIC_COVER) pic_hold(p, &S.apps[p->i].cover_tex, NULL);
    }
    S.page_app = S.prev_app = -1;
    for (int i = 0; i < S.napps; i++) free_app(&S.apps[i]);
    memset(S.apps, 0, sizeof S.apps);
    S.napps = 0;
    net_drop(TAG_ICON, -1, S.generation); /* the old list's pictures, waiting or on their way: their apps are gone */
    net_drop(TAG_ART, -1, S.generation);
    S.generation++;
    cJSON_ArrayForEach(v, arr) {
        if (S.napps >= MAX_APPS) break;
        App *a = &S.apps[S.napps++];
        snprintf(a->id, sizeof a->id, "%s", jstr(v, "id"));
        const char *rt = jstr(v, "rawTitle");
        text_fmt(a->raw_title, sizeof a->raw_title, "%s", rt[0] ? rt : jstr(v, "title"));
        text_fmt(a->title, sizeof a->title, "%s", jstr(v, "title"));
        snprintf(a->icon, sizeof a->icon, "%s", jstr(v, "icon"));
        snprintf(a->art, sizeof a->art, "%s", jstr(v, "art"));
        a->has_col = parse_hex(jstr(v, "color"), a->col);
        a->removable = cJSON_IsTrue(cJSON_GetObjectItem(v, "removable"));
    }
    cJSON_Delete(o);
    apply_custom_labels();

    rebuild_items();
    for (int i = 0; i < S.nitems; i++) {
        App *a = item_app(i);
        if (a && keep[0] && !strcmp(a->id, keep)) S.focus = i;
    }
    request_icons();
    S.shelf_cur = -1;
    return 1;
}

/* Every app's icon (its tile's logo and cover are made from it): the rows on screen first, then the
 * ones next to them, then the rest; apps you've hidden last. */
void request_icons(void)
{
    int asked[MAX_APPS] = { 0 }, row = S.focus / COLS;
    for (int k = 0; k < S.nitems + S.napps; k++) {
        int i = k < S.nitems ? S.items[k] : k - S.nitems; /* (in their order on screen, then any left: hidden) */
        if (i < 0 || asked[i] || !S.apps[i].icon[0]) continue;
        asked[i] = 1;
        int d = k < S.nitems ? abs(k / COLS - row) : 99;
        S.apps[i].icon_state = 1;
        net_get_image(S.apps[i].icon, TAG_ICON, i, S.generation, 1, ICON_FIT, ICON_FIT, d <= 1 ? PRIO_NOW : d <= 3 ? PRIO_SOON : PRIO_LATER);
    }
}

/* Opens an app. params: where in it (its launch parameters, as JSON), or NULL; hint: an
 * optional message the system shows over the app once it has opened. */
void launch_app(const char *id, const char *params, const char *hint)
{
    cJSON *o = cJSON_CreateObject(), *p = params ? cJSON_Parse(params) : NULL;
    cJSON_AddStringToObject(o, "id", id);
    if (p) cJSON_AddItemToObject(o, "params", p);
    if (hint && hint[0]) cJSON_AddStringToObject(o, "toast", hint);
    char *body = cJSON_PrintUnformatted(o);
    net_post("/api/launch", body, TAG_LAUNCH);
    free(body);
    cJSON_Delete(o);
    S.away = 1;
}

void launch(const char *id, const char *hint) { launch_app(id, NULL, hint); }

/* OK on a Continue Watching card whose app can't be told what to play: it opens, and says where the title is */
void open_at_title(const App *a, const char *name)
{
    char hint[300];
    text_fmt(hint, sizeof hint, T(CONTINUE_HINT), name, a->title);
    launch(a->id, hint);
    text_fmt(hint, sizeof hint, T("Opening %s. Look for \xE2\x80\x9C%s\xE2\x80\x9D in Continue Watching."), a->title, name);
    toast(hint, 6000);
}

/* Plays a title in its app (from_start: from its start, else from where it stopped): the service opens the app and
 * has it start the title there, through Jellyfin's server, or Stremio Origin's link (from its start: its receiver,
 * paired; origin.c). A title the service doesn't know gets what OK does on any card (results.c). */
void resume_title(const App *a, const char *id, int from_start)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "app", a->id);
    cJSON_AddStringToObject(o, "source", SRC_ID[media_source(a)]);
    cJSON_AddStringToObject(o, "id", id);
    cJSON_AddBoolToObject(o, "fromStart", from_start);
    char *body = cJSON_PrintUnformatted(o);
    net_post("/api/resume", body, TAG_RESUME);
    free(body);
    cJSON_Delete(o);
    S.away = 1;
    copy_id(S.resume_app, a->id);
    S.resume_hint[0] = 0;
    for (int i = 0; i < S.nrail; i++)
        if (!strcmp(S.rail[i].id, id)) text_fmt(S.resume_hint, sizeof S.resume_hint, T(CONTINUE_HINT), S.rail[i].name, a->title);
    char msg[200];
    text_fmt(msg, sizeof msg, T("Opening %s\xE2\x80\xA6"), a->title);
    toast(msg, 6000);
}

void launch_recommendation(const char *id, const char *recommendation_id, const char *hint)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "id", id);
    cJSON_AddStringToObject(o, "recommendationId", recommendation_id);
    if (hint && hint[0]) cJSON_AddStringToObject(o, "toast", hint);
    char *body = cJSON_PrintUnformatted(o);
    net_post("/api/launch", body, TAG_LAUNCH);
    free(body);
    cJSON_Delete(o);
    S.away = 1;
}

void close_apps(const char *id)
{
    cJSON *o = cJSON_CreateObject();
    if (id) cJSON_AddStringToObject(o, "id", id);
    else cJSON_AddTrueToObject(o, "all");
    char *body = cJSON_PrintUnformatted(o);
    net_post("/api/close", body, TAG_CLOSED);
    free(body);
    cJSON_Delete(o);
}

App *app_by_id(const char *id)
{
    for (int i = 0; i < S.napps; i++)
        if (!strcmp(S.apps[i].id, id)) return &S.apps[i];
    return NULL;
}


static char opt_app_id[ID_LEN];
static unsigned opt_gen;

void open_app_sheet(void)
{
    Folder *f = item_folder(S.focus);
    if (f && S.zone == 0) {
        folder_sheet_opts(-(S.items[S.focus] + 2));
        return;
    }
    App *a = item_app(S.focus);
    if (!a || S.zone != 0) return;
    snprintf(opt_app_id, sizeof opt_app_id, "%s", a->id);
    opt_gen++;
    sheet_open(a->title);
    S.sheet.page = PAGE_APP_OPTS;
    sheet_add(T("Move"), ACT_MOVE, 0, 0);
    sheet_add_app(T("Add to Folder"), ACT_ADD_TO_FOLDER, a->id, 0);
    sheet_add_app(T("Rename App"), ACT_APP_RENAME, a->id, 0);
    if (a->custom_title[0]) sheet_add_app(T("Reset App Name"), ACT_APP_RESET_NAME, a->id, 0);
    if (!strcmp(a->id, YOUTUBE_APP))
        sheet_add(S.yt_std_icon ? T("Use Original App Icon") : T("Use Standard YouTube Icon"), ACT_YT_STD_ICON, 0, 0);
    int src = media_source(a);
    if (src && !(src == SRC_STREMIO ? S.rail_stremio : S.src_connected[src])) {
        char t[96];
        text_fmt(t, sizeof t, T("Sign In to %s"), SRC_NAME[src]);
        sheet_add(t, ACT_MEDIA_LINK, src, 0);
    }
    if (!strcmp(a->id, YOUTUBE_APP) && !S.youtube_connected)
        sheet_add(T("Connect YouTube"), S.youtube_configured ? ACT_YOUTUBE_LINK : ACT_PAGE, S.youtube_configured ? 0 : PAGE_ACCOUNTS, 0);
    if (!a->feat_subs) { /* (your YouTube subscriptions aren't its recommendations: Settings -> Accounts signs out) */
        if (is_recs_hidden(a->id)) sheet_add_app(T("Show Recommendations"), ACT_RECS, a->id, 0);
        else if (a->feat_recs) sheet_add_app(T("Hide Recommendations"), ACT_RECS, a->id, 0); /* its own, in its Top Shelf */
    }
    sheet_add(T("Hide App"), ACT_HIDE, 0, 0); /* not red: Hidden gives it back */
    if (a->removable) sheet_add_app(T("Delete App"), ACT_DELETE_ASK, a->id, 1); /* from the TV, like tvOS's */
    sheet_add(T("Cancel"), ACT_CANCEL, 0, 0);
}

void draw_item_opts_panel(float x, float y, float w, Uint8 ca)
{
    static Tex *t_sub, *t_tag;
    static int ws, hs, wt, ht, last_fi = -1;
    static unsigned built_gen, seen_lang;
    static int last_page;
    int is_folder = S.sheet.page == PAGE_FOLDER_OPTS;
    int fi = is_folder ? S.sheet.parent_index : -1;
    App *a = !is_folder ? app_by_id(opt_app_id) : NULL;
    if (lang_stale(&seen_lang) || built_gen != opt_gen || last_page != S.sheet.page || last_fi != fi || !t_sub) {
        built_gen = opt_gen;
        last_page = S.sheet.page;
        last_fi = fi;
        tex_free(&t_sub); tex_free(&t_tag);
        char b[160];
        if (is_folder && fi >= 0 && fi < S.nfolders) {
            text_fmt(b, sizeof b, T("%d apps in this folder"), S.folders[fi].n);
            t_sub = text_render(S.f_medium, 21, b, (int)w - 110, &ws, &hs);
        } else if (a) {
            snprintf(b, sizeof b, "%s", a->removable ? T("Installed app") : T("System app"));
            t_sub = text_render(S.f_medium, 21, b, (int)w - 160, &ws, &hs);
            if (a->feat_recs && !is_recs_hidden(a->id))
                t_tag = text_render(S.f_medium, 18, T("Top Shelf"), 180, &wt, &ht);
        }
    }
    const float ch = 66.0f;
    r_shape(x, y, w, ch, 18, 16, 18, 26, (Uint8)(100 * ca / 255), 0, 1, 1);
    r_shape(x, y, w, ch, 18, 255, 255, 255, (Uint8)(22 * ca / 255), 1.0f, 1, 1);
    if (!is_folder && a && a->icon_tex) {
        r_image(a->icon_tex, x + 14, y + (ch - 44) / 2.0f, 44, 44, 255, 255, 255, ca, 10);
    } else {
        Tex *ic = gfx_icon_cached(is_folder ? ICON_FOLDER : ICON_TILES);
        if (ic) r_image(ic, x + 18, y + (ch - 32) / 2.0f, 32, 32, 220, 226, 236, ca, 0);
    }
    if (t_sub) draw_text(t_sub, ws, hs, x + 74, y + (ch - hs) / 2.0f, (Uint8)(TEXT_STATIC * ca / 255));
    if (t_tag) draw_text(t_tag, wt, ht, x + w - 20 - wt, y + (ch - ht) / 2.0f, (Uint8)(TEXT_SECONDARY * ca / 255));
}

/* Hold OK on a Jellyfin card, or on a Stremio one with Stremio Origin. Its button keeps the title's id: the carousel
 * can change behind the sheet. */
void open_card_sheet(void)
{
    App *a = item_app(S.focus);
    if (!a || S.rail_index >= S.nrail) return;
    const RailItem *it = &S.rail[S.rail_index];
    char name[ID_LEN], t[ID_LEN + 48];
    sheet_open(it->name);
    if (it->progress > 0) sheet_add_app(T("Play From Beginning"), ACT_PLAY_START, it->id, 0); /* (a next episode starts there anyway) */
    short_title(a, name, sizeof name);
    text_fmt(t, sizeof t, T("Open %s"), name);
    sheet_add_app(t, ACT_LAUNCH_ID, a->id, 0);
    sheet_add(T("Cancel"), ACT_CANCEL, 0, 0);
}

void open_hidden_sheet(void)
{
    sheet_open(T("Hidden Apps"));
    S.sheet.page = PAGE_HIDDEN;
    int n = 0;
    for (int i = 0; i < S.napps; i++) {
        if (!is_hidden(S.apps[i].id)) continue;
        char label[200];
        text_fmt(label, sizeof label, T("Show \xE2\x80\x9C%s\xE2\x80\x9D"), S.apps[i].title);
        sheet_add_app(label, ACT_UNHIDE, S.apps[i].id, 0);
        n++;
    }
    if (n > 1) sheet_add(T("Show All"), ACT_UNHIDE_ALL, 0, 0);
    sheet_add(T("Cancel"), ACT_CANCEL, 0, 0);
}

void move_item_to(int to)
{
    int last = S.nitems - 1;
    if (last >= 0 && S.items[last] == -1) last--; /* never past the Hidden tile */
    if (to > last) to = last;
    if (to < 0 || to == S.focus) return;
    int v = S.items[S.focus];
    if (to < S.focus) memmove(&S.items[to + 1], &S.items[to], (S.focus - to) * sizeof(int));
    else memmove(&S.items[S.focus], &S.items[S.focus + 1], (to - S.focus) * sizeof(int));
    S.items[to] = v;
    S.focus = to;
}

/* the app list hasn't come yet (and Home+ isn't stuck on an error) */
int apps_loading(void) { return !S.nitems && (S.setup <= SETUP_RESTARTING || S.setup == SETUP_DONE); }
