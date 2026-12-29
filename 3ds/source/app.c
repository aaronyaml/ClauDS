#include "plat.h"
#include "net.h"
#include "doc.h"
#include "ui.h"
#include "sdcard.h"
#include "logo_data.h"
#include "icon_data.h"
#include "crypto.h"
#include "quirc/quirc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Color top_px[400 * 240], bot_px[320 * 240];
Canvas app_top = {400, 240, top_px, 0, 0, 400, 240}, app_bot = {320, 240, bot_px, 0, 0, 320, 240};
int app_dirty = 1;
#define T (&app_top)
#define B (&app_bot)
#define VERSION "0.8.0"
#define BUILD "16" /* the same as RemasterVersion in app.rsf: the bridge offers an update when it has a higher one */
#define OWN_TITLE 0x000400000FC1D500ull
#define ELL "\xe2\x80\xa6"

/* ---- state ---- */
enum { S_CONNECT, S_LIST, S_PROJECTS, S_CHAT, S_TALK, S_SETTINGS, S_CAMERA, S_SCAN, S_PAIR };
static int screen = S_CONNECT;
static uint32_t now_ms;
typedef struct { char role; char *text; size_t n, cap; Doc doc; int kind; char id[24]; int iw, ih; uint16_t *px; int asked, stale; } Msg;
static Msg *msgs; static int nmsg, capmsg;
typedef struct { char *id, *title, *sub, *preview; int running, chat; /* not a Code session */ } Item;
static Item items[200]; static int nitem, sel, list_scroll, list_loaded; static char *list_buf;
static char *proj[80]; static int nproj, proj_loaded; static char *proj_buf;
static int displaced; /* another console took over; wait for the user before reconnecting */
static char chat_id[40], chat_title[80], chat_model[24], chat_mode[24], chat_effort[16]; static int chat_code, running, sending;
static char draft[4000], unsent[4000], status[96]; static uint32_t status_until;
static char bridge_name[48]; static int has_stt, has_tts;
static int scroll, follow = 1;
static char steps[5][96]; static int nsteps;
/* A card needs an answer before anything else can happen. */
enum { C_NONE, C_PERMIT, C_QUESTION, C_FILE };
typedef struct { int kind; char id[48]; char *buf; const char *title, *detail; char *body; Doc doc;
    int nopt, multi, cur; const char *lab[12], *desc[12]; int on[12];
    char op[8]; const char *path; const char *data; size_t dn; char own[600]; } Card;
#define MAXC 8
static Card cards[MAXC]; static int ncard, card_scroll; static uint32_t card_t;
/* An SD card job the user has allowed. It runs a little each frame, and the first card stays up to show how far it is. */
enum { J_NONE, J_SHOW, J_RUN, J_WRITE, J_MOD /* a mod's files are arriving, or a game's are leaving */ }; static int job; static size_t job_done; static uint32_t job_t, quit_at;

static void toast(const char *s) { snprintf(status, sizeof status, "%s", s); status_until = now_ms + 4000; app_dirty = 1; }

/* ---- options the user can cycle through; the first value is always the default ---- */
typedef struct { const char *key, *name; int n; const char *val[5], *label[5], *help[5]; char *cur; int code_only; } Opt;
static const Opt OPT[] = {
    {"mode", "Mode", 3, {"", "acceptEdits", "plan"}, {"Ask first", "Auto edits", "Plan only"}, {
        "Claude asks here before it changes a file or runs a command.",
        "Claude edits files in the project without asking. Most commands still need your OK.",
        "Claude reads and works out a plan, and changes nothing until you approve it."}, chat_mode, 1},
    {"model", "Model", 5, {"", "haiku", "sonnet", "opus", "fable"}, {"Default", "Haiku", "Sonnet", "Opus", "Fable"}, {
        "Whatever Claude Code is set to use on the bridge.", "Quickest, and lightest on your usage limits. Good for talk mode.",
        "A good balance of speed and skill.", "Stronger on hard problems, and uses your limits faster.", "The most capable, and uses your limits fastest. Your plan may not include it."}, chat_model, 0},
    {"effort", "Effort", 4, {"", "low", "medium", "high"}, {"Default", "Low", "Medium", "High"}, {
        "The model's own setting.", "Answers sooner, thinks less.", "A middle ground.", "Thinks longer before answering."}, chat_effort, 0},
};
static int opt_i(const Opt *o) { for (int i = 0; i < o->n; i++) if (!strcmp(o->val[i], o->cur)) return i; return 0; }
static void opt_step(const Opt *o, int d) {
    if (running) { toast("Wait for Claude to finish first"); return; }
    int i = (opt_i(o) + d + o->n) % o->n; strcpy(o->cur, o->val[i]); net_sendf('M', 2, o->key, o->val[i]); app_dirty = 1;
    if (o == OPT && screen == S_CHAT) toast(i == 0 ? "Claude asks before each change" : i == 1 ? "Claude edits files without asking" : "Claude plans, and changes nothing");
}
static int photos; /* attached to the next message */
static uint16_t *cam_view, *cam_shot; static int cam_selfie, set_sel;

/* ---- messages ---- */
static void msg_free(Msg *m) { free(m->text); free(m->px); doc_free(&m->doc); }
static void msgs_clear(void) { for (int i = 0; i < nmsg; i++) msg_free(msgs + i); nmsg = 0; scroll = 0; follow = 1; nsteps = 0; }
#define TW 384
static void msg_layout(Msg *m) {
    if (m->role == 'i') { m->doc.h = m->ih + 6; return; }
    doc_layout(&m->doc, m->text, m->role == 'a' ? DOC_MARKDOWN : m->role == 't' || m->role == 'n' ? DOC_NOTE : m->role == 'e' ? DOC_ERR : DOC_UI, m->role == 'u' ? TW - 40 : TW);
}
static Msg *msg_add(char role, const char *t) {
    if (nmsg == capmsg) { int c = capmsg ? capmsg * 2 : 64; Msg *q = realloc(msgs, c * sizeof *q); if (!q) return NULL; msgs = q; capmsg = c; }
    Msg *m = msgs + nmsg; memset(m, 0, sizeof *m); m->role = role; m->n = strlen(t); m->cap = m->n + 256; m->text = malloc(m->cap);
    if (!m->text) return NULL;
    memcpy(m->text, t, m->n + 1); nmsg++;
    if (role == 'i') { char alt[8]; if (sscanf(t, "%23s %d %d%7c", m->id, &m->iw, &m->ih, alt) < 3 || m->iw < 1 || m->ih < 1 || m->iw > 400 || m->ih > 240) m->iw = m->ih = 1; }
    msg_layout(m); app_dirty = 1; return m;
}
static void msg_append(const char *t) {
    Msg *m = nmsg ? msgs + nmsg - 1 : NULL; size_t l = strlen(t);
    if (!m || m->role != 'a') { msg_add('a', t); return; }
    if (m->n + l + 1 > m->cap) { size_t c = (m->n + l) * 2 + 256; char *q = realloc(m->text, c); if (!q) return; m->text = q; m->cap = c; }
    memcpy(m->text + m->n, t, l + 1); m->n += l; m->stale = 1; app_dirty = 1;
}
/* ---- tool steps: a run of them shows as one line, like "Read a file, ran 5 commands" ---- */
static int show_steps;
static const struct { const char *pre, *one, *many; int uniq; } KIND[] = {
    {"$ ", "ran a command", "ran %d commands", 0}, {"Reading the 3DS", "read the 3DS app guide", "read the 3DS app guide", 0}, {"Reading ", "read a file", "read %d files", 1},
    {"Editing ", "edited a file", "edited %d files", 1}, {"Writing ", "wrote a file", "wrote %d files", 1}, {"Searching the web", "searched the web", "searched the web %d times", 0},
    {"Searching for", "searched the project", "searched the project %d times", 0}, {"Opening ", "opened a web page", "opened %d web pages", 1}, {"Helper", "used a helper", "used %d helpers", 0},
    {"Looking at the SD", "looked at the SD card", "looked at the SD card", 0}, {"Checking which apps", "checked the installed apps", "checked the installed apps", 0}, {"Asking about", "used the SD card", "used the SD card %d times", 0}, {"", "used a tool", "used %d tools", 0}};
#define NKIND (int)(sizeof KIND / sizeof *KIND)
static int kind_of(const char *t) { int k = 0; while (strncmp(t, KIND[k].pre, strlen(KIND[k].pre))) k++; return k; }
/* Sums up the steps among messages a to b-1, in the order they first happened. */
static void summary(int a, int b, char *o, size_t cap) {
    int cnt[NKIND] = {0}, ord[NKIND], no = 0; size_t n = 0; o[0] = 0;
    for (int i = a; i < b; i++) {
        if (msgs[i].role != 't') continue;
        int k = kind_of(msgs[i].text), dup = 0;
        if (KIND[k].uniq) for (int j = i - 1; j >= a && !dup; j--) dup = msgs[j].role == 't' && !strcmp(msgs[j].text, msgs[i].text); /* the same file twice is one file */
        if (dup) continue;
        if (!cnt[k]++) ord[no++] = k;
    }
    for (int i = 0; i < no && n < cap; i++) { if (i) n += snprintf(o + n, cap - n, ", "); if (n < cap) n += snprintf(o + n, cap - n, cnt[ord[i]] > 1 ? KIND[ord[i]].many : KIND[ord[i]].one, cnt[ord[i]]); }
    if (o[0] >= 'a' && o[0] <= 'z') o[0] -= 32;
}
static int step_head(int i) { return msgs[i].role == 't' && (!i || msgs[i-1].role != 't'); }
static int step_end(int i) { while (i < nmsg && msgs[i].role == 't') i++; return i; }
#define SUMH 17
static int gap(int i) { return !i || (msgs[i].role == 't' && msgs[i-1].role == 't') ? 0 : 9; }
static int mh(Msg *m) { if (m->role == 't') return (step_head(m - msgs) ? SUMH : 0) + (show_steps ? m->doc.h : 0); return m->doc.h + (m->role == 'u' ? 12 : 0); }
static int total_h(void) { int h = 6; for (int i = 0; i < nmsg; i++) h += gap(i) + mh(msgs + i); return h + 8; }
static void layout_stale(void) { for (int i = nmsg - 1; i >= 0 && i >= nmsg - 40; i--) if (msgs[i].stale) { msgs[i].stale = 0; msg_layout(msgs + i); } }
static void step(const char *s) {
    if (nsteps == 5) { memmove(steps, steps + 1, sizeof steps[0] * 4); nsteps = 4; }
    snprintf(steps[nsteps++], sizeof steps[0], "%s", s); app_dirty = 1;
}

/* ---- talk mode ---- */
enum { TK_IDLE, TK_LISTEN, TK_THINK, TK_SPEAK };
static int tk, tk_done, dictating; static uint32_t tk_t;
#define REC_MAX (MIC_RATE * 60)
static int16_t *rec; static int nrec, level, rec_first;
static int noise, voiced, silent, heard;
typedef struct Snd { struct Snd *next; int n; int16_t pcm[]; } Snd;
static Snd *q_head, *q_tail;
static void snd_clear(void) { plat_play_stop(); while (q_head) { Snd *s = q_head; q_head = s->next; free(s); } q_tail = NULL; }
static int rec_start(void) {
    if (!rec) rec = malloc(REC_MAX * 2);
    nrec = level = voiced = silent = heard = rec_first = 0; noise = 200;
    if (!rec || !plat_mic_start()) { toast("The microphone isn't available"); return 0; }
    return 1;
}
static void rec_send(char mode, int from) {
    plat_mic_stop(); int n = nrec - from; char *b = malloc(n * 2 + 1);
    if (b) { b[0] = mode; memcpy(b + 1, rec + from, n * 2); net_send('V', b, n * 2 + 1); free(b); }
    free(rec); rec = NULL; /* 2 MB, only held while recording */
}
/* Reads new samples. Returns 1 once the speaker has clearly finished. */
static int rec_tick(void) {
    static int16_t t[4096]; int n = plat_mic_read(t, 4096), end = 0;
    if (nrec + n > REC_MAX) n = REC_MAX - nrec;
    if (n > 0) {
        memcpy(rec + nrec, t, n * 2); nrec += n; int64_t e = 0, m = 0;
        for (int i = 0; i < n; i++) m += t[i];
        m /= n; for (int i = 0; i < n; i++) e += (t[i] - m) * (int64_t)(t[i] - m);
        e /= n; int r = 0; while ((int64_t)(r + 1) * (r + 1) <= e) r += r < 256 ? 1 : 16;
        level = (level * 2 + r) / 3; int th = noise * 5 / 2; if (th < 350) th = 350;
        if (r > th) { voiced += n; silent = 0; } else { silent += n; if (!heard) { voiced = 0; noise += (r - noise) / 16; if (noise < 40) noise = 40; } }
        if (!heard && voiced > MIC_RATE / 8) { heard = 1; rec_first = nrec - voiced - MIC_RATE / 2; if (rec_first < 0) rec_first = 0; }
        if (heard && silent > MIC_RATE * 11 / 10) end = 1;
        app_dirty = 1;
    }
    if (nrec >= REC_MAX) end = 1;
    /* While nobody has spoken, keep only the last few seconds. */
    if (!heard && nrec > MIC_RATE * 8) { int k = MIC_RATE * 2; memmove(rec, rec + nrec - k, k * 2); nrec = k; }
    return end;
}
static void talk_listen(void) { snd_clear(); tk_t = now_ms; tk = rec_start() ? TK_LISTEN : TK_IDLE; app_dirty = 1; }
static void talk_stop(void) { plat_mic_stop(); snd_clear(); tk = TK_IDLE; free(rec); rec = NULL; app_dirty = 1; }
static void talk_tick(void) {
    if (tk == TK_LISTEN) {
        int end = rec_tick();
        if (end) { rec_send('1', rec_first); tk = TK_THINK; tk_done = 0; app_dirty = 1; }
        else if (!heard && now_ms - tk_t > 30000) talk_stop();
    } else if (tk == TK_THINK || tk == TK_SPEAK) {
        if (!plat_playing()) {
            if (q_head) { Snd *s = q_head; q_head = s->next; if (!q_head) q_tail = NULL; plat_play(s->pcm, s->n); free(s); tk = TK_SPEAK; tk_t = now_ms; app_dirty = 1; }
            else if (tk_done && !ncard) { if (now_ms - tk_t > 350) talk_listen(); }
            else if (tk == TK_SPEAK) { tk = TK_THINK; app_dirty = 1; }
        } else tk_t = now_ms;
    }
}

/* ---- cards ---- */
static void card_pop(void) {
    if (!ncard) return;
    job = J_NONE;
    free(cards[0].buf); free(cards[0].body); doc_free(&cards[0].doc);
    memmove(cards, cards + 1, sizeof cards[0] * --ncard); card_scroll = 0; card_t = now_ms; app_dirty = 1;
}
static void cards_drop(int files_too) { /* the bridge re-sends whatever is still open */
    for (int i = 0; i < ncard; ) {
        if ((cards[i].kind == C_FILE && !files_too) || (!i && job)) { i++; continue; } /* a job that has started is finished, even if the link drops */
        free(cards[i].buf); free(cards[i].body); doc_free(&cards[i].doc);
        memmove(cards + i, cards + i + 1, sizeof cards[0] * (--ncard - i));
    }
    card_scroll = 0; app_dirty = 1;
}
static Card *card_new(int kind, const char *id, const char *data, size_t n) {
    if (ncard == MAXC) return NULL;
    Card *c = cards + ncard; memset(c, 0, sizeof *c); c->kind = kind; snprintf(c->id, sizeof c->id, "%s", id);
    if (!(c->buf = malloc(n + 1))) return NULL;
    memcpy(c->buf, data, n); c->buf[n] = 0;
    if (!ncard++) { card_t = now_ms; card_scroll = 0; }
    app_dirty = 1; return c;
}
static void file_reply(const char *id, int ok, const char *data, size_t n) {
    size_t l = strlen(id); char *b = malloc(l + 3 + n); if (!b) return;
    memcpy(b, id, l + 1); b[l+1] = ok ? '1' : '0'; b[l+2] = 0; memcpy(b + l + 3, data, n); net_send('F', b, l + 3 + n); free(b);
}
static void file_say(const char *id, int ok, const char *m) { file_reply(id, ok, m, strlen(m)); }
static void card_answer(int yes) {
    Card *c = cards;
    if (c->kind == C_PERMIT) net_sendf('A', 2, c->id, yes ? "1" : "0");
    else if (c->kind == C_FILE) {
        if (yes) { job = J_SHOW; job_done = 0; app_dirty = 1; return; }
        file_say(c->id, 0, "The user said no on the console.");
    }
    card_pop();
}
static int is_app(const char *path) { size_t l = strlen(path); return l > 5 && !strcasecmp(path + l - 5, ".3dsx"); }
static void mod_stop(const char *why) { sd_mod_end(); sd_take_end(); toast(why); card_pop(); }
static int taking(void) { return !strcmp(cards[0].op, "modtake"); }
static const char *mod_note(void) { int on = sd_mod_enabled(); return on == 1 ? "Luma's game patching is on, so the game will use it next time it starts." : on ? "It couldn't tell if Luma's game patching is on. The user can check: hold SELECT while turning the console on, and tick \"Enable game patching\"." : "Luma's game patching is OFF, so it won't do anything yet. The user must hold SELECT while turning the console on, tick \"Enable game patching\", and press START to save."; }
static void mod_data(const char *id, const char *title, const char *d, size_t n) {
    if (job != J_MOD || taking() || strcmp(cards[0].path, title)) { file_say(id, 0, "The install was stopped on the console or timed out. Nothing was changed."); return; }
    const char *e; job_t = now_ms; app_dirty = 1; if (!sd_mod_data(d, n, &job_done, &e)) { file_say(id, 1, ""); return; }
    file_say(id, !e, e ? e : mod_note()); mod_stop(e ? e : sd_mod_enabled() ? "Mod installed" : "Mod installed, but game patching is off");
}
static void take_data(const char *id, const char *root) {
    if (job != J_MOD || !taking() || strcmp(cards[0].path, root)) { file_say(id, 0, "The copy was stopped on the console or timed out."); return; }
    static char b[256 << 10]; const char *e; size_t n; int end = sd_take_data(b, sizeof b, &n, &job_done, &e); job_t = now_ms; app_dirty = 1;
    if (e) file_say(id, 0, e); else file_reply(id, 1, b, n);
    if (end) mod_stop(e ? e : "Copied to your computer");
}
static void job_tick(void) {
    Card *c = cards; const char *e = NULL; int up = !strcmp(c->op, "update"), w = up || !strcmp(c->op, "write");
    if (job == J_SHOW) { job = J_RUN; return; } /* one frame first, so the screen says what's happening */
    if (job == J_MOD) { if (net_state != NET_READY || now_ms - job_t > 30000) mod_stop(taking() ? "The copy didn't finish" : "The mod didn't all arrive. Nothing changed"); return; }
    if (taking()) { char *z; if ((e = sd_take_start(c->path, c->data, &z, &c->dn))) { file_say(c->id, 0, e); mod_stop(e); return; } file_say(c->id, 1, z); free(z); if (c->dn) { job = J_MOD; job_t = now_ms; app_dirty = 1; } else mod_stop("Copied to your computer"); return; }
    if (!strcmp(c->op, "mods")) { if ((e = sd_mod_start(c->path, c->data))) { file_say(c->id, 0, e); mod_stop(e); } else { file_say(c->id, 1, ""); job = J_MOD; job_t = now_ms; app_dirty = 1; } return; }
    if (!strncmp(c->op, "mod", 3)) { int off = !strcmp(c->op, "modoff"); e = off ? sd_mod_off(c->path) : sd_mod_back(c->path); file_say(c->id, !e, e ? e : off ? "Done. The mods are in the backup folder and can be put back." : mod_note()); toast(e ? e : off ? "Mods removed (backup kept)" : "Earlier mods are back"); card_pop(); return; }
    if (job == J_RUN && w) { if (!(e = up ? plat_update_start(c->data, c->dn) : sd_write_start(c->path, c->data, c->dn))) { job = J_WRITE; return; } }
    else if (job == J_WRITE) {
        uint32_t t = plat_ms(); int end; while (!(end = up ? plat_update_step(&job_done, &e) : sd_write_step(32768, &job_done, &e)) && plat_ms() - t < 40) { }
        if (!end) { if (now_ms - job_t > 120) { job_t = now_ms; app_dirty = 1; } return; }
    }
    if (up) { file_say(c->id, !e, e ? e : "Updated."); toast(e ? e : "Updated. Starting the new version" ELL); if (!e) quit_at = now_ms + 1500; }
    else if (!strcmp(c->op, "read")) {
        size_t n = 0; char *d = sd_read(c->path, &n, 4u << 20);
        if (d) file_reply(c->id, 1, d, n); else file_say(c->id, 0, "Couldn't read that file (4 MB is the most).");
        free(d);
    } else {
        if (!w) e = sd_delete(c->path);
        file_say(c->id, !e, e ? e : "Done."); toast(e ? e : !w ? "Deleted (backup kept)" : is_app(c->path) ? "Installed. It's in the Homebrew Launcher" : "Saved to the SD card");
    }
    card_pop();
}
/* The list of installed apps, built one title a frame so the screen never stops. */
static char *apps_buf, apps_id[48]; static size_t apps_n;
static void apps_end(void) { free(apps_buf); apps_buf = NULL; apps_n = 0; }
static void apps_tick(void) {
    char l[400] = ""; int more = plat_apps_next(l, sizeof l); size_t k = strlen(l);
    if (k) { char *q = realloc(apps_buf, apps_n + k + 1); if (q) { apps_buf = q; memcpy(q + apps_n, l, k + 1); apps_n += k; } }
    if (!more) { file_reply(apps_id, 1, apps_buf, apps_n); apps_end(); }
}
static void card_choose(void) {
    Card *c = cards; size_t n = strlen(c->id) + 1; char b[4200]; memcpy(b, c->id, n);
    for (int i = 0; i < c->nopt; i++) if (c->multi ? c->on[i] : i == c->cur) { size_t l = strlen(c->lab[i]) + 1; if (n + l < sizeof b) { memcpy(b + n, c->lab[i], l); n += l; } }
    net_send('U', b, n - 1); card_pop();
}
static void card_other(void) {
    if (cards[0].own[0]) { net_sendf('U', 2, cards[0].id, cards[0].own); card_pop(); return; }
    char t[600] = ""; if (plat_keyboard(t, sizeof t, "Your answer", 0) && t[0]) { net_sendf('U', 2, cards[0].id, t); card_pop(); }
    card_t = plat_ms(); app_dirty = 1;
}
static void human(char *o, size_t cap, long n) { if (n < 1024) snprintf(o, cap, "%ld bytes", n); else if (n < 1 << 20) snprintf(o, cap, "%ld KB", (n + 512) >> 10); else snprintf(o, cap, "%ld.%ld MB", n >> 20, (n * 10 >> 20) % 10); }
/* Which title an installer file is for, or 0. This is the ID the system will install it under. */
static uint64_t cia_title(const uint8_t *d, size_t n) {
    #define LE(o) ((uint32_t)d[o] | (uint32_t)d[(o)+1] << 8 | (uint32_t)d[(o)+2] << 16 | (uint32_t)d[(o)+3] << 24)
    #define UP(x) (((uint64_t)(x) + 63) & ~63ull)
    if (n < 0x2020 || LE(0) != 0x2020) return 0;
    uint64_t o = UP(0x2020) + UP(LE(8)) + UP(LE(12)); if (o + 0x1E0 > n || d[o] || d[o+1] != 1 || d[o+2] || d[o+3] != 4) return 0;
    uint64_t t = 0; for (int i = 0; i < 8; i++) t = t << 8 | d[o + 0x18C + i]; return t;
    #undef LE
    #undef UP
}
static void file_request(char *d, size_t n) { /* id, op, path, reason, data... */
    char *id = d, *end = d + n, *op = id + strlen(id) + 1; if (op >= end) return;
    char *path = op + strlen(op) + 1; if (path >= end) return;
    char *why = path + strlen(path) + 1; if (why > end) return;
    char *data = why + strlen(why) + 1; size_t dn = data <= end ? end - data : 0;
    if (!strcmp(op, "apps")) { /* names only, so it doesn't ask */
        if (apps_buf) { file_say(id, 0, "Already looking, try again in a moment."); return; }
        if (!plat_apps_start() || !(apps_buf = calloc(1, 1))) { file_say(id, 0, "The console wouldn't say what's installed."); return; }
        apps_n = 0; snprintf(apps_id, sizeof apps_id, "%s", id); return;
    }
    if (!strcmp(op, "list")) {
        if (!sd_can_read(path)) { file_say(id, 0, "That path isn't allowed."); return; }
        size_t l; char *o = sd_list(path, &l); if (o) file_reply(id, 1, o, l); else { char m[100] = "No such folder."; if (*path != '/' && plat_game_err && strncasecmp(path, "nand:", 5) && strncasecmp(path, "twl:", 4)) snprintf(m, sizeof m, "The console wouldn't open that game's files (%s).", plat_game_err); file_say(id, 0, m); } free(o); return;
    }
    if (!strcmp(op, "update")) { /* path is the version */
        if (!plat_can_update()) { file_say(id, 0, "Only the HOME Menu version can update itself."); return; }
        if (cia_title((const uint8_t *)data, dn) != OWN_TITLE) { file_say(id, 0, "That isn't a ClauDS update."); return; }
        Card *c = card_new(C_FILE, id, d, n); if (!c) { file_say(id, 0, "Too many requests are already waiting."); return; }
        char a[24]; human(a, sizeof a, dn); snprintf(c->op, sizeof c->op, "update"); c->path = c->buf + (path - d); c->data = c->buf + (data - d); c->dn = dn; c->title = "Update ClauDS?";
        if (!(c->body = malloc(400))) { card_pop(); return; }
        snprintf(c->body, 400, "Version %.20s is ready. This console has " VERSION ".\n\nIt installs over this one, then ClauDS starts again. Your pairing is kept.%s%.100s\n\nSize: %s", c->path, *why ? "\n\n" : "", why, a);
        c->detail = c->body; doc_layout(&c->doc, c->body, DOC_UI, 372); return;
    }
    if (!strcmp(op, "patching")) { file_say(id, 1, mod_note()); return; }
    if (!strcmp(op, "moddata")) { mod_data(id, path, data, dn); return; }
    if (!strcmp(op, "takedata")) { take_data(id, path); return; }
    if (!strcmp(op, "modtake")) { /* path is game:/ or update:/ and a title ID; the data lists the files */
        const char *t = strchr(path, '/'), *l = data <= end ? data : "", *e = NULL; size_t total = 0; int files = 0; char *z; char probe[64]; snprintf(probe, sizeof probe, "%s/", path);
        if (!t || !sd_is_game(t + 1) || t[17] || !sd_can_read(probe)) e = "That isn't a game or app whose files can be copied.";
        else if (job == J_MOD) e = "Something else is being copied. Try again when it's done.";
        else if (!(e = sd_take_start(path, l, &z, &total))) { free(z); sd_take_end(); }
        if (e) { file_say(id, 0, e); return; }
        Card *c = card_new(C_FILE, id, d, n); if (!c) { file_say(id, 0, "Too many requests are already waiting."); return; }
        snprintf(c->op, sizeof c->op, "%s", op); c->path = c->buf + (path - d); c->data = c->buf + (l - d); c->dn = total; c->title = "Copy a game's files?";
        if (!plat_title_name(strtoull(t + 1, NULL, 16), c->own, sizeof c->own)) snprintf(c->own, sizeof c->own, "Not found on this console");
        for (const char *s = c->data; *s; s++) files += *s == '\n';
        size_t cap = strlen(why) + 6000, k; char a[24]; human(a, sizeof a, total); if (!(c->body = malloc(cap))) { card_pop(); return; }
        k = snprintf(c->body, cap, "%s\n%s\n\n%s%s%sClaude gets a copy on your computer to work from. Nothing on the console changes.\n\n%d file%s, %s:\n", c->own, t + 1, *why ? "Claude's reason: " : "", why, *why ? "\n\n" : "", files, files == 1 ? "" : "s", a);
        const char *s = c->data; for (int i = 0; *s && i < 20; i++) { const char *q = strchr(s, '\n'); k += snprintf(c->body + k, cap - k, "%.*s\n", (int)(q - s - 1), s + 1); s = q + 1; }
        if (files > 20) snprintf(c->body + k, cap - k, "and %d more", files - 20);
        c->detail = c->body; doc_layout(&c->doc, c->body, DOC_UI, 372); return;
    }
    int in = !strcmp(op, "mods"), off = !strcmp(op, "modoff"); /* path is the title ID */
    if (in || off || !strcmp(op, "modback")) {
        int files = 0, code = 0; size_t total = 0; const char *e = in ? sd_mod_check(path, data <= end ? data : "", &files, &total, &code) : sd_is_game(path) && !path[16] ? NULL : "That isn't a game or app that can have mods.";
        if (e) { file_say(id, 0, e); return; }
        Card *c = card_new(C_FILE, id, d, n); if (!c) { file_say(id, 0, "Too many requests are already waiting."); return; }
        char a[24], live[40]; human(a, sizeof a, total); snprintf(live, sizeof live, "/luma/titles/%s", path); int had = sd_exists(live, NULL);
        snprintf(c->op, sizeof c->op, "%s", op); c->path = c->buf + (path - d); c->data = data <= end ? c->buf + (data - d) : ""; c->dn = total;
        if (!plat_title_name(strtoull(path, NULL, 16), c->own, sizeof c->own)) snprintf(c->own, sizeof c->own, "Not found on this console");
        c->title = in ? had ? "Replace a game's mods?" : "Install a mod?" : off ? "Remove a game's mods?" : "Put earlier mods back?";
        size_t cap = strlen(why) + 6000, l; if (!(c->body = malloc(cap))) { card_pop(); return; }
        l = snprintf(c->body, cap, "%s\n%s\n\n%s%s%s", c->own, path, *why ? "Claude's reason: " : "", why, *why ? "\n\n" : "");
        if (in) {
            l += snprintf(c->body + l, cap - l, "%s%s%d file%s, %s:\n", code ? "This mod runs its own code in the game, so only allow it if you trust where it came from.\n\n" : "", had ? "It replaces every mod this game has now. Those are kept in /3ds/ClauDS/backup.\n\n" : "", files, files == 1 ? "" : "s", a);
            const char *p = c->data; for (int i = 0; *p && i < 20; i++) { const char *t = strchr(p, '\t') + 1, *q = strchr(t, '\n'); l += snprintf(c->body + l, cap - l, "%.*s\n", (int)(q - t), t); p = q + 1; }
            if (files > 20) snprintf(c->body + l, cap - l, "and %d more", files - 20);
        } else snprintf(c->body + l, cap - l, "%s", off ? "Patches, replaced files, cheats and language settings for this game all move to /3ds/ClauDS/backup. The game and its saves aren't touched." : had ? "The newest set in /3ds/ClauDS/backup swaps places with what this game has now. The game and its saves aren't touched." : "The newest set in /3ds/ClauDS/backup goes back in place. The game and its saves aren't touched.");
        c->detail = c->body; doc_layout(&c->doc, c->body, DOC_UI, 372); return;
    }
    int w = !strcmp(op, "write"), del = !strcmp(op, "delete"), rd = !strcmp(op, "read");
    if (!w && !del && !rd) { file_say(id, 0, "This version of ClauDS can't do that."); return; }
    if (rd ? !sd_can_read(path) : !sd_can_write(path)) { file_say(id, 0, rd ? "That file is off limits." : "ClauDS only writes inside /3ds, /Themes, /Splashes and one game's own mod folders on the SD card, and never to its own folder. Internal storage is read-only."); return; }
    Card *c = card_new(C_FILE, id, d, n); if (!c) { file_say(id, 0, "Too many requests are already waiting."); return; }
    long old = 0; int ex = sd_exists(path, &old); char a[24], b[24]; human(a, sizeof a, dn); human(b, sizeof b, old);
    snprintf(c->op, sizeof c->op, "%s", op); c->path = c->buf + (path - d); c->data = c->buf + (data - d); c->dn = dn;
    size_t pl = strlen(path); int app = w && is_app(path);
    c->title = rd ? *path == '/' ? "Read a file from your SD card?" : sd_is_game(strchr(path, '/') + 1) ? "Copy a file from a game?" : "Read from internal storage?" : del ? "Delete a file?" : app ? (ex ? "Update an app?" : "Install a new app?") : ex ? "Replace a file?" : "Add a file?";
    c->body = malloc(pl + strlen(why) + 400); if (!c->body) { card_pop(); return; }
    sprintf(c->body, "%s\n\n%s%s%s%s%s", path, *why ? "Claude's reason: " : "", why, *why ? "\n\n" : "",
        rd ? "Claude will be able to see what's in it. Size: " : del ? "A backup is kept in /3ds/ClauDS/backup. Size: " : ex ? "The old version is kept in /3ds/ClauDS/backup. New size: " : "Size: ", rd || del ? b : a);
    if (rd && *path != '/' && !sd_is_game(strchr(path, '/') + 1)) strcat(c->body, "\n\nThis is the console's own storage. ClauDS can read it but never change it.");
    if (w && sd_is_mod(path)) strcat(c->body, "\n\nThis changes how one game runs, so only allow it if you trust where it came from.");
    if (app) strcat(c->body, "\n\nApps can do anything on your console, so only allow ones you asked for.");
    c->detail = c->body; doc_layout(&c->doc, c->body, DOC_UI, 372);
}

/* ---- network ---- */
static char *split(char **p, char *end) { char *s = *p; if (s > end) return ""; *p = s + strlen(s) + 1; return s; }
static int del_chat; static char del_id[40], del_title[80]; /* the chat you're being asked about deleting */
static int save_config(void); static void change_key(void); static void forget_pairing(const char *said); static int key_asked, unpair_ask; static uint32_t unpair_t;
static void ask_list(void) { net_sendf('L', 2, "code", "all"); /* sessions, and any chats kept from before or sent from claude.ai */ }
static void go(int s) { screen = s; app_dirty = 1; }
static void open_chat(const char *id) { char b[40]; snprintf(b, sizeof b, "%s", id); net_sendf('O', 1, b); }
/* How much of each Claude limit is used: the session, the week, and any model with its own. The bridge sends them, or none if it can't tell. */
typedef struct { char name[24], note[32]; int pct; } Use;
static Use use[4]; static int nuse;
void net_on_frame(char type, char *d, size_t n) {
    char *p = d, *end = d + n; app_dirty = 1;
    switch (type) {
    case 1: nuse = 0; if (key_asked == 2) toast("This console has a new key"); key_asked = 0;
        if (net_v2 && !net_pinned) { net_pinned = 1; save_config(); }
        net_sendf('H', 3, "1", BUILD, plat_can_update() ? "cia" : "3dsx"); if (chat_id[0]) open_chat(chat_id); ask_list(); if (screen == S_CONNECT) go(chat_id[0] ? S_CHAT : S_LIST); break;
    case 'I': snprintf(bridge_name, sizeof bridge_name, "%s", split(&p, end)); has_stt = *split(&p, end) == '1'; has_tts = *split(&p, end) == '1'; break;
    case 'l': {
        char *q = malloc(n + 1); if (!q) break;
        memcpy(q, d, n + 1); free(list_buf); list_buf = q; p = q; end = q + n; nitem = 0; list_loaded = 1;
        while (p < end && nitem < 200) { Item *i = items + nitem++; i->id = split(&p, end); i->title = split(&p, end); i->sub = split(&p, end); i->preview = split(&p, end); const char *f = split(&p, end); i->running = *f == '1'; i->chat = *f && f[1] == 'h'; }
        if (sel > nitem) sel = nitem;
        break; }
    case 'p': { char *q = malloc(n + 1); if (!q) break; memcpy(q, d, n + 1); free(proj_buf); proj_buf = q; p = q; end = q + n; nproj = 0; proj_loaded = 1; while (p < end && nproj < 80) proj[nproj++] = split(&p, end); if (screen == S_PROJECTS && !sel && nproj) sel = 1; break; }
    case 'o': msgs_clear(); cards_drop(0); snprintf(chat_id, sizeof chat_id, "%s", split(&p, end)); snprintf(chat_title, sizeof chat_title, "%s", split(&p, end));
        chat_code = *split(&p, end) == 'c'; snprintf(chat_model, sizeof chat_model, "%s", split(&p, end)); snprintf(chat_mode, sizeof chat_mode, "%s", split(&p, end)); snprintf(chat_effort, sizeof chat_effort, "%s", split(&p, end)); photos = atoi(split(&p, end)); running = 0; sending = 0; if (screen != S_TALK && screen != S_SETTINGS && screen != S_CAMERA) go(S_CHAT); break;
    case 'h': if (n > 1) { if (*d == 't') step(d + 1); msg_add(*d, d + 1); } break;
    case 'm': snprintf(chat_mode, sizeof chat_mode, "%s", d); break;
    case 'c': photos = atoi(d); break;
    case 'T': snprintf(chat_title, sizeof chat_title, "%s", d); break;
    case 'r': running = *d == '1'; sending = 0;
        if (unsent[0]) { /* did the bridge get the last message? If not, hand it back as a draft. */
            int got = 0; for (int i = nmsg - 1; i >= 0 && i > nmsg - 12; i--) if (msgs[i].role == 'u' && !strcmp(msgs[i].text, unsent)) got = 1;
            if (!got && !draft[0]) { memcpy(draft, unsent, sizeof draft); toast("That message didn't send"); } unsent[0] = 0;
        } break;
    case 'd': msg_append(d); break;
    case 't': msg_add('t', d); step(d); break;
    case 's': nsteps = 0; break; /* a new turn has begun */
    case 'i': msg_add('i', d); break;
    case 'b': { char *id = split(&p, end); size_t l = p <= end ? end - p : 0;
        for (int i = 0; i < nmsg; i++) if (msgs[i].role == 'i' && !strcmp(msgs[i].id, id) && !msgs[i].px && l == (size_t)msgs[i].iw * msgs[i].ih * 2) { if ((msgs[i].px = malloc(l))) memcpy(msgs[i].px, p, l); }
        break; }
    case 'q': { char *id = split(&p, end); Card *c = card_new(C_PERMIT, id, d, n); if (!c) break;
        size_t o = p - d; c->title = c->buf + (o <= n ? o : n); split(&p, end); o = p - d; c->detail = c->buf + (o <= n ? o : n); doc_layout(&c->doc, c->detail, DOC_MONO, 372); break; }
    case 'u': { char *id = split(&p, end); Card *c = card_new(C_QUESTION, id, d, n); if (!c) break;
        char *e2 = c->buf + n, *r = c->buf + (p - d); c->multi = *split(&r, e2) == '1'; c->title = split(&r, e2); c->detail = split(&r, e2);
        while (r < e2 && c->nopt < 12) { c->lab[c->nopt] = split(&r, e2); c->desc[c->nopt++] = split(&r, e2); } break; }
    case 'Q': for (int i = 0; i < ncard; i++) if (!strcmp(cards[i].id, d) && (i || !job)) { if (!i) card_pop(); else { free(cards[i].buf); free(cards[i].body); doc_free(&cards[i].doc); memmove(cards + i, cards + i + 1, sizeof cards[0] * (--ncard - i)); } break; } break;
    case 'z': running = 0; if (n) { msg_add('e', d); if (screen == S_TALK) talk_stop(); } if (screen == S_TALK && !has_tts) tk_done = 1; break;
    case 'v': { int ok = *split(&p, end) == '1'; char *t = split(&p, end);
        if (dictating && ncard) { /* a spoken answer to a question: show it first, A sends it */
            dictating = 0; Card *c = cards; if (!ok) toast(t); else if (!*t) toast("Didn't catch that"); else if (c->kind == C_QUESTION) { snprintf(c->own, sizeof c->own, "%s", t); c->cur = c->nopt; card_t = now_ms; }
        } else if (screen == S_TALK) { if (!ok || !*t) { if (!ok) { toast(t); talk_stop(); } else talk_listen(); } }
        else { dictating = 0; if (!ok) toast(t); else if (!*t) toast("Didn't catch that"); else { size_t l = strlen(draft); snprintf(draft + l, sizeof draft - l, "%s%s", l ? " " : "", t); } } break; }
    case 'w': if (screen == S_TALK && (tk == TK_THINK || tk == TK_SPEAK) && n >= 2) { Snd *s = malloc(sizeof *s + n); if (s) { s->next = NULL; s->n = n / 2; memcpy(s->pcm, d, s->n * 2); if (q_tail) q_tail->next = s; else q_head = s; q_tail = s; } } break;
    case 'W': tk_done = 1; break;
    case 'f': file_request(d, n); break;
    case 'E': toast(d); break;
    case 'U': nuse = 0; while (p < end && nuse < 4) { Use *u = use + nuse++; snprintf(u->name, sizeof u->name, "%s", split(&p, end)); u->pct = atoi(split(&p, end)); u->pct = u->pct < 0 ? 0 : u->pct > 100 ? 100 : u->pct; snprintf(u->note, sizeof u->note, "%s", split(&p, end)); } break;
    case 'R': change_key(); break;
    case 'Z': forget_pairing("Unpaired"); break;
    case 'D': displaced = 1; net_close(); snprintf(net_error, sizeof net_error, "Another console is using the bridge"); go(S_CONNECT); break;
    }
}

/* ---- connection ---- */
static char hosts[4][80]; static int nhost, host_i, tried, have_key; static uint32_t retry_at; static int fails;
static void load_config(void) {
    char p[160]; snprintf(p, sizeof p, "%s/3ds/ClauDS/config.txt", plat_sd); FILE *f = fopen(p, "r"); char l[200]; nhost = 0;
    if (!f) { snprintf(p, sizeof p, "%s/3ds/ClauDS/config.new", plat_sd); f = fopen(p, "r"); } /* power was lost between the two steps of saving */
    if (!f) return;
    while (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; if (!strncmp(l, "key=", 4)) { have_key = net_set_key(l + 4); if (have_key) snprintf(net_pair_key, sizeof net_pair_key, "%s", l + 4); } else if (!strcmp(l, "v2=1")) net_pinned = 1; else if (!strncmp(l, "host=", 5) && nhost < 4) snprintf(hosts[nhost++], 80, "%s", l + 5); }
    fclose(f);
}
static char found_host[40], found_name[48]; static int found_port, found_pair, pair_port; static uint32_t found_at; static char pair_host[80];
/* The new file is written and read back before the old one goes, so a key can't be lost halfway. */
static int save_config(void) {
    char p[160], q[160], l[200]; snprintf(p, sizeof p, "%s/3ds/ClauDS/config.txt", plat_sd); snprintf(q, sizeof q, "%s/3ds/ClauDS/config.new", plat_sd); sd_mkdirs("/3ds/ClauDS/x");
    FILE *f = fopen(q, "w"); int ok = f != NULL;
    if (f) {
        if (net_pair_key[0]) fprintf(f, "key=%s\n", net_pair_key);
        if (net_pinned) fprintf(f, "v2=1\n");
        for (int i = 0; i < nhost; i++) fprintf(f, "host=%s\n", hosts[i]);
        ok = !ferror(f); if (fclose(f)) ok = 0;
    }
    if (ok && net_pair_key[0]) { f = fopen(q, "r"); ok = f && fgets(l, sizeof l, f) && !strncmp(l, "key=", 4) && !strncmp(l + 4, net_pair_key, 64); if (f) fclose(f); }
    if (ok) { remove(p); ok = !rename(q, p); }
    if (!ok) toast("Couldn't save to the SD card");
    return ok;
}
/* The bridge has the next key ready. Both sides worked it out from this connection's one-time keys, so there's nothing to send. */
static void change_key(void) {
    char old[65]; memcpy(old, net_pair_key, 65); if (!net_v2 || !net_next_key[0]) return;
    memcpy(net_pair_key, net_next_key, 65);
    if (save_config()) { net_set_key(net_pair_key); net_close(); if (key_asked) key_asked = 2; } /* coming back with the new key is what tells the bridge to drop the old one */
    else { memcpy(net_pair_key, old, 65); key_asked = 0; net_sendf('R', 1, "0"); }
    memset(old, 0, sizeof old); memset(net_next_key, 0, sizeof net_next_key);
}
/* Forgets the computer on this side: the key, its addresses and what was on screen. */
static void forget_pairing(const char *said) {
    net_close(); cards_drop(1); apps_end(); msgs_clear(); char none[65]; memset(none, '0', 64); none[64] = 0; net_set_key(none);
    memset(net_pair_key, 0, sizeof net_pair_key); memset(net_next_key, 0, sizeof net_next_key); have_key = net_pinned = nhost = host_i = 0; unpair_ask = 0; unpair_t = 0; key_asked = 0;
    chat_id[0] = del_id[0] = draft[0] = 0; nitem = sel = list_scroll = list_loaded = nproj = 0; net_error[0] = 0; if (save_config()) toast(said); go(S_CONNECT);
}
static void start_pair(const char *h, int port) { snprintf(pair_host, sizeof pair_host, "%s", h); pair_port = port; net_pair(h, port); app_dirty = 1; }
static void discover(void) {
    int pt, pr; char h[40], n[48];
    while (net_discover(h, sizeof h, &pt, n, sizeof n, &pr)) {
        if (strcmp(h, found_host) || strcmp(n, found_name) || pr != found_pair) app_dirty = 1;
        snprintf(found_host, sizeof found_host, "%s", h); snprintf(found_name, sizeof found_name, "%s", n); found_port = pt; found_pair = pr; found_at = now_ms;
        if (have_key && !pr) { /* the computer's address at home changed: use the new one first */
            char a[80]; snprintf(a, sizeof a, "%s:%d", h, pt); int k = 0; while (k < nhost && strcmp(hosts[k], a)) k++;
            if (k == nhost) { if (nhost < 4) nhost++; memmove(hosts + 1, hosts, sizeof hosts[0] * (nhost - 1)); snprintf(hosts[0], 80, "%s", a); host_i = 0; retry_at = 0; }
        }
    }
    if (found_host[0] && now_ms - found_at > 12000) { found_host[0] = found_name[0] = 0; app_dirty = 1; }
}
static void try_connect(void) {
    if (!have_key || !nhost) return;
    char h[80]; snprintf(h, sizeof h, "%s", hosts[host_i]); char *c = strrchr(h, ':'); int port = 4747; if (c) { *c = 0; port = atoi(c + 1); }
    tried = 1; displaced = 0; net_connect(h, port); app_dirty = 1;
}
static void edit_host(void) {
    char h[80]; snprintf(h, sizeof h, "%s", nhost ? hosts[host_i] : ""); if (!plat_keyboard(h, sizeof h, "Address, like 192.168.1.20:4747", 0) || !h[0]) return;
    snprintf(hosts[nhost ? host_i : 0], 80, "%s", h); if (!nhost) nhost = 1;
    if (!have_key) { char a[80]; snprintf(a, sizeof a, "%s", h); char *c = strrchr(a, ':'); int port = 4747; if (c) { *c = 0; port = atoi(c + 1); } nhost = 0; start_pair(a, port); return; }
    save_config();
    try_connect();
}

/* ---- drawing ---- */
static int pressed_y(const Input *in, int x, int y, int w, int h) { return (in->down & K_TOUCH) && in->tx >= x && in->tx < x + w && in->ty >= y && in->ty < y + h; }
static void button(int x, int y, int w, int h, const char *label, const char *key, int style) { /* 0 plain, 1 strong, 2 blue */
    Color bg = style == 1 ? INK : style == 2 ? BLUE : SURF, fg = style ? BG : INK; gfx_rrect(B, x, y, w, h, 10, bg);
    int lw = gfx_textw(&font_ui_b, label, -1), kw = key ? gfx_textw(&font_ui, key, -1) + 14 : 0, x0 = x + (w - lw - kw) / 2, ty = y + (h - 17) / 2;
    if (key) { gfx_rrect(B, x0, ty + 1, kw - 5, 16, 8, fg); gfx_text_center(B, &font_ui, x0, ty + 1, kw - 5, bg, key); }
    gfx_text(B, &font_ui_b, x0 + kw, ty, fg, label, -1);
}
static void icon(Canvas *c, const Icon *ic, int x, int y, Color col) { for (int i = 0; i < ic->s * ic->s; i++) { unsigned a = i & 1 ? ic->bits[i >> 1] >> 4 : ic->bits[i >> 1] & 15; if (a) gfx_blend(c, x + i % ic->s, y + i / ic->s, col, a * 17 + 1); } }
static void mark(int x, int y) { /* the ClauDS logo, on the top screen */
    for (int i = 0; i < LOGO_S * LOGO_S; i++) { unsigned a = i & 1 ? logo_bits[i >> 1] >> 4 : logo_bits[i >> 1] & 15; if (a) gfx_blend(T, x + i % LOGO_S, y + i / LOGO_S, INK, a * 17 + 1); }
}
static void chevron(Canvas *c, int x, int cy, int open) { /* points right when closed, down when open */
    for (int i = 0; i < 4; i++) for (int k = 0; k < 2; k++) if (open) { gfx_blend(c, x + i, cy - 1 + i + k, DIM, k ? 140 : 256); gfx_blend(c, x + 6 - i, cy - 1 + i + k, DIM, k ? 140 : 256); } else { gfx_blend(c, x + i + k, cy - 3 + i, DIM, k ? 140 : 256); gfx_blend(c, x + i + k, cy + 3 - i, DIM, k ? 140 : 256); }
}
static int batt = -1, batt_ch; static uint32_t batt_t;
static int battery(Canvas *c, int right, int y) { /* returns the x where it starts */
    if (batt < 0) return right;
    char s[8]; snprintf(s, sizeof s, "%d%%", batt); int w = gfx_textw(&font_ui, s, -1), x = right - w - 26, low = batt <= 15 && !batt_ch; Color k = low ? BAD : DIM;
    gfx_rrect(c, x, y + 4, 19, 10, 3, k); gfx_rrect(c, x + 1, y + 5, 17, 8, 2, BG); gfx_rect(c, x + 19, y + 7, 2, 4, k);
    int f = batt * 15 / 100; if (f < 1) f = 1; gfx_rect(c, x + 2, y + 6, f, 6, batt_ch ? BLUE : low ? BAD : INK);
    gfx_text(c, &font_ui, x + 25, y, k, s, -1); return x;
}
#define VIEW_H (nuse ? 198 : 217) /* the transcript's height: the limits take a line under it */
static void use_bar(int x, int y, int w, int h, int pct) { gfx_rrect(T, x, y, w, h, h / 2, LINE); int f = w * pct / 100; if (pct && f < h) f = h; if (f) gfx_rrect(T, x, y, f, h, h / 2, pct >= 75 ? BAD : BLUE); }
static void draw_use_line(void) {
    if (!nuse) return;
    gfx_rect(T, 0, 221, 400, 19, BG); gfx_rect(T, 0, 221, 400, 1, LINE); int w = 384 / nuse;
    for (int i = 0; i < nuse; i++) { char s[8]; snprintf(s, sizeof s, "%d%%", use[i].pct); int x = 8 + i * w, r = x + w - (i < nuse - 1 ? 14 : 0), pw = gfx_textw(&font_ui, s, -1), lw = gfx_textw(&font_ui, use[i].name, -1), most = r - x - pw - 26; if (lw > most) lw = most;
        gfx_text_fit(T, &font_ui, x, 222, lw + 1, DIM, use[i].name); use_bar(x + lw + 6, 229, r - x - lw - pw - 12, 5, use[i].pct); gfx_text(T, &font_ui, r - pw, 222, use[i].pct >= 75 ? BAD : INK, s, -1); }
}
static void draw_use_cards(void) {
    if (!nuse) return;
    int w = (376 + 8) / nuse;
    for (int i = 0; i < nuse; i++) { char s[8]; snprintf(s, sizeof s, "%d%%", use[i].pct); int x = 12 + i * w, k = w - 8; gfx_rrect(T, x, 180, k, 54, 9, SURF);
        int pw = gfx_textw(&font_ui_b, s, -1); gfx_text_fit(T, &font_ui_b, x + 10, 183, k - pw - 26, INK, use[i].name); gfx_text(T, &font_ui_b, x + k - 10 - pw, 183, use[i].pct >= 75 ? BAD : INK, s, -1);
        use_bar(x + 10, 204, k - 20, 6, use[i].pct); gfx_text_fit(T, &font_ui, x + 10, 213, k - 20, DIM, use[i].note); }
}
static void draw_scrollbar(int h, int view, int y0, int pos) { if (h <= view) return; int bh = view * view / h; if (bh < 16) bh = 16; gfx_rrect(T, 395, y0 + (view - bh) * pos / (h - view), 3, bh, 1, LINE); }
static void draw_transcript(int y0, int h) {
    int th = total_h(), max = th > h ? th - h : 0; if (follow || scroll > max) scroll = max; if (scroll < 0) scroll = 0;
    gfx_clip(T, 0, y0, 400, h); int y = y0 + 6 - scroll;
    for (int i = 0; i < nmsg; i++) {
        Msg *m = msgs + i; y += gap(i); int hh = mh(m);
        if (y < y0 + h && y + hh > y0) {
            if (m->role == 'u') { int w = 0; for (int k = 0; k < m->doc.n; k++) { Run *r = m->doc.r + k; int e = r->x + gfx_textw(&font_ui, m->text + r->off, r->len); if (e > w) w = e; }
                gfx_rrect(T, 392 - w - 20, y, w + 20, hh, 9, SURF); doc_draw(T, &m->doc, m->text, 392 - w - 10, y + 6, TW); }
            else if (m->role == 'i') { int x = 8; if (m->px) gfx_image565(T, x, y, m->iw, m->ih, m->px); else { gfx_rrect(T, x, y, m->iw, m->ih, 6, SURF); gfx_text_center(T, &font_ui, x, y + m->ih / 2 - 8, m->iw, DIM, "Loading image" ELL); if (!m->asked && net_state == NET_READY) { m->asked = 1; net_sendf('G', 1, m->id); } } }
            else if (m->role == 't') {
                int y1 = y; if (step_head(i)) { char sm[200]; summary(i, step_end(i), sm, sizeof sm); int w = gfx_textw(&font_ui, sm, -1); if (w > TW - 16) w = TW - 16; gfx_text_fit(T, &font_ui, 8, y, TW - 16, DIM, sm); chevron(T, 8 + w + 6, y + 8, show_steps); y1 += SUMH; }
                if (show_steps) doc_draw(T, &m->doc, m->text, 18, y1, TW - 10);
            } else doc_draw(T, &m->doc, m->text, 8, y, TW);
        } else if (m->px && (y > y0 + h + 600 || y + hh < y0 - 600)) { free(m->px); m->px = NULL; m->asked = 0; } /* far away: load again later */
        y += hh;
    }
    gfx_noclip(T); draw_scrollbar(th, h, y0, scroll);
}
static void top_bar(const char *left, const char *right) {
    gfx_rect(T, 0, 0, 400, 22, BG); int rw = gfx_textw(&font_ui, right, -1), bx = battery(T, 392, 3), rx = bx - rw - (bx < 392 ? 12 : 0); gfx_text_fit(T, &font_ui_b, 8, 3, rx - 20, INK, left);
    gfx_text(T, &font_ui, rx, 3, DIM, right, -1); gfx_rect(T, 0, 22, 400, 1, LINE);
}
static const char *spin(void) { static const char *const S[] = {"Working", "Working.", "Working..", "Working..."}; return S[now_ms / 400 % 4]; }
static const char *link_text(void) { return net_state == NET_READY ? running ? spin() : "Connected" : "Reconnecting" ELL; }

static void draw_connect(void) {
    if (net_state == NET_PAIR_CODE || net_state == NET_PAIR_WAIT) {
        gfx_text_center(T, &font_ui_b, 0, 34, 400, INK, "Does your computer show the same code?"); char c[12]; snprintf(c, sizeof c, "%.3s %.3s", net_pair_code, net_pair_code + 3);
        gfx_rrect(T, 90, 72, 220, 74, 14, SURF); gfx_text_center(T, &font_title, 0, 92, 400, INK, c);
        gfx_text_center(T, &font_ui, 0, 168, 400, DIM, "If the codes are different, press B: someone else may be"); gfx_text_center(T, &font_ui, 0, 184, 400, DIM, "on the line between this console and your computer.");
        if (net_state == NET_PAIR_WAIT) { gfx_text_center(B, &font_ui_b, 0, 90, 320, INK, "Now say yes on your computer"); gfx_text_center(B, &font_ui, 0, 112, 320, DIM, "Type y and press Enter in the bridge window."); }
        else { button(20, 50, 280, 64, "They match", "A", 1); button(20, 126, 280, 56, "They're different", "B", 0); }
        return;
    }
    battery(T, 392, 3); mark(166, 36); gfx_text_center(T, &font_title, 0, 116, 400, INK, "ClauDS"); int busy = net_state != NET_OFF, f = found_host[0] != 0;
    const char *m = !plat_wifi() ? "Waiting for Wi-Fi" ELL : busy ? have_key ? "Connecting to your bridge" ELL : "Starting to pair" ELL : net_error[0] ? net_error : !have_key ? f ? "Found your computer" : "Looking for your computer" ELL : "Not connected";
    gfx_text_center(T, &font_ui_b, 0, 156, 400, INK, m);
    gfx_text_center(T, &font_ui, 0, 176, 400, DIM, displaced ? "Try again takes it back." : have_key ? "Is the bridge running on your computer?" : f && found_pair ? "Now scan the code it's showing." : f ? "In the bridge window, type p and press Enter to pair." : "Start the bridge on your computer, then scan the code it shows.");
    gfx_text_center(T, &font_ui, 0, 218, 400, DIM, net_error[0] && net_detail[0] && !displaced ? net_detail : "Unofficial. Not made or endorsed by Anthropic or Nintendo.");
    if (have_key) { gfx_text_center(B, &font_ui, 0, 34, 320, DIM, "Bridge address"); gfx_text_center(B, &font_mono, 0, 52, 320, INK, nhost ? hosts[host_i] : "none"); button(40, 84, 240, 44, "Try again", "A", 1); button(40, 136, 240, 40, "Change address", "X", 0); button(40, 182, 240, 30, "Pair again", "Y", 0); }
    else { button(20, 20, 280, 72, "Scan the QR code", "A", 1); if (f) button(20, 102, 280, 46, "Compare a code", "Y", 0); button(20, f ? 158 : 102, 280, 46, "Type an address", "X", 0); }
    gfx_text_center(B, &font_ui, 0, 220, 320, DIM, "START to quit");
}
#define ROW 40
static void draw_delete(void) {
    top_bar(del_chat ? "Delete this chat?" : "Delete this session?", net_state == NET_READY ? "" : "Reconnecting" ELL); gfx_text_fit(T, &font_title, 12, 52, 376, INK, del_title);
    static Doc d; const char *t = del_chat ? "It goes for good, with its pictures, from this console and your computer. Nothing changes on claude.ai." : "The conversation goes from this console and from Claude Code on your computer. Your project's files stay as they are.\n\nYour computer keeps a copy in ~/.clauds/deleted."; doc_layout(&d, t, DOC_UI, 370); doc_draw(T, &d, t, 12, 94, 370);
    button(20, 62, 280, 56, "Delete", "A", 1); button(20, 128, 280, 56, "Keep it", "B", 0);
}
static void draw_pair(void) {
    static Doc d; int on = net_state == NET_READY; const char *t;
    top_bar(unpair_ask ? "Unpair this console?" : "Pairing", on ? "Connected" : "Not connected");
    if (unpair_t) { gfx_text_center(T, &font_title, 0, 96, 400, INK, "Unpairing" ELL); return; }
    if (unpair_ask) t = on ? "This console and your computer both forget the key, and it stops working.\n\nTo use them again, or to pair with another computer, scan a new code. Your sessions stay on your computer."
        : "This console forgets the key, but your computer can't be reached, so **it still accepts it**.\n\nIf the key may have leaked, run this on your computer too, with the number it lists:\n\n`clauds_bridge.py devices`\n\n`clauds_bridge.py forget 1`";
    else t = "**Change the key** if someone may have seen it, for example on your SD card. It takes a second, and the old key stops working.\n\n**Unpair** to move to another computer, or if someone may already be using your key.\n\nThe key also changes by itself after every update.";
    gfx_text_fit(T, &font_title, 12, 32, 376, INK, unpair_ask ? "Forget this computer" : bridge_name[0] ? bridge_name : "Your computer"); doc_layout(&d, t, DOC_MARKDOWN, 376); doc_draw(T, &d, t, 12, 70, 376);
    if (unpair_ask) { button(20, 62, 280, 56, "Unpair", "A", 1); button(20, 128, 280, 56, "Keep it", "B", 0); return; }
    button(20, 30, 280, 56, key_asked ? "Changing the key" ELL : "Change the key", "A", 1); button(20, 96, 280, 56, "Unpair", "Y", 0); button(20, 162, 280, 40, "Back", "B", 0);
}
static void input_pair(const Input *in) {
    if (unpair_t) return;
    if (unpair_ask) {
        if ((in->down & K_B) || pressed_y(in, 20, 128, 280, 56)) { unpair_ask = 0; app_dirty = 1; }
        else if ((in->down & K_A) || pressed_y(in, 20, 62, 280, 56)) { if (net_state == NET_READY) { net_sendf('Z', 1, "1"); unpair_t = now_ms ? now_ms : 1; app_dirty = 1; } else forget_pairing("Unpaired on this console"); }
        return;
    }
    if ((in->down & K_B) || pressed_y(in, 20, 162, 280, 40)) go(S_LIST);
    else if ((in->down & K_Y) || pressed_y(in, 20, 96, 280, 56)) { unpair_ask = 1; app_dirty = 1; }
    else if ((in->down & K_A) || pressed_y(in, 20, 30, 280, 56)) {
        if (net_state != NET_READY) toast("Not connected yet"); else if (!net_v2) toast("Update the bridge first"); else if (!key_asked) { key_asked = 1; net_sendf('R', 1, "1"); app_dirty = 1; }
    }
}
static void draw_list(void) {
    if (del_id[0]) { draw_delete(); return; }
    top_bar("ClauDS", net_state == NET_READY ? bridge_name : "Reconnecting" ELL);
    if (sel > 0 && sel <= nitem) {
        Item *i = items + sel - 1; gfx_text_fit(T, &font_title, 12, 32, 376, INK, i->title); gfx_text_fit(T, &font_ui, 12, 68, 376, DIM, i->sub);
        static Doc d; doc_layout(&d, i->preview, DOC_MARKDOWN, 376); gfx_clip(T, 0, 90, 400, nuse ? 86 : 146); doc_draw(T, &d, i->preview, 12, 92, 376); gfx_noclip(T);
    } else {
        int y = nuse ? 48 : 66; mark(20, y); gfx_text(T, &font_title, 96, y + 8, INK, "Build something", -1);
        gfx_text(T, &font_ui, 96, y + 44, DIM, "Claude Code, working in your own project folders.", -1);
    }
    draw_use_cards();
    int vis = 5; if (sel - list_scroll >= vis) list_scroll = sel - vis + 1; if (sel < list_scroll) list_scroll = sel;
    gfx_clip(B, 0, 6, 320, 206);
    for (int k = 0; k <= nitem; k++) {
        int y = 8 + (k - list_scroll) * ROW; if (y < 0 || y > 205) continue;
        if (k == sel) gfx_rrect(B, 8, y, 304, ROW - 2, 10, SURF);
        if (!k) { gfx_text(B, &font_ui_b, 20, y + 10, BLUE, "+  New session", -1); continue; }
        Item *i = items + k - 1; gfx_text_fit(B, &font_ui_b, 20, y + 3, i->running ? 200 : 276, INK, i->title); gfx_text_fit(B, &font_ui, 20, y + 20, 276, DIM, i->sub);
        if (i->running) gfx_text(B, &font_ui, 250, y + 4, BLUE, "Working", -1);
    }
    gfx_noclip(B); gfx_text_center(B, &font_ui, 0, 219, 320, DIM, !list_loaded ? "Loading" ELL : sel > 0 && sel <= nitem ? "A open   Y delete   SELECT pairing   START quit" : "A open    SELECT pairing    START quit");
}
static void draw_projects(void) {
    int n = nproj + 1; top_bar("New session", bridge_name); gfx_text(T, &font_title, 12, 60, INK, "Which project?", -1);
    static Doc d; const char *t = sel ? "These are project folders on your computer. Claude can read the one you pick, and asks here before it changes a file or runs a command." : "Type a name, and your computer makes an empty folder for it in \"ClauDS Projects\". Then tell Claude what to build."; doc_layout(&d, t, DOC_UI, 370); doc_draw(T, &d, t, 12, 100, 370);
    int vis = 5; if (sel - list_scroll >= vis) list_scroll = sel - vis + 1; if (sel < list_scroll) list_scroll = sel;
    for (int k = list_scroll; k < n && k < list_scroll + vis; k++) { int y = 8 + (k - list_scroll) * ROW; if (k == sel) gfx_rrect(B, 8, y, 304, ROW - 2, 10, SURF); gfx_text_fit(B, &font_ui_b, 20, y + 10, 276, k ? INK : BLUE, k ? proj[k-1] : "+  New project"); }
    if (!nproj) gfx_text_center(B, &font_ui, 0, 100, 320, DIM, proj_loaded ? "To show folders you already have, run:" : "Loading" ELL);
    if (!nproj && proj_loaded) gfx_text_center(B, &font_mono, 0, 122, 320, INK, "clauds_bridge.py sync on");
    gfx_text_center(B, &font_ui, 0, 219, 320, DIM, "A choose    B back");
}
static void draw_chat(void) {
    top_bar(chat_title[0] ? chat_title : "New chat", link_text());
    if (!nmsg) { gfx_text_center(T, &font_title, 0, 90, 400, INK, chat_code ? "What are we building?" : "What's on your mind?"); }
    else draw_transcript(23, VIEW_H);
    draw_use_line();
    const Opt *xo = OPT + (chat_code ? 0 : 1); button(8, 6, 68, 26, "Back", "B", 0); button(82, 6, 118, 26, xo->label[opt_i(xo)], "X", 0); button(206, 6, 106, 26, "Settings", "SEL", 0);
    if ((running || sending) && !draft[0]) { /* what Claude is doing right now */
        gfx_rrect(B, 8, 40, 304, 92, 10, SURF); gfx_text(B, &font_ui_b, 18, 45, INK, sending ? "Sending" ELL : spin(), -1);
        if (!sending) gfx_text(B, &font_ui, 118, 46, DIM, "You can close the lid now.", -1);
        int n = nsteps, a = nmsg; while (a > 0 && msgs[a-1].role != 'u') a--; /* everything since your last message */
        char sm[200]; summary(a, nmsg, sm, sizeof sm);
        if (n) { gfx_text_fit(B, &font_ui, 18, 68, 284, DIM, sm); gfx_text(B, &font_ui, 18, 90, DIM, "Now", -1); gfx_text_fit(B, &font_mono, 18, 106, 284, INK, steps[nsteps - 1]); }
        if (!n) gfx_text(B, &font_ui, 18, 66, DIM, "Claude keeps going, and the answer will be here.", -1);
    } else {
        gfx_rrect(B, 8, 40, 304, 92, 10, LINE); gfx_rrect(B, 9, 41, 302, 90, 9, WHITE);
        if (draft[0]) { static Doc d; doc_layout(&d, draft, DOC_UI, 284); gfx_clip(B, 10, 44, 300, 84); int y = 47; if (d.h > 80) y -= d.h - 80; doc_draw(B, &d, draft, 18, y, 284); gfx_noclip(B); }
        else gfx_text(B, &font_ui, 18, 48, DIM, chat_code ? "Tap to describe a task" : "Tap to write a message", -1);
    }
    if (photos) { char m[24]; snprintf(m, sizeof m, photos > 1 ? "%d photos added" : "Photo added", photos); int w = gfx_textw(&font_ui, m, -1) + 18; gfx_rrect(B, 304 - w, 108, w, 19, 9, BLUE); gfx_text_center(B, &font_ui, 304 - w, 109, w, BG, m); }
    if (dictating) { gfx_rrect(B, 8, 140, 148, 44, 10, BLUE); if (dictating == 1) { int w = level / 40; if (w > 120) w = 120; gfx_rrect(B, 82 - w / 2, 172, w + 4, 4, 2, BG); gfx_text_center(B, &font_ui_b, 8, 148, 148, BG, "Listening" ELL); } else gfx_text_center(B, &font_ui_b, 8, 154, 148, BG, "Writing it down" ELL); }
    else button(8, 140, 148, 44, "Hold: dictate", "Y", 0);
    if (draft[0] || photos) button(164, 140, 148, 44, running ? "Send next" : "Send", "A", 1); else button(164, 140, 148, 44, "Write", "A", 1);
    button(8, 190, 148, 44, "Talk mode", "L", 2); button(164, 190, 148, 44, running ? "Stop" : "Photo", "R", 0);
}
static void draw_settings(void) {
    static Doc d; top_bar("Settings", link_text()); const char *name = "Bridge address", *val = nhost ? hosts[host_i] : "none", *help = "Where this console finds your bridge. A opens the keyboard.";
    if (set_sel == 3) { name = "Tool steps"; val = show_steps ? "Shown" : "Summed up"; help = show_steps ? "Every command and file Claude touches is listed in the chat." : "Tool runs show as one line, like \"Read a file, ran 5 commands\". Press Left on the D-pad in a chat to open them."; }
    if (set_sel < 3) { const Opt *o = OPT + set_sel; int i = opt_i(o); name = o->name; val = o->label[i]; help = o->help[i]; }
    gfx_text(T, &font_ui, 14, 46, DIM, name, -1); gfx_text_fit(T, set_sel < 4 ? &font_title : &font_serif_b, 14, 62, 372, INK, val); doc_layout(&d, help, DOC_MARKDOWN, 372); doc_draw(T, &d, help, 14, 104, 372);
    if (!set_sel && !chat_code) gfx_text(T, &font_ui, 14, 160, DIM, "This chat has no project folder, so it can't change files.", -1);
    gfx_text(T, &font_ui, 14, 216, DIM, "ClauDS " VERSION ", unofficial. SD card changes always ask, in every mode.", -1);
    for (int k = 0; k < 5; k++) { int y = 6 + k * 41, on = k == set_sel; gfx_rrect(B, 8, y, 304, 37, 10, on ? INK : SURF); Color f = on ? BG : INK; const char *v = k < 3 ? OPT[k].label[opt_i(OPT + k)] : k == 3 ? show_steps ? "Shown" : "Summed up" : "Change" ELL;
        gfx_text(B, &font_ui_b, 20, y + 10, f, k < 3 ? OPT[k].name : k == 3 ? "Tool steps" : "Bridge address", -1); gfx_text(B, &font_ui, 296 - gfx_textw(&font_ui, v, -1), y + 11, f, v, -1); }
    gfx_text_center(B, &font_ui, 0, 219, 320, DIM, "Up / Down choose    X or A change    B done");
}
static void draw_camera(void) {
    if (cam_shot) for (int y = 0; y < 240; y++) for (int x = 0; x < 400; x++) { int in = x >= 40 && x < 360; uint16_t v = in ? cam_shot[(y * 2) * PHOTO_W + (x - 40) * 2] : 0; T->px[y * 400 + x] = (v >> 11) << 19 | (v >> 5 & 63) << 10 | (v & 31) << 3; }
    else if (cam_view) gfx_image565(T, 0, 0, 400, 240, cam_view);
    if (cam_shot) { button(20, 40, 280, 70, "Use this photo", "A", 1); button(20, 122, 280, 56, "Take another", "B", 0); }
    else { gfx_circle(B, 160, 92, 50, INK); gfx_circle(B, 160, 92, 43, BG); gfx_circle(B, 160, 92, 38, INK); gfx_text_center(B, &font_ui_b, 110, 84, 100, BG, "A"); button(20, 170, 136, 44, "Cancel", "B", 0); button(164, 170, 136, 44, "Flip", "X", 0); }
}
static void draw_talk(void) {
    top_bar(chat_title[0] ? chat_title : "Talk mode", link_text()); draw_transcript(23, VIEW_H); draw_use_line();
    static const char *const L[] = {"Tap to talk", "Listening", "Thinking", "Speaking"}; static const char *const H[] = {"or press A", "Tap when you're done, or just pause", "Tap to stop", "Tap to interrupt"};
    int r = 54, cx = 160, cy = 96;
    if (tk == TK_LISTEN) { int e = level / 60; if (e > 18) e = 18; gfx_circle(B, cx, cy, r + 6 + e, 0xD9E1F5); }
    else if (tk != TK_IDLE) { int ph = now_ms / 30 % 40; if (ph > 20) ph = 40 - ph; gfx_circle(B, cx, cy, r + 4 + ph / 2, SURF); }
    gfx_circle(B, cx, cy, r, tk == TK_LISTEN ? BLUE : tk == TK_IDLE ? INK : 0x3A3A3A);
    if (tk == TK_SPEAK) for (int i = 0; i < 5; i++) { int h = 10 + (int)((now_ms / 60 * (i + 3) * 7) % 34); gfx_rrect(B, cx - 34 + i * 15, cy - h / 2, 8, h, 4, BG); }
    else if (tk == TK_THINK) for (int i = 0; i < 3; i++) gfx_circle(B, cx - 20 + i * 20, cy, now_ms / 250 % 3 == (unsigned)i ? 7 : 4, BG);
    else icon(B, &icon_mic, cx - icon_mic.s / 2, cy - icon_mic.s / 2, BG);
    gfx_text_center(B, &font_ui_b, 0, 180, 320, INK, L[tk]); gfx_text_center(B, &font_ui, 0, 197, 320, DIM, H[tk]); gfx_text_center(B, &font_ui, 0, 219, 320, DIM, "B back to typing");
}
static void draw_job(void) {
    Card *c = cards; int up = !strcmp(c->op, "update"), mod = !strncmp(c->op, "mod", 3), in = !strcmp(c->op, "mods"), tk = !strcmp(c->op, "modtake"), w = up || in || tk || !strcmp(c->op, "write"), rd = !strcmp(c->op, "read"), pc = c->dn ? (int)((uint64_t)job_done * 100 / c->dn) : 0; char a[24], b[24], s[80];
    const char *h = tk ? "Copying the files" ELL : in ? "Installing the mod" ELL : mod ? "Changing the mods" ELL : !w ? rd ? "Reading the file" ELL : "Deleting the file" ELL : up ? "Updating ClauDS" ELL : is_app(c->path) ? "Installing the app" ELL : "Saving the file" ELL;
    top_bar(h, ""); gfx_text_center(T, &font_title, 0, 84, 400, INK, h); const char *n = strrchr(c->path, '/'); n = mod ? c->own : n ? n + 1 : c->path; int nw = gfx_textw(&font_mono, n, -1); gfx_text_fit(T, &font_mono, nw < 360 ? 200 - nw / 2 : 20, 116, 360, DIM, n);
    if (w) {
        human(a, sizeof a, job_done); human(b, sizeof b, c->dn); snprintf(s, sizeof s, "%s of %s", a, b);
        gfx_rrect(T, 50, 146, 300, 14, 7, SURF); if (pc > 4) gfx_rrect(T, 50, 146, 3 * pc, 14, 7, BLUE); gfx_text_center(T, &font_ui, 0, 168, 400, DIM, s);
        snprintf(s, sizeof s, "%d%%", pc); gfx_text_center(B, &font_title, 0, 76, 320, INK, s);
    }
    gfx_text_center(B, &font_ui_b, 0, 112, 320, INK, up ? "Installing the new version" : tk ? "Sending to your computer" : w ? "Writing to the SD card" : "Just a moment"); gfx_text_center(B, &font_ui, 0, 136, 320, DIM, "Don't turn off the console or take the card out.");
    if (job == J_MOD) button(60, 176, 200, 40, "Stop", "B", 0);
}
static void draw_card(void) {
    if (job) { draw_job(); return; }
    Card *c = cards; gfx_rect(T, 0, 0, 400, 240, BG); gfx_rect(B, 0, 0, 320, 240, BG); char more[24] = ""; if (ncard > 1) snprintf(more, sizeof more, "%d more waiting", ncard - 1);
    if (c->kind != C_QUESTION) {
        int up = c->kind == C_FILE && !strcmp(c->op, "update");
        top_bar(c->title, more); int max = c->doc.h + 12 - 216; if (max < 0) max = 0; if (card_scroll > max) card_scroll = max;
        gfx_clip(T, 0, 23, 400, 217); doc_draw(T, &c->doc, c->detail, 12, 30 - card_scroll, 372); gfx_noclip(T); draw_scrollbar(c->doc.h + 12, 216, 23, card_scroll);
        gfx_text_center(B, &font_ui_b, 0, 22, 320, INK, up ? "A new version of ClauDS" : "Claude needs your OK");
        char l[200]; snprintf(l, sizeof l, "%s", c->kind == C_PERMIT ? c->detail : !strncmp(c->op, "mod", 3) ? c->own : c->path); l[strcspn(l, "\n")] = 0; const char *v = l; int lw = gfx_textw(&font_mono, l, -1); /* the command or file, at a glance */
        if (*l == '/' && lw > 288) { while (*v && gfx_textw(&font_mono, v, -1) > 280) { v++; while ((*v & 0xc0) == 0x80) v++; } char u[210]; snprintf(u, sizeof u, ELL "%s", v); gfx_text_center(B, &font_mono, 0, 44, 320, DIM, u); } /* a path matters most at its end */
        else gfx_text_fit(B, &font_mono, lw < 288 ? 160 - lw / 2 : 16, 44, 288, DIM, l);
        button(20, 74, 280, 56, up ? "Update" : "Allow", "A", 1); button(20, 140, 280, 56, up ? "Not now" : "Don't allow", "B", 0);
        gfx_text_center(B, &font_ui, 0, 212, 320, DIM, max && card_scroll < max ? "X or scroll to see the rest" : "The top screen shows exactly what it will do");
        return;
    }
    top_bar(c->title[0] ? c->title : "Question", more); static Doc q, d; doc_layout(&q, c->detail, DOC_MARKDOWN, 376); doc_draw(T, &q, c->detail, 12, 34, 376);
    if (c->cur < c->nopt) { int y = 34 + q.h + 14; doc_layout(&d, c->desc[c->cur], DOC_UI, 352); gfx_rrect(T, 12, y, 376, 32 + d.h, 10, SURF); gfx_text_fit(T, &font_ui_b, 24, y + 6, 352, INK, c->lab[c->cur]); doc_draw(T, &d, c->desc[c->cur], 24, y + 24, 352); }
    int rows = c->nopt + 1 + c->multi, rh = rows > 5 ? 200 / rows : 40; if (rh < 24) rh = 24;
    for (int i = 0; i < rows; i++) {
        int y = 6 + i * rh, on = i == c->cur; gfx_rrect(B, 8, y, 304, rh - 4, 9, on ? INK : SURF); Color f = on ? BG : INK; int ty = y + (rh - 4 - 17) / 2, x = 20;
        if (i < c->nopt && c->multi) { icon(B, c->on[i] ? &icon_check_on : &icon_check_off, x - 2, ty, f); x += 24; }
        gfx_text_fit(B, &font_ui_b, x, ty, 292 - x, f, i < c->nopt ? c->lab[i] : i == c->nopt ? dictating == 1 ? "Listening" ELL : dictating ? "Writing it down" ELL : c->own[0] ? c->own : "My own answer" ELL : "Done");
    }
    if (c->cur == c->nopt) { int y = 34 + q.h + 14; doc_layout(&d, c->own[0] ? c->own : "Press A to type, or hold Y and say it.", DOC_UI, 352); gfx_rrect(T, 12, y, 376, 32 + d.h, 10, SURF); gfx_text(T, &font_ui_b, 24, y + 6, INK, c->own[0] ? "Your answer. A sends it, Y says it again." : "In your own words", -1); doc_draw(T, &d, c->own[0] ? c->own : "Press A to type, or hold Y and say it.", 24, y + 24, 352); }
    gfx_text_center(B, &font_ui, 0, 221, 320, DIM, "X next   A choose   hold Y speak   B skip");
}

/* ---- input ---- */
static void send_draft(void) { if (net_state != NET_READY) { toast("Not connected yet"); return; } photos = 0; net_sendf('S', 1, draft); memcpy(unsent, draft, sizeof unsent); /* kept until the bridge confirms */ draft[0] = 0; sending = !running; follow = 1; }
static void write_draft(void) { plat_keyboard(draft, sizeof draft, chat_code ? "Describe a task" : "Message Claude", 1); app_dirty = 1; }
static void scroll_input(const Input *in, int *pos) { int v = 0; if (in->held & K_UP) v = -5; if (in->held & K_DOWN) v = 5; if (in->stick_y > 30 || in->stick_y < -30) v = -in->stick_y / 14; if (v) { *pos += v; if (*pos < 0) *pos = 0; app_dirty = 1; } }
static void chat_scroll(const Input *in) { int o = scroll; scroll_input(in, &scroll); if (scroll != o) { int max = total_h() - VIEW_H; follow = scroll >= max; } if (in->down & K_RIGHT) { follow = 1; app_dirty = 1; } if (in->down & K_LEFT) { show_steps = !show_steps; app_dirty = 1; } }
static int list_nav(const Input *in, int n) {
    static uint32_t rep; int d = 0;
    if (in->down & (K_UP | K_DOWN)) { d = in->down & K_UP ? -1 : 1; rep = now_ms + 350; } else if ((in->held & (K_UP | K_DOWN)) && now_ms > rep) { d = in->held & K_UP ? -1 : 1; rep = now_ms + 90; }
    if (d) { sel += d; if (sel < 0) sel = 0; if (sel >= n) sel = n - 1; if (sel < 0) sel = 0; app_dirty = 1; }
    return d;
}
static void input_card(const Input *in) {
    Card *c = cards; int ready = now_ms - card_t > 450; /* a card that has just appeared ignores presses meant for the screen below */
    if (c->kind != C_QUESTION) { scroll_input(in, &card_scroll); if (in->down & K_X) { int max = c->doc.h + 12 - 216; card_scroll = max <= 0 || card_scroll >= max ? 0 : card_scroll + 180; app_dirty = 1; } if (!ready) return; if ((in->down & K_A) || pressed_y(in, 20, 74, 280, 56)) card_answer(1); else if ((in->down & K_B) || pressed_y(in, 20, 140, 280, 56)) card_answer(0); return; }
    int rows = c->nopt + 1 + c->multi, rh = rows > 5 ? 200 / rows : 40, act = -1; if (rh < 24) rh = 24;
    if (in->down & K_UP) { c->cur = (c->cur + rows - 1) % rows; app_dirty = 1; } if (in->down & (K_DOWN | K_X)) { c->cur = (c->cur + 1) % rows; app_dirty = 1; }
    if (!ready) return;
    if ((in->down & K_Y) && !dictating) { if (!has_stt) toast("Voice isn't set up on the bridge"); else if (rec_start()) { dictating = 1; c->cur = c->nopt; app_dirty = 1; } }
    if (dictating == 1) { rec_tick(); if (!(in->held & K_Y) || nrec >= REC_MAX) { if (nrec > MIC_RATE / 4) { rec_send('0', 0); dictating = 2; } else { plat_mic_stop(); dictating = 0; } app_dirty = 1; } return; }
    if (dictating) return;
    if (in->down & K_B) { net_sendf('U', 1, c->id); card_pop(); return; }
    if (in->down & K_A) act = c->cur;
    for (int i = 0; i < rows; i++) if (pressed_y(in, 8, 6 + i * rh, 304, rh - 4)) act = c->cur = i;
    if (act < 0) return;
    app_dirty = 1;
    if (act == c->nopt) card_other(); else if (act > c->nopt) { for (int i = 0; i < c->nopt; i++) if (c->on[i]) { card_choose(); return; } toast("Pick at least one"); } else if (c->multi) c->on[act] = !c->on[act]; else card_choose();
}
static int touch_row(const Input *in, int y0, int n) { if (!(in->down & K_TOUCH) || in->ty < y0 || in->ty >= 212) return -1; int k = (in->ty - y0) / ROW + list_scroll; return k < n ? k : -1; }
static void cam_free(void) { plat_cam_stop(); free(cam_view); free(cam_shot); cam_view = cam_shot = NULL; }
static void cam_open(void) { cam_view = calloc(400 * 240, 2); if (cam_view && plat_cam_start(cam_selfie ? CAM_FRONT : CAM_BACK)) go(S_CAMERA); else { cam_free(); toast("The camera isn't available"); } }
static void input_camera(const Input *in) {
    if (cam_shot) {
        if ((in->down & K_A) || pressed_y(in, 20, 40, 280, 70)) {
            if (net_state != NET_READY) { toast("Not connected yet"); return; }
            size_t n = PHOTO_W * PHOTO_H * 2; char *b = malloc(n + 8); if (b) { memcpy(b, "640\0" "480\0", 8); memcpy(b + 8, cam_shot, n); net_send('C', b, n + 8); free(b); photos++; } cam_free(); go(S_CHAT);
        } else if ((in->down & K_B) || pressed_y(in, 20, 122, 280, 56)) { free(cam_shot); cam_shot = NULL; if (!plat_cam_start(cam_selfie ? CAM_FRONT : CAM_BACK)) { cam_free(); go(S_CHAT); } app_dirty = 1; }
        return;
    }
    if (plat_cam_frame(cam_view)) app_dirty = 1;
    if ((in->down & K_B) || pressed_y(in, 20, 170, 136, 44)) { cam_free(); go(S_CHAT); }
    else if ((in->down & K_X) || pressed_y(in, 164, 170, 136, 44)) { cam_selfie = !cam_selfie; plat_cam_stop(); if (!plat_cam_start(cam_selfie ? CAM_FRONT : CAM_BACK)) { cam_free(); go(S_CHAT); } }
    else if ((in->down & (K_A | K_R | K_L)) || pressed_y(in, 100, 32, 120, 120)) { cam_shot = malloc(PHOTO_W * PHOTO_H * 2); if (!cam_shot || !plat_cam_shoot(cam_shot)) { free(cam_shot); cam_shot = NULL; toast("That didn't work, try again"); } else plat_cam_stop(); app_dirty = 1; }
}
/* ---- pairing by QR code: CLAUDS:<32 hex digits>:<host>:<port> ---- */
static struct quirc *qr; static char qr_text[128]; static int qr_seen, qr_wait, qr_near, scan_zoom = 1; static uint32_t qr_near_t, scan_t;
static void scan_job(void) { /* off the main thread */
    static struct quirc_code code; static struct quirc_data data; quirc_end(qr); int near = quirc_count(qr);
    for (int i = 0; i < quirc_count(qr) && !qr_seen; i++) {
        quirc_extract(qr, i, &code); int e = quirc_decode(&code, &data); if (e) { quirc_flip(&code); e = quirc_decode(&code, &data); }
        if (!e) { snprintf(qr_text, sizeof qr_text, "%s", (const char *)data.payload); qr_seen = 1; }
    }
    qr_near = near > 0;
}
static void scan_close(void) {
    plat_job_wait(); qr_seen = qr_wait = qr_near = 0; cam_free(); if (qr) quirc_destroy(qr); qr = NULL; }
static void scan_open(void) {
    qr = quirc_new(); cam_view = calloc(400 * 240, 2);
    if (qr && cam_view && quirc_resize(qr, 400, 240) == 0 && plat_cam_start(scan_zoom ? CAM_ZOOM : CAM_BACK)) { scan_t = qr_near_t = now_ms; go(S_SCAN); } else { scan_close(); toast("The camera isn't available"); }
}
static int scan_use(const char *t) {
    if (strncmp(t, "CLAUDS:", 7) || strlen(t) < 44 || t[39] != ':' || strspn(t + 7, "0123456789ABCDEF") != 32) return 0;
    const char *h = t + 40, *c = strrchr(h, ':'); if (!c || c == h || c - h > 70 || atoi(c + 1) < 1 || strspn(h, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:") != strlen(h)) return 0;
    uint8_t k[32]; Sha256 s; sha256_init(&s); sha256_update(&s, "qr", 2); sha256_update(&s, t + 7, 32); sha256_final(&s, k);
    for (int i = 0; i < 32; i++) sprintf(net_pair_key + 2 * i, "%02x", k[i]);
    snprintf(pair_host, sizeof pair_host, "%.*s", (int)(c - h), h); for (char *p = pair_host; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
    pair_port = atoi(c + 1); net_state = NET_PAIRED; return 1;
}
static void input_scan(const Input *in) {
    if ((in->down & K_B) || pressed_y(in, 20, 160, 136, 50)) { scan_close(); go(S_CONNECT); return; }
    int fresh = plat_cam_frame(cam_view), fr, rs; if (fresh) { static int part; app_dirty = 1; net_stir(cam_view + 400 * 20 * (part++ % 12), 400 * 20 * 2); } /* sensor noise, a strip at a time */
    plat_cam_stats(&fr, &rs); int dead = !fr && now_ms - scan_t > 2500; /* no picture at all: the other mode may work */
    if ((in->down & K_X) || pressed_y(in, 164, 160, 136, 50) || (dead && scan_zoom)) {
        plat_job_wait(); qr_wait = 0; plat_cam_stop(); scan_zoom = !scan_zoom; scan_t = now_ms;
        if (!plat_cam_start(scan_zoom ? CAM_ZOOM : CAM_BACK)) { scan_close(); go(S_CONNECT); toast("The camera isn't available"); } app_dirty = 1; return;
    }
    if (qr_wait && !plat_job_busy()) {
        qr_wait = 0; if (qr_near) qr_near_t = now_ms;
        if (qr_seen) { qr_seen = 0; if (scan_use(qr_text)) { scan_close(); go(S_CONNECT); return; } toast("That isn't a ClauDS code"); }
    }
    if (fresh && !qr_wait) { uint8_t *g = quirc_begin(qr, NULL, NULL); for (int i = 0; i < 400 * 240; i++) g[i] = (cam_view[i] >> 5 & 63) << 2; qr_wait = plat_job(scan_job); }
}
static void draw_scan(void) {
    if (cam_view) gfx_image565(T, 0, 0, 400, 240, cam_view);
    for (int i = 0; i < 4; i++) { int x = i & 1 ? 290 : 110, y = i & 2 ? 210 : 30, dx = i & 1 ? -26 : 0, dy = i & 2 ? -26 : 0; gfx_rect(T, x + dx - 3, y - 3, 32, 6, WHITE); gfx_rect(T, x - 3, y + dy - 3, 6, 32, WHITE); }
    int fr, rs, near = now_ms - qr_near_t < 1200 && qr_near_t != scan_t; plat_cam_stats(&fr, &rs); char st[64]; snprintf(st, sizeof st, "%d pictures, %d restarts", fr, rs);
    gfx_text_center(B, &font_ui_b, 0, 36, 320, near ? BLUE : INK, near ? "I can see a code. Hold still" ELL : "Point the camera at the code");
    gfx_text_center(B, &font_ui, 0, 60, 320, DIM, near ? "If it doesn't read, move a little closer or" : "Start about 30 cm away and move slowly until");
    gfx_text_center(B, &font_ui, 0, 76, 320, DIM, near ? "further away, and avoid glare on the screen." : "the code fills the frame on the top screen.");
    button(20, 160, 136, 50, "Cancel", "B", 0); button(164, 160, 136, 50, scan_zoom ? "Zoom out" : "Zoom in", "X", 0); gfx_text_center(B, &font_ui, 0, 220, 320, DIM, st);
}
static void input_settings(const Input *in) {
    if (in->down & K_UP) { set_sel = (set_sel + 4) % 5; app_dirty = 1; } if (in->down & K_DOWN) { set_sel = (set_sel + 1) % 5; app_dirty = 1; }
    int d = in->down & K_LEFT ? -1 : in->down & (K_A | K_X | K_RIGHT) ? 1 : 0; for (int k = 0; k < 5; k++) if (pressed_y(in, 8, 6 + k * 41, 304, 37)) { set_sel = k; d = 1; }
    if (d && set_sel < 3) opt_step(OPT + set_sel, d); else if (d && set_sel == 3) { show_steps = !show_steps; app_dirty = 1; } else if (d) edit_host();
    if (in->down & (K_B | K_SELECT)) go(S_CHAT);
}
static void input(const Input *in) {
    switch (screen) {
    case S_CONNECT:
        if (net_state == NET_PAIR_CODE) { if ((in->down & K_A) || pressed_y(in, 20, 50, 280, 64)) net_pair_answer(1); else if ((in->down & K_B) || pressed_y(in, 20, 126, 280, 56)) net_pair_answer(0); app_dirty = 1; break; }
        if (net_state == NET_PAIR_WAIT) { if (in->down & K_B) net_close(); break; }
        if (have_key) { if ((in->down & K_A) || pressed_y(in, 40, 84, 240, 44)) try_connect(); else if ((in->down & K_Y) || pressed_y(in, 40, 182, 240, 30)) { net_close(); have_key = 0; net_error[0] = 0; app_dirty = 1; } else if ((in->down & K_X) || pressed_y(in, 40, 136, 240, 40)) edit_host(); }
        else if ((in->down & K_A) || pressed_y(in, 20, 20, 280, 72)) scan_open(); else if (found_host[0] && ((in->down & K_Y) || pressed_y(in, 20, 102, 280, 46))) start_pair(found_host, found_port); else if ((in->down & K_X) || pressed_y(in, 20, found_host[0] ? 158 : 102, 280, 46)) edit_host();
        break;
    case S_LIST: {
        if (del_id[0]) {
            if ((in->down & K_B) || pressed_y(in, 20, 128, 280, 56)) { del_id[0] = 0; app_dirty = 1; }
            else if ((in->down & K_A) || pressed_y(in, 20, 62, 280, 56)) { if (net_state != NET_READY) toast("Not connected yet"); else { net_sendf('D', 1, del_id); del_id[0] = 0; } app_dirty = 1; }
            break;
        }
        if (in->down & K_SELECT) { unpair_ask = 0; go(S_PAIR); break; }
        if ((in->down & K_Y) && sel > 0 && sel <= nitem) { del_chat = items[sel-1].chat; snprintf(del_id, sizeof del_id, "%s", items[sel-1].id); snprintf(del_title, sizeof del_title, "%s", items[sel-1].title); app_dirty = 1; break; }
        list_nav(in, nitem + 1); int k = touch_row(in, 8, nitem + 1); if (k >= 0) sel = k; if (in->down & K_A) k = sel; if (k < 0) break;
        app_dirty = 1; if (net_state != NET_READY) { toast("Reconnecting" ELL); break; }
        if (k > 0) open_chat(items[k-1].id); else { net_sendf('P', 1, "code"); sel = list_scroll = nproj = proj_loaded = 0; go(S_PROJECTS); } break; }
    case S_PROJECTS: {
        int n = nproj + 1; list_nav(in, n); int k = touch_row(in, 8, n); if (in->down & K_A) k = sel;
        if (k >= 0 && k < n && proj_loaded) {
            if (k != sel) { sel = k; app_dirty = 1; }
            if (net_state != NET_READY) toast("Not connected yet");
            else if (k) { net_sendf('N', 2, "code", proj[k-1]); sel = 0; }
            else { char t[121] = ""; if (plat_keyboard(t, sizeof t, "Name your project", 0) && t[0]) net_sendf('N', 3, "code", t, "new"); app_dirty = 1; }
        } if (in->down & K_B) { sel = list_scroll = 0; go(S_LIST); } break; }
    case S_CHAT: {
        chat_scroll(in);
        int yb = pressed_y(in, 8, 140, 148, 44);
        if (((in->down & K_Y) || yb) && !dictating) { if (!has_stt) toast("Voice isn't set up on the bridge"); else if (rec_start()) { dictating = 1; app_dirty = 1; } }
        if (dictating == 1) { rec_tick(); if (!(in->held & (K_Y | K_TOUCH)) || nrec >= REC_MAX) { if (nrec > MIC_RATE / 4) { rec_send('0', 0); dictating = 2; } else { plat_mic_stop(); dictating = 0; } app_dirty = 1; } break; }
        if ((in->down & K_B) || pressed_y(in, 4, 2, 80, 34)) { chat_id[0] = 0; net_sendf('O', 1, ""); sel = 0; ask_list(); go(S_LIST); break; }
        if ((in->down & K_X) || pressed_y(in, 80, 2, 122, 34)) opt_step(OPT + (chat_code ? 0 : 1), 1);
        if ((in->down & K_SELECT) || pressed_y(in, 204, 2, 112, 34)) { set_sel = chat_code ? 0 : 1; go(S_SETTINGS); break; }
        if (pressed_y(in, 8, 40, 304, 92)) write_draft();
        else if ((in->down & K_A) || pressed_y(in, 164, 140, 148, 44)) { if (draft[0] || photos) send_draft(); else write_draft(); }
        else if ((in->down & K_R) || pressed_y(in, 164, 190, 148, 44)) { if (running) net_send('X', "", 0); else if (photos >= 4) toast("Four photos is the most per message"); else cam_open(); }
        else if ((in->down & K_L) || pressed_y(in, 8, 190, 148, 44)) { if (!has_stt) toast("Voice isn't set up on the bridge"); else if (net_state != NET_READY) toast("Not connected yet"); else { go(S_TALK); follow = 1; talk_listen(); } }
        break; }
    case S_SETTINGS: input_settings(in); break;
    case S_CAMERA: input_camera(in); break;
    case S_SCAN: input_scan(in); break;
    case S_PAIR: input_pair(in); break;
    case S_TALK:
        chat_scroll(in);
        if (in->down & K_B) { if (tk == TK_THINK || tk == TK_SPEAK) net_sendf('X', 1, "voice"); talk_stop(); go(S_CHAT); break; }
        if ((in->down & K_A) || pressed_y(in, 60, 20, 200, 180)) {
            if (tk == TK_IDLE) talk_listen();
            else if (tk == TK_LISTEN) { if (heard) { rec_send('1', rec_first); tk = TK_THINK; tk_done = 0; } else talk_stop(); }
            else { net_send('X', "", 0); talk_listen(); }
            app_dirty = 1;
        }
        break;
    }
}
void app_init(void) { load_config(); if (!have_key) app_dirty = 1; }
int app_frame(const Input *in, uint32_t now) {
    now_ms = now; if (quit_at && now >= quit_at && !ncard) return 0; /* after an update */
    if (in->down) net_stir(in, sizeof *in);
    int was = net_state; net_tick(now);
    if (was == NET_READY && net_state == NET_OFF) { cards_drop(1); apps_end(); sending = 0; if (dictating) { plat_mic_stop(); dictating = 0; } if (screen == S_TALK) talk_stop(); app_dirty = 1; fails = 0; retry_at = now + 500; }
    if (net_state == NET_OFF && was != NET_OFF && was != NET_READY && have_key) { if (net_again) retry_at = now + 100; else { fails++; host_i = nhost ? (host_i + 1) % nhost : 0; retry_at = now + (fails < nhost ? 100 : 4000); } app_dirty = 1; }
    if (net_state == NET_PAIRED) { /* keep the key, then connect with it */
        have_key = net_set_key(net_pair_key); char a[80]; snprintf(a, sizeof a, "%.60s:%d", pair_host, pair_port); int k = 0; while (k < nhost && strcmp(hosts[k], a)) k++;
        if (k == nhost) { if (nhost < 4) nhost++; memmove(hosts + 1, hosts, sizeof hosts[0] * (nhost - 1)); snprintf(hosts[0], 80, "%s", a); }
        host_i = 0; net_pinned = 0; save_config(); try_connect();
    }
    if (unpair_t && (net_state != NET_READY || now - unpair_t > 5000)) forget_pairing("Unpaired here, but your computer didn't confirm");
    if (net_state != NET_READY) discover();
    if (net_state == NET_READY) fails = 0;
    if (net_state == NET_OFF && !displaced && have_key && nhost && now >= retry_at && plat_wifi()) { retry_at = now + 4000; try_connect(); }
    if (in->down & K_START && (screen == S_CONNECT || screen == S_LIST) && !ncard) return 0;
    if (ncard && dictating == 1 && cards[0].kind != C_QUESTION) { plat_mic_stop(); free(rec); rec = NULL; dictating = 0; }
    if (apps_buf) apps_tick();
    if (job == J_MOD && ((in->down & K_B) || pressed_y(in, 60, 176, 200, 40))) mod_stop(taking() ? "Stopped" : "Stopped. Nothing changed");
    if (job) job_tick(); else if (ncard) input_card(in); else if (now_ms - card_t > 450 || (in->held && !in->down)) input(in); /* a press meant for a card that just closed must not land on the chat */
    if (screen == S_TALK) talk_tick();
    if (!batt_t || now - batt_t > 15000) { int c, b = plat_battery(&c); if (b != batt || c != batt_ch) app_dirty = 1; batt = b; batt_ch = c; batt_t = now ? now : 1; }
    static uint32_t anim; int live = running || sending || (screen == S_TALK && tk > TK_LISTEN);
    if (live && now - anim > (screen == S_TALK ? 60u : 400u)) { anim = now; app_dirty = 1; }
    if (status[0] && now > status_until) { status[0] = 0; app_dirty = 1; }
    if (app_dirty) {
        layout_stale(); gfx_noclip(T); gfx_noclip(B); gfx_rect(T, 0, 0, 400, 240, BG); gfx_rect(B, 0, 0, 320, 240, BG);
        if (ncard) draw_card(); else if (screen == S_CONNECT) draw_connect(); else if (screen == S_LIST) draw_list(); else if (screen == S_PROJECTS) draw_projects(); else if (screen == S_CHAT) draw_chat(); else if (screen == S_SETTINGS) draw_settings(); else if (screen == S_CAMERA) draw_camera(); else if (screen == S_SCAN) draw_scan(); else if (screen == S_PAIR) draw_pair(); else draw_talk();
        if (status[0]) { int w = gfx_textw(&font_ui_b, status, -1) + 28; if (w > 384) w = 384; gfx_rrect(T, 200 - w / 2, 204, w, 28, 14, INK); gfx_text_fit(T, &font_ui_b, 214 - w / 2, 209, w - 28, BG, status); /* on the top screen, so it never covers a button */ }
    }
    return 1;
}
