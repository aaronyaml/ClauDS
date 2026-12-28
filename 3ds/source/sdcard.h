#pragma once
#include <stddef.h>
/* File operations Claude may ask for. Anything that writes is limited to a few folders, always. */
int  sd_can_read(const char *path);   /* 1 if allowed */
int  sd_can_write(const char *path);
int  sd_exists(const char *path, long *size);
char *sd_list(const char *path, size_t *n);
char *sd_read(const char *path, size_t *n, size_t max);
/* Both keep a backup of what was there and return NULL on success or a message. */
const char *sd_write(const char *path, const void *d, size_t n);
const char *sd_delete(const char *path);
int  sd_mkdirs(const char *path);     /* creates the folders above path */
