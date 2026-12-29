#include "sdcard.h"
#include "plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <unistd.h>
#include <time.h>
#include <sys/stat.h>
/* The only places Claude can write. Firmware, Luma, the boot files and installed titles are all outside. */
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
static int own(const char *p) { return !strncasecmp(p, "/3ds/clauds", 11) && (!p[11] || p[11] == '/'); }
/* Internal storage. Returns the path inside it, or NULL for an SD card path. */
static const char *inner(const char *p, int *twl) {
    if (!strncasecmp(p, "nand:/", 6)) { *twl = 0; return p + 5; }
    if (!strncasecmp(p, "twl:/", 5)) { *twl = 1; return p + 4; }
    return NULL;
}
/* What identifies this console or its accounts stays private, even for reading. */
static int secret(const char *p) {
    static const char *const S[] = {"movable.sed", "SecureInfo_", "LocalFriendCodeSeed_", "00010032", "00010038", NULL}; /* the last two are the friends and account saves */
    for (; (p = strchr(p, '/')); p++) for (int i = 0; S[i]; i++) if (!strncasecmp(p + 1, S[i], strlen(S[i]))) return 1;
    return 0;
}
int sd_can_read(const char *p) {
    int twl; const char *in = inner(p, &twl); if (in) return clean(in) && !secret(in);
    return clean(p) && strcasecmp(p, "/3ds/ClauDS/config.txt") && strcasecmp(p, "/3ds/ClauDS/config.new"); /* those hold the key */
}
int sd_can_write(const char *p) {
    if (!clean(p) || own(p) || p[strlen(p) - 1] == '/') return 0;
    for (int i = 0; WRITABLE[i]; i++) if (!strncasecmp(p, WRITABLE[i], strlen(WRITABLE[i])) && p[strlen(WRITABLE[i])]) return 1;
    return 0;
}
static char *full(const char *p, char *b, size_t n) { snprintf(b, n, "%s%s", plat_sd, p); return b; }
static char *full_read(const char *p, char *b, size_t n) { /* the only way to internal storage: used for looking and reading, never for writing */
    int twl; const char *in = inner(p, &twl), *root; if (!in) return full(p, b, n);
    if (!(root = plat_internal(twl))) return NULL;
    snprintf(b, n, "%s%s", root, in); return b;
}
int sd_exists(const char *p, long *size) { char b[320]; struct stat s; if (!full_read(p, b, sizeof b) || stat(b, &s)) return 0; if (size) *size = s.st_size; return S_ISDIR(s.st_mode) ? 2 : 1; }
int sd_mkdirs(const char *p) {
    char b[320]; full(p, b, sizeof b); size_t skip = strlen(plat_sd) + 1;
    for (char *s = b + skip; *s; s++) if (*s == '/') { *s = 0; mkdir(b, 0777); *s = '/'; }
    return 0;
}
char *sd_list(const char *p, size_t *n) {
    char b[320]; DIR *d = full_read(p, b, sizeof b) ? opendir(b) : NULL; if (!d) return NULL;
    size_t cap = 4096, len = 0; char *o = malloc(cap); struct dirent *e; int count = 0;
    while (o && (e = readdir(d)) && count++ < 1000) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char f[640]; struct stat s; snprintf(f, sizeof f, "%s/%s", b, e->d_name); int ok = !stat(f, &s);
        if (len + 300 > cap) { char *q = realloc(o, cap *= 2); if (!q) break; o = q; }
        if (ok && S_ISDIR(s.st_mode)) len += snprintf(o + len, cap - len, "%.255s/\n", e->d_name);
        else len += snprintf(o + len, cap - len, "%.255s\t%ld\n", e->d_name, ok ? (long)s.st_size : -1L);
    }
    closedir(d); *n = len; return o;
}
char *sd_read(const char *p, size_t *n, size_t max) {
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
