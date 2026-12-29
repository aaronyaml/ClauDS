#pragma once
#include <stddef.h>
/* File operations Claude may ask for. Anything that writes is limited to a few folders on the SD card, always.
   nand:/ and twl:/ are the console's internal storage: they can be listed and read, never written. */
int  sd_can_read(const char *path);   /* 1 if allowed */
int  sd_can_write(const char *path);
int  sd_exists(const char *path, long *size);
char *sd_list(const char *path, size_t *n);
char *sd_read(const char *path, size_t *n, size_t max);
/* Both keep a backup of what was there and return NULL on success or a message. */
const char *sd_write(const char *path, const void *d, size_t n);
const char *sd_delete(const char *path);
/* The same as sd_write a slice at a time, so the screen can show progress. The data must stay put until it's done.
   Start returns a message if it can't. Step returns 1 when finished, with *err NULL on success. One file at a time. */
const char *sd_write_start(const char *path, const void *d, size_t n);
int  sd_write_step(size_t max, size_t *done, const char **err);
int  sd_mkdirs(const char *path);     /* creates the folders above path */
/* Mods for one game, given by its 16-digit title ID. Luma loads them from /luma/titles. */
int  sd_is_game(const char *id);      /* 1 if it may have mods: never a system title, or ClauDS */
int  sd_is_mod(const char *path);
/* Installing one: check the list ("size<tab>path<newline>" for each file), start, then feed the files' contents one after the other.
   data returns 1 at the end, with *err NULL if the mod is in place. Until then the game's folder isn't touched. end cleans up. */
const char *sd_mod_check(const char *id, const char *list, int *files, size_t *total, int *code);
const char *sd_mod_start(const char *id, const char *list);
int  sd_mod_data(const char *d, size_t n, size_t *done, const char **err);
void sd_mod_end(void);
const char *sd_mod_off(const char *id);  /* moves the game's mods to the backup folder */
const char *sd_mod_back(const char *id); /* swaps in the newest ones from there */
int  sd_mod_enabled(void);            /* Luma's "Enable game patching": 1 on, 0 off, -1 unknown */
/* Copying a game's own files out. root is game:/<title ID> or update:/<title ID>, list has a path on each line.
   start gives each file's size on a line of its own (free it) and the total. data fills o and returns 1 once everything has been read. */
const char *sd_take_start(const char *root, const char *list, char **sizes, size_t *total);
int  sd_take_data(char *o, size_t cap, size_t *n, size_t *done, const char **err);
void sd_take_end(void);
