#include "doc.h"
#include "ui.h"
#include <stdlib.h>
#include <string.h>
static const Font *const F[] = {&font_serif, &font_serif_b, &font_ui, &font_ui_b, &font_mono};
static const uint8_t LH[] = {18, 18, 15, 16, 14};
static void push(Doc *d, int x, int y, int font, int col, size_t off, size_t len) {
    if (d->n == d->cap) { int c = d->cap ? d->cap * 2 : 32; Run *r = realloc(d->r, c * sizeof *r); if (!r) return; d->r = r; d->cap = c; }
    d->r[d->n++] = (Run){y, x, font, col, off, len};
}
void doc_free(Doc *d) { free(d->r); memset(d, 0, sizeof *d); }
typedef struct { Doc *d; const char *t; int x, y, left, width, lh, space; } Pen;
static void nl(Pen *p) { p->y += p->lh; p->x = p->left; p->space = 0; }
/* Places a chunk with no spaces in it, moving to a new line only where a space allowed it. */
static void word(Pen *p, const char *s, const char *e, int font, int col) {
    const Font *f = F[font]; int w = gfx_textw(f, s, e - s);
    if (p->space && p->x > p->left && p->x + p->space + w > p->width) nl(p);
    p->x += p->space; p->space = 0;
    while (p->x + w > p->width) { /* wider than what is left: split between characters */
        const char *q = s, *cut = s; int cw = 0;
        while (q < e) { const char *b = q; utf8_next(&q, e); int gw = gfx_textw(f, b, q - b); if (p->x + cw + gw > p->width) break; cw += gw; cut = q; }
        if (cut == s) { if (p->x > p->left) { nl(p); continue; } cut = s; utf8_next(&cut, e); }
        push(p->d, p->x, p->y, font, col, s - p->t, cut - s); s = cut; nl(p);
        if (s >= e) return;
        w = gfx_textw(f, s, e - s);
    }
    if (e > s) { push(p->d, p->x, p->y, font, col, s - p->t, e - s); p->x += w; }
}
static void inline_text(Pen *p, const char *s, const char *e, int base, int md) {
    int bold = 0, code = 0;
    while (s < e) {
        if (*s == ' ' || *s == '\t') { p->space += gfx_textw(F[base], " ", 1); s++; continue; }
        if (md && !code && s + 1 < e && s[0] == '*' && s[1] == '*') { bold = !bold; s += 2; continue; }
        if (md && *s == '`') { code = !code; s++; continue; }
        const char *q = s;
        while (q < e && *q != ' ' && *q != '\t') { if (md && (*q == '`' || (!code && q + 1 < e && q[0] == '*' && q[1] == '*'))) break; q++; }
        word(p, s, q, code ? DF_MONO : bold ? DF_SERIF_B : base, code ? DC_CODE : DC_TEXT);
        if (q == s) s++; else s = q;
    }
}
void doc_layout(Doc *d, const char *t, int kind, int width) {
    d->n = 0; d->h = 0;
    int base = kind == DOC_MARKDOWN ? DF_SERIF : kind == DOC_MONO || kind == DOC_NOTE ? DF_MONO : DF_UI, fence = 0;
    Pen p = {d, t, 0, 0, 0, width, LH[base], 0};
    const char *s = t, *end = t + strlen(t);
    while (s < end) {
        const char *e = memchr(s, '\n', end - s); if (!e) e = end;
        const char *a = s; while (a < e && (*a == ' ' || *a == '\t')) a++;
        p.left = p.x = 0; p.space = 0; p.lh = LH[base];
        if (kind == DOC_MARKDOWN && e - a >= 3 && !memcmp(a, "```", 3)) { fence = !fence; p.y += fence ? 4 : 6; s = e + (e < end); continue; }
        if (fence || kind == DOC_MONO) {
            int y0 = p.y, first = d->n; p.lh = LH[DF_MONO]; p.left = p.x = fence ? 6 : 0;
            if (fence) { push(d, 0, y0, DF_MONO, DC_CODEBG, 0, 0); }
            int cw = gfx_textw(&font_mono, " ", 1);
            for (const char *q = s; q < e; ) { /* keep indentation, wrap anywhere */
                if (*q == '\t') { p.x += cw * 4; q++; continue; }
                if (*q == '\r') { q++; continue; }
                const char *r = q; int w = 0;
                while (r < e && *r != '\t') { const char *b = r; utf8_next(&r, e); int gw = gfx_textw(&font_mono, b, r - b); if (p.x + w + gw > width - (fence ? 4 : 0) && (w || p.x > p.left)) { r = b; break; } w += gw; }
                if (r < e && *r != '\t') { /* wrapping: prefer to break after a space or slash, if one is near */
                    const char *k = r; while (k > q && k[-1] != ' ' && k[-1] != '/') k--;
                    if (k > q && k - q > (r - q) * 3 / 5) { w -= gfx_textw(&font_mono, k, r - k); r = k; }
                }
                if (r > q) push(d, p.x, p.y, DF_MONO, DC_TEXT, q - t, r - q);
                p.x += w; q = r;
                if (q < e && *q != '\t') { nl(&p); if (fence) push(d, 0, p.y, DF_MONO, DC_CODEBG, 0, 0); }
            }
            /* backgrounds must come before the text on their line */
            if (fence) for (int i = first; i < d->n; i++) if (d->r[i].col == DC_CODEBG) { Run k = d->r[i]; int j = i; while (j > first && d->r[j-1].y == k.y) { d->r[j] = d->r[j-1]; j--; } d->r[j] = k; }
            p.y += p.lh; s = e + (e < end); continue;
        }
        if (a == e) { p.y += base == DF_SERIF ? 8 : p.lh / 2; s = e + (e < end); continue; }
        if (kind == DOC_MARKDOWN) {
            int h = 0; while (a + h < e && a[h] == '#') h++;
            if (h && h < 7 && a + h < e && a[h] == ' ') {
                if (p.y) p.y += 4;
                inline_text(&p, a + h + 1, e, DF_SERIF_B, 1); p.y += p.lh + 1; s = e + (e < end); continue;
            }
            int ind = (a - s) * 4; if (ind > 32) ind = 32;
            if (e - a > 2 && (*a == '-' || *a == '*' || *a == '+') && a[1] == ' ') {
                push(d, ind + 3, p.y, DF_SERIF, 0xff, 0, 0); p.left = p.x = ind + 14; a += 2;
            } else {
                const char *q = a; while (q < e && *q >= '0' && *q <= '9') q++;
                if (q > a && q - a < 4 && q + 1 < e && (*q == '.' || *q == ')') && q[1] == ' ') {
                    push(d, ind, p.y, DF_SERIF, DC_DIM, a - t, q + 1 - a);
                    p.left = p.x = ind + gfx_textw(&font_serif, a, q + 1 - a) + 5; a = q + 2;
                }
            }
        }
        int first = d->n;
        inline_text(&p, a, e, base, kind == DOC_MARKDOWN);
        if (kind == DOC_NOTE || kind == DOC_ERR) for (int i = first; i < d->n; i++) d->r[i].col = kind == DOC_ERR ? DC_ERR : DC_DIM;
        p.y += p.lh; s = e + (e < end);
    }
    d->h = p.y;
}
void doc_draw(Canvas *c, const Doc *d, const char *t, int x, int y, int width) {
    static const Color C[] = {INK, DIM, CODEC, SURF, BAD};
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < d->n; i++) { /* backgrounds first, so they never cover the line above */
        const Run *r = d->r + i; int ry = y + r->y;
        if ((r->col != DC_CODEBG) != pass || ry > c->cy1 || ry + 20 < c->cy0) continue;
        if (!pass) gfx_rect(c, x, ry - 2, width, LH[DF_MONO] + 5, SURF);
        else if (r->col == 0xff) gfx_circle(c, x + r->x + 2, ry + 11, 2, INK);
        else gfx_text(c, F[r->font], x + r->x, ry + (r->col == DC_CODE ? font_serif.asc - font_mono.asc : 0), C[r->col], t + r->off, r->len); /* inline code shares the serif's baseline */
    }
}
