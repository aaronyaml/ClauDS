#pragma once
#include <stdint.h>
#include <stddef.h>
typedef uint32_t Color; /* 0xRRGGBB */
typedef struct { uint32_t cp, off; int8_t ox, oy; uint8_t w, h; int8_t adv; } Glyph;
typedef struct { const Glyph *g; int n; const unsigned char *bits; int asc, line; } Font;
typedef struct { int w, h; Color *px; int cx0, cy0, cx1, cy1; } Canvas;
extern const Font font_serif, font_serif_b, font_title, font_ui, font_ui_b, font_mono;

void gfx_clip(Canvas *c, int x, int y, int w, int h);
void gfx_noclip(Canvas *c);
void gfx_rect(Canvas *c, int x, int y, int w, int h, Color col);
void gfx_rrect(Canvas *c, int x, int y, int w, int h, int r, Color col);
void gfx_blend(Canvas *c, int x, int y, Color col, unsigned a); /* a: 0..256 */
void gfx_circle(Canvas *c, int cx, int cy, int r, Color col);
void gfx_image565(Canvas *c, int x, int y, int w, int h, const uint16_t *px);
/* n < 0 means NUL-terminated. y is the top of the line box. Returns the x after the text. */
int  gfx_text(Canvas *c, const Font *f, int x, int y, Color col, const char *s, int n);
int  gfx_textw(const Font *f, const char *s, int n);
void gfx_text_center(Canvas *c, const Font *f, int x, int y, int w, Color col, const char *s);
/* Draws on one line, ending in an ellipsis when it does not fit. */
void gfx_text_fit(Canvas *c, const Font *f, int x, int y, int w, Color col, const char *s);
uint32_t utf8_next(const char **p, const char *end);
