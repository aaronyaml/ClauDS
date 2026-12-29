/* Runs the console app on a desktop for tests. Reads a script from stdin:
   press <keys> | hold <keys> <ms> | touch <x> <y> | wait <ms> | type <text> | shot <file> | mic <ms-of-tone> | quit */
#include "plat.h"
#include "romfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
const char *plat_sd = "./sd";
const char *plat_internal(int twl) { return twl ? NULL : getenv("CLAUDS_NAND"); }
/* CLAUDS_GAME: a RomFS image that stands in for the one game this console has */
const char *plat_game_err; static FILE *game_f;
int plat_game_read(uint64_t at, void *o, size_t n) { return game_f && !fseek(game_f, at, SEEK_SET) && fread(o, 1, n, game_f) == n; }
int plat_game(uint64_t id, int update) {
    if (id && game_f) return 1; if (game_f) { rom_close(); fclose(game_f); game_f = NULL; } plat_game_err = NULL; if (!id) return 0;
    if (id != 0x0004000000055D00ull || update || !getenv("CLAUDS_GAME") || !(game_f = fopen(getenv("CLAUDS_GAME"), "rb"))) { plat_game_err = "Title C8804478"; return 0; }
    if ((plat_game_err = rom_open())) { fclose(game_f); game_f = NULL; return 0; } return 1;
}
static size_t up_n, up_done; static const void *up_d; int plat_can_update(void) { return !getenv("CLAUDS_3DSX"); }
const char *plat_update_start(const void *d, size_t n) { up_d = d; up_n = n; up_done = 0; return NULL; }
int plat_update_step(size_t *done, const char **err) { usleep(20000); up_done += 32768; if (up_done > up_n) up_done = up_n; *done = up_done; *err = NULL; if (up_done < up_n) return 0; FILE *f = fopen("installed.cia", "wb"); fwrite(up_d, 1, up_n, f); fclose(f); return 1; }
static int app_i; int plat_apps_start(void) { app_i = 0; return 1; }
int plat_title_name(uint64_t id, char *n, size_t cap) { if (id != 0x0004000000055D00ull) return 0; snprintf(n, cap, "Snake Quest"); return 1; }
int plat_apps_next(char *l, size_t cap) { if (app_i++ >= 150) return 0; if (app_i == 90) snprintf(l, cap, "Anemone3DS\tAstronautlevel\t000400000BB52E00\tCTR-P-ANEM\tv2048\tSD\n"); return 1; }
static char typed[4000]; static int mic_on, tone_ms, spk_until; static uint32_t mic_t; static long played;
uint32_t plat_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); static time_t s; if (!s) s = t.tv_sec; return (t.tv_sec - s) * 1000 + t.tv_nsec / 1000000 + 1; }
int plat_random(void *p, size_t n) { int f = open("/dev/urandom", O_RDONLY); if (read(f, p, n) < 0) abort(); close(f); return !getenv("CLAUDS_WEAK"); }
int plat_wifi(void) { return 1; }
int plat_battery(int *c) { const char *b = getenv("CLAUDS_BATTERY"); *c = b && strchr(b, '+'); return b ? atoi(b) : 82; }
int plat_keyboard(char *b, size_t cap, const char *h, int m) { (void)m; printf("keyboard: %s\n", h); if (!typed[0]) return 0; snprintf(b, cap, "%s", typed); typed[0] = 0; return 1; }
int plat_mic_start(void) { mic_on = 1; mic_t = plat_ms(); return 1; }
int plat_mic_read(int16_t *o, int max) {
    static double ph; uint32_t now = plat_ms(); int n = (now - mic_t) * MIC_RATE / 1000; if (!mic_on || n < 1) return 0; if (n > max) n = max; mic_t = now;
    for (int i = 0; i < n; i++) { ph += 220 * 6.2832 / MIC_RATE; o[i] = tone_ms > 0 ? sin(ph) * 6000 : rand() % 60 - 30; }
    if (tone_ms > 0) tone_ms -= n * 1000 / MIC_RATE;
    return n;
}
void plat_mic_stop(void) { mic_on = 0; }
void plat_play(const int16_t *p, int n) { (void)p; played += n; printf("play %d samples\n", n); spk_until = plat_ms() + n * 1000 / SPK_RATE / 8; }
int plat_playing(void) { return (int)plat_ms() < spk_until; }
void plat_play_stop(void) { spk_until = 0; }
static int cam; static void fakecam(uint16_t *p, int w, int h) { for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) p[y * w + x] = (x * 31 / w) << 11 | (y * 63 / h) << 5 | (cam ? 20 : 8); }
int plat_cam_start(int s) { cam = s; return 1; }
int plat_cam_frame(uint16_t *p) { /* CLAUDS_CAM: a 400x240 PPM to pretend the camera sees */
    const char *n = getenv("CLAUDS_CAM"); FILE *f = n ? fopen(n, "rb") : NULL; int w, h; unsigned char c[3];
    if (f && fscanf(f, "P6 %d %d 255%*c", &w, &h) == 2 && w == 400 && h == 240) { for (int i = 0; i < w * h; i++) if (fread(c, 1, 3, f) == 3) p[i] = (c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3; } else fakecam(p, 400, 240);
    if (f) fclose(f);
    return 1; }
int plat_cam_shoot(uint16_t *p) { fakecam(p, PHOTO_W, PHOTO_H); return 1; }
void plat_cam_stop(void) {}
void plat_cam_stats(int *f, int *r) { *f = 1; *r = 0; }
int plat_job(void (*fn)(void)) { fn(); return 1; }
int plat_job_busy(void) { return 0; }
void plat_job_wait(void) {}
static void shot(const char *name) {
    FILE *f = fopen(name, "wb"); fprintf(f, "P6\n400 484\n255\n");
    for (int y = 0; y < 484; y++) for (int x = 0; x < 400; x++) { Color c = 0x888888; if (y < 240) c = app_top.px[y * 400 + x]; else if (y >= 244 && x >= 40 && x < 360) c = app_bot.px[(y - 244) * 320 + x - 40]; fputc(c >> 16, f); fputc(c >> 8, f); fputc(c, f); }
    fclose(f);
}
static uint32_t keys(const char *s) {
    static const struct { const char *n; uint32_t k; } K[] = {{"A",K_A},{"B",K_B},{"X",K_X},{"Y",K_Y},{"UP",K_UP},{"DOWN",K_DOWN},{"LEFT",K_LEFT},{"RIGHT",K_RIGHT},{"L",K_L},{"R",K_R},{"START",K_START},{"SELECT",K_SELECT}};
    for (unsigned i = 0; i < sizeof K / sizeof *K; i++) if (!strcmp(K[i].n, s)) return K[i].k;
    fprintf(stderr, "bad key %s\n", s); exit(2);
}
static int step(Input in) { int r = app_frame(&in, plat_ms()); usleep(16000); return r; }
int main(void) {
    char l[4096]; setvbuf(stdout, NULL, _IOLBF, 0); if (getenv("CLAUDS_SD")) plat_sd = getenv("CLAUDS_SD"); app_init(); Input none = {0};
    while (fgets(l, sizeof l, stdin)) {
        l[strcspn(l, "\n")] = 0; char *a = strchr(l, ' '); if (a) *a++ = 0; else a = "";
        if (!strcmp(l, "press")) { Input i = {0}; i.down = i.held = keys(a); if (!step(i)) { puts("app quit"); return 0; } step(none); }
        else if (!strcmp(l, "touch")) { Input i = {0}; i.down = i.held = K_TOUCH; sscanf(a, "%d %d", &i.tx, &i.ty); step(i); step(none); }
        else if (!strcmp(l, "hold")) { char k[16]; int ms = 0; sscanf(a, "%15s %d", k, &ms); Input i = {0}; i.down = i.held = keys(k); uint32_t e = plat_ms() + ms; while (plat_ms() < e) { step(i); i.down = 0; } step(none); }
        else if (!strcmp(l, "wait")) { uint32_t e = plat_ms() + atoi(a); while (plat_ms() < e) step(none); }
        else if (!strcmp(l, "type")) snprintf(typed, sizeof typed, "%s", a);
        else if (!strcmp(l, "mic")) tone_ms = atoi(a);
        else if (!strcmp(l, "shot")) { app_dirty = 1; step(none); shot(a); }
        else if (!strcmp(l, "quit")) break;
    }
    printf("played %ld samples in total\n", played); return 0;
}
