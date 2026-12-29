#include "romfs.h"
#include "plat.h"
#include <stdlib.h>
#include <string.h>
#define NONE 0xFFFFFFFFu
#define MOST (16u << 20) /* a list of files bigger than this isn't one */
static uint8_t *dirs, *files; static uint32_t ndirs, nfiles; static uint64_t base, data;
static uint32_t u32le(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t u64le(const uint8_t *p) { return u32le(p) | (uint64_t)u32le(p + 4) << 32; }
void rom_close(void) { free(dirs); free(files); dirs = files = NULL; ndirs = nfiles = 0; }
static uint8_t *table(uint64_t at, uint32_t n) { uint8_t *b = n <= MOST ? malloc(n + 1) : NULL; if (b && !plat_game_read(at, b, n)) { free(b); b = NULL; } return b; }
const char *rom_open(void) {
    uint8_t h[0x60]; rom_close(); base = 0;
    if (!plat_game_read(0, h, sizeof h)) return "its first part couldn't be read";
    if (!memcmp(h, "IVFC", 4)) { /* hashes come first. The files are after the first of them, at the next whole block */
        uint32_t sh = u32le(h + 0x4C); if (sh < 4 || sh > 24) return "it isn't laid out as expected";
        uint64_t b = 1ull << sh; base = (0x60 + (uint64_t)u32le(h + 8) + b - 1) / b * b;
        if (!plat_game_read(base, h, 0x28)) return "its header couldn't be read";
    }
    if (u32le(h) != 0x28) return "it isn't laid out as expected";
    ndirs = u32le(h + 0x10); nfiles = u32le(h + 0x20); data = base + u32le(h + 0x24);
    if (ndirs < 0x18 || !(dirs = table(base + u32le(h + 0x0C), ndirs)) || !(files = table(base + u32le(h + 0x1C), nfiles))) { rom_close(); return "its list of files couldn't be read"; }
    return NULL;
}
/* The entry at an offset, or NULL if it isn't wholly inside its table. */
static const uint8_t *entry(int dir, uint32_t at) {
    const uint8_t *t = dir ? dirs : files; uint32_t n = dir ? ndirs : nfiles, head = dir ? 0x18 : 0x20;
    if (!t || (at & 3) || at >= n || n - at < head) return NULL;
    return u32le(t + at + head - 4) <= n - at - head ? t + at : NULL;
}
static int fill(int dir, uint32_t at, char *name, size_t cap, RomEnt *e) { /* the name goes from UTF-16 to UTF-8. 1 if the entry is good */
    const uint8_t *p = entry(dir, at); if (!p) return 0;
    uint32_t head = dir ? 0x18 : 0x20, n = u32le(p + head - 4) / 2; size_t k = 0; p += head;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t c = p[i*2] | p[i*2+1] << 8;
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n) { uint32_t d = p[i*2+2] | p[i*2+3] << 8; if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i++; } }
        if (c >= 0xD800 && c < 0xE000) c = '?'; /* half a pair means nothing */
        if (k + 5 > cap) break;
        if (c < 0x80) name[k++] = c < 32 ? '?' : c;
        else if (c < 0x800) { name[k++] = 0xC0 | c >> 6; name[k++] = 0x80 | (c & 63); }
        else if (c < 0x10000) { name[k++] = 0xE0 | c >> 12; name[k++] = 0x80 | (c >> 6 & 63); name[k++] = 0x80 | (c & 63); }
        else { name[k++] = 0xF0 | c >> 18; name[k++] = 0x80 | (c >> 12 & 63); name[k++] = 0x80 | (c >> 6 & 63); name[k++] = 0x80 | (c & 63); }
    }
    name[k] = 0; e->dir = dir; e->at = at; e->pos = e->size = 0;
    if (!dir) { p -= head; e->pos = u64le(p + 8); e->size = u64le(p + 16); if (e->pos >> 40 || e->size >> 32) return 0; e->pos += data; }
    return 1;
}
/* *it: 0 to start, then the next entry's offset + 1, with the top bit set once it's on to files. */
int rom_next(const RomEnt *dir, uint32_t *it, char *name, size_t cap, RomEnt *e) {
    const uint8_t *p; uint32_t at; int d = !(*it >> 31);
    if (!*it) { if (!dir->dir || !(p = entry(1, dir->at))) return 0; at = u32le(p + 8); } else if (*it == NONE) return 0; else at = (*it & 0x7FFFFFFF) - 1;
    if (d && at == NONE) at = 0x7FFFFFFE;
    if (d && at == 0x7FFFFFFE) { if (!(p = entry(1, dir->at))) return 0; at = u32le(p + 12); d = 0; if (at == NONE) { *it = NONE; return 0; } }
    if (!(p = entry(d, at)) || !fill(d, at, name, cap, e)) { *it = NONE; return 0; }
    uint32_t next = u32le(p + 4); /* a damaged list could go round in circles, so callers count */
    *it = next != NONE ? (next + 1) | (d ? 0 : 1u << 31) : d ? 0x7FFFFFFF : NONE; return 1;
}
int rom_find(const char *path, RomEnt *e) {
    char name[400]; if (*path != '/' || !fill(1, 0, name, sizeof name, e)) return 0;
    while (*path == '/') path++;
    while (*path) {
        size_t n = strcspn(path, "/"); uint32_t it = 0; RomEnt k; int got = 0, most = 100000;
        while (!got && most-- && rom_next(e, &it, name, sizeof name, &k)) got = strlen(name) == n && !memcmp(name, path, n) && (k.dir || !path[n]);
        if (!got) return 0;
        *e = k; path += n; while (*path == '/') path++;
    }
    return 1;
}
int rom_read(const RomEnt *f, uint64_t from, void *o, size_t n) { return !f->dir && from <= f->size && n <= f->size - from && (!n || plat_game_read(f->pos + from, o, n)); }
