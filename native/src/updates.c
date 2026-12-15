/* Home+ release notices. The service checks releases; this file only shows state, and opens the
 * Homebrew Channel, where a release is installed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "home.h"

typedef struct {
    char version[48], current[48], phase[24];
    char title[160], summary[400], message[400];
    int prompt, automatic;
} UpdateState;

static UpdateState U;
/* kept: the release this run shows no more notices for (kept, or the Homebrew Channel opened for it) */
static char shown_version[48], kept[48];
static int pending, getting, generation, valid, update_view_dirty, about_view_dirty;
static unsigned updates_gen;
static int busy(void) { return !strcmp(U.phase, "checking"); }

static void text(char *out, size_t size, cJSON *object, const char *key)
{
    const char *value = jstr(object, key);
    if (strlen(value) >= size) out[0] = 0;
    else {
        text_fmt(out, size, "%s", value);
        for (char *p = out; *p; p++) if ((unsigned char)*p < 32) *p = ' ';
    }
}

static void page(void)
{
    sheet_open(!strcmp(U.phase, "checking") ? T("Checking for Home Max Updates") :
               !strcmp(U.phase, "error") ? T("Home Max Update Status") : U.title[0] ? U.title : T("Home Max Updates"));
    S.sheet.page = PAGE_UPDATES;
    updates_gen++;
    char body[900];
    if (U.summary[0] && U.message[0]) text_fmt(body, sizeof body, "%s\n%s", U.summary, U.message);
    else snprintf(body, sizeof body, "%s", U.summary[0] ? U.summary : U.message);
    if (body[0]) sheet_body(body);
    snprintf(shown_version, sizeof shown_version, "%s", U.version);
    int ready = !busy() && valid && !strcmp(U.phase, "ready") && shown_version[0];
    if (ready) sheet_add(T("Open Homebrew Channel"), ACT_UPDATE_OPEN, 0, 0);
    sheet_add(ready ? T("Keep Current Version") : T("Close"), ACT_UPDATE_KEEP, 0, 0);
    if (!pending && !busy()) sheet_add(T("Check Again"), ACT_UPDATE_CHECK, 0, 0);
    /* A held OK that opened this sheet must never activate its first choice. */
    S.ok_long = 1;
}

void draw_updates_panel(float x, float y, float w, Uint8 ca)
{
    static Tex *t_lbl_cur, *t_lbl_new, *t_cur, *t_new, *t_arrow;
    static int wlc, hlc, wln, hln, wc, hc, wn, hn, wa, ha;
    static unsigned built_gen, seen_lang;
    const float ch = 70.0f, cw = (w - 40.0f) / 2.0f;
    if (lang_stale(&seen_lang) || built_gen != updates_gen || !t_lbl_cur) {
        built_gen = updates_gen;
        tex_free(&t_lbl_cur); tex_free(&t_lbl_new); tex_free(&t_cur); tex_free(&t_new);
        if (!t_arrow) t_arrow = text_render(S.f_semi, 24, "\xE2\x86\x92", 40, &wa, &ha);
        const char *current = U.current[0] ? U.current : S.svc_version;
        const char *latest = U.version[0] ? U.version :
                             !strcmp(U.phase, "checking") ? T("Checking\xE2\x80\xA6") :
                             !strcmp(U.phase, "error") ? "\xE2\x80\x94" : T("Up to date");
        t_lbl_cur = text_render(S.f_medium, 18, T("Installed"), (int)cw - 32, &wlc, &hlc);
        t_lbl_new = text_render(S.f_medium, 18, T("Available"), (int)cw - 32, &wln, &hln);
        t_cur = text_render(S.f_bold, 24, current[0] ? current : "\xE2\x80\x94", (int)cw - 32, &wc, &hc);
        t_new = text_render(S.f_bold, 24, latest, (int)cw - 32, &wn, &hn);
    }
    r_shape(x, y, cw, ch, 18, 16, 18, 26, (Uint8)(100 * ca / 255), 0, 1, 1);
    r_shape(x, y, cw, ch, 18, 255, 255, 255, (Uint8)(22 * ca / 255), 1.0f, 1, 1);
    if (t_lbl_cur) draw_text(t_lbl_cur, wlc, hlc, x + (cw - wlc) / 2.0f, y + 11, (Uint8)(TEXT_SECONDARY * ca / 255));
    if (t_cur) draw_text(t_cur, wc, hc, x + (cw - wc) / 2.0f, y + 36, (Uint8)(TEXT_STATIC * ca / 255));

    if (t_arrow) draw_text(t_arrow, wa, ha, x + cw + (40.0f - wa) / 2.0f, y + (ch - ha) / 2.0f, (Uint8)(TEXT_SECONDARY * ca / 255));

    float x2 = x + cw + 40.0f;
    Uint8 br = 255, bg = 255, bb = 255, ba = 26;
    if (!strcmp(U.phase, "ready") && U.version[0]) br = 88, bg = 208, bb = 138, ba = 165;
    else if (!strcmp(U.phase, "checking")) br = 96, bg = 180, bb = 255, ba = 140;
    else if (!strcmp(U.phase, "error")) br = 244, bg = 186, bb = 78, ba = 150;
    r_shape(x2, y, cw, ch, 18, 16, 18, 26, (Uint8)(100 * ca / 255), 0, 1, 1);
    r_shape(x2, y, cw, ch, 18, br, bg, bb, (Uint8)(ba * ca / 255), 1.2f, 1, 1);
    if (t_lbl_new) draw_text(t_lbl_new, wln, hln, x2 + (cw - wln) / 2.0f, y + 11, (Uint8)(TEXT_SECONDARY * ca / 255));
    if (t_new) r_image(t_new, x2 + (cw - wn) / 2.0f, y + 36, (float)wn, (float)hn,
                       ba > 40 ? br : 255, ba > 40 ? bg : 255, ba > 40 ? bb : 255, ca, 0);
}

static void refresh_view(void)
{
    if (S.offscreen || S.away) return;
    if (S.sheet.open) {
        if (S.sheet.page == PAGE_UPDATES && update_view_dirty) page();
        else if (S.sheet.split && S.sheet.cat_page[S.sheet.cat] == PAGE_ABOUT && about_view_dirty) settings_again();
    }
    update_view_dirty = about_view_dirty = 0;
}

static void post(cJSON *object)
{
    char *json = cJSON_PrintUnformatted(object);
    cJSON_Delete(object);
    if (!json) return;
    pending = 1;
    generation++;
    getting = 0;
    net_post("/api/updates", json, TAG_UPDATE_ACTION);
    free(json);
    S.updates_poll = 0;
}

void updates_keep(void)
{
    if (!pending && !busy() && valid && !strcmp(U.phase, "ready") && shown_version[0]) {
        cJSON *object = cJSON_CreateObject();
        cJSON_AddStringToObject(object, "action", "keep");
        cJSON_AddStringToObject(object, "version", shown_version);
        snprintf(kept, sizeof kept, "%s", shown_version);
        post(object);
    }
    sheet_dismiss();
}

/* OK on Open Homebrew Channel. It has no link to one app's page, so it opens on its list, and a toast there says
 * what to press. The release isn't kept: its notice is back the next time Home+ starts, if it's still to install. */
void updates_channel(void)
{
    snprintf(kept, sizeof kept, "%s", shown_version);
    sheet_dismiss();
    launch(HBC_APP, T("Choose Home Max in the list, then press Update"));
}

void updates_open(int check)
{
    page();
    if (check && !pending && !busy()) {
        cJSON *object = cJSON_CreateObject();
        cJSON_AddStringToObject(object, "action", "check");
        post(object);
        snprintf(U.phase, sizeof U.phase, "checking");
        text_fmt(U.message, sizeof U.message, T("Checking for a newer release..."));
        page();
    }
}

void updates_action(Action act, int arg)
{
    (void)arg;
    if (act == ACT_UPDATE_KEEP) { updates_keep(); return; }
    if (act == ACT_UPDATE_CHECK) { updates_open(1); return; }
    if (act != ACT_UPDATE_AUTO || pending) return;
    int next = !S.updates_automatic;
    S.updates_automatic = next;
    if (S.sheet.open && S.sheet.split && !S.sheet.side && S.sheet.cat_page[S.sheet.cat] == PAGE_ABOUT) {
        for (int i = 0; i < S.sheet.n; i++)
            if (S.sheet.it[i].act == ACT_UPDATE_AUTO && S.sheet.it[i].toggle) S.sheet.it[i].on = next;
    }
    cJSON *object = cJSON_CreateObject();
    cJSON_AddStringToObject(object, "action", "automatic");
    cJSON_AddBoolToObject(object, "enabled", next);
    post(object);
}

void updates_result(Result *result)
{
    if (result->tag == TAG_UPDATES && result->generation != generation) return;
    int was_pending = pending;
    if (result->tag == TAG_UPDATES) getting = 0;
    else pending = 0;
    UpdateState old = U;
    cJSON *object = result->body ? cJSON_Parse(result->body) : NULL;
    valid = result->status == 200 && object && cJSON_IsTrue(cJSON_GetObjectItem(object, "returnValue"));
    if (valid) {
        memset(&U, 0, sizeof U);
#define FIELD(member, key) text(U.member, sizeof U.member, object, key)
        FIELD(version, "upstreamVersion"); FIELD(current, "currentVersion"); FIELD(phase, "phase");
        FIELD(title, "title"); FIELD(summary, "summary"); FIELD(message, "message");
#undef FIELD
        U.prompt = cJSON_IsTrue(cJSON_GetObjectItem(object, "prompt"));
        U.automatic = cJSON_IsTrue(cJSON_GetObjectItem(object, "automatic"));
        S.updates_automatic = U.automatic;
    } else {
        U.prompt = 0;
        snprintf(U.phase, sizeof U.phase, "error");
        text_fmt(U.message, sizeof U.message, "%s", object && jstr(object, "errorText")[0] ? jstr(object, "errorText") : T("The update service did not answer. Check again to retry."));
        if (result->tag == TAG_UPDATE_ACTION) { kept[0] = 0; toast(U.message, 5000); }
    }
    cJSON_Delete(object);
    S.updates_poll = SDL_GetTicks() + (busy() ? 1000 : 60000);
    if (was_pending || memcmp(&old, &U, sizeof U)) { updates_gen++; update_view_dirty = 1; }
    if (old.automatic != U.automatic) {
        if (S.sheet.open && S.sheet.split && S.sheet.cat_page[S.sheet.cat] == PAGE_ABOUT) {
            for (int i = 0; i < S.sheet.n; i++)
                if (S.sheet.it[i].act == ACT_UPDATE_AUTO && S.sheet.it[i].toggle) S.sheet.it[i].on = U.automatic;
        } else {
            about_view_dirty = 1;
        }
    }
    refresh_view();
}

void updates_tick(void)
{
    if (S.offscreen || S.away || S.setup != SETUP_DONE || !S.onboarded) return;
    refresh_view();
    Uint32 now = SDL_GetTicks();
    if (!pending && !getting && (!S.updates_poll || (Sint32)(now - S.updates_poll) >= 0)) {
        getting = 1;
        S.updates_poll = 0;
        net_get_json("/api/updates", TAG_UPDATES, 0, generation);
    }
    if (valid && U.prompt && !strcmp(U.phase, "ready") && strcmp(kept, U.version) && !pending && !S.sheet.open && !S.cc.open &&
        !S.recents.open && !S.moving && !S.launching && !S.ok_down && !S.idle_stage) page();
}
