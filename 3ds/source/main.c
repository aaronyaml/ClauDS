/* 3DS side of plat.h: screens, buttons, microphone, speakers, camera, network. */
#include <3ds.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "plat.h"
#include "crypto.h"
const char *plat_sd = "sdmc:";
u32 __stacksize__ = 256 * 1024; /* reading QR codes needs more than the default 32 KB */
static int have_ps, have_ac, have_snd, have_cam;
uint32_t plat_ms(void) { return (uint32_t)osGetTime(); }
int plat_random(void *p, size_t n) {
    if (have_ps && R_SUCCEEDED(PS_GenerateRandomBytes(p, n))) return 1;
    /* Guessable, so it's never enough to make a key from. Sessions still work, as the pairing key and the bridge's random half protect them. */
    static uint32_t count; uint8_t h[32]; uint64_t t[4] = {svcGetSystemTick(), osGetTime(), ++count, (uintptr_t)&t};
    for (size_t i = 0; i < n; i += 32) { t[2] += i; t[0] ^= svcGetSystemTick() << 17; Sha256 s; sha256_init(&s); sha256_update(&s, t, sizeof t); sha256_final(&s, h); memcpy((uint8_t *)p + i, h, n - i < 32 ? n - i : 32); }
    return 0;
}
int plat_wifi(void) { u32 s = 0; return !have_ac || (R_SUCCEEDED(ACU_GetWifiStatus(&s)) && s != 0); }

/* The exact percentage comes from the power chip. If that's refused, the system's own 0 to 5 scale is close enough. */
int plat_battery(int *charging) {
    u8 v = 0, ch = 0; int pct = -1; *charging = 0;
    if (R_SUCCEEDED(mcuHwcInit())) { if (R_SUCCEEDED(MCUHWC_GetBatteryLevel(&v)) && v <= 100) pct = v; mcuHwcExit(); }
    if (R_SUCCEEDED(ptmuInit())) { if (R_SUCCEEDED(PTMU_GetBatteryChargeState(&ch))) *charging = ch != 0; if (pct < 0 && R_SUCCEEDED(PTMU_GetBatteryLevel(&v)) && v <= 5) pct = v * 20; ptmuExit(); }
    return pct;
}

/* ---- keyboard ---- */
int plat_keyboard(char *buf, size_t cap, const char *hint, int multi) {
    static SwkbdState k; char *out = malloc(cap); if (!out) return 0;
    int max = cap / 3 - 1; if (max > 1200) max = 1200; /* UTF-16 characters */
    swkbdInit(&k, SWKBD_TYPE_NORMAL, 2, max); swkbdSetHintText(&k, hint); swkbdSetInitialText(&k, buf);
    swkbdSetFeatures(&k, SWKBD_DARKEN_TOP_SCREEN | SWKBD_ALLOW_HOME | SWKBD_ALLOW_RESET | SWKBD_ALLOW_POWER | (multi ? SWKBD_MULTILINE : 0));
    swkbdSetButton(&k, SWKBD_BUTTON_LEFT, "Cancel", false); swkbdSetButton(&k, SWKBD_BUTTON_RIGHT, "Done", true);
    out[0] = 0; int ok = swkbdInputText(&k, out, cap) == SWKBD_BUTTON_RIGHT;
    if (ok) snprintf(buf, cap, "%s", out);
    free(out); app_dirty = 2; return ok;
}

/* ---- microphone ---- */
#define MICBUF 0x10000
static u8 *micbuf; static u32 micpos, micsize; static int micon;
int plat_mic_start(void) {
    if (micon) return 1;
    if (!micbuf) {
        if (!(micbuf = memalign(0x1000, MICBUF))) return 0;
        if (R_FAILED(micInit(micbuf, MICBUF))) { free(micbuf); micbuf = NULL; return 0; }
        micsize = micGetSampleDataSize(); MICU_SetPower(true); MICU_SetGain(60);
    }
    micpos = 0; micon = R_SUCCEEDED(MICU_StartSampling(MICU_ENCODING_PCM16_SIGNED, MICU_SAMPLE_RATE_16360, 0, micsize, true)); return micon;
}
int plat_mic_read(int16_t *o, int max) {
    if (!micon) return 0;
    u32 end = micGetLastSampleOffset() & ~1u; int n = 0; if (end >= micsize) end = 0;
    while (micpos != end && n < max) { memcpy(o + n++, micbuf + micpos, 2); micpos += 2; if (micpos >= micsize) micpos = 0; }
    return n;
}
void plat_mic_stop(void) { if (micon) MICU_StopSampling(); micon = 0; }

/* ---- speakers: CSND, which works without a DSP firmware dump ---- */
#define CHN 0x10
static void *snd; static uint32_t snd_end;
void plat_play_stop(void) { if (have_snd && snd) { CSND_SetPlayState(CHN, 0); csndExecCmds(true); } if (snd) { linearFree(snd); snd = NULL; } }
void plat_play(const int16_t *p, int n) {
    plat_play_stop(); if (!have_snd || n < 32 || !(snd = linearMemAlign(n * 2, 0x20))) return;
    memcpy(snd, p, n * 2); GSPGPU_FlushDataCache(snd, n * 2);
    if (R_FAILED(csndPlaySound(CHN, SOUND_ONE_SHOT | SOUND_FORMAT_16BIT, SPK_RATE, 1.0f, 0.0f, snd, NULL, n * 2))) { linearFree(snd); snd = NULL; return; }
    u32 full = CSND_VOL(1.0f, -1.0f) | CSND_VOL(1.0f, 1.0f); CSND_SetVol(CHN, full, full); csndExecCmds(true); /* libctru's centre pan is only half volume on each side */
    snd_end = plat_ms() + (uint32_t)((uint64_t)n * 1000 / SPK_RATE) + 40;
}
int plat_playing(void) { if (!snd) return 0; if ((int32_t)(plat_ms() - snd_end) < 0) return 1; plat_play_stop(); return 0; }

/* ---- worker ---- */
static Thread job_th; static volatile int job_on; static void (*job_fn)(void);
static void job_main(void *a) { (void)a; job_fn(); job_on = 0; }
void plat_job_wait(void) { if (job_th) { threadJoin(job_th, U64_MAX); threadFree(job_th); job_th = NULL; } job_on = 0; }
int plat_job_busy(void) { return job_on; }
int plat_job(void (*fn)(void)) {
    plat_job_wait(); s32 prio = 0x30; svcGetThreadPriority(&prio, CUR_THREAD_HANDLE); bool n3 = false; APT_CheckNew3DS(&n3); job_fn = fn; job_on = 1;
    if (n3) job_th = threadCreate(job_main, NULL, 0x20000, prio, 2, false); /* the New models' extra core */
    if (!job_th) job_th = threadCreate(job_main, NULL, 0x20000, prio < 0x3e ? prio + 1 : prio, -2, false); /* or whatever time the app leaves over */
    if (!job_th) { job_on = 0; return 0; }
    return 1;
}

/* ---- camera ----
   The camera never waits. Unless each frame is collected the moment it's ready, its small buffer overflows and the
   picture tears, so a thread of its own does nothing else, and restarts the stream cleanly after any overflow. */
enum { CE_QUIT, CE_ERROR, CE_FRAME };
static Handle cam_ev[3]; static u16 *cam_buf[2]; static u32 cam_unit, cam_sel; static Thread cam_th; static LightLock cam_lock; static volatile int cam_fresh, cam_frames, cam_restarts; static int cam_front, cam_zoom;
static int cam_mode(CAMU_Size size, int w, int h) {
    if (R_FAILED(CAMU_SetSize(cam_sel, size, CONTEXT_A))) return 0;
    CAMU_SetOutputFormat(cam_sel, OUTPUT_RGB_565, CONTEXT_A); CAMU_SetFrameRate(cam_sel, FRAME_RATE_30);
    CAMU_SetNoiseFilter(cam_sel, true); CAMU_SetAutoExposure(cam_sel, true); CAMU_SetAutoWhiteBalance(cam_sel, true);
    if (cam_zoom && size == SIZE_VGA && w == 400) { /* keep only the middle 400x240 of the full picture */
        if (R_FAILED(CAMU_SetTrimming(PORT_CAM1, true)) || R_FAILED(CAMU_SetTrimmingParamsCenter(PORT_CAM1, 400, 240, 640, 480))) return 0;
    } else CAMU_SetTrimming(PORT_CAM1, false);
    return R_SUCCEEDED(CAMU_GetMaxBytes(&cam_unit, w, h)) && R_SUCCEEDED(CAMU_SetTransferBytes(PORT_CAM1, cam_unit, w, h)) && R_SUCCEEDED(CAMU_Activate(cam_sel))
        && R_SUCCEEDED(CAMU_GetBufferErrorInterruptEvent(&cam_ev[CE_ERROR], PORT_CAM1));
}
static void cam_drop(int i) { if (cam_ev[i]) { svcCloseHandle(cam_ev[i]); cam_ev[i] = 0; } }
/* Starting capture waits for the top of the next picture, so what follows is always aligned. */
static int cam_restart(void *to, u32 size) {
    cam_drop(CE_FRAME); CAMU_StopCapture(PORT_CAM1); CAMU_ClearBuffer(PORT_CAM1);
    if (R_FAILED(CAMU_SetReceiving(&cam_ev[CE_FRAME], to, PORT_CAM1, size, (s16)cam_unit))) { cam_ev[CE_FRAME] = 0; return 0; }
    return R_SUCCEEDED(CAMU_StartCapture(PORT_CAM1));
}
static void cam_main(void *a) {
    (void)a; const u32 size = 400 * 240 * 2; int back = !cam_front; s32 i;
    while (1) {
        if (!cam_ev[CE_FRAME] && !cam_restart(cam_buf[back], size)) { if (svcWaitSynchronization(cam_ev[CE_QUIT], 20000000LL) == 0) break; continue; }
        i = -1; Result r = svcWaitSynchronizationN(&i, cam_ev, 3, false, 500000000LL);
        if (r == 0 && i == CE_QUIT) break;
        if (r == 0 && i == CE_FRAME) {
            cam_drop(CE_FRAME); LightLock_Lock(&cam_lock); cam_front = back; cam_fresh = 1; cam_frames++; LightLock_Unlock(&cam_lock); back = !back;
            if (R_FAILED(CAMU_SetReceiving(&cam_ev[CE_FRAME], cam_buf[back], PORT_CAM1, size, (s16)cam_unit))) cam_ev[CE_FRAME] = 0;
        } else { cam_drop(CE_FRAME); cam_restarts++; } /* overflow or silence: start again from a clean picture */
    }
    cam_drop(CE_FRAME);
}
static void cam_halt(void) {
    if (cam_th) { svcSignalEvent(cam_ev[CE_QUIT]); threadJoin(cam_th, U64_MAX); threadFree(cam_th); cam_th = NULL; }
    CAMU_StopCapture(PORT_CAM1); bool busy = true; for (int i = 0; busy && i < 50; i++) { if (R_FAILED(CAMU_IsBusy(&busy, PORT_CAM1))) break; if (busy) svcSleepThread(2000000); }
    CAMU_ClearBuffer(PORT_CAM1); cam_drop(CE_FRAME); cam_drop(CE_ERROR); cam_drop(CE_QUIT); CAMU_Activate(SELECT_NONE);
}
static int cam_view_start(void) {
    s32 prio = 0x30; svcGetThreadPriority(&prio, CUR_THREAD_HANDLE); cam_fresh = cam_frames = cam_restarts = 0; LightLock_Init(&cam_lock);
    if (!cam_mode(cam_zoom ? SIZE_VGA : SIZE_CTR_TOP_LCD, 400, 240) || R_FAILED(svcCreateEvent(&cam_ev[CE_QUIT], RESET_STICKY))) { cam_halt(); return 0; }
    cam_th = threadCreate(cam_main, NULL, 0x4000, prio > 0x19 ? prio - 1 : prio, -2, false); if (!cam_th) { cam_halt(); return 0; } /* ahead of the app */
    return 1;
}
void plat_cam_stats(int *f, int *r) { *f = cam_frames; *r = cam_restarts; }
int plat_cam_start(int which) {
    if (!have_cam && R_FAILED(camInit())) return 0;
    have_cam = 1; cam_sel = which == CAM_FRONT ? SELECT_IN1 : SELECT_OUT1; cam_zoom = which == CAM_ZOOM;
    for (int i = 0; i < 2; i++) if (!cam_buf[i] && !(cam_buf[i] = memalign(0x1000, i ? 400 * 240 * 2 : PHOTO_W * PHOTO_H * 2))) { plat_cam_stop(); return 0; }
    if (!cam_view_start()) { plat_cam_stop(); return 0; }
    return 1;
}
int plat_cam_frame(uint16_t *px) {
    if (!cam_th || !cam_fresh) return 0;
    LightLock_Lock(&cam_lock); memcpy(px, cam_buf[cam_front], 400 * 240 * 2); cam_fresh = 0; LightLock_Unlock(&cam_lock); return 1;
}
int plat_cam_shoot(uint16_t *px) {
    if (!cam_th) return 0;
    cam_halt(); int good = 0, ok = cam_mode(SIZE_VGA, PHOTO_W, PHOTO_H);
    for (int i = 0; ok && i < 10 && good < 4; i++) { /* the first pictures after a size change are still settling */
        s32 w = -1; if (!cam_restart(cam_buf[0], PHOTO_W * PHOTO_H * 2)) continue;
        if (svcWaitSynchronizationN(&w, &cam_ev[CE_ERROR], 2, false, 600000000LL) == 0 && w == 1) { good++; memcpy(px, cam_buf[0], PHOTO_W * PHOTO_H * 2); }
        cam_drop(CE_FRAME);
    }
    if (good) CAMU_PlayShutterSound(SHUTTER_SOUND_TYPE_NORMAL);
    cam_halt(); if (!good) cam_view_start();
    return good > 0;
}
void plat_cam_stop(void) { if (!have_cam) return; cam_halt(); camExit(); have_cam = 0; for (int i = 0; i < 2; i++) { free(cam_buf[i]); cam_buf[i] = NULL; } }

/* ---- internal storage and installed titles: looking only. Nothing here opens a file for writing or calls an AM function that changes anything. ---- */
const char *plat_internal(int twl) {
    static int ok[2]; static const char *const N[] = {"nand", "twln"}, *const R[] = {"nand:", "twln:"};
    if (!ok[twl]) ok[twl] = R_SUCCEEDED(archiveMount(twl ? ARCHIVE_NAND_TWL_FS : ARCHIVE_NAND_CTR_FS, fsMakePath(PATH_EMPTY, ""), N[twl]));
    return ok[twl] ? R[twl] : NULL;
}
uint32_t plat_game_err;
const char *plat_game(uint64_t id, int update) {
    static u64 open; static int open_up; if (id && open == id && open_up == update) return "game:";
    if (open) romfsUnmount("game");
    open = 0; plat_game_err = 0; if (!id) return NULL;
    static const FS_MediaType M[] = {MEDIATYPE_SD, MEDIATYPE_GAME_CARD, MEDIATYPE_NAND}; Result r = 0;
    for (int i = 0; i < (update ? 1 : 3); i++) { r = romfsMountFromTitle(update ? id | 0xE00000000ull : id, M[i], "game"); if (R_SUCCEEDED(r)) { open = id; open_up = update; return "game:"; } if (!i || R_SUMMARY(r) != RS_NOTFOUND) plat_game_err = r; }
    return NULL;
}
static u64 *app_ids; static u32 app_n[2], app_i;
int plat_apps_start(void) {
    free(app_ids); app_ids = NULL; app_i = app_n[0] = app_n[1] = 0; if (R_FAILED(amInit())) return 0;
    u32 want[2] = {0}; AM_GetTitleCount(MEDIATYPE_SD, &want[0]); AM_GetTitleCount(MEDIATYPE_NAND, &want[1]);
    if (want[0] + want[1] && (app_ids = malloc((want[0] + want[1]) * sizeof *app_ids))) {
        if (R_FAILED(AM_GetTitleList(&app_n[0], MEDIATYPE_SD, want[0], app_ids))) app_n[0] = 0;
        if (R_FAILED(AM_GetTitleList(&app_n[1], MEDIATYPE_NAND, want[1], app_ids + app_n[0]))) app_n[1] = 0;
    }
    if (app_n[0] + app_n[1]) return 1;
    amExit(); return 0;
}
static void smdh_text(char *o, size_t cap, const u16 *in, int max) {
    u16 t[129]; memcpy(t, in, max * 2); t[max] = 0; ssize_t n = utf16_to_utf8((u8 *)o, t, cap - 1); o[n > 0 && n < (ssize_t)cap ? n : 0] = 0;
    for (char *c = o; *c; c++) if ((unsigned char)*c < 32) *c = ' '; /* names can have line breaks */
}
/* The name and publisher are in the title's icon file. */
static int title_text(FS_MediaType m, u64 id, char *name, size_t ncap, char *by, size_t bcap) {
    u32 a[4] = {(u32)id, id >> 32, m, 0}; static const u32 f[5] = {0, 0, 2, 0x6E6F6369, 0}; Handle h; u32 got = 0; static u8 icon[0x36C0]; static u16 t[256];
    FS_Path ap = {PATH_BINARY, sizeof a, a}, fp = {PATH_BINARY, sizeof f, f};
    Result r = FSUSER_OpenFileDirectly(&h, ARCHIVE_SAVEDATA_AND_CONTENT, ap, fp, FS_OPEN_READ, 0);
    if (R_SUCCEEDED(r)) { r = FSFILE_Read(h, &got, 0, icon, sizeof icon); FSFILE_Close(h); } /* all of it from the start: the system checks its hash, and refuses part of it */
    if (R_FAILED(r) || got != sizeof icon || memcmp(icon, "SMDH", 4)) { snprintf(name, ncap, "(name unreadable, error %08lX, %lu bytes)", (unsigned long)r, (unsigned long)got); return 0; }
    static const u8 L[] = {1, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}; /* English if there is one, then any language */
    for (unsigned i = 0; i < sizeof L && !name[0]; i++) { memcpy(t, icon + 8 + L[i] * 0x200, 0x200); smdh_text(name, ncap, t, 64); smdh_text(by, bcap, t + 192, 64); }
    return name[0] != 0;
}
int plat_title_name(uint64_t id, char *name, size_t cap) {
    static const FS_MediaType M[] = {MEDIATYPE_SD, MEDIATYPE_GAME_CARD, MEDIATYPE_NAND}; char by[200];
    for (int i = 0; i < 3; i++) { name[0] = by[0] = 0; if (title_text(M[i], id, name, cap, by, sizeof by)) return 1; }
    name[0] = 0; return 0;
}
int plat_apps_next(char *line, size_t cap) {
    line[0] = 0; if (app_i >= app_n[0] + app_n[1]) { free(app_ids); app_ids = NULL; amExit(); return 0; }
    int sd = app_i < app_n[0]; FS_MediaType m = sd ? MEDIATYPE_SD : MEDIATYPE_NAND; u64 id = app_ids[app_i++]; u32 hi = id >> 32;
    int dsi = (hi >> 16) == 0x0004 && (hi & 0x8000); if (hi != 0x00040000 && hi != 0x00040010 && !dsi) return 1; /* updates, extra content and system parts aren't apps */
    char name[260] = "", by[200] = "", code[17] = ""; AM_TitleInfo ti = {0}; AM_GetTitleInfo(m, 1, &id, &ti); AM_GetTitleProductCode(m, id, code); code[16] = 0;
    if (!dsi) title_text(m, id, name, sizeof name, by, sizeof by);
    snprintf(line, cap, "%s\t%s\t%016llX\t%s\tv%u\t%s\n", name[0] ? name : "(no name)", by, (unsigned long long)id, code, ti.version, sd ? "SD" : dsi ? "internal, DSi" : "internal, system"); return 1;
}

/* ---- updating this app over the link ---- */
static Handle up_h; static const u8 *up_d; static size_t up_n, up_done;
int plat_can_update(void) { return !envIsHomebrew(); }
const char *plat_update_start(const void *d, size_t n) {
    static char m[64]; if (R_FAILED(amInit())) return "The console wouldn't start the update";
    Result r = AM_StartCiaInstall(MEDIATYPE_SD, &up_h); if (R_FAILED(r)) { amExit(); snprintf(m, sizeof m, "The update couldn't start (%08lX)", (unsigned long)r); return m; }
    up_d = d; up_n = n; up_done = 0; aptSetHomeAllowed(false); return NULL;
}
int plat_update_step(size_t *done, const char **err) {
    static char m[64]; static u8 b[0x8000]; u32 k = up_n - up_done < sizeof b ? up_n - up_done : sizeof b, w = 0; *err = NULL; memcpy(b, up_d + up_done, k);
    Result r = FSFILE_Write(up_h, &w, up_done, b, k, FS_WRITE_FLUSH); up_done += w; *done = up_done;
    if (R_SUCCEEDED(r) && w == k && up_done < up_n) return 0;
    if (R_FAILED(r) || w != k) AM_CancelCIAInstall(up_h); else r = AM_FinishCiaInstall(up_h); /* the old version stays until this succeeds */
    if (R_FAILED(r) || w != k) { snprintf(m, sizeof m, "The update didn't install (%08lX)", (unsigned long)r); *err = m; } else aptSetChainloaderToSelf();
    amExit(); aptSetHomeAllowed(true); return 1;
}

/* ---- screens ---- */
static void show(gfxScreen_t s, const Canvas *c) { /* the panels are mounted sideways: columns, bottom to top, BGR */
    u8 *fb = gfxGetFramebuffer(s, GFX_LEFT, NULL, NULL); int w = c->w;
    for (int x0 = 0; x0 < w; x0 += 16) { int x1 = x0 + 16 < w ? x0 + 16 : w; /* small blocks keep both sides in cache */
        for (int y = 0; y < 240; y++) { const Color *p = c->px + y * w; for (int x = x0; x < x1; x++) { u8 *q = fb + (x * 240 + 239 - y) * 3; Color v = p[x]; q[0] = v; q[1] = v >> 8; q[2] = v >> 16; } } }
}
static uint32_t keymap(u32 k) {
    static const struct { u32 a; uint32_t b; } M[] = {{KEY_A,K_A},{KEY_B,K_B},{KEY_X,K_X},{KEY_Y,K_Y},{KEY_DUP,K_UP},{KEY_DDOWN,K_DOWN},{KEY_DLEFT,K_LEFT},{KEY_DRIGHT,K_RIGHT},{KEY_L,K_L},{KEY_R,K_R},{KEY_ZL,K_L},{KEY_ZR,K_R},{KEY_START,K_START},{KEY_SELECT,K_SELECT},{KEY_TOUCH,K_TOUCH}};
    uint32_t r = 0; for (unsigned i = 0; i < sizeof M / sizeof *M; i++) if (k & M[i].a) r |= M[i].b; return r;
}
int main(void) {
    osSetSpeedupEnable(true); /* 804 MHz on New models */
    gfxInitDefault(); gfxSetDoubleBuffering(GFX_TOP, true); gfxSetDoubleBuffering(GFX_BOTTOM, true);
    have_ac = R_SUCCEEDED(acInit()); have_ps = R_SUCCEEDED(psInit()); have_snd = R_SUCCEEDED(csndInit());
    u32 *soc = memalign(0x1000, 0x80000); int have_soc = soc && R_SUCCEEDED(socInit(soc, 0x80000));
    app_init();
    while (aptMainLoop()) {
        hidScanInput(); touchPosition t; hidTouchRead(&t); circlePosition c; hidCircleRead(&c);
        static int lx, ly; u32 h = hidKeysHeld(); if (h & KEY_TOUCH) { lx = t.px; ly = t.py; }
        Input in = {keymap(hidKeysDown()), keymap(h), keymap(hidKeysUp()), lx, ly, c.dy};
        if (!app_frame(&in, plat_ms())) break;
        if (app_dirty) { app_dirty = 0; show(GFX_TOP, &app_top); show(GFX_BOTTOM, &app_bot); gfxFlushBuffers(); gfxSwapBuffers(); }
        gspWaitForVBlank();
    }
    plat_mic_stop(); if (micbuf) { micExit(); free(micbuf); } plat_cam_stop(); plat_play_stop();
    if (have_snd) csndExit(); if (have_ps) psExit(); if (have_ac) acExit(); if (have_soc) socExit(); free(soc); gfxExit(); return 0;
}
