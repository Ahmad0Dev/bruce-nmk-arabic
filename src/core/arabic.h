// NMK Arabic engine for Bruce: shaping (incl. lam-alef), simplified BiDi, AA glyph rendering.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define AR_FONT_SMALL 0 // 18 px line, menus
#define AR_FONT_BIG 1   // 26 px line, titles
#define AR_LINE_H 18
#define AR_LINE_H_BIG 26
#define AR_MAX_CP 160

// true if the UTF-8 string contains Arabic letters
bool arHasArabic(const char *utf8);
// Shape + reorder into visual order. Returns number of code points written.
size_t arPrepare(const char *utf8, uint16_t *out, size_t maxOut);
// Pixel width of a visual-order run
int arWidth(const uint16_t *vis, size_t n, uint8_t font = AR_FONT_SMALL);
int arLineH(uint8_t font);
// Render visual run into an 8-bit coverage buffer (values 0..15), max-combined, clipped.
void arRender(const uint16_t *vis, size_t n, uint8_t *cov, int bufW, int bufH, int x0, uint8_t font = AR_FONT_SMALL);
// Translation lookup (exact match). Returns nullptr when there is no entry.
const char *arLookup(const char *en);
