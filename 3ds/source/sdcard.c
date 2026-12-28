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
int sd_can_read(const char *p) { return clean(p) && strcasecmp(p, "/3ds/ClauDS/config.txt"); } /* that file holds the key */
int sd_can_write(const char *p) {
    if (!clean(p) || own(p) || p[strlen(p) - 1] == '/') return 0;
    for (int i = 0; WRITABLE[i]; i++) if (!strncasecmp(p, WRITABLE[i], strlen(WRITABLE[i])) && p[strlen(WRITABLE[i])]) return 1;
    return 0;
}
static char *full(const char *p, char *b, size_t n) { snprintf(b, n, "%s%s", plat_sd, p); return b; }
int sd_exists(const char *p, long *size) { char b[320]; struct stat s; if (stat(full(p, b, sizeof b), &s)) return 0; if (size) *size = s.st_size; return S_ISDIR(s.st_mode) ? 2 : 1; }
int sd_mkdirs(const char *p) {
    char b[320]; full(p, b, sizeof b); size_t skip = strlen(plat_sd) + 1;
    for (char *s = b + skip; *s; s++) if (*s == '/') { *s = 0; mkdir(b, 0777); *s = '/'; }
    return 0;
}
char *sd_list(const char *p, size_t *n) {
    char b[320]; DIR *d = opendir(full(p, b, sizeof b)); if (!d) return NULL;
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
    char b[320]; FILE *f = fopen(full(p, b, sizeof b), "rb"); if (!f) return NULL;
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
const char *sd_write(const char *p, const void *d, size_t n) {
    char b[320], tmp[330]; full(p, b, sizeof b); snprintf(tmp, sizeof tmp, "%s.new", b); sd_mkdirs(p);
    int ex = sd_exists(p, NULL); if (ex == 2) return "There's a folder with that name";
    FILE *f = fopen(tmp, "wb"); if (!f) return "Couldn't write to the SD card";
    size_t w = fwrite(d, 1, n, f); int bad = fclose(f) != 0 || w != n; /* old file stays until the new one is complete */
    if (bad) { remove(tmp); return "The SD card is full or not writable"; }
    if (ex) { const char *e = backup(p); if (e) { remove(tmp); return e; } }
    return rename(tmp, b) ? "Couldn't finish writing the file" : NULL;
}
const char *sd_delete(const char *p) {
    int ex = sd_exists(p, NULL); if (!ex) return "No such file"; if (ex == 2) return "Folders can't be deleted, only files";
    return backup(p);
}
