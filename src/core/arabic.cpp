#include "arabic.h"
struct ArGlyph { uint16_t cp; uint32_t off; uint8_t adv; int8_t xo; int8_t yo; uint8_t w; uint8_t h; };
struct ArFont { const ArGlyph *gl; const uint8_t *bmp; int count; int lineH; int base; };
#include "arabic_font_S.inc"
#include "arabic_font_B.inc"
static inline const ArFont &fontOf(uint8_t f) { return f ? AR_FONT_B : AR_FONT_S; }
#include "arabic_tr.h"
#include <string.h>

// ---------- UTF-8 ----------
static size_t readUtf8(const char *s, uint32_t &cp) {
    const uint8_t *p = (const uint8_t *)s;
    cp = '?';
    if (!p || !*p) return 0;
    if (*p < 0x80) { cp = *p; return 1; }
    size_t len = *p >= 0xC2 && *p <= 0xDF ? 2 : *p >= 0xE0 && *p <= 0xEF ? 3 :
                 *p >= 0xF0 && *p <= 0xF4 ? 4 : 0;
    if (!len) return 1;
    uint32_t c = *p & (0x7F >> len);
    for (size_t i = 1; i < len; ++i) {
        if (!p[i] || (p[i] & 0xC0) != 0x80) return 1;
        c = (c << 6) | (p[i] & 0x3F);
    }
    if ((len == 3 && c < 0x800) || (len == 4 && c < 0x10000) ||
        c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) return 1;
    cp = c;
    return len;
}
size_t arUtf8Next(const char *s, size_t offset) {
    uint32_t cp;
    return offset + readUtf8(s + offset, cp);
}
size_t arUtf8Count(const char *s) {
    size_t n = 0;
    while (*s) { uint32_t cp; s += readUtf8(s, cp); ++n; }
    return n;
}
size_t arUtf8Prefix(const char *s, size_t maxBytes) {
    size_t end = 0;
    while (s[end]) {
        size_t next = arUtf8Next(s, end);
        if (next > maxBytes) break;
        end = next;
    }
    return end;
}
static bool combining(uint32_t c) {
    return (c >= 0x0300 && c <= 0x036F) || (c >= 0x0610 && c <= 0x061A) ||
           (c >= 0x064B && c <= 0x065F) || c == 0x0670 || (c >= 0x06D6 && c <= 0x06ED) ||
           (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0x1F3FB && c <= 0x1F3FF);
}
size_t arUtf8LastCluster(const char *s) {
    size_t last = 0, pos = 0;
    bool joined = false;
    while (s[pos]) {
        uint32_t cp;
        size_t len = readUtf8(s + pos, cp);
        if (!combining(cp) && cp != 0x200D && !joined) last = pos;
        joined = cp == 0x200D;
        pos += len;
    }
    return last;
}
size_t arUtf8Encode(uint32_t cp, char out[5]) {
    size_t n = 0;
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = '?';
    if (cp < 0x80) out[n++] = (char)cp;
    else if (cp < 0x800) { out[n++] = 0xC0 | (cp >> 6); out[n++] = 0x80 | (cp & 0x3F); }
    else if (cp < 0x10000) {
        out[n++] = 0xE0 | (cp >> 12); out[n++] = 0x80 | ((cp >> 6) & 0x3F); out[n++] = 0x80 | (cp & 0x3F);
    } else {
        out[n++] = 0xF0 | (cp >> 18); out[n++] = 0x80 | ((cp >> 12) & 0x3F);
        out[n++] = 0x80 | ((cp >> 6) & 0x3F); out[n++] = 0x80 | (cp & 0x3F);
    }
    out[n] = 0;
    return n;
}
static size_t decode(const char *s, uint16_t *out, size_t maxOut) {
    size_t n = 0;
    while (*s && n < maxOut) {
        uint32_t c;
        s += readUtf8(s, c);
        if ((c >= 0x064B && c <= 0x065F) || c == 0x0670) continue; // drop tashkeel
        out[n++] = c <= 0xFFFF ? (uint16_t)c : '?';
    }
    return n;
}

bool arHasArabic(const char *s) {
    while (*s) {
        uint32_t c;
        s += readUtf8(s, c);
        if ((c >= 0x0600 && c <= 0x06FF) || (c >= 0xFB50 && c <= 0xFDFF) ||
            (c >= 0xFE70 && c <= 0xFEFF)) return true;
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
    if (c == 0x200E || c == 0x202A || c == 0x202D || c == 0x2066) return T_L;
    if (c == 0x200F || c == 0x061C || c == 0x202B || c == 0x202E || c == 0x2067) return T_R;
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
static bool directionControl(uint16_t c) {
    return c == 0x061C || (c >= 0x200B && c <= 0x200F) ||
           (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069) || c == 0xFEFF;
}
static size_t bidi(uint16_t *b, size_t n) {
    uint8_t t[AR_MAX_CP];
    for (size_t i = 0; i < n; i++) t[i] = btype(b[i]);
    // File/URL tokens need an LTR outer order even when a component is Arabic.
    // Reverse their Arabic letter runs first, then keep the components together.
    // Ordinary Arabic alternatives such as "تشغيل/إيقاف" retain paragraph direction.
    for (size_t start = 0; start < n;) {
        if (b[start] <= ' ' || directionControl(b[start])) { ++start; continue; }
        size_t end = start;
        bool arabic = false, latin = false, separator = false;
        while (end < n && b[end] > ' ' && !directionControl(b[end])) {
            arabic = arabic || t[end] == T_R;
            latin = latin || t[end] == T_L;
            separator = separator || b[end] == '/' || b[end] == '\\' || b[end] == '.';
            ++end;
        }
        if (arabic && separator && (latin || b[start] == '/' || b[start] == '\\')) {
            size_t i = start;
            while (i < end) {
                if (t[i] != T_R) { ++i; continue; }
                size_t j = i + 1;
                while (j < end && t[j] == T_R) ++j;
                reverse(b, t, i, j);
                i = j;
            }
            for (size_t i = start; i < end; ++i) t[i] = T_L;
        }
        start = end;
    }
    // Keep ASCII paths, extensions, URLs and identifiers intact, including their leading slash/dot.
    // Explicit LRM before a token acts as a strong L boundary; formatting controls are removed below.
    for (size_t i = 0; i < n;) {
        if (b[i] <= ' ' || b[i] >= 0x7F) { ++i; continue; }
        size_t end = i;
        bool latin = false;
        while (end < n && b[end] > ' ' && b[end] < 0x7F) {
            latin = latin || btype(b[end]) == T_L || btype(b[end]) == T_EN;
            ++end;
        }
        if (latin) {
            for (size_t k = i; k < end; ++k) {
                uint16_t c = b[k];
                if (btype(c) != T_N || c == '/' || c == '\\' || c == '.' || c == '_' ||
                    c == '-' || c == ':' || c == '@' || c == '#' || c == '%' || c == '+' || c == '=') t[k] = T_L;
            }
        }
        i = end;
    }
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
    size_t out = 0;
    for (size_t k = 0; k < n; ++k) if (!directionControl(b[k])) b[out++] = b[k];
    return out;
}

size_t arPrepare(const char *utf8, uint16_t *out, size_t maxOut) {
    if (maxOut > AR_MAX_CP) maxOut = AR_MAX_CP;
    size_t n = decode(utf8, out, maxOut);
    n = shape(out, n);
    return bidi(out, n);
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
void arRender(const uint16_t *vis, size_t n, uint8_t *cov, int bufW, int bufH, int x0, uint8_t font, int y0) {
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
            int py = F.base + g->yo + pix / g->w - y0;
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
static bool arDecode(const uint8_t *p, char *out, size_t cap) {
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
    return *p == 0;
}

bool arLookup(const char *en, char *out, size_t capacity) {
    if (!out || capacity == 0) return false;
    out[0] = 0;
    size_t len;
    uint32_t h = arHash(en, len);
    if (len == 0 || len > 255) return false;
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
                return arDecode(AR_TR_BLOB + (AR_TR[i].m >> 8), out, capacity);
            }
            return false;
        }
    }
    return false;
}
