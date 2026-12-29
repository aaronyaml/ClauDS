#include "sdcard.h"
#include "plat.h"
#include "romfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <dirent.h>
#include <unistd.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
/* The only places Claude can write, besides one game's own mod folders (see sd_is_mod). Firmware, Luma itself, the boot files and installed titles are all outside. */
static const char *const WRITABLE[] = {"/3ds/", "/themes/", "/splashes/", NULL};
/* The SD card is FAT: case-insensitive, with ~1 short names. Anything ambiguous is refused. */
static int clean(const char *p) {
    size_t n = strlen(p); if (p[0] != '/' || n > 200) return 0;
    if (strpbrk(p, ":\\*?\"<>|~")) return 0;
    for (const char *s = p; *s; s++) if ((unsigned char)*s < 32) return 0;
    for (const char *s = p + 1; ; ) {
        const char *e = strchr(s, '/'); size_t l = e ? (size_t)(e - s) : strlen(s);
        if (!l) return e == NULL && s == p + 1; /* only "/" may have an empty part */
        if (s[l-1] == '.' || s[l-1] == ' ' || s[0] == ' ') return 0; /* also covers . and .. */
        if (!e) return 1;
        s = e + 1; if (!*s) return 1;
    }
}
/* A game or app the user installed or put in the slot. System titles, whose mods could stop the console starting, begin differently. ClauDS itself is left out too. */
int sd_is_game(const char *id) {
    int n = 0; while (n < 16 && ((id[n] >= '0' && id[n] <= '9') || ((id[n] | 32) >= 'a' && (id[n] | 32) <= 'f'))) n++;
    return n == 16 && (!id[16] || id[16] == '/') && !strncmp(id, "00040000", 8) && strncasecmp(id + 8, "0FC1D500", 8);
}
/* The files Luma loads for one game, and nothing else in /luma. default.3gx, which would load into every game, isn't one of them. */
int sd_is_mod(const char *p) {
    static const char *const F[] = {"code.ips", "code.ups", "code.bin", "exheader.bin", "locale.txt", "cheats.txt", NULL};
    if (!strncasecmp(p, "/luma/titles/", 13) && sd_is_game(p + 13) && p[29] == '/') {
        for (int i = 0; F[i]; i++) if (!strcasecmp(p + 30, F[i])) return 1;
        return !strncasecmp(p + 30, "romfs/", 6) && p[36];
    }
    if (strncasecmp(p, "/luma/plugins/", 14) || !sd_is_game(p + 14) || p[30] != '/') return 0;
    size_t n = strlen(p + 31); return n > 4 && !strchr(p + 31, '/') && !strcasecmp(p + 31 + n - 4, ".3gx");
}
static int own(const char *p) { return !strncasecmp(p, "/3ds/clauds", 11) && (!p[11] || p[11] == '/'); }
/* Internal storage. Returns the path inside it, or NULL for an SD card path. */
static const char *inner(const char *p, int *twl) {
    if (!strncasecmp(p, "nand:/", 6)) { *twl = 0; return p + 5; }
    if (!strncasecmp(p, "twl:/", 5)) { *twl = 1; return p + 4; }
    return NULL;
}
/* A game's own files: game:/<title ID>/path, or update:/<title ID>/path. Returns the path inside, starting with /. */
static const char *in_game(const char *p, int *update) {
    *update = !strncasecmp(p, "update:/", 8); if (!*update && strncasecmp(p, "game:/", 6)) return NULL;
    p += *update ? 8 : 6; return sd_is_game(p) && p[16] == '/' ? p + 16 : NULL;
}
/* What identifies this console or its accounts stays private, even for reading. */
static int secret(const char *p) {
    static const char *const S[] = {"movable.sed", "SecureInfo_", "LocalFriendCodeSeed_", "00010032", "00010038", NULL}; /* the last two are the friends and account saves */
    for (; (p = strchr(p, '/')); p++) for (int i = 0; S[i]; i++) if (!strncasecmp(p + 1, S[i], strlen(S[i]))) return 1;
    return 0;
}
int sd_can_read(const char *p) {
    int twl; const char *in = inner(p, &twl); if (in) return clean(in) && !secret(in);
    if ((in = in_game(p, &twl))) return clean(in);
    return clean(p) && strcasecmp(p, "/3ds/ClauDS/config.txt") && strcasecmp(p, "/3ds/ClauDS/config.new"); /* those hold the key */
}
int sd_can_write(const char *p) {
    if (!clean(p) || own(p) || p[strlen(p) - 1] == '/') return 0;
    for (int i = 0; WRITABLE[i]; i++) if (!strncasecmp(p, WRITABLE[i], strlen(WRITABLE[i])) && p[strlen(WRITABLE[i])]) return 1;
    return sd_is_mod(p);
}
/* Finds something inside a game, opening the game first if need be. */
static int game_find(const char *p, RomEnt *e) { int up; const char *in = in_game(p, &up); return in && plat_game(strtoull(in - 16, NULL, 16), up) && rom_find(in, e); }
static int is_game_path(const char *p) { return !strncasecmp(p, "game:", 5) || !strncasecmp(p, "update:", 7); }
static char *full(const char *p, char *b, size_t n) { snprintf(b, n, "%s%s", plat_sd, p); return b; }
static char *full_read(const char *p, char *b, size_t n) { /* the only way to internal storage: used for looking and reading, never for writing */
    int twl; const char *in = inner(p, &twl), *root; if (is_game_path(p)) return NULL; /* those go through game_find */
    if (!in) return full(p, b, n);
    if (!(root = plat_internal(twl))) return NULL;
    snprintf(b, n, "%s%s", root, in); return b;
}
int sd_exists(const char *p, long *size) { char b[320]; struct stat s; RomEnt e; if (is_game_path(p)) { if (!game_find(p, &e)) return 0; if (size) *size = e.size; return e.dir ? 2 : 1; } if (!full_read(p, b, sizeof b) || stat(b, &s)) return 0; if (size) *size = s.st_size; return S_ISDIR(s.st_mode) ? 2 : 1; }
int sd_mkdirs(const char *p) {
    char b[320]; full(p, b, sizeof b); size_t skip = strlen(plat_sd) + 1;
    for (char *s = b + skip; *s; s++) if (*s == '/') { *s = 0; mkdir(b, 0777); *s = '/'; }
    return 0;
}
static char *game_list(const char *p, size_t *n) {
    RomEnt d, e; uint32_t it = 0; char name[256]; size_t cap = 4096, len = 0; int count = 0; if (!game_find(p, &d) || !d.dir) return NULL;
    char *o = malloc(cap);
    while (o && count++ < 5000 && rom_next(&d, &it, name, sizeof name, &e)) {
        if (len + 300 > cap) { char *q = realloc(o, cap *= 2); if (!q) break; o = q; }
        if (e.dir) len += snprintf(o + len, cap - len, "%s/\n", name); else len += snprintf(o + len, cap - len, "%s\t%llu\n", name, (unsigned long long)e.size);
    }
    *n = len; return o;
}
char *sd_list(const char *p, size_t *n) {
    if (is_game_path(p)) return game_list(p, n);
    char b[320]; DIR *d = full_read(p, b, sizeof b) ? opendir(b) : NULL; if (!d) return NULL;
    size_t cap = 4096, len = 0; char *o = malloc(cap); struct dirent *e; int count = 0;
    while (o && (e = readdir(d)) && count++ < 5000) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char f[640]; struct stat s; snprintf(f, sizeof f, "%s/%s", b, e->d_name); int ok = !stat(f, &s);
        if (len + 300 > cap) { char *q = realloc(o, cap *= 2); if (!q) break; o = q; }
        if (ok && S_ISDIR(s.st_mode)) len += snprintf(o + len, cap - len, "%.255s/\n", e->d_name);
        else len += snprintf(o + len, cap - len, "%.255s\t%ld\n", e->d_name, ok ? (long)s.st_size : -1L);
    }
    closedir(d); *n = len; return o;
}
char *sd_read(const char *p, size_t *n, size_t max) {
    if (is_game_path(p)) { RomEnt e; if (!game_find(p, &e) || e.dir || e.size > max) return NULL; char *o = malloc(e.size + 1); if (o && !rom_read(&e, 0, o, e.size)) { free(o); o = NULL; } *n = e.size; return o; }
    char b[320]; FILE *f = full_read(p, b, sizeof b) ? fopen(b, "rb") : NULL; if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); rewind(f);
    if (l < 0 || (size_t)l > max) { fclose(f); return NULL; }
    char *o = malloc(l + 1); if (o) { *n = fread(o, 1, l, f); if (*n != (size_t)l) { free(o); o = NULL; } }
    fclose(f); return o;
}
static const char *backup(const char *p) { /* moves the file aside */
    char from[320], to[400], flat[220]; full(p, from, sizeof from);
    snprintf(flat, sizeof flat, "%s", p + 1); for (char *s = flat; *s; s++) if (*s == '/') *s = '_';
    if (strlen(flat) > 120) memmove(flat, flat + strlen(flat) - 120, 121);
    sd_mkdirs("/3ds/ClauDS/backup/x");
    snprintf(to, sizeof to, "%s/3ds/ClauDS/backup/%lld-%u-%s", plat_sd, (long long)time(NULL), (unsigned)(plat_ms() % 100000), flat);
    return rename(from, to) ? "Couldn't back up the existing file, so nothing was changed" : NULL;
}
static struct { FILE *f; const char *d; size_t n, done; int ex; char path[220], to[320], tmp[330]; } wr;
const char *sd_write_start(const char *p, const void *d, size_t n) {
    if (!sd_can_write(p)) return "That path can't be written"; /* checked again here, so no caller can skip it */
    if (wr.f) return "Another file is still being written";
    if (strlen(p) >= sizeof wr.path) return "That path is too long";
    full(p, wr.to, sizeof wr.to); snprintf(wr.tmp, sizeof wr.tmp, "%s.new", wr.to); snprintf(wr.path, sizeof wr.path, "%s", p); sd_mkdirs(p);
    wr.ex = sd_exists(p, NULL); if (wr.ex == 2) return "There's a folder with that name";
    wr.d = d; wr.n = n; wr.done = 0; wr.f = fopen(wr.tmp, "wb"); return wr.f ? NULL : "Couldn't write to the SD card";
}
int sd_write_step(size_t max, size_t *done, const char **err) {
    size_t k = wr.n - wr.done; if (k > max) k = max; *err = NULL;
    size_t w = k ? fwrite(wr.d + wr.done, 1, k, wr.f) : 0; wr.done += w; *done = wr.done;
    if (w == k && wr.done < wr.n) return 0;
    int bad = fclose(wr.f) != 0 || w != k; wr.f = NULL; /* old file stays until the new one is complete */
    if (bad) { remove(wr.tmp); *err = "The SD card is full or not writable"; return 1; }
    if (wr.ex && (*err = backup(wr.path))) { remove(wr.tmp); return 1; }
    if (rename(wr.tmp, wr.to)) *err = "Couldn't finish writing the file";
    return 1;
}
const char *sd_write(const char *p, const void *d, size_t n) {
    const char *e = sd_write_start(p, d, n); size_t done; if (e) return e;
    while (!sd_write_step(n, &done, &e)) { } return e;
}
const char *sd_delete(const char *p) {
    if (!sd_can_write(p)) return "That path can't be changed";
    int ex = sd_exists(p, NULL); if (!ex) return "No such file"; if (ex == 2) return "Folders can't be deleted, only files";
    return backup(p);
}

/* ---- a whole mod ----
   It's put together in ClauDS's own folder and moved into place once every file is there, so a game never sees half a mod.
   Whatever the game had before moves to the backup folder. */
#define STAGE "/3ds/ClauDS/mods/new"
#define BACKUPS "/3ds/ClauDS/backup"
static struct { char id[17], *list; const char *at; FILE *f; size_t left, total, done; } md;
static void rm_tree(char *b, size_t cap) { /* only ever used on STAGE */
    DIR *d = opendir(b); struct dirent *e; size_t l = strlen(b);
    while (d && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || l + strlen(e->d_name) + 2 > cap) continue;
        struct stat s; sprintf(b + l, "/%s", e->d_name); if (!lstat(b, &s) && S_ISDIR(s.st_mode)) rm_tree(b, cap); else remove(b);
        b[l] = 0;
    }
    if (d) closedir(d);
    rmdir(b);
}
static const char *mod_line(const char *s, char *rel, size_t cap, size_t *size) { /* "size<tab>path<newline>". Returns the next line, or NULL if this one is wrong */
    const char *e = strchr(s, '\n'), *t = strchr(s, '\t'); if (!e || !t || t > e || t == s || t - s > 9 || (size_t)(e - t) > cap) return NULL;
    *size = 0; for (; s < t; s++) { if (*s < '0' || *s > '9') return NULL; *size = *size * 10 + *s - '0'; }
    memcpy(rel, t + 1, e - t - 1); rel[e - t - 1] = 0; return e + 1;
}
const char *sd_mod_check(const char *id, const char *list, int *files, size_t *total, int *code) {
    char rel[210], p[260]; size_t n; *files = *code = 0; *total = 0;
    if (!sd_is_game(id) || id[16]) return "That isn't a game or app that can have mods";
    while (*list) {
        if (!(list = mod_line(list, rel, sizeof rel, &n))) return "The list of files is wrong";
        snprintf(p, sizeof p, "/luma/titles/%s/%s", id, rel);
        if (!sd_can_write(p)) { static char m[300]; snprintf(m, sizeof m, "This can't be part of a mod: %s", rel); return m; }
        if (++*files > 5000 || (*total += n) > 1u << 30) return "That mod is too big";
        if (strncasecmp(rel, "romfs/", 6) && strcasecmp(rel, "locale.txt") && strcasecmp(rel, "cheats.txt")) *code = 1;
    }
    return *files ? NULL : "There's nothing in that mod";
}
void sd_mod_end(void) {
    if (md.f) fclose(md.f);
    if (md.list) { char b[700]; free(md.list); full(STAGE, b, sizeof b); rm_tree(b, sizeof b); }
    memset(&md, 0, sizeof md);
}
const char *sd_mod_start(const char *id, const char *list) {
    int files, code; size_t total; const char *e = sd_mod_check(id, list, &files, &total, &code); if (e) return e;
    sd_mod_end(); char b[700]; full(STAGE, b, sizeof b); rm_tree(b, sizeof b); /* left over from a crash */
    sd_mkdirs(STAGE "/x"); struct statvfs v; full("/", b, sizeof b);
    if (!statvfs(b, &v) && v.f_bsize && (uint64_t)v.f_bavail * v.f_bsize < (uint64_t)total + files * (uint64_t)v.f_bsize) return "There isn't enough space on the SD card";
    if (!(md.list = strdup(list))) return "Not enough memory";
    md.at = md.list; md.total = total; snprintf(md.id, sizeof md.id, "%s", id); return NULL;
}
static int kept(const char *name, const char *id, long long *t) { /* is this backup the mods of that game? */
    char tail[32]; char *e; *t = strtoll(name, &e, 10); snprintf(tail, sizeof tail, "-mods-%s", id); return e != name && !strcasecmp(e, tail);
}
static long long newest(const char *id, char *name, size_t cap) {
    char b[320]; DIR *d = opendir(full(BACKUPS, b, sizeof b)); struct dirent *e; long long best = 0, t;
    while (d && (e = readdir(d))) if (kept(e->d_name, id, &t) && t > best) { best = t; if (name) snprintf(name, cap, "%s", e->d_name); }
    if (d) closedir(d);
    return best;
}
/* Puts the folder at `from` in place as the game's mods, or nothing if it's NULL. */
static const char *mod_swap(const char *id, const char *from) {
    char live[320], old[320], in[320], p[80]; snprintf(p, sizeof p, "/luma/titles/%s", id); full(p, live, sizeof live); int had = sd_exists(p, NULL);
    sd_mkdirs("/luma/titles/x"); sd_mkdirs(BACKUPS "/x");
    long long t = time(NULL), last = newest(id, NULL, 0); if (t <= last) t = last + 1; /* the console's clock can be set back */
    snprintf(p, sizeof p, BACKUPS "/%lld-mods-%s", t, id); full(p, old, sizeof old);
    if (had && rename(live, old)) return "Couldn't back up the mods it has now, so nothing was changed";
    if (from && rename(full(from, in, sizeof in), live)) return had && rename(old, live) ? "Couldn't put the mods in place. The old ones are in /3ds/ClauDS/backup" : "Couldn't put the mods in place, so nothing was changed";
    return NULL;
}
int sd_mod_data(const char *d, size_t n, size_t *done, const char **err) {
    *err = NULL; if (!md.list) { *err = "No mod is being installed"; return 1; }
    for (;;) {
        if (!md.f) {
            if (!*md.at) { if (n) { *err = "More arrived than was agreed"; return 1; } break; }
            char rel[210], p[260], b[320]; md.at = mod_line(md.at, rel, sizeof rel, &md.left); /* checked by sd_mod_start */
            snprintf(p, sizeof p, STAGE "/%s", rel); sd_mkdirs(p);
            if (!(md.f = fopen(full(p, b, sizeof b), "wb"))) { *err = "Couldn't write to the SD card"; return 1; }
        }
        size_t k = md.left < n ? md.left : n; if (k && fwrite(d, 1, k, md.f) != k) { *err = "The SD card is full or not writable"; return 1; }
        d += k; n -= k; md.left -= k; *done = md.done += k;
        if (md.left) return 0;
        int bad = fclose(md.f); md.f = NULL; if (bad) { *err = "The SD card is full or not writable"; return 1; }
        if (!n && md.done < md.total) return 0; /* empty files at the end have nothing to wait for */
    }
    *err = mod_swap(md.id, STAGE); return 1;
}
const char *sd_mod_off(const char *id) {
    char p[80]; if (!sd_is_game(id) || id[16]) return "That isn't a game or app that can have mods";
    snprintf(p, sizeof p, "/luma/titles/%s", id); return sd_exists(p, NULL) == 2 ? mod_swap(id, NULL) : "That game has no mods";
}
const char *sd_mod_back(const char *id) {
    char p[120], name[64] = ""; if (!sd_is_game(id) || id[16]) return "That isn't a game or app that can have mods";
    if (!newest(id, name, sizeof name)) return "There are no earlier mods for that game";
    snprintf(p, sizeof p, BACKUPS "/%s", name); return mod_swap(id, p);
}
int sd_mod_enabled(void) {
    size_t n; char *s = sd_read("/luma/config.ini", &n, 64 << 10), *p; int on = -1; if (!s) return -1;
    s[n] = 0; if ((p = strstr(s, "enable_game_patching")) && (p = strchr(p, '='))) { while (*++p == ' ') { } on = *p == '1'; }
    free(s); return on;
}

/* ---- copying a game's files to the computer: the list is agreed first, then their contents go one after the other ---- */
static struct { char *list; const char *at; int open; RomEnt f; size_t left, total, done; char root[40]; } tk;
static const char *take_line(const char *s, char *p, size_t cap) { /* one path in the game per line, starting with / */
    const char *e = strchr(s, '\n'); if (!e || *s != '/' || snprintf(p, cap, "%s%.*s", tk.root, (int)(e - s), s) >= (int)cap) return NULL;
    return e + 1;
}
void sd_take_end(void) { free(tk.list); memset(&tk, 0, sizeof tk); plat_game(0, 0); }
const char *sd_take_start(const char *root, const char *list, char **sizes, size_t *total) {
    static char m[320]; char p[260]; int files = 0; size_t len = 0; long n; const char *s = list;
    sd_take_end(); snprintf(tk.root, sizeof tk.root, "%s", root); *sizes = malloc(strlen(list) * 6 + 16); if (!*sizes) return "Not enough memory";
    **sizes = 0;
    while (*s) {
        const char *e = NULL; const char *next = take_line(s, p, sizeof p);
        if (!next || !sd_can_read(p) || (*p != 'g' && *p != 'u')) e = "The list of files is wrong";
        else if (sd_exists(p, &n) != 1) { if (plat_game_err) snprintf(m, sizeof m, "The console wouldn't open that game's files (%s)", plat_game_err); else snprintf(m, sizeof m, "The game has no file called %s", p + strlen(root)); e = m; }
        else if (++files > 5000 || (tk.total += n) > 1u << 30) e = "That's too much at once";
        if (e) { free(*sizes); *sizes = NULL; tk.total = 0; return e; }
        len += sprintf(*sizes + len, "%ld\n", n); s = next;
    }
    if (!files) { free(*sizes); *sizes = NULL; return "No files were asked for"; }
    *total = tk.total; if (!(tk.list = strdup(list))) { free(*sizes); *sizes = NULL; return "Not enough memory"; }
    tk.at = tk.list; return NULL;
}
int sd_take_data(char *o, size_t cap, size_t *n, size_t *done, const char **err) {
    *n = 0; *err = NULL; if (!tk.list) { *err = "Nothing is being copied"; return 1; }
    for (int files = 0; *n < cap && files < 16; ) {
        if (!tk.open) {
            char p[260]; if (!*tk.at || tk.done == tk.total) break;
            tk.at = take_line(tk.at, p, sizeof p); files++;
            if (!game_find(p, &tk.f) || tk.f.dir) { *err = "Couldn't read the game's files"; return 1; }
            tk.open = 1; tk.left = tk.f.size;
        }
        size_t k = cap - *n < tk.left ? cap - *n : tk.left; if (!rom_read(&tk.f, tk.f.size - tk.left, o + *n, k)) { *err = "Couldn't read the game's files"; return 1; }
        *n += k; tk.left -= k; tk.done += k; if (!tk.left) tk.open = 0;
    }
    *done = tk.done; return tk.done == tk.total;
}
