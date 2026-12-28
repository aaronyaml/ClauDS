#pragma once
#include "gfx.h"
/* Turns a message into positioned runs of text. Understands the small part of Markdown that suits a tiny screen. */
typedef struct { int y; int16_t x; uint8_t font, col; uint32_t off; uint16_t len; } Run;
typedef struct { Run *r; int n, cap, h; } Doc;
enum { DF_SERIF, DF_SERIF_B, DF_UI, DF_UI_B, DF_MONO };
enum { DC_TEXT, DC_DIM, DC_CODE, DC_CODEBG, DC_ERR };
enum { DOC_MARKDOWN, DOC_UI, DOC_NOTE, DOC_MONO, DOC_ERR };
void doc_layout(Doc *d, const char *text, int kind, int width);
void doc_draw(Canvas *c, const Doc *d, const char *text, int x, int y, int width);
void doc_free(Doc *d);
