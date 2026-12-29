#pragma once
#include <stdint.h>
#include <stddef.h>
#include "gfx.h"
/* Everything the app needs from the machine. plat_3ds.c is the console, host/plat_host.c is for tests. */
enum { K_A = 1, K_B = 2, K_X = 4, K_Y = 8, K_UP = 16, K_DOWN = 32, K_LEFT = 64, K_RIGHT = 128, K_L = 256, K_R = 512, K_START = 1024, K_SELECT = 2048, K_TOUCH = 4096 };
typedef struct { uint32_t down, held, up; int tx, ty; int stick_y; } Input;
uint32_t plat_ms(void);
int  plat_random(void *p, size_t n); /* returns 0 if the system's secure generator wasn't available */
int  plat_wifi(void);
int  plat_battery(int *charging); /* percent, or -1 if the console won't say */
/* Opens the system keyboard. Returns 1 if the user confirmed. */
int  plat_keyboard(char *buf, size_t cap, const char *hint, int multiline);
/* 16-bit mono microphone samples at about 16 kHz. */
#define MIC_RATE 16364
int  plat_mic_start(void);
int  plat_mic_read(int16_t *out, int max);
void plat_mic_stop(void);
/* 16-bit mono at 16 kHz. Copies the samples. */
#define SPK_RATE 16000
void plat_play(const int16_t *pcm, int n);
int  plat_playing(void);
void plat_play_stop(void);
/* Camera, RGB565. The viewfinder is 400x240, a photo is PHOTO_W x PHOTO_H. */
#define PHOTO_W 640
#define PHOTO_H 480
enum { CAM_BACK, CAM_FRONT, CAM_ZOOM }; /* ZOOM: the middle of the back camera at full resolution, for reading codes */
int  plat_cam_start(int which);
int  plat_cam_frame(uint16_t *px); /* 1 when px holds a new picture */
int  plat_cam_shoot(uint16_t *px);
void plat_cam_stop(void);
void plat_cam_stats(int *frames, int *restarts); /* since the camera was started */
/* Runs one slow job beside the app, so the screen doesn't stutter. */
int  plat_job(void (*fn)(void));  /* 1 if it started */
int  plat_job_busy(void);
void plat_job_wait(void);
/* Internal storage, only ever opened for reading. Gives the prefix of its root, or NULL if it can't be opened. */
const char *plat_internal(int twl); /* 0: 3DS side, 1: DSi side */
/* A game's own data files (its RomFS), or its update's. Only ever read. 1 if it's open, or 0 with the reason in plat_game_err.
   The last one stays open; id 0 closes it. */
int  plat_game(uint64_t id, int update);
int  plat_game_read(uint64_t at, void *o, size_t n); /* raw bytes of the open one, for romfs.c. 1 if all of them were read */
extern const char *plat_game_err;
/* Lists installed titles one at a time, because each takes a moment. next returns 0 at the end, or 1 with a line (empty to skip). */
int  plat_apps_start(void);
int  plat_apps_next(char *line, size_t cap);
int  plat_title_name(uint64_t id, char *name, size_t cap); /* 0 if it isn't on this console or in the card slot */
/* Installs a new version of this app over itself, a slice at a time like sd_write. The caller has checked it is this app.
   Afterwards the new version starts by itself once app_frame returns 0. */
int  plat_can_update(void); /* 0 in the Homebrew Launcher version, which isn't an installed title */
const char *plat_update_start(const void *d, size_t n);
int  plat_update_step(size_t *done, const char **err);
extern const char *plat_sd; /* prefix of the SD card root, without a trailing slash */
void app_init(void);
int  app_frame(const Input *in, uint32_t now); /* returns 0 to quit */
extern Canvas app_top, app_bot; extern int app_dirty;
