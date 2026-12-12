#include "arabic.h"
struct ArGlyph { uint16_t cp; uint32_t off; uint8_t adv; int8_t xo; int8_t yo; uint8_t w; uint8_t h; };
struct ArFont { const ArGlyph *gl; const uint8_t *bmp; int count; int lineH; int base; };
#include "arabic_font_S.inc"
#include "arabic_font_B.inc"
static inline const ArFont &fontOf(uint8_t f) { return f ? AR_FONT_B : AR_FONT_S; }
#include "arabic_tr.h"
#include <string.h>

// ---------- UTF-8 ----------
static size_t decode(const char *s, uint16_t *out, size_t maxOut) {
    const uint8_t *p = (const uint8_t *)s;
    size_t n = 0;
    while (*p && n < maxOut) {
        uint32_t c;
        if (*p < 0x80) c = *p++;
        else if ((*p & 0xE0) == 0xC0 && p[1]) { c = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); p += 2; }
        else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) {
            c = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); p += 3;
        } else if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { c = '?'; p += 4; }
        else { p++; continue; }
        if ((c >= 0x064B && c <= 0x065F) || c == 0x0670) continue; // drop tashkeel
        out[n++] = (uint16_t)c;
    }
    return n;
}

bool arHasArabic(const char *s) {
    const uint8_t *p = (const uint8_t *)s;
    for (; *p; p++) {
        if ((p[0] == 0xD8 || p[0] == 0xD9 || p[0] == 0xDA || p[0] == 0xDB) && (p[1] & 0xC0) == 0x80) return true;
        if (p[0] == 0xEF && (p[1] == 0xBA || p[1] == 0xBB || p[1] == 0xAD || p[1] == 0xAE || p[1] == 0xAF || p[1] == 0xB9)) return true;
    }
    return false;
}

// ---------- Shaping ----------
// joining type: 0 = none, 1 = right-joining (2 forms), 2 = dual-joining (4 forms), 3 = join-causing (tatweel)
struct ArLetter { uint16_t iso; uint8_t type; };
static const ArLetter LETTERS[] = {
    /*0621*/ {0xFE80, 0}, {0xFE81, 1}, {0xFE83, 1}, {0xFE85, 1}, {0xFE87, 1}, {0xFE89, 2}, {0xFE8D, 1}, {0xFE8F, 2},
    /*0629*/ {0xFE93, 1}, {0xFE95, 2}, {0xFE99, 2}, {0xFE9D, 2}, {0xFEA1, 2}, {0xFEA5, 2}, {0xFEA9, 1}, {0xFEAB, 1},
    /*0631*/ {0xFEAD, 1}, {0xFEAF, 1}, {0xFEB1, 2}, {0xFEB5, 2}, {0xFEB9, 2}, {0xFEBD, 2}, {0xFEC1, 2}, {0xFEC5, 2},
    /*0639*/ {0xFEC9, 2}, {0xFECD, 2}, {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0x0640, 3},
    /*0641*/ {0xFED1, 2}, {0xFED5, 2}, {0xFED9, 2}, {0xFEDD, 2}, {0xFEE1, 2}, {0xFEE5, 2}, {0xFEE9, 2}, {0xFEED, 1},
    /*0649*/ {0xFEEF, 1}, {0xFEF1, 2},
};
static inline const ArLetter *letter(uint16_t c) {
    if (c < 0x0621 || c > 0x064A) return nullptr;
    const ArLetter *l = &LETTERS[c - 0x0621];
    return l->iso ? l : nullptr;
}
static inline uint8_t jtype(uint16_t c) {
    const ArLetter *l = letter(c);
    return l ? l->type : 0;
}

static size_t shape(uint16_t *b, size_t n) {
    size_t o = 0;
    bool prevJoins = false; // previous letter can connect to the one after it
    for (size_t i = 0; i < n; i++) {
        uint16_t c = b[i];
        const ArLetter *l = letter(c);
        if (!l) { b[o++] = c; prevJoins = false; continue; }
        uint16_t nx = (i + 1 < n) ? b[i + 1] : 0;
        bool joinPrev = prevJoins && l->type != 0;
        // lam + alef ligature
        if (c == 0x0644 && (nx == 0x0622 || nx == 0x0623 || nx == 0x0625 || nx == 0x0627)) {
            uint16_t lig = nx == 0x0622 ? 0xFEF5 : nx == 0x0623 ? 0xFEF7 : nx == 0x0625 ? 0xFEF9 : 0xFEFB;
            b[o++] = lig + (joinPrev ? 1 : 0);
            i++;
            prevJoins = false;
            continue;
        }
        bool joinNext = (l->type >= 2) && jtype(nx) != 0;
        if (l->type == 3) b[o++] = c;
        else if (l->type == 2) b[o++] = l->iso + (joinPrev && joinNext ? 3 : joinNext ? 2 : joinPrev ? 1 : 0);
        else b[o++] = l->iso + (joinPrev ? 1 : 0);
        prevJoins = l->type >= 2;
    }
    return o;
}

// ---------- BiDi (simplified UAX#9: R / L / EN / neutral, RTL paragraph) ----------
enum { T_N = 0, T_L, T_R, T_EN };
static inline uint8_t btype(uint16_t c) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0x00C0 && c <= 0x024F)) return T_L;
    if (c >= '0' && c <= '9') return T_EN;
    if ((c >= 0x0600 && c <= 0x06FF) || (c >= 0xFB50 && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF)) {
        if (c >= 0x0660 && c <= 0x0669) return T_EN;
        return T_R;
    }
    return T_N;
}
static inline uint16_t mirror(uint16_t c) {
    switch (c) {
        case '(': return ')'; case ')': return '(';
        case '[': return ']'; case ']': return '[';
        case '{': return '}'; case '}': return '{';
        case '<': return '>'; case '>': return '<';
    }
    return c;
}
static void reverse(uint16_t *a, uint8_t *t, size_t i, size_t j) { // [i, j)
    while (i + 1 < j) {
        j--;
        uint16_t x = a[i]; a[i] = a[j]; a[j] = x;
        uint8_t y = t[i]; t[i] = t[j]; t[j] = y;
        i++;
    }
}
static void bidi(uint16_t *b, size_t n) {
    static uint8_t t[AR_MAX_CP];
    for (size_t i = 0; i < n; i++) t[i] = btype(b[i]);
    // number separators / signs stuck to digits behave as digits
    for (size_t i = 0; i < n; i++) {
        if (t[i] != T_N) continue;
        uint16_t c = b[i];
        bool pe = i > 0 && t[i - 1] == T_EN, ne = i + 1 < n && t[i + 1] == T_EN;
        if ((c == '.' || c == ',' || c == ':' || c == '/' || c == '-') && pe && ne) t[i] = T_EN;
        else if ((c == '%' ) && pe) t[i] = T_EN;
        else if ((c == '+' || c == '-' || c == '#' || c == '$') && ne && !(i > 0 && t[i - 1] == T_L)) t[i] = T_EN;
    }
    // digits glued to latin words (PN532, 2.4GHz) join the latin run; others stay numbers (LTR too)
    for (size_t i = 0; i < n; i++)
        if (t[i] == T_EN) t[i] = T_L;
    // neutrals: between two L -> L, otherwise paragraph direction (R)
    size_t i = 0;
    while (i < n) {
        if (t[i] != T_N) { i++; continue; }
        size_t j = i;
        while (j < n && t[j] == T_N) j++;
        uint8_t before = i > 0 ? t[i - 1] : T_R, after = j < n ? t[j] : T_R;
        uint8_t r = (before == T_L && after == T_L) ? T_L : T_R;
        for (size_t k = i; k < j; k++) t[k] = r;
        if (r == T_R && before == T_L && (b[i] == ')' || b[i] == ']')) {
            uint16_t open = b[i] == ')' ? '(' : '[';
            for (size_t k = i; k-- > 0 && t[k] == T_L;)
                if (b[k] == open) { t[i] = T_L; break; }
        }
        i = j;
    }
    for (size_t k = 0; k < n; k++)
        if (t[k] == T_R) b[k] = mirror(b[k]);
    reverse(b, t, 0, n);
    i = 0;
    while (i < n) {
        if (t[i] != T_L) { i++; continue; }
        size_t j = i;
        while (j < n && t[j] == T_L) j++;
        reverse(b, t, i, j);
        i = j;
    }
}

size_t arPrepare(const char *utf8, uint16_t *out, size_t maxOut) {
    if (maxOut > AR_MAX_CP) maxOut = AR_MAX_CP;
    size_t n = decode(utf8, out, maxOut);
    n = shape(out, n);
    bidi(out, n);
    return n;
}

// ---------- Font ----------
static const ArGlyph *glyph(const ArFont &F, uint16_t cp) {
    int lo = 0, hi = F.count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint16_t c = F.gl[mid].cp;
        if (c == cp) return &F.gl[mid];
        if (c < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    return nullptr;
}
int arLineH(uint8_t font) { return fontOf(font).lineH; }
int arWidth(const uint16_t *vis, size_t n, uint8_t font) {
    const ArFont &F = fontOf(font);
    int w = 0;
    for (size_t i = 0; i < n; i++) {
        const ArGlyph *g = glyph(F, vis[i]);
        if (!g) g = glyph(F, '?');
        w += g->adv;
    }
    return w;
}
void arRender(const uint16_t *vis, size_t n, uint8_t *cov, int bufW, int bufH, int x0, uint8_t font) {
    const ArFont &F = fontOf(font);
    int pen = x0;
    for (size_t i = 0; i < n; i++) {
        const ArGlyph *g = glyph(F, vis[i]);
        if (!g) g = glyph(F, '?');
        // RLE 4-bit stream: nibble 1..15 = one pixel, nibble 0 followed by n = n+1 empty pixels
        const uint8_t *d = F.bmp + g->off;
        int total = g->w * g->h, pix = 0, nib = 0;
        while (pix < total) {
            uint8_t v = (nib & 1) ? (d[nib >> 1] & 0x0F) : (d[nib >> 1] >> 4);
            nib++;
            if (!v) {
                uint8_t r = (nib & 1) ? (d[nib >> 1] & 0x0F) : (d[nib >> 1] >> 4);
                nib++;
                pix += r + 1;
                continue;
            }
            int px = pen + g->xo + pix % g->w;
            int py = F.base + g->yo + pix / g->w;
            pix++;
            if (px < 0 || px >= bufW || py < 0 || py >= bufH) continue;
            uint8_t *c = &cov[py * bufW + px];
            if (v > *c) *c = v;
        }
        pen += g->adv;
    }
}

// ---------- Translation table ----------
static uint32_t arHash(const char *s, size_t &len) {
    uint32_t h = 2166136261u;
    len = 0;
    for (; *s; s++, len++) {
        h ^= (uint8_t)*s;
        h *= 16777619u;
    }
    return h;
}

// Decodes one compact Arabic string (see gen_translations.py) to UTF-8.
static void arDecode(const uint8_t *p, char *out, size_t cap) {
    size_t o = 0;
    while (*p && o + 4 < cap) {
        uint32_t cp;
        if (*p == 0x01) {
            cp = ((uint32_t)p[1] << 8) | p[2];
            p += 3;
        } else if (*p >= 0x80) {
            cp = 0x0600 + (*p++ - 0x80);
        } else {
            out[o++] = (char)*p++;
            continue;
        }
        if (cp < 0x800) {
            out[o++] = (char)(0xC0 | (cp >> 6));
            out[o++] = (char)(0x80 | (cp & 0x3F));
        } else {
            out[o++] = (char)(0xE0 | (cp >> 12));
            out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (cp & 0x3F));
        }
    }
    out[o] = 0;
}

const char *arLookup(const char *en) {
    static char bufs[4][400]; // rotating, so a caller can hold two results at once
    static uint8_t next = 0;
    size_t len;
    uint32_t h = arHash(en, len);
    if (len == 0 || len > 255) return nullptr;
    int lo = 0, hi = AR_TR_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint32_t c = AR_TR[mid].h;
        if (c < h) lo = mid + 1;
        else if (c > h) hi = mid - 1;
        else {
            int i = mid;
            while (i > 0 && AR_TR[i - 1].h == h) i--;
            for (; i < AR_TR_COUNT && AR_TR[i].h == h; i++) {
                if ((AR_TR[i].m & 0xFF) != len) continue;
                char *b = bufs[next];
                next = (next + 1) & 3;
                arDecode(AR_TR_BLOB + (AR_TR[i].m >> 8), b, sizeof(bufs[0]));
                return b;
            }
            return nullptr;
        }
    }
    return nullptr;
}
