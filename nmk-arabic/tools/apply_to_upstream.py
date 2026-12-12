# Legacy 1.17 application helper. Current repaired sources are authoritative.
raise SystemExit("Legacy 1.17 patch helper is disabled: it predates the repaired UTF-8/PSRAM/cache implementation. Port the current src/core changes explicitly; gen_translations.py and gen_font.py remain supported.")
# Applies the NMK Arabic UI hooks to a clean Bruce checkout (run from repo root).
def sub(path, old, new, count=1):
    s=open(path,encoding='utf8').read()
    assert s.count(old)==count, (path, old[:70], s.count(old))
    open(path,'w',encoding='utf8').write(s.replace(old,new))

D='src/core/display.cpp'
sub(D,'#define MAX_MENU_SIZE (int)(tftHeight / 25)','''#define MAX_MENU_SIZE (int)(tftHeight / 25)

// ===================== NMK Arabic UI =====================
#include "arabic.h"

bool arUI() { return bruceConfig.arabicUI != 0; }

// Translate a UI string when the Arabic UI is on. Falls back to the original text.
String arTr(const String &s) {
    if (!arUI() || s.length() < 2 || s.length() > 120) return s;
    const char *t = arLookup(s.c_str());
    if (t) return String(t);
    String k = s;
    k.trim();
    if (k.length() != s.length()) {
        t = arLookup(k.c_str());
        if (t) return String(t);
    }
    // "Key: value" labels (Sound: ON, Frequency: 433.92 ...)
    int p = k.indexOf(':');
    if (p > 0) {
        String left = k.substring(0, p);
        String right = k.substring(p + 1);
        left.trim();
        right.trim();
        const char *tl = arLookup(left.c_str());
        if (tl) {
            const char *tr = right.length() ? arLookup(right.c_str()) : nullptr;
            return String(tl) + ": " + (tr ? String(tr) : right);
        }
    }
    return s;
}

bool arIsArabic(const String &s) { return arUI() && arHasArabic(s.c_str()); }

static inline uint16_t arBlend(uint16_t fg, uint16_t bg, uint8_t a) { // a: 0..15
    int r = (((fg >> 11) & 0x1F) * a + ((bg >> 11) & 0x1F) * (15 - a)) / 15;
    int g = (((fg >> 5) & 0x3F) * a + ((bg >> 5) & 0x3F) * (15 - a)) / 15;
    int b = ((fg & 0x1F) * a + (bg & 0x1F) * (15 - a)) / 15;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

// Draws one shaped/reordered line inside the box (x, y, w, lineH) and fills the box with bg.
// align: 0 = right, 1 = center, 2 = left. Returns the text width in pixels.
int arDrawLine(const String &s, int x, int y, int w, uint8_t align, uint16_t fg, uint16_t bg, uint8_t font) {
    static uint8_t cov[320 * AR_LINE_H_BIG];
    static uint16_t px[320 * AR_LINE_H_BIG];
    static uint16_t vis[AR_MAX_CP];
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (w > 320) w = 320;
    if (w <= 0) return 0;
    int h = arLineH(font);
    size_t n = arPrepare(s.c_str(), vis, AR_MAX_CP);
    int tw = arWidth(vis, n, font);
    int ox = align == 0 ? w - tw : align == 1 ? (w - tw) / 2 : 0;
    if (tw > w) ox = w - tw; // keep the beginning (right side) visible
    memset(cov, 0, (size_t)w * h);
    arRender(vis, n, cov, w, h, ox, font);
    uint16_t pal[16];
    for (int i = 0; i < 16; i++) pal[i] = arBlend(fg, bg, i);
    for (int i = 0; i < w * h; i++) px[i] = pal[cov[i]];
    bool sw = tft.getSwapBytes();
    tft.setSwapBytes(true);
    tft.pushImage(x, y, w, h, px);
    tft.setSwapBytes(sw);
    return tw > w ? w : tw;
}

int arTextWidth(const String &s, uint8_t font) {
    static uint16_t vis[AR_MAX_CP];
    size_t n = arPrepare(s.c_str(), vis, AR_MAX_CP);
    return arWidth(vis, n, font);
}

// Word-wraps (logical order) to maxW pixels.
static std::vector<String> arWrap(const String &text, int maxW) {
    std::vector<String> lines;
    String cur;
    int start = 0;
    int len = text.length();
    while (start <= len) {
        int sp = text.indexOf(' ', start);
        int nl = text.indexOf('\\n', start);
        int end = len;
        bool brk = false;
        if (sp >= 0 && sp < end) end = sp;
        if (nl >= 0 && nl < end) {
            end = nl;
            brk = true;
        }
        String word = text.substring(start, end);
        start = end + 1;
        if (word.length()) {
            String cand = cur.length() ? cur + " " + word : word;
            if (cur.length() && arTextWidth(cand, AR_FONT_SMALL) > maxW) {
                lines.push_back(cur);
                cur = word;
            } else cur = cand;
        }
        if (brk && cur.length()) {
            lines.push_back(cur);
            cur = "";
        }
        if (end >= len) break;
    }
    if (cur.length()) lines.push_back(cur);
    if (lines.empty()) lines.push_back("");
    return lines;
}
// =========================================================''')

sub(D,'''    int size;
    if (fgcolor == bgcolor && fgcolor == TFT_WHITE) fgcolor = TFT_BLACK;
''','''    int size;
    if (fgcolor == bgcolor && fgcolor == TFT_WHITE) fgcolor = TFT_BLACK;

    String arText = arTr(text);
    if (arIsArabic(arText)) {
        int innerW = tftWidth - 2 * BORDER_PAD_X - 8;
        std::vector<String> arLines = arWrap(arText, innerW);
        int lh = AR_LINE_H + 2;
        int bh = arLines.size() * lh + 8;
        tft.drawPixel(0, 0, 0);
        tft.fillRoundRect(BORDER_PAD_X, tftHeight / 2 - bh / 2, tftWidth - 2 * BORDER_PAD_X, bh, 7, bgcolor);
        int sy = tftHeight / 2 - (arLines.size() * lh) / 2;
        for (size_t i = 0; i < arLines.size(); i++)
            arDrawLine(arLines[i], BORDER_PAD_X + 4, sy + i * lh, innerW, 1, fgcolor, bgcolor, AR_FONT_SMALL);
        return;
    }
''')

sub(D,'''        tft.println(s);
        return;
    }

    String buff;''','''        tft.println(s);
        return;
    }

    {
        String arText = arTr(s);
        if (arIsArabic(arText)) {
            int w = tftWidth - 2 * BORDER_PAD_X - 4;
            std::vector<String> arLines = arWrap(arText, w);
            for (auto &l : arLines) {
                int y = tft.getCursorY();
                if (y + AR_LINE_H > tftHeight - BORDER_OFFSET_FROM_SCREEN_EDGE) break;
                arDrawLine(l, BORDER_PAD_X + 2, y, w, 0, bruceConfig.priColor, bruceConfig.bgColor, AR_FONT_SMALL);
                tft.setCursor(padx * BORDER_PAD_X, y + AR_LINE_H);
            }
            return;
        }
    }

    String buff;''')
sub(D,'''        tft.println(str);
        return;
    }
''','''        tft.println(str);
        return;
    }
    if (arUI()) {
        String arS = arTr(String(str));
        if (arIsArabic(arS)) {
            padprintln(arS, padx);
            return;
        }
    }
''')

sub(D,'''            String txt = options[index].label;
            displayScrollingText(txt, coord, true);''','''            String txt = options[index].label;
            if (!arIsArabic(arTr(txt))) displayScrollingText(txt, coord, true);''')

sub(D,'''            String text = "";
            if (i == index) {
                text += ">";''','''            String arLabel = arTr(options[i].label);
            if (arIsArabic(arLabel)) {
                uint16_t arHl = options[i].hasColor ? options[i].color : bruceConfig.priColor;
                uint16_t arFg = !options[i].enabled   ? (uint16_t)TFT_DARKGREY
                                : options[i].selected ? selcolor
                                : options[i].hasColor ? options[i].color
                                                      : fgcolor;
                if (i == index) {
                    coord.x = boxX + BORDER_OFFSET_FROM_SCREEN_EDGE + FM * LW;
                    coord.y = cursorY + 4;
                    coord.size = (boxW - 10) / (LW * FM) - 1;
                    coord.fgcolor = options[i].hasColor ? options[i].color : fgcolor;
                    coord.bgcolor = bgcolor;
                    arDrawLine(arLabel, boxX + 6, cursorY + 2, boxW - 12, 0, bgcolor, arHl, AR_FONT_SMALL);
                } else {
                    arDrawLine(arLabel, boxX + 6, cursorY + 2, boxW - 12, 0, arFg, bgcolor, AR_FONT_SMALL);
                }
                tft.setTextColor(fgcolor, bgcolor);
                tft.setCursor(boxX + BORDER_OFFSET_FROM_SCREEN_EDGE, cursorY + FM * LH + 4);
                cont++;
                if (cont > menuSize) break;
                continue;
            }

            String text = "";
            if (i == index) {
                text += ">";''')

sub(D,'''    tft.drawString(title, BORDER_PAD_X, STATUS_BAR_HEIGHT);

    int selectedTextSize''','''    String arTitle = arTr(String(title));
    bool arTitleOn = arIsArabic(arTitle);
    if (!arTitleOn) tft.drawString(title, BORDER_PAD_X, STATUS_BAR_HEIGHT);
    const int arSubX = BORDER_OFFSET_FROM_SCREEN_EDGE + 1;
    const int arSubW = tftWidth - 2 * (BORDER_OFFSET_FROM_SCREEN_EDGE + 1) - BORDER_OFFSET_FROM_SCREEN_EDGE;

    int selectedTextSize''')
sub(D,'''    int spaceAbove = middle - contentTop - neighborTextH / 2;''','''    if (arTitleOn)
        arDrawLine(
            arTitle, arSubX, STATUS_BAR_HEIGHT - 3, arSubW, 0, bruceConfig.priColor, bruceConfig.bgColor,
            AR_FONT_SMALL
        );

    int spaceAbove = middle - contentTop - neighborTextH / 2;''')
sub(D,'''        tft.drawCentreString(options[idx].label, tftWidth / 2, y, SMOOTH_FONT);''','''        {
            String arL = arTr(options[idx].label);
            if (arIsArabic(arL))
                arDrawLine(
                    arL, arSubX, itemCenterY - AR_LINE_H / 2, arSubW, 1,
                    options[idx].enabled ? bruceConfig.secColor : (uint16_t)TFT_DARKGREY, bruceConfig.bgColor,
                    AR_FONT_SMALL
                );
            else tft.drawCentreString(options[idx].label, tftWidth / 2, y, SMOOTH_FONT);
        }''',2)
sub(D,'''    tft.drawCentreString(options[index].label, tftWidth / 2, middle - selectedTextH / 2, SMOOTH_FONT);
    tft.drawFastHLine(
        tftWidth / 2 - strlen(options[index].label.c_str()) * selectedTextSize * LW / 2,
        middle + selectedTextH / 2 + 1,
        strlen(options[index].label.c_str()) * selectedTextSize * LW,
        bruceConfig.priColor
    );''','''    String arSel = arTr(options[index].label);
    if (arIsArabic(arSel)) {
        int arW = arDrawLine(
            arSel, arSubX, middle - AR_LINE_H_BIG / 2, arSubW, 1,
            options[index].enabled ? bruceConfig.priColor : (uint16_t)TFT_DARKGREY, bruceConfig.bgColor, AR_FONT_BIG
        );
        tft.drawFastHLine(arSubX + (arSubW - arW) / 2, middle + AR_LINE_H_BIG / 2 + 1, arW, bruceConfig.priColor);
    } else {
        tft.drawCentreString(options[index].label, tftWidth / 2, middle - selectedTextH / 2, SMOOTH_FONT);
        tft.drawFastHLine(
            tftWidth / 2 - strlen(options[index].label.c_str()) * selectedTextSize * LW / 2,
            middle + selectedTextH / 2 + 1,
            strlen(options[index].label.c_str()) * selectedTextSize * LW,
            bruceConfig.priColor
        );
    }''')
sub(D,'''void printTitle(const String &title) {
    String t = title;''','''void printTitle(const String &title) {
    {
        String arT = arTr(title);
        if (arIsArabic(arT)) {
            arDrawLine(
                arT, BORDER_PAD_X, BORDER_PAD_Y - 1, tftWidth - 2 * BORDER_PAD_X, 1, bruceConfig.priColor,
                bruceConfig.bgColor, AR_FONT_SMALL
            );
            tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
            tft.setTextSize(FP);
            tft.setCursor(BORDER_PAD_X, BORDER_PAD_Y + AR_LINE_H);
            return;
        }
    }
    String t = title;''')
sub(D,'''void printSubtitle(const String &subtitle, bool withLine) {
''','''void printSubtitle(const String &subtitle, bool withLine) {
    {
        String arT = arTr(subtitle);
        if (arIsArabic(arT)) {
            int y = BORDER_PAD_Y + FM * LH + 2;
            arDrawLine(
                arT, BORDER_PAD_X, y, tftWidth - 2 * BORDER_PAD_X, 1, bruceConfig.priColor, bruceConfig.bgColor,
                AR_FONT_SMALL
            );
            tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
            tft.setTextSize(FP);
            tft.setCursor(BORDER_PAD_X, y + AR_LINE_H + 2);
            return;
        }
    }
''')
for fn,al in (('printFootnote',2),('printCenterFootnote',1)):
    sub(D,'void %s(const String &text) {\n'%fn,'''void %s(const String &text) {
    {
        String arT = arTr(text);
        if (arIsArabic(arT)) {
            arDrawLine(
                arT, BORDER_PAD_X, tftHeight - BORDER_PAD_X - AR_LINE_H + 2, tftWidth - 2 * BORDER_PAD_X, %d,
                bruceConfig.priColor, bruceConfig.bgColor, AR_FONT_SMALL
            );
            return;
        }
    }
'''%(fn,al))

sub('src/core/display.h','void displayScrollingText(const String &text, Opt_Coord &coord, bool highlight = false);','''void displayScrollingText(const String &text, Opt_Coord &coord, bool highlight = false);

// NMK Arabic UI helpers (see arabic.h)
bool arUI();
String arTr(const String &s);
bool arIsArabic(const String &s);
int arTextWidth(const String &s, uint8_t font = 0);
int arDrawLine(const String &s, int x, int y, int w, uint8_t align, uint16_t fg, uint16_t bg, uint8_t font = 0);''')

sub('include/MenuItemInterface.h','''        int nchars = (tftWidth - 16) / (LW * FM);
        tft.drawCentreString(getName().substring(0, nchars), iconCenterX, titleY, 1);''','''        int nchars = (tftWidth - 16) / (LW * FM);
        String arName = arTr(getName());
        if (arIsArabic(arName)) {
            arDrawLine(
                arName, arrowAreaX, titleY - 1, tftWidth - 2 * arrowAreaX, 1, bruceConfig.priColor,
                bruceConfig.bgColor, 0
            );
            return;
        }
        tft.drawCentreString(getName().substring(0, nchars), iconCenterX, titleY, 1);''')

sub('src/core/config.h','    int soundEnabled = 1;','    int soundEnabled = 1;\n    int arabicUI = 1; // NMK: Arabic interface (1 = Arabic, 0 = English)')
sub('src/core/config.cpp','    setting["soundEnabled"] = soundEnabled;','    setting["soundEnabled"] = soundEnabled;\n    setting["arabicUI"] = arabicUI;')
sub('src/core/config.cpp','''    if (!setting["soundEnabled"].isNull()) {''','''    if (!setting["arabicUI"].isNull()) arabicUI = setting["arabicUI"].as<int>() ? 1 : 0;
    if (!setting["soundEnabled"].isNull()) {''')
sub('src/core/menu_items/ConfigMenu.cpp','''            {"Brightness",  [this]() { setBrightnessMenu(); }               },''','''            {bruceConfig.arabicUI ? "\\xD8\\xA7\\xD9\\x84\\xD9\\x84\\xD8\\xBA\\xD8\\xA9: \\xD8\\xA7\\xD9\\x84\\xD8\\xB9\\xD8\\xB1\\xD8\\xA8\\xD9\\x8A\\xD8\\xA9" : "Language: English",
             []() {
                 bruceConfig.arabicUI = !bruceConfig.arabicUI;
                 bruceConfig.saveFile();
             }                                                              },
            {"Brightness",  [this]() { setBrightnessMenu(); }               },''')
print('patched OK')

# Backlight PWM frequency
try:
    sub('src/hal/bright/bright.h', '#define HAL_BRIGHT_PWM_FREQ 1000', '#define HAL_BRIGHT_PWM_FREQ 10000 // NMK: was 1000 Hz')
except AssertionError:
    print('bright.h: pattern not found, skipped')
print('Now copy nmk-arabic/src_core/* into src/core/ and run tools/gen_translations.py')
