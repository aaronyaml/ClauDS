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
