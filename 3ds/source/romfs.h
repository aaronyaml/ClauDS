#pragma once
#include <stdint.h>
#include <stddef.h>
/* Reads the files in a game's RomFS, given its raw bytes by plat_game_read. There's nothing here that writes.
   Everything in it comes from the game, so every offset is checked before it's used. */
typedef struct { int dir; uint32_t at; uint64_t pos, size; } RomEnt; /* at: where its entry is in the table. pos: where its data is */
const char *rom_open(void);   /* loads the list of files. NULL, or what went wrong */
void rom_close(void);
int  rom_find(const char *path, RomEnt *e);  /* path starts with /. 1 if it's there */
/* Goes through a folder: set *it to 0 first. 0 when there are no more. */
int  rom_next(const RomEnt *dir, uint32_t *it, char *name, size_t cap, RomEnt *e);
int  rom_read(const RomEnt *f, uint64_t from, void *o, size_t n); /* 1 if all of it was read */
