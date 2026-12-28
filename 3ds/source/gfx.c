#include "gfx.h"
#include <string.h>
void gfx_noclip(Canvas *c) { c->cx0 = c->cy0 = 0; c->cx1 = c->w; c->cy1 = c->h; }
void gfx_clip(Canvas *c, int x, int y, int w, int h) {
    gfx_noclip(c);
    if (x > 0) c->cx0 = x;
    if (y > 0) c->cy0 = y;
    if (x + w < c->cx1) c->cx1 = x + w;
    if (y + h < c->cy1) c->cy1 = y + h;
}
static inline void blend(Color *d, Color s, unsigned a) { /* a: 0..256 */
    Color o = *d;
    unsigned rb = o & 0xff00ff, g = o & 0x00ff00;
    rb += (((s & 0xff00ff) - rb) * a) >> 8; g += (((s & 0x00ff00) - g) * a) >> 8;
    *d = (rb & 0xff00ff) | (g & 0x00ff00);
}
void gfx_rect(Canvas *c, int x, int y, int w, int h, Color col) {
    int x1 = x + w, y1 = y + h;
    if (x < c->cx0) x = c->cx0;
    if (y < c->cy0) y = c->cy0;
    if (x1 > c->cx1) x1 = c->cx1;
    if (y1 > c->cy1) y1 = c->cy1;
    for (; y < y1; y++) { Color *p = c->px + y * c->w; for (int i = x; i < x1; i++) p[i] = col; }
}
/* Coverage of a pixel by a disc, using 4x4 samples. */
static unsigned disc_cov(int dx8, int dy8, int r8) {
    unsigned n = 0;
    for (int j = 1; j < 8; j += 2) for (int i = 1; i < 8; i += 2) {
        int x = dx8 + i, y = dy8 + j; n += x * x + y * y <= r8 * r8;
    }
    return n * 16;
}
static void put(Canvas *c, int x, int y, Color col, unsigned a) {
    if (a && x >= c->cx0 && x < c->cx1 && y >= c->cy0 && y < c->cy1) blend(c->px + y * c->w + x, col, a);
}
void gfx_blend(Canvas *c, int x, int y, Color col, unsigned a) { put(c, x, y, col, a); }
void gfx_rrect(Canvas *c, int x, int y, int w, int h, int r, Color col) {
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    gfx_rect(c, x + r, y, w - 2 * r, r, col);
    gfx_rect(c, x, y + r, w, h - 2 * r, col);
    gfx_rect(c, x + r, y + h - r, w - 2 * r, r, col);
    for (int j = 0; j < r; j++) for (int i = 0; i < r; i++) {
        unsigned a = disc_cov(i * 8, j * 8, r * 8);
        put(c, x + w - r + i, y + h - r + j, col, a); put(c, x + r - 1 - i, y + h - r + j, col, a);
        put(c, x + w - r + i, y + r - 1 - j, col, a); put(c, x + r - 1 - i, y + r - 1 - j, col, a);
    }
}
void gfx_circle(Canvas *c, int cx, int cy, int r, Color col) { gfx_rrect(c, cx - r, cy - r, 2 * r, 2 * r, r, col); }
void gfx_image565(Canvas *c, int x, int y, int w, int h, const uint16_t *px) {
    for (int j = 0; j < h; j++) {
        if (y + j < c->cy0 || y + j >= c->cy1) continue;
        for (int i = 0; i < w; i++) if (x + i >= c->cx0 && x + i < c->cx1) {
            unsigned v = px[j * w + i], r = v >> 11, g = v >> 5 & 63, b = v & 31;
            c->px[(y + j) * c->w + x + i] = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
        }
    }
}
uint32_t utf8_next(const char **p, const char *end) {
    const unsigned char *s = (const unsigned char *)*p; int n = 0; uint32_t c = *s;
    if (c < 0x80) { ++*p; return c; }
    if ((c & 0xe0) == 0xc0) { n = 1; c &= 0x1f; } else if ((c & 0xf0) == 0xe0) { n = 2; c &= 15; }
    else if ((c & 0xf8) == 0xf0) { n = 3; c &= 7; } else { ++*p; return 0xfffd; }
    for (int i = 1; i <= n; i++) {
        if ((const char *)s + i >= end || (s[i] & 0xc0) != 0x80) { *p += i; return 0xfffd; }
        c = c << 6 | (s[i] & 0x3f);
    }
    *p += n + 1; return c;
}
static const Glyph *find(const Font *f, uint32_t cp) {
    if (cp >= 0x20 && cp < 0x7f) return f->g + (cp - 0x20); /* ASCII is always baked first */
    int lo = 0, hi = f->n - 1;
    while (lo <= hi) { int m = (lo + hi) / 2; if (f->g[m].cp == cp) return f->g + m; if (f->g[m].cp < cp) lo = m + 1; else hi = m - 1; }
    return NULL;
}
/* Emoji, joiners and combining marks take no space; other unknown characters show as a box. */
static int invisible(uint32_t cp) {
    return cp < 0x20 || cp == 0x7f || (cp >= 0x300 && cp < 0x370) || (cp >= 0x200b && cp <= 0x200f) || cp == 0xfeff
        || (cp >= 0xfe00 && cp <= 0xfe0f) || (cp >= 0x1f000 && cp <= 0x1ffff) || (cp >= 0x2600 && cp <= 0x27bf);
}
int gfx_text(Canvas *c, const Font *f, int x, int y, Color col, const char *s, int n) {
    if (n < 0) n = strlen(s);
    const char *end = s + n; int base = y + f->asc;
    while (s < end) {
        uint32_t cp = utf8_next(&s, end); const Glyph *g = find(f, cp);
        if (!g) {
            if (invisible(cp)) continue;
            int bw = f->asc / 2, bh = f->asc * 2 / 3;
            gfx_rect(c, x + 1, base - bh, bw, 1, col); gfx_rect(c, x + 1, base - 1, bw, 1, col);
            gfx_rect(c, x + 1, base - bh, 1, bh, col); gfx_rect(c, x + bw, base - bh, 1, bh, col);
            x += bw + 2; continue;
        }
        const unsigned char *b = f->bits + g->off; int i = 0, gx = x + g->ox, gy = base - g->oy;
        if (gy < c->cy1 && gy + g->h > c->cy0 && gx < c->cx1 && gx + g->w > c->cx0)
            for (int yy = 0; yy < g->h; yy++) for (int xx = 0; xx < g->w; xx++, i++) {
                unsigned a = i & 1 ? b[i >> 1] >> 4 : b[i >> 1] & 15;
                if (a) put(c, gx + xx, gy + yy, col, a * 17 + 1);
            }
        x += g->adv;
    }
    return x;
}
int gfx_textw(const Font *f, const char *s, int n) {
    if (n < 0) n = strlen(s);
    const char *end = s + n; int x = 0;
    while (s < end) { uint32_t cp = utf8_next(&s, end); const Glyph *g = find(f, cp); x += g ? g->adv : invisible(cp) ? 0 : f->asc / 2 + 2; }
    return x;
}
void gfx_text_center(Canvas *c, const Font *f, int x, int y, int w, Color col, const char *s) {
    gfx_text(c, f, x + (w - gfx_textw(f, s, -1)) / 2, y, col, s, -1);
}
void gfx_text_fit(Canvas *c, const Font *f, int x, int y, int w, Color col, const char *s) {
    if (gfx_textw(f, s, -1) <= w) { gfx_text(c, f, x, y, col, s, -1); return; }
    const char *p = s, *end = s + strlen(s), *cut = s; int dots = gfx_textw(f, "\xe2\x80\xa6", -1);
    while (p < end) { const char *q = p; utf8_next(&q, end); if (gfx_textw(f, s, q - s) + dots > w) break; p = cut = q; }
    x = gfx_text(c, f, x, y, col, s, cut - s); gfx_text(c, f, x, y, col, "\xe2\x80\xa6", -1);
}
