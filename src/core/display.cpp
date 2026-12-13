#include "display.h"
#include "hal/power/gauge.h"
#include "core/wifi/webInterface.h" // for server
#include "core/wifi/wg.h"           //for isConnectedWireguard to print wireguard lock
#include "mykeyboard.h"
#include "settings.h" //for timeStr
#include "utils.h"
#include <JPEGDecoder.h>
#include <interface.h> //for charging ischarging to print charging indicator
#include <memory>
#if defined(ESP32)
#include <esp_heap_caps.h>
#endif

#define MAX_MENU_SIZE (int)(tftHeight / 25)

// ===================== NMK Arabic UI =====================
#include "arabic.h"

bool arUI() { return bruceConfig.arabicUI != 0; }

// Translate a UI string when the Arabic UI is on. Falls back to the original text.
String arTr(const String &s) {
    if (!arUI() || s.length() < 2) return s;
    char translated[400];
    if (arLookup(s.c_str(), translated, sizeof(translated))) return String(translated);
    String k = s;
    k.trim();
    if (k.length() != s.length()) {
        if (arLookup(k.c_str(), translated, sizeof(translated))) return String(translated);
    }
    // "Key: value" labels (Sound: ON, Frequency: 433.92 ...)
    int p = k.indexOf(':');
    if (p > 0) {
        String left = k.substring(0, p);
        String right = k.substring(p + 1);
        left.trim();
        right.trim();
        bool found = arLookup(left.c_str(), translated, sizeof(translated));
        if (!found) found = arLookup((left + ": ").c_str(), translated, sizeof(translated));
        if (!found) found = arLookup((left + ":").c_str(), translated, sizeof(translated));
        if (found) {
            String label(translated);
            label.trim();
            if (label.endsWith(":")) label.remove(label.length() - 1);
            label.trim();
            bool valueFound = right.length() && arLookup(right.c_str(), translated, sizeof(translated));
            return label + ": " + (valueFound ? String(translated) : right);
        }
    }
    return s;
}

// For messages only (not option lists, which can hold file names / SSIDs): also translates a known
// leading phrase of a dynamic message, e.g. "Saved to /BruceRF/a.sub" -> "<ar> /BruceRF/a.sub".
String arTrMsg(const String &s) {
    String t = arTr(s);
    if (!arUI() || t != s) return t;
    String k = s;
    k.trim();
    int cut = k.length();
    for (int words = 0; words < 6; words++) {
        cut = k.lastIndexOf(' ', cut - 1);
        if (cut <= 1) break;
        String head = k.substring(0, cut);
        head.trim();
        char translated[400];
        if (arLookup(head.c_str(), translated, sizeof(translated))) return String(translated) + k.substring(cut);
    }
    return s;
}

// Language controls translation, not whether an Arabic filename can be rendered correctly.
bool arIsArabic(const String &s) { return arHasArabic(s.c_str()); }

void drawUiString(const String &text, int x, int y, int width, uint8_t align) {
    String label = arTrMsg(text);
    if (width <= 0) width = tftWidth - x - BORDER_OFFSET_FROM_SCREEN_EDGE;
    if (arIsArabic(label)) {
        arDrawLine(label, x, y, width, align, tft.getTextColor(), tft.getTextBgColor());
    } else if (align == 0) tft.drawRightString(label, x + width, y);
    else if (align == 1) tft.drawCentreString(label, x + width / 2, y);
    else tft.drawString(label, x, y);
}

static inline uint16_t arBlend(uint16_t fg, uint16_t bg, uint8_t a) { // a: 0..15
    int r = (((fg >> 11) & 0x1F) * a + ((bg >> 11) & 0x1F) * (15 - a)) / 15;
    int g = (((fg >> 5) & 0x3F) * a + ((bg >> 5) & 0x3F) * (15 - a)) / 15;
    int b = ((fg & 0x1F) * a + (bg & 0x1F) * (15 - a)) / 15;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

// Draws one shaped/reordered line inside the box (x, y, w, lineH) and fills the box with bg.
// align: 0 = right, 1 = center, 2 = left. Returns the text width in pixels.
int arDrawLine(const String &s, int x, int y, int w, uint8_t align, uint16_t fg, uint16_t bg, uint8_t font, int scroll) {
    uint16_t vis[AR_MAX_CP];
    if (x < 0) {
        w += x;
        x = 0;
    }
    w = min(w, min(320, tftWidth - x));
    if (w <= 0) return 0;
    int h = arLineH(font);
    // The remote canvas receives one logical-text command, independent of the physical rendering path.
    // Its browser font is an approximation, not a framebuffer capture of these glyphs.
    tft.logArabicText(s.c_str(), x, y, w, h, fg, bg, align, scroll);
    size_t n = arPrepare(s.c_str(), vis, AR_MAX_CP);
    int tw = arWidth(vis, n, font);
    // Static labels visibly indicate clipping. Selected menu rows can scroll over the complete visual run.
    if (tw > w && scroll < 0 && n > 3) {
        size_t drop = 0;
        uint16_t dots[3] = {'.', '.', '.'};
        const int ellipsisW = arWidth(dots, 3, font);
        while (drop < n && arWidth(vis + drop, n - drop, font) + ellipsisW > w) ++drop;
        size_t keep = min(n - drop, (size_t)AR_MAX_CP - 3);
        memmove(vis + 3, vis + n - keep, keep * sizeof(uint16_t));
        memcpy(vis, dots, sizeof(dots));
        n = keep + 3;
        tw = arWidth(vis, n, font);
    }
    int ox = align == 0 ? w - tw : align == 1 ? (w - tw) / 2 : 0;
    if (tw > w) ox = w - tw + max(0, min(scroll, tw - w));
    uint16_t pal[16];
    for (int i = 0; i < 16; i++) pal[i] = arBlend(fg, bg, i);
    // The old static coverage/pixel arrays reserved 24,960 bytes of internal RAM permanently.
    // Keep the fast full-line rendering in PSRAM only, and fall back to a bounded scanline on small boards.
    uint8_t *scratch = nullptr;
#if defined(ESP32)
    scratch = (uint8_t *)heap_caps_malloc((size_t)w * h * 3, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
    bool sw = tft.getSwapBytes();
    tft.setSwapBytes(true);
    if (scratch) {
        uint8_t *cov = scratch;
        uint16_t *px = (uint16_t *)(scratch + w * h);
        memset(cov, 0, (size_t)w * h);
        arRender(vis, n, cov, w, h, ox, font);
        for (int i = 0; i < w * h; i++) px[i] = pal[cov[i]];
        tft.pushImage(x, y, w, h, px);
#if defined(ESP32)
        heap_caps_free(scratch);
#endif
    } else {
        uint8_t cov[320];
        uint16_t px[320];
        for (int row = 0; row < h; ++row) {
            memset(cov, 0, (size_t)w);
            arRender(vis, n, cov, w, 1, ox, font, row);
            for (int col = 0; col < w; ++col) px[col] = pal[cov[col]];
            tft.pushImage(x, y + row, w, 1, px);
        }
    }
    tft.setSwapBytes(sw);
    return tw > w ? w : tw;
}

int arTextWidth(const String &s, uint8_t font) {
    uint16_t vis[AR_MAX_CP];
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
        int nl = text.indexOf('\n', start);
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
            // A filename/URL without spaces must also wrap, always on UTF-8 boundaries.
            while (arTextWidth(cur, AR_FONT_SMALL) > maxW || arUtf8Count(cur.c_str()) > AR_MAX_CP) {
                size_t fit = 0, next = 0;
                while (cur[next]) {
                    next = arUtf8Next(cur.c_str(), next);
                    String piece = cur.substring(0, next);
                    if (arTextWidth(piece, AR_FONT_SMALL) > maxW || arUtf8Count(piece.c_str()) > AR_MAX_CP) break;
                    fit = next;
                }
                if (!fit) fit = arUtf8Next(cur.c_str(), 0);
                lines.push_back(cur.substring(0, fit));
                cur = cur.substring(fit);
            }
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
// =========================================================

// Translate the template before inserting user/protocol data. Never translate arguments.
String arFormatV(const char *format, va_list args) {
    String translated(format);
    char exact[400];
    if (arUI() && arLookup(format, exact, sizeof(exact))) translated = exact;
    else if (arUI()) {
        // Fallback lookup may trim the key; preserve the format's whitespace/newlines.
        String key(format);
        key.trim();
        const String value = arTr(key);
        if (value != key) {
            size_t first = 0, last = strlen(format);
            auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
            while (first < last && space(format[first])) ++first;
            while (last > first && space(format[last - 1])) --last;
            translated = String(format).substring(0, first) + value + String(format).substring(last);
        }
    }
    char buffer[1024];
    const int length = vsnprintf(buffer, sizeof(buffer), translated.c_str(), args);
    if (length < 0) return String();
    if (length >= sizeof(buffer)) {
        // Inspect the final scalar before accepting a bounded vsnprintf result. The generic
        // UTF-8 decoder intentionally consumes invalid bytes, so cannot detect truncation here.
        const size_t used = sizeof(buffer) - 1;
        size_t tail = used;
        while (tail && ((uint8_t)buffer[tail - 1] & 0xC0) == 0x80) --tail;
        if (tail) {
            --tail;
            const uint8_t lead = buffer[tail];
            const size_t required = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
            if (used - tail < required) buffer[tail] = '\0';
        }
    }
    return String(buffer);
}

String arFormat(const char *format, ...) {
    va_list args;
    va_start(args, format);
    String result = arFormatV(format, args);
    va_end(args);
    return result;
}

static std::vector<String> arWrapExact(const String &text, int width) {
    std::vector<String> rows;
    size_t start = 0;
    while (start < text.length()) {
        size_t end = start, count = 0;
        while (end < text.length()) {
            const size_t next = max(end + 1, arUtf8Next(text.c_str(), end));
            if (end > start && (arTextWidth(text.substring(start, next)) > width || count >= AR_MAX_CP)) break;
            end = next;
            ++count;
        }
        rows.push_back(text.substring(start, end));
        start = end;
    }
    return rows;
}

static void uiWrite(const String &text, bool translate) {
    // Treat each explicit newline separately: dictionary trimming must not remove line breaks.
    size_t start = 0;
    while (start < text.length()) {
        int end = text.indexOf('\n', start);
        const bool newline = end >= 0;
        if (!newline) end = text.length();
        String line = text.substring(start, end);
        if (translate) line = arTrMsg(line);
        if (arIsArabic(line)) {
            const int x = max(0, (int)tft.getCursorX());
            int y = tft.getCursorY();
            const int available = tftWidth - x;
            if (available <= 0) return;
            const auto rows = arWrapExact(line, available);
            for (size_t i = 0; i < rows.size(); ++i) {
                if (y + AR_LINE_H > tftHeight) return;
                const int width = min(available, arTextWidth(rows[i]));
                const int drawn = arDrawLine(rows[i], x, y, width, 2,
                                             tft.getTextColor(), tft.getTextBgColor());
                if (i + 1 < rows.size()) y += AR_LINE_H;
                else tft.setCursor(newline ? 0 : x + drawn, y + (newline ? AR_LINE_H : 0));
            }
        } else {
            tft.print(line);
            if (newline) {
                // Keep UI rows tall enough when the following row contains Arabic.
                const int h = arUI() ? max(AR_LINE_H, (int)tft.fontHeight()) : tft.fontHeight();
                tft.setCursor(0, tft.getCursorY() + h);
            }
        }
        start = end + 1;
    }
}

void uiPrint(const String &text) { uiWrite(text, true); }
void printRawText(const String &text) { uiWrite(text, false); }
void uiPrintln(const String &text) { uiWrite(text + "\n", true); }
void uiPrintf(const char *format, ...) {
    va_list args;
    va_start(args, format);
    const String result = arFormatV(format, args);
    va_end(args);
    uiWrite(result, false);
}

uint8_t mainMenuGridColumns = 0;
bool (*gridPageTapHandler)(int x, int y, int currentIndex, int &newIndex) = nullptr;

#if defined(HAS_TOUCH)
static bool s_pageUpVisible = false, s_pageDownVisible = false;
static int s_pageUpX = 0, s_pageUpY = 0, s_pageUpW = 0, s_pageUpH = 0;
static int s_pageDownX = 0, s_pageDownY = 0, s_pageDownW = 0, s_pageDownH = 0;
static int s_pageUpTargetIndex = 0, s_pageDownTargetIndex = 0;
#endif

// Send the ST7789 into or out of sleep mode
void panelSleep(bool on) {
#if defined(ST7789_2_DRIVER) || defined(ST7789_DRIVER)
    if (on) {
        tft.writecommand(0x10); // SLPIN: panel off
        delay(5);
    } else {
        tft.writecommand(0x11); // SLPOUT: panel on
        delay(120);
    }
#endif
    // Disables tft writings on the display
    tft.setSleepMode(on);
}

// Boards without their own isCharging() fall back to the HAL (gauge IC or analog divider heuristic)
bool __attribute__((weak)) isCharging() { return hal_gauge_is_charging(); }
/***************************************************************************************
** Function name: displayScrollingText
** Description:   Scroll large texts into screen
***************************************************************************************/
void displayScrollingText(const String &text, Opt_Coord &coord, bool highlight) {
    String translated = arTr(text);
    if (arIsArabic(translated)) {
        String &previous = coord.arabicScrollText;
        uint32_t &started = coord.arabicScrollStarted, &lastDraw = coord.arabicScrollLastDraw;
        int &previousY = coord.arabicScrollPreviousY;
        const uint32_t now = millis();
        if (translated != previous || previousY != coord.y) {
            previous = translated;
            previousY = coord.y;
            started = now;
            lastDraw = 0;
        }
        const int width = coord.pixelWidth ? coord.pixelWidth : min(320, tftWidth - (int)coord.x - BORDER_PAD_X);
        const int overflow = arTextWidth(translated) - width;
        if (overflow <= 0 || now - lastDraw < 50) return;
        // Pause at both ends, and move in pixels instead of slicing a shaped UTF-8 string.
        const uint32_t travel = (uint32_t)overflow * 35;
        const uint32_t phase = (now - started) % (2 * travel + 1600);
        int offset = phase < 800 ? 0 : phase < travel + 800 ? (phase - 800) / 35 :
                     phase < travel + 1600 ? overflow : overflow - (phase - travel - 1600) / 35;
        arDrawLine(translated, coord.x, coord.y, width, 0,
                   highlight ? coord.bgcolor : coord.fgcolor,
                   highlight ? coord.fgcolor : coord.bgcolor, AR_FONT_SMALL, offset);
        lastDraw = now;
        return;
    }
    int len = text.length();
    String displayText = text + "        "; // Add spaces for smooth looping
    int scrollLen = len + 8;                // Full text plus space buffer
    static int i = 0;
    static long _lastmillis = 0;
    if (highlight) tft.setTextColor(coord.bgcolor, coord.fgcolor);
    else tft.setTextColor(coord.fgcolor, coord.bgcolor);
    if (len < coord.size) {
        // Text fits within limit, no scrolling needed
        return;
    } else if (millis() > _lastmillis + 200) {
        String scrollingPart =
            displayText.substring(i, i + (coord.size - 1)); // Display charLimit characters at a time
        tft.fillRect(
            coord.x,
            coord.y,
            (coord.size - 1) * LW * tft.getTextSize(),
            LH * tft.getTextSize(),
            highlight ? coord.fgcolor : bruceConfig.bgColor
        ); // Clear display area
        tft.setCursor(coord.x, coord.y);
        tft.print(scrollingPart);
        if (i >= scrollLen - coord.size) i = -1; // Loop back
        _lastmillis = millis();
        i++;
        if (i == 1) _lastmillis = millis() + 1000;
    }
}

/***************************************************************************************
** Function name: TouchFooter
** Description:   Draw touch screen footer
***************************************************************************************/
void TouchFooter(uint16_t color) {
#if defined(HAS_TOUCH)
    tft.drawRoundRect(
        BORDER_OFFSET_FROM_SCREEN_EDGE,
        tftHeight + BORDER_OFFSET_FROM_SCREEN_EDGE - 3,
        tftWidth - 2 * BORDER_OFFSET_FROM_SCREEN_EDGE,
        TOUCH_FOOTER_HEIGHT - BORDER_OFFSET_FROM_SCREEN_EDGE + 3,
        FP + 4,
        color
    );
    tft.setTextColor(color);
    tft.setTextSize(FM);
    drawUiString("PREV", 0, tftHeight + BORDER_OFFSET_FROM_SCREEN_EDGE - 1, tftWidth / 3, 1);
    drawUiString("SEL", tftWidth / 3, tftHeight + BORDER_OFFSET_FROM_SCREEN_EDGE - 1, tftWidth / 3, 1);
    drawUiString("NEXT", 2 * tftWidth / 3, tftHeight + BORDER_OFFSET_FROM_SCREEN_EDGE - 1, tftWidth / 3, 1);
#endif
}
/***************************************************************************************
** Function name: TouchFooter
** Description:   Draw touch screen footer
***************************************************************************************/
void MegaFooter(uint16_t color) {
    tft.drawRoundRect(
        BORDER_OFFSET_FROM_SCREEN_EDGE,
        tftHeight + BORDER_OFFSET_FROM_SCREEN_EDGE - 3,
        tftWidth - 2 * BORDER_OFFSET_FROM_SCREEN_EDGE,
        TOUCH_FOOTER_HEIGHT - BORDER_OFFSET_FROM_SCREEN_EDGE + 3,
        FP + 4,
        color
    );
    tft.setTextColor(color);
    tft.setTextSize(FM);
    drawUiString("Exit", 0, tftHeight + BORDER_OFFSET_FROM_SCREEN_EDGE - 1, tftWidth / 3, 1);
    drawUiString("UP", tftWidth / 3, tftHeight + BORDER_OFFSET_FROM_SCREEN_EDGE - 1, tftWidth / 3, 1);
    drawUiString("DOWN", 2 * tftWidth / 3, tftHeight + BORDER_OFFSET_FROM_SCREEN_EDGE - 1, tftWidth / 3, 1);
}

/***************************************************************************************
** Function name: resetTftDisplay
** Description:   set cursor to 0,0, screen and text to default color
***************************************************************************************/
void resetTftDisplay(int x, int y, uint16_t fc, int size, uint16_t bg, uint16_t screen) {
    tft.setCursor(x, y);
    tft.fillScreen(screen);
    tft.setTextSize(size);
    tft.setTextColor(fc, bg);
    tft.setTextDatum(0);
}

/***************************************************************************************
** Function name: setTftDisplay
** Description:   set cursor, font color, size and bg font color
***************************************************************************************/
void setTftDisplay(int x, int y, uint16_t fc, int size, uint16_t bg) {
    if (x >= 0 && y < 0) tft.setCursor(x, tft.getCursorY());      // if -1 on x, sets only y
    else if (x < 0 && y >= 0) tft.setCursor(tft.getCursorX(), y); // if -1 on y, sets only x
    else if (x >= 0 && y >= 0) tft.setCursor(x, y);               // if x and y > 0, sets both
    tft.setTextSize(size);
    tft.setTextColor(fc, bg);
}

void turnOffDisplay() { setBrightness(0, false); }

bool wakeUpScreen() {
    previousMillis = millis();
    if (isScreenOff) {
        isScreenOff = false;
        dimmer = false;
        getBrightness();
        vTaskDelay(pdMS_TO_TICKS(200));
        return true;
    } else if (dimmer) {
        dimmer = false;
        getBrightness();
        vTaskDelay(pdMS_TO_TICKS(200));
        return true;
    }
    return false;
}

/***************************************************************************************
** Function name: wrapText
** Description:   Wrap text to fit within a maximum width, returning vector of lines
***************************************************************************************/
std::vector<String> wrapText(const String &text, int maxCharsPerLine) {
    std::vector<String> lines;
    if (maxCharsPerLine <= 0) return lines;

    String remaining = text;
    while (remaining.length() > 0) {
        if (remaining.length() <= maxCharsPerLine) {
            lines.push_back(remaining);
            break;
        }
        // Find last space within maxCharsPerLine
        int splitPos = -1;
        for (int i = maxCharsPerLine - 1; i >= 0; i--) {
            if (remaining[i] == ' ' || remaining[i] == '-' || remaining[i] == '_') {
                splitPos = i;
                break;
            }
        }
        if (splitPos <= 0) {
            // No word boundary found, force split at max
            splitPos = maxCharsPerLine;
        }
        lines.push_back(remaining.substring(0, splitPos));
        remaining = remaining.substring(splitPos + 1);
    }
    return lines;
}

/***************************************************************************************
** Function name: displayRedStripe
** Description:   Display Red Stripe with information (supports multi-line text wrapping)
***************************************************************************************/
void displayRedStripe(const String &text, uint16_t fgcolor, uint16_t bgcolor) {
    // detect if not running in interactive mode -> show nothing onscreen and return immediately
    // if (server || isSleeping || isScreenOff) return; // webui is running

    int size;
    if (fgcolor == bgcolor && fgcolor == TFT_WHITE) fgcolor = TFT_BLACK;

    String arText = arTrMsg(text);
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

    // Calculate max chars per line based on font size
    int maxCharsFM = (tftWidth - 2 * BORDER_PAD_X) / (LW * FM);
    int maxCharsFP = (tftWidth - 2 * BORDER_PAD_X) / (LW * FP);

    // Determine if we need to wrap the text
    std::vector<String> wrappedLines;

    if (text.length() * LW * FM < (tftWidth - 2 * FM * LW)) {
        // Text fits with FM font
        size = FM;
        wrappedLines = wrapText(text, maxCharsFM);
    } else {
        // Text needs FP font or larger
        size = FP;
        wrappedLines = wrapText(text, maxCharsFP);
    }

    // Line pitch must fit the actual glyph height at this size, or wrapped lines overlap.
    int lineHeight = LH * size + 2;
    int boxHeight = wrappedLines.size() * lineHeight + 8;

    tft.drawPixel(0, 0, 0);
    tft.fillRoundRect(
        BORDER_PAD_X, tftHeight / 2 - boxHeight / 2, tftWidth - 2 * BORDER_PAD_X, boxHeight, 7, bgcolor
    );
    tft.setTextColor(fgcolor, bgcolor);
    tft.setTextSize(size);

    // Draw each line centered
    int startY = tftHeight / 2 - (wrappedLines.size() * lineHeight) / 2;
    for (size_t i = 0; i < wrappedLines.size(); i++) {
        tft.drawCentreString(wrappedLines[i], tftWidth / 2, startY + i * lineHeight);
    }
}

void drawButton(
    int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color, const char *text, bool inverted = false
) {
    if (inverted) {
        tft.fillRoundRect(x, y, w, h, 5, color);
    } else {
        tft.fillRoundRect(x, y, w, h, 5, TFT_BLACK);
        tft.drawRoundRect(x, y, w, h, 5, color);
    }
    tft.setTextColor(inverted ? TFT_BLACK : color);
    String label = arTr(text);
    if (arIsArabic(label))
        arDrawLine(label, x + 3, y + (h - AR_LINE_H) / 2, w - 6, 1,
                   inverted ? TFT_BLACK : color, inverted ? color : TFT_BLACK);
    else tft.drawString(label, x + w / 2, y + h);
}

int8_t displayMessage(
    const char *message, const char *leftButton, const char *centerButton, const char *rightButton,
    uint16_t color
) {

    uint8_t oldTextDatum = tft.getTextDatum();

    tft.setTextColor(color);
    tft.setTextSize(FM);
    tft.setTextDatum(TC_DATUM);

    // Handle newline characters in message
    String msg = arTrMsg(String(message));
    if (arIsArabic(msg)) {
        const auto lines = arWrap(msg, tftWidth - 2 * BORDER_PAD_X);
        const int blockHeight = lines.size() * AR_LINE_H;
        int arY = max(BORDER_PAD_Y, (tftHeight - blockHeight) / 2 - 10);
        for (const auto &line : lines) {
            if (arY + AR_LINE_H > tftHeight - (LH * FM + 8)) break;
            arDrawLine(line, BORDER_PAD_X, arY, tftWidth - 2 * BORDER_PAD_X, 1, color, bruceConfig.bgColor);
            arY += AR_LINE_H;
        }
    }
    int y = tftHeight / 2 - 20;
    int start = 0;
    int end = msg.indexOf('\n');

    while (!arIsArabic(msg) && end != -1) {
        tft.drawString(msg.substring(start, end), tftWidth / 2, y);
        y += FM * LH;
        start = end + 1;
        end = msg.indexOf('\n', start);
    }
    if (!arIsArabic(msg)) tft.drawString(msg.substring(start), tftWidth / 2, y);

    tft.setTextDatum(BC_DATUM);
    int16_t buttonHeight = LH * FM + 4;
    int16_t buttonY = tftHeight - buttonHeight - BORDER_OFFSET_FROM_SCREEN_EDGE;
    int16_t buttonWidth = tftWidth / 3 - BORDER_PAD_X;

    int8_t totalButtons = (leftButton ? 1 : 0) + (centerButton ? 1 : 0) + (rightButton ? 1 : 0);
    if (totalButtons == 0) { tft.setTextDatum(oldTextDatum); return -1; }
    int8_t selected = 0; // Start at first available button
    bool redraw = true;

    while (true) {
        if (check(PrevPress) || check(EscPress)) {
            selected = (selected - 1 + totalButtons) % totalButtons; // Cycle backward
            redraw = true;
        }
        if (check(NextPress)) {
            selected = (selected + 1) % totalButtons; // Cycle forward
            redraw = true;
        }
        if (check(SelPress)) { break; }

        // Draw buttons with selection highlighting
        int8_t index = 0;

        if (redraw) {
            if (leftButton) {
                drawButton(
                    BORDER_OFFSET_FROM_SCREEN_EDGE,
                    buttonY,
                    buttonWidth,
                    buttonHeight,
                    color,
                    leftButton,
                    selected == index
                );
                index++;
            }

            if (centerButton) {
                drawButton(
                    tftWidth / 3 + BORDER_OFFSET_FROM_SCREEN_EDGE,
                    buttonY,
                    buttonWidth,
                    buttonHeight,
                    color,
                    centerButton,
                    selected == index
                );
                index++;
            }

            if (rightButton) {
                drawButton(
                    tftWidth * 2 / 3 + BORDER_OFFSET_FROM_SCREEN_EDGE,
                    buttonY,
                    buttonWidth,
                    buttonHeight,
                    color,
                    rightButton,
                    selected == index
                );
            }
            redraw = false;
        }

        delay(10);
    }

    tft.setTextDatum(oldTextDatum);

    return selected;
}

void displayError(const String &txt, bool waitKeyPress) {
    displayRedStripe(txt);
    Serial.println("ERR: " + txt);
#ifdef USE_DUMMY_TFT
    return;
#endif
    delay(200);
    while (waitKeyPress && !check(AnyKeyPress)) vTaskDelay(10 / portTICK_PERIOD_MS);
}

void displayWarning(const String &txt, bool waitKeyPress) {
    displayRedStripe(txt, TFT_BLACK, TFT_YELLOW);
    Serial.println("WARN: " + txt);
#ifdef USE_DUMMY_TFT
    return;
#endif
    delay(200);
    while (waitKeyPress && !check(AnyKeyPress)) vTaskDelay(10 / portTICK_PERIOD_MS);
}

void displayInfo(const String &txt, bool waitKeyPress) {
    displayRedStripe(txt, TFT_WHITE, TFT_BLUE);
    Serial.println("INFO: " + txt);
#ifdef USE_DUMMY_TFT
    return;
#endif
    delay(200);
    while (waitKeyPress && !check(AnyKeyPress)) vTaskDelay(10 / portTICK_PERIOD_MS);
}

void displaySuccess(const String &txt, bool waitKeyPress) {
    displayRedStripe(txt, TFT_WHITE, TFT_DARKGREEN);
    Serial.println("SUCCESS: " + txt);
#ifdef USE_DUMMY_TFT
    return;
#endif
    delay(200);
    while (waitKeyPress && !check(AnyKeyPress)) vTaskDelay(10 / portTICK_PERIOD_MS);
}

void displayTextLine(const String &txt, bool waitKeyPress) {
    displayRedStripe(txt, getComplementaryColor2(bruceConfig.priColor), bruceConfig.priColor);
    Serial.println("MESSAGE: " + txt);
#ifdef USE_DUMMY_TFT
    return;
#endif
    delay(200);
    while (waitKeyPress && !check(AnyKeyPress)) vTaskDelay(10 / portTICK_PERIOD_MS);
}

void setPadCursor(int16_t padx, int16_t pady) {
    for (int y = 0; y < pady; y++) tft.println();
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
}

void padprintf(int16_t padx, const char *format, ...) {
    va_list args;
    va_start(args, format);
    const String text = arFormatV(format, args);
    va_end(args);
    padprint(text, padx);
}
void padprintf(const char *format, ...) {
    va_list args;
    va_start(args, format);
    const String text = arFormatV(format, args);
    va_end(args);
    padprint(text, 1);
}

void padprint(const String &s, int16_t padx) {
    String label = arTrMsg(s);
    if (arIsArabic(label)) {
        int x = padx * BORDER_PAD_X;
        int y = tft.getCursorY();
        const auto lines = arWrap(label, tftWidth - x - BORDER_PAD_X);
        for (size_t i = 0; i < lines.size(); ++i) {
            if (y + AR_LINE_H > tftHeight) break;
            // print() is a fragment API: preserve its left cursor anchor for subsequent native prints.
            // Complete right-aligned lines use padprintln().
            const int width = min(arTextWidth(lines[i]), tftWidth - x - BORDER_PAD_X);
            const int drawn = arDrawLine(lines[i], x, y, width, 2,
                                        tft.getTextColor(), tft.getTextBgColor());
            if (i + 1 < lines.size()) y += AR_LINE_H;
            else if (s.endsWith("\n")) tft.setCursor(x, y + AR_LINE_H);
            else tft.setCursor(x + drawn, y);
        }
        return;
    }
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.print(s);
}
void padprint(const char str[], int16_t padx) {
    padprint(String(str), padx);
}
void padprint(char c, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.print(c);
}
void padprint(unsigned char b, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.print(b, base);
}
void padprint(int n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.print(n, base);
}
void padprint(unsigned int n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.print(n, base);
}
void padprint(long n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.print(n, base);
}
void padprint(unsigned long n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.print(n, base);
}
void padprint(long long n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.print(n, base);
}
void padprint(unsigned long long n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.print(n, base);
}
void padprint(double n, int digits, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.print(n, digits);
}

void padprintln(const String &s, int16_t padx) {
    if (s.isEmpty()) {
        tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
        tft.println(s);
        return;
    }

    {
        String arText = arTrMsg(s);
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

    String buff;
    size_t start = 0;
    int _maxCharsInLine = (tftWidth - (padx + 1) * BORDER_PAD_X) / (FP * LW);

    // automatically split into multiple lines
    while (!(buff = s.substring(start, start + _maxCharsInLine)).isEmpty()) {
        tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
        tft.println(buff);
        start += buff.length();
    }
}
void padprintln(const char str[], int16_t padx) {
    if (strcmp(str, "") == 0) {
        tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
        tft.println(str);
        return;
    }
    if (arUI()) {
        String arS = arTrMsg(String(str));
        if (arIsArabic(arS)) {
            padprintln(arS, padx);
            return;
        }
    }

    String buff;
    size_t start = 0;
    int _maxCharsInLine = (tftWidth - (padx + 1) * BORDER_PAD_X) / (FP * LW);

    // automatically split into multiple lines
    while (!(buff = String(str).substring(start, start + _maxCharsInLine)).isEmpty()) {
        tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
        tft.println(buff);
        start += buff.length();
    }
}
void padprintln(char c, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.println(c);
}
void padprintln(unsigned char b, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.println(b, base);
}
void padprintln(int n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.println(n, base);
}
void padprintln(unsigned int n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.println(n, base);
}
void padprintln(long n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.println(n, base);
}
void padprintln(unsigned long n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.println(n, base);
}
void padprintln(long long n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.println(n, base);
}
void padprintln(unsigned long long n, int base, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.println(n, base);
}
void padprintln(double n, int digits, int16_t padx) {
    tft.setCursor(padx * BORDER_PAD_X, tft.getCursorY());
    tft.println(n, digits);
}

/*********************************************************************
**  Function: loopOptions
**  Where you choose among the options in menu
**********************************************************************/
int loopOptions(
    std::vector<Option> &options, uint8_t menuType, const char *subText, int index, bool interpreter,
    bool letterShortcuts, uint16_t pageJumpSize, bool border, bool compact
) {
    if (options.empty()) return -1;

    bool useTapToSelect = menuType == MENU_TYPE_REGULAR ||
                          (bruceConfig.mainMenuStyle == MAIN_MENU_GRID && menuType == MENU_TYPE_MAIN);
    if (menuType == MENU_TYPE_SUBMENU) {
        useTapToSelect = false;
        touchZoneOutsideFooterEnabled = true;
    }

    bool prevTouchZoneOutsideFooterEnabled = touchZoneOutsideFooterEnabled;
    if (useTapToSelect) touchZoneOutsideFooterEnabled = false;

    auto findFirstEnabled = [&]() -> int {
        for (size_t i = 0; i < options.size(); i++) {
            if (options[i].enabled) return static_cast<int>(i);
        }
        return -1;
    };

    auto findNextEnabled = [&](int start, int step) -> int {
        if (options.empty()) return -1;
        int size = static_cast<int>(options.size());
        int idx = start;
        for (int i = 0; i < size; i++) {
            idx = (idx + step + size) % size;
            if (options[idx].enabled) return idx;
        }
        return -1;
    };

    if (index < 0 || index >= static_cast<int>(options.size())) index = 0;
    if (!options[index].enabled) {
        int firstEnabled = findFirstEnabled();
        if (firstEnabled < 0) return -1;
        index = firstEnabled;
    }
    RemoteMenuScope remoteMenu(options, menuType, subText, index);

    Opt_Coord coord;
    bool redraw = true;
    bool exit = false;
    int menuSize = options.size();
    int devModeCounter = 0;
    static unsigned long _clock_bat_timer = millis();
    if (options.size() > MAX_MENU_SIZE) { menuSize = MAX_MENU_SIZE; }
    if (index > 0 && !compact) {
        if (border)
            tft.fillRoundRect(
                tftWidth * 0.10,
                tftHeight / 2 - menuSize * (FM * 8 + 4) / 2 - 5,
                tftWidth * 0.8,
                (FM * 8 + 4) * menuSize + 10,
                5,
                bruceConfig.bgColor
            );
        else
            tft.fillRoundRect(
                BORDER_OFFSET_FROM_SCREEN_EDGE,
                BORDER_OFFSET_FROM_SCREEN_EDGE,
                tftWidth - 2 * BORDER_OFFSET_FROM_SCREEN_EDGE,
                tftHeight - 2 * BORDER_OFFSET_FROM_SCREEN_EDGE,
                5,
                bruceConfig.bgColor
            );
    }
    if (index >= options.size()) index = 0;
    bool firstRender = true;
    unsigned long menuOpenTs =
        0; // timestamp when this menu was first rendered (per-invocation, not shared across nested menus)
#if defined(HAS_TOUCH)
    bool showEscButton = useTapToSelect && menuType == MENU_TYPE_REGULAR;
    const int escW = 5 * LW * FM + 4;
    const int escH = LH * FM + 4;
    const int escX = tftWidth - BORDER_OFFSET_FROM_SCREEN_EDGE - 2 - escW;
    const int escY = BORDER_OFFSET_FROM_SCREEN_EDGE + 2;
#endif
    if (!compact) drawMainBorder();
    while (1) {
        // Check for shutdown before drawing menu to avoid drawing a black bar on the screen
        if (exit) break;
        if (menuType == MENU_TYPE_MAIN) {
            checkReboot();
            if (devModeCounter >= 5 && !bruceConfig.devMode) {
                bruceConfig.setDevMode(true);
                displayInfo("Dev Mode Enabled", true);
            }
            if (millis() - _clock_bat_timer > 30000) {
                _clock_bat_timer = millis();
                drawStatusBar(); // update clock and battery status each 30s
            }
        }

        if (redraw) {
            menuOptionType = menuType; // updates menutype to the remote controller
            menuOptionLabel = subText;
            // update the hovered
            for (auto &opt : options) opt.hovered = false;
            options[index].hovered = true;

            bool renderedByLambda = false;
            if (options[index].hover)
                renderedByLambda = options[index].hover(options[index].hoverPointer, true);

            if (!renderedByLambda) {
                if (menuType == MENU_TYPE_SUBMENU) drawSubmenu(index, options, subText);
                else
                    coord = drawOptions(
                        index,
                        options,
                        bruceConfig.priColor,
                        bruceConfig.secColor,
                        bruceConfig.bgColor,
                        firstRender,
                        border,
                        compact
                    );
            }
            if (firstRender) menuOpenTs = millis();
            firstRender = false;
            redraw = false;
        }

#if defined(HAS_TOUCH)
        // Tap the "[ x ]" close button to fire EscPress, same as the top-left zone used to.
        if (showEscButton && touchPoint.pressed && touchPoint.x >= escX && touchPoint.x < escX + escW &&
            touchPoint.y >= escY && touchPoint.y < escY + escH) {
            EscPress = true;
            touchPoint.pressed = false;
        }
        // Grid page-up/page-down tap zone (right edge strip) — needed because tap-to-select can
        // only ever reach cells that are actually on screen, unlike Prev/Next which auto-scroll.
        if (useTapToSelect && touchPoint.pressed && menuType == MENU_TYPE_MAIN && mainMenuGridColumns > 1 &&
            gridPageTapHandler) {
            int newIndex;
            if (gridPageTapHandler(touchPoint.x, touchPoint.y, index, newIndex)) {
                index = newIndex;
                redraw = true;
                touchPoint.pressed = false;
            }
        }
        if (touchPoint.pressed) {
            if (s_pageUpVisible && touchPoint.x >= s_pageUpX && touchPoint.x < s_pageUpX + s_pageUpW &&
                touchPoint.y >= s_pageUpY && touchPoint.y < s_pageUpY + s_pageUpH) {
                index = s_pageUpTargetIndex;
                redraw = true;
                touchPoint.pressed = false;
            } else if (
                s_pageDownVisible && touchPoint.x >= s_pageDownX &&
                touchPoint.x < s_pageDownX + s_pageDownW && touchPoint.y >= s_pageDownY &&
                touchPoint.y < s_pageDownY + s_pageDownH
            ) {
                index = s_pageDownTargetIndex;
                redraw = true;
                touchPoint.pressed = false;
            }
        }
        // Tap-to-select: a tap on a different item just selects it (redraw); a second tap on the
        // item that's already selected fires SelPress to execute it, same as the physical button.
        if (useTapToSelect && touchPoint.pressed) {
            for (size_t i = 0; i < options.size(); i++) {
                if (options[i].enabled && options[i].contain(touchPoint.x, touchPoint.y)) {
                    if (static_cast<int>(i) == index) SelPress = true;
                    else {
                        index = static_cast<int>(i);
                        redraw = true;
                    }
                    break;
                }
            }
            touchPoint.pressed = false;
        }
#endif

        // handleSerialCommands(); // always use serial task for it
#ifdef HAS_KEYBOARD
        if (menuType == MENU_TYPE_MAIN && checkShortcutPress()) break;

        if (letterShortcuts) {
            char pressed_letter = checkLetterShortcutPress();
            if (pressed_letter > 0) {
                char pl = tolower(pressed_letter);
                int size = static_cast<int>(options.size());
                // start right after the current item so repeated presses cycle through duplicates
                int start = (tolower(options[index].label.c_str()[0]) == pl) ? index + 1 : 0;
                for (int i = 0; i < size; i++) {
                    int idx = (start + i) % size;
                    if (options[idx].enabled && tolower(options[idx].label.c_str()[0]) == pl) {
                        index = idx;
                        redraw = true;
                        break;
                    }
                }
            }
        }
#endif

        if (pageJumpSize > 0) {
            if (check(NextPagePress)) {
                index += pageJumpSize;
                if (index >= static_cast<int>(options.size())) index = static_cast<int>(options.size()) - 1;
                redraw = true;
            }
            if (check(PrevPagePress)) {
                index -= pageJumpSize;
                if (index < 0) index = 0;
                redraw = true;
            }
        }

        if (menuType == MENU_TYPE_REGULAR) {
            String txt = options[index].label;
            displayScrollingText(txt, coord, true);
        }
#ifdef HAS_3_BUTTONS
        if (EscPress && PrevPress) EscPress = false;
#endif
        if (menuType != MENU_TYPE_MAIN && check(EscPress)) {
            index = -1;
            break;
        }
        if (menuType == MENU_TYPE_MAIN && mainMenuGridColumns > 1 &&
            mainMenuGridColumns < static_cast<int>(options.size())) {
            int rowStep = 0;
            if (check(UpPress)) rowStep = -1;
            else if (check(DownPress)) rowStep = 1;

            if (rowStep != 0) {
                int size = static_cast<int>(options.size());
                int cols = mainMenuGridColumns;
                int rows = (size + cols - 1) / cols;
                int col = index % cols;
                int row = index / cols + rowStep;

                if (row < 0) row = rows - 1;
                else if (row >= rows) row = 0;

                int idx = row * cols + col;
                if (idx >= size) idx = size - 1; // the last row can be shorter than the others
                if (options[idx].enabled) index = idx;

                devModeCounter = 0;
                redraw = true;
            }
        }

#ifdef HAS_ENCODER
        int32_t rotarySteps = drainRotarySteps();
        if (rotarySteps != 0) {
            check(PrevPress);
            check(NextPress);
            check(UpPress);
            check(DownPress);
            devModeCounter = 0;
            while (rotarySteps > 0) {
                int prevEnabled = findNextEnabled(index, -1);
                if (prevEnabled < 0) break;
                index = prevEnabled;
                rotarySteps--;
                redraw = true;
            }
            while (rotarySteps < 0) {
                int nextEnabled = findNextEnabled(index, +1);
                if (nextEnabled < 0) break;
                if (!bruceConfig.devMode && nextEnabled <= index) devModeCounter++;
                index = nextEnabled;
                rotarySteps++;
                redraw = true;
            }
            vTaskDelay(4 / portTICK_PERIOD_MS);
            PrevPress = false;
            NextPress = false;
            UpPress = false;
            DownPress = false;
        } else
#endif
        {
            if (PrevPress || check(UpPress)) {
                devModeCounter = 0;
#ifdef HAS_KEYBOARD
                check(PrevPress);
                int prevEnabled = findNextEnabled(index, -1);
                if (prevEnabled >= 0) index = prevEnabled;
                redraw = true;
#else
                long _tmp = millis();
#ifndef HAS_ENCODER // T-Embed doesn't need it
                LongPress = true;
                while (PrevPress && menuType != MENU_TYPE_MAIN) {
                    if (millis() - _tmp > 200)
                        tft.drawArc(
                            tftWidth / 2,
                            tftHeight / 2,
                            25,
                            15,
                            0,
                            360 * (millis() - (_tmp + 200)) / 500,
                            getColorVariation(bruceConfig.priColor),
                            bruceConfig.bgColor
                        );
                    vTaskDelay(10 / portTICK_RATE_MS);
                }
                tft.drawArc(
                    tftWidth / 2, tftHeight / 2, 25, 15, 0, 360, bruceConfig.bgColor, bruceConfig.bgColor
                );
                LongPress = false;
#endif
                if (millis() - _tmp > 700) { // longpress detected to exit
                    index = -1;
                    break;
                } else {
                    check(PrevPress);
                    int prevEnabled = findNextEnabled(index, -1);
                    if (prevEnabled >= 0) index = prevEnabled;
                    redraw = true;
                }
#endif
            }
            /* DW Btn to next item */
            if (check(NextPress) || check(DownPress)) {
                int nextEnabled = findNextEnabled(index, +1);
                if (nextEnabled >= 0) {
                    if (!bruceConfig.devMode && nextEnabled <= index) devModeCounter++;
                    index = nextEnabled;
                }
                redraw = true;
            }
            vTaskDelay(10 / portTICK_PERIOD_MS);
        }

        // Remote selections belong to this exact live menu scope.
        // Prevent immediate selection if the SEL button was already being held when the menu opened.
        // Allow a short grace period for the user to release the button first.
        static const unsigned long MENU_SELECT_IGNORE_MS = 600; // ms to ignore SEL after menu opens

        remoteMenu.updateIndex(index);
        const int forced = remoteMenu.takeSelection();
        if (forced >= 0 || (millis() - menuOpenTs > MENU_SELECT_IGNORE_MS && check(SelPress))) {
            uint16_t chosen = index;
            if (forced >= 0) {
                chosen = forced;
                Serial.print("Forcely ");
            }
            if (chosen >= options.size() || !options[chosen].enabled) continue;
            Serial.println("Selected: " + String(options[chosen].label));
            index = chosen;
            // A callback can replace the same options vector while it runs. Keep its target alive locally.
            auto operation = options[chosen].operation;
            remoteMenu.suspend();
            if (operation) operation();
            break;
        }
        // interpreter_start -> running the interpreter
        // interpreter -> loopOptions helper inside the Javascript
        if (interpreter_state > 0 && !interpreter) { break; }
    }

    RotaryNetSteps = 0; // reset rotary steps to avoid unexpected jumps in the next menu
    touchZoneOutsideFooterEnabled = prevTouchZoneOutsideFooterEnabled;
    return index;
}

/***************************************************************************************
** Function name: progressHandler
** Description:   Função para manipular o progresso da atualização
** Dependencia: prog_handler =>>    0 - Flash, 1 - LittleFS
***************************************************************************************/
void progressHandler(int progress, size_t total, const String &message) {
    int barHeight = LH * FP + 5;
    int barY = tftHeight - barHeight - BORDER_PAD_Y;
    int barWidth = map(progress, 0, total, 0, tftWidth - 4 * BORDER_PAD_X);
    if (barWidth < 3) {
        tft.fillRect(
            BORDER_OFFSET_FROM_SCREEN_EDGE + 1,
            STATUS_BAR_HEIGHT - 3,
            tftWidth - 2 * (BORDER_OFFSET_FROM_SCREEN_EDGE + 1),
            tftHeight - STATUS_BAR_HEIGHT - BORDER_OFFSET_FROM_SCREEN_EDGE,
            bruceConfig.bgColor
        );
        tft.drawRect(
            2 * BORDER_PAD_X, barY - 2, tftWidth - 4 * BORDER_PAD_X, barHeight + 4, bruceConfig.priColor
        );
        displayRedStripe(message, TFT_WHITE, bruceConfig.priColor);
    }
    tft.fillRect(2 * BORDER_PAD_X, barY, barWidth, barHeight, bruceConfig.priColor);
}

/***************************************************************************************
** Function name: drawOptions
** Description:   Função para desenhar e mostrar as opçoes de contexto
***************************************************************************************/
Opt_Coord drawOptions(
    int index, std::vector<Option> &options, uint16_t fgcolor, uint16_t selcolor, uint16_t bgcolor,
    bool firstRender, bool border, bool compact
) {
    static int last_index = 0;
    static int last_init = -1;

    Opt_Coord coord;

    int rowHeightPx = FM * LH + 4;
    int32_t margin = 10; // matches Launcher's tftHeight-20 (10px top+bottom) for both border states
    int fitRows = (tftHeight - 2 * margin) / rowHeightPx;
    // Compact context menus sit over their caller's screen; keep them small
    // even when there are many actions. The existing paging handles the rest.
    if (compact && fitRows > 5) fitRows = 5;
    if (fitRows < 1) fitRows = 1;

    int arraySize = static_cast<int>(options.size());
    bool needsPaging = arraySize > fitRows;
#if defined(HAS_TOUCH)
    bool touchPaging = needsPaging;
#else
    bool touchPaging = false;
#endif

    struct SubmenuPage {
        int start;
        int count;
        bool pageUp;
        bool pageDown;
    };
    std::vector<SubmenuPage> pages;
    int maxRowsAcrossPages = 0;
    if (needsPaging) {
        int remaining = arraySize;
        int pageStart = 0;
        while (remaining > 0) {
            bool hasUp = touchPaging && !pages.empty();
            int maxOptions = fitRows - (hasUp ? 1 : 0);
            if (maxOptions < 1) maxOptions = 1;
            int count = remaining < maxOptions ? remaining : maxOptions;
            bool hasDown = false;
            if (touchPaging) {
                hasDown = remaining > count;
                if (hasDown) {
                    int maxWithDown = fitRows - (hasUp ? 1 : 0) - 1;
                    if (maxWithDown < 1) maxWithDown = 1;
                    count = count < maxWithDown ? count : maxWithDown;
                    if (count >= remaining) hasDown = false;
                }
            }
            pages.push_back({pageStart, count, hasUp, hasDown});
            int rowsForThisPage = count + (hasUp ? 1 : 0) + (hasDown ? 1 : 0);
            if (rowsForThisPage > maxRowsAcrossPages) maxRowsAcrossPages = rowsForThisPage;
            pageStart += count;
            remaining -= count;
        }
    }
    if (pages.empty()) pages.push_back({0, arraySize < fitRows ? arraySize : fitRows, false, false});

    int currentPage = 0;
    for (size_t p = 0; p < pages.size(); ++p) {
        currentPage = static_cast<int>(p);
        if (index >= pages[p].start && index < pages[p].start + pages[p].count) break;
    }
    int init = pages[currentPage].start;
    int menuSize = pages[currentPage].count;
    if (menuSize < 1) menuSize = 1;
    bool showPageUp = pages[currentPage].pageUp;
    bool showPageDown = pages[currentPage].pageDown;

#if defined(HAS_TOUCH)
    s_pageUpVisible = false;
    s_pageDownVisible = false;
    if (showPageUp) s_pageUpTargetIndex = pages[currentPage - 1].start;
    if (showPageDown) s_pageDownTargetIndex = pages[currentPage + 1].start;
#endif

    int totalRows = needsPaging ? maxRowsAcrossPages : menuSize;
    if (totalRows < 1) totalRows = 1;
    int32_t boxX = border ? tftWidth * 0.10 : BORDER_OFFSET_FROM_SCREEN_EDGE;
    int32_t boxW = border ? tftWidth * 0.8 : tftWidth - 2 * BORDER_OFFSET_FROM_SCREEN_EDGE;
    int32_t contentTopY = border ? tftHeight / 2 - totalRows * rowHeightPx / 2 : margin;
    int32_t boxTopY = border ? contentTopY - BORDER_OFFSET_FROM_SCREEN_EDGE : BORDER_OFFSET_FROM_SCREEN_EDGE;
    int32_t boxH = border ? rowHeightPx * totalRows + 10 : tftHeight - 2 * BORDER_OFFSET_FROM_SCREEN_EDGE;

    // Uncomment to update the statusBar (causes flickering)
    // drawStatusBar();

    tft.drawPixel(0, 0, bruceConfig.bgColor);
    if (firstRender) {
        tft.fillRoundRect(boxX, boxTopY, boxW, boxH, 5, bgcolor);
        tft.drawRoundRect(boxX, boxTopY, boxW, boxH, 5, fgcolor);
    } else if (init != last_init) {
        tft.fillRect(boxX + 2, contentTopY, boxW - 4, totalRows * rowHeightPx, bgcolor);
    }
    last_init = init;
    tft.setTextColor(fgcolor, bgcolor);
    tft.setTextSize(FM);
    tft.setCursor(boxX + BORDER_OFFSET_FROM_SCREEN_EDGE, contentTopY);

    int i = 0;
    int cont = 1;

    // check if cycling from last item to first
    if (abs(index - last_index) >= menuSize) {
        if (index > last_index) last_index = init; // from first to last
        else last_index = menuSize - 1;            // from last to first
    }

    // Scrolled-out items keep a stale tap rect otherwise; clear before repopulating the visible ones.
    for (auto &opt : options) {
        opt.w = 0;
        opt.h = 0;
    }

#if defined(HAS_TOUCH)
    if (showPageUp) {
        int16_t cursorY = tft.getCursorY();
        tft.fillRect(boxX + 2, cursorY, boxW - 4, FM * LH + 4, bgcolor);
        tft.setTextColor(getColorVariation(fgcolor), bgcolor);
        drawUiString("-- Page Up --", boxX + 4, cursorY + 4, boxW - 8, 1);
        s_pageUpVisible = true;
        s_pageUpX = boxX;
        s_pageUpY = cursorY;
        s_pageUpW = boxW;
        s_pageUpH = FM * LH + 4;
        tft.setCursor(boxX + BORDER_OFFSET_FROM_SCREEN_EDGE, cursorY + FM * LH + 4);
        tft.setTextColor(fgcolor, bgcolor);
    }
#endif

    cont = 1;
    for (i = 0; i < options.size(); i++) {
        if (i >= init) {
            int16_t cursorY = tft.getCursorY();
            options[i].x = boxX;
            options[i].y = cursorY;
            options[i].w = boxW;
            options[i].h = FM * LH + 4;
            // Erase previously highlited element,
            if (i == last_index) {
                tft.fillRoundRect(boxX + 2, cursorY + 2, boxW - 4, FM * LH + 2, 3, bruceConfig.bgColor);
            }
            if (i == index) {
                uint16_t highlightColor = options[i].hasColor ? options[i].color : bruceConfig.priColor;
                tft.fillRoundRect(boxX + 2, cursorY + 2, boxW - 4, FM * LH + 2, 3, highlightColor);
            }

            if (options[i].selected) tft.setTextColor(selcolor, bgcolor); // if selected, change Text color
            else if (options[i].hasColor) tft.setTextColor(options[i].color, bgcolor);
            else tft.setTextColor(fgcolor, bgcolor);
            if (!options[i].enabled) tft.setTextColor(TFT_DARKGREY, bgcolor);

            String arLabel = arTr(options[i].label);
            if (arIsArabic(arLabel)) {
                uint16_t arHl = options[i].hasColor ? options[i].color : bruceConfig.priColor;
                uint16_t arFg = !options[i].enabled   ? (uint16_t)TFT_DARKGREY
                                : options[i].selected ? selcolor
                                : options[i].hasColor ? options[i].color
                                                      : fgcolor;
                if (i == index) {
                    coord.x = boxX + 6;
                    coord.y = cursorY + 2;
                    coord.pixelWidth = boxW - 12;
                    coord.size = (boxW - 10) / (LW * FM) - 1;
                    coord.fgcolor = arHl;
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
                text += ">";
                coord.x = boxX + BORDER_OFFSET_FROM_SCREEN_EDGE + FM * LW;
                coord.y = tft.getCursorY() + 4;
                coord.size = (boxW - 10) / (LW * FM) - 1;
                coord.fgcolor = options[i].hasColor ? options[i].color : fgcolor;
                coord.bgcolor = bgcolor;
            } else text += " ";
            text += String(options[i].label) + "                                                      ";
            tft.setCursor(boxX + BORDER_OFFSET_FROM_SCREEN_EDGE, tft.getCursorY() + 4);

            // Draw text with appropriate colors for selection
            if (i == index) {
                uint16_t highlightColor = options[i].hasColor ? options[i].color : bruceConfig.priColor;
                tft.setTextColor(bgcolor, highlightColor);
            }
            tft.println(text.substring(0, (boxW - 10) / (LW * FM) - 1));

            // Reset text color for next item
            tft.setTextColor(fgcolor, bgcolor);

            cont++;
        }
        if (cont > menuSize) break;
    }
#if defined(HAS_TOUCH)
    if (showPageDown) {
        int16_t cursorY = tft.getCursorY();
        tft.fillRect(boxX + 2, cursorY, boxW - 4, FM * LH + 4, bgcolor);
        tft.setTextColor(getColorVariation(fgcolor), bgcolor);
        drawUiString("-- Page Down --", boxX + 4, cursorY + 4, boxW - 8, 1);
        s_pageDownVisible = true;
        s_pageDownX = boxX;
        s_pageDownY = cursorY;
        s_pageDownW = boxW;
        s_pageDownH = FM * LH + 4;
        tft.setTextColor(fgcolor, bgcolor);
    }
#endif
    int rowsDrawnThisPage = menuSize + (showPageUp ? 1 : 0) + (showPageDown ? 1 : 0);
    for (int r = rowsDrawnThisPage; r < totalRows; r++) {
        int16_t cursorY = tft.getCursorY();
        tft.fillRect(boxX + 2, cursorY, boxW - 4, rowHeightPx, bgcolor);
        tft.setCursor(boxX + BORDER_OFFSET_FROM_SCREEN_EDGE, cursorY + rowHeightPx);
    }
    // update history
    last_index = index;
#if defined(HAS_TOUCH)
    int escW = 5 * LW * FM + 4;
    int escX = tftWidth - BORDER_OFFSET_FROM_SCREEN_EDGE - 2 - escW;
    tft.setTextColor(getColorVariation(bruceConfig.priColor), bgcolor);
    tft.setTextSize(FM);
    tft.drawString("[ x ]", escX, BORDER_OFFSET_FROM_SCREEN_EDGE + 2, 1);
    TouchFooter();
#endif
    return coord;
}

/***************************************************************************************
** Function name: drawSubmenu
** Description:   Função para desenhar e mostrar as opçoes de contexto
***************************************************************************************/
void drawSubmenu(int index, std::vector<Option> &options, const char *title) {
    drawStatusBar();
    int menuSize = options.size();
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.setTextSize(FP);
    tft.drawPixel(0, 0, 0);
    tft.fillRect(
        BORDER_OFFSET_FROM_SCREEN_EDGE + 1,
        STATUS_BAR_HEIGHT,
        tftWidth - 2 * (BORDER_OFFSET_FROM_SCREEN_EDGE + 1),
        LH * FP,
        bruceConfig.bgColor
    );
    String arTitle = arTr(String(title));
    bool arTitleOn = arIsArabic(arTitle);
    if (!arTitleOn) tft.drawString(title, BORDER_PAD_X, STATUS_BAR_HEIGHT);
    const int arSubX = BORDER_OFFSET_FROM_SCREEN_EDGE + 1;
    const int arSubW = tftWidth - 2 * (BORDER_OFFSET_FROM_SCREEN_EDGE + 1) - BORDER_OFFSET_FROM_SCREEN_EDGE;

    int selectedTextSize = options[index].label.length() <= tftWidth / (LW * FG) - 1 ? FG : FM;
    int selectedTextH = selectedTextSize * LH;
    int neighborTextH = FM * LH;
    int rowGap = FP * (LH / 2);
    int rowPitch = FG * LH + rowGap;
    int rowClearH = FG * LH + rowGap;

    // Keep the title row intact and center the selected option in the remaining content area.
    int contentTop = STATUS_BAR_HEIGHT + LH * FP + 4;
    int contentBottom = tftHeight - BORDER_OFFSET_FROM_SCREEN_EDGE - 1;
    int middle = contentTop + (contentBottom - contentTop) / 2;

    tft.fillRect(
        BORDER_OFFSET_FROM_SCREEN_EDGE + 1,
        contentTop,
        tftWidth - 2 * (BORDER_OFFSET_FROM_SCREEN_EDGE + 1),
        contentBottom - contentTop,
        bruceConfig.bgColor
    );

    if (arTitleOn)
        arDrawLine(
            arTitle, arSubX, STATUS_BAR_HEIGHT - 3, arSubW, 0, bruceConfig.priColor, bruceConfig.bgColor,
            AR_FONT_SMALL
        );

    int spaceAbove = middle - contentTop - neighborTextH / 2;
    int spaceBelow = contentBottom - middle - neighborTextH / 2;
    int neighborSpaceEachSide = spaceAbove < spaceBelow ? spaceAbove : spaceBelow;
    int maxNeighbors = neighborSpaceEachSide > 0 ? neighborSpaceEachSide / rowPitch : 0;
    int maxByList = (menuSize - 1) / 2;
    int neighbors = maxNeighbors < maxByList ? maxNeighbors : maxByList;
    if (neighbors < 0) neighbors = 0;

    tft.setTextSize(FM);
    for (int k = neighbors; k >= 1; k--) {
        int idx = ((index - k) % menuSize + menuSize) % menuSize;
        int itemCenterY = middle - k * rowPitch;
        int y = itemCenterY - neighborTextH / 2;
        tft.setTextColor(options[idx].enabled ? bruceConfig.secColor : TFT_DARKGREY);
        tft.fillRect(
            BORDER_OFFSET_FROM_SCREEN_EDGE + 1,
            itemCenterY - rowClearH / 2,
            tftWidth - 2 * (BORDER_OFFSET_FROM_SCREEN_EDGE + 1),
            rowClearH,
            bruceConfig.bgColor
        );
        {
            String arL = arTr(options[idx].label);
            if (arIsArabic(arL))
                arDrawLine(
                    arL, arSubX, itemCenterY - AR_LINE_H / 2, arSubW, 1,
                    options[idx].enabled ? bruceConfig.secColor : (uint16_t)TFT_DARKGREY, bruceConfig.bgColor,
                    AR_FONT_SMALL
                );
            else tft.drawCentreString(options[idx].label, tftWidth / 2, y, SMOOTH_FONT);
        }
    }

    // Selected item
    tft.setTextSize(selectedTextSize);
    tft.setTextColor(options[index].enabled ? bruceConfig.priColor : TFT_DARKGREY);
    tft.fillRect(
        BORDER_OFFSET_FROM_SCREEN_EDGE + 1,
        middle - rowClearH / 2,
        tftWidth - 2 * (BORDER_OFFSET_FROM_SCREEN_EDGE + 1),
        rowClearH,
        bruceConfig.bgColor
    );
    String arSel = arTr(options[index].label);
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
    }

    tft.setTextSize(FM);
    for (int k = 1; k <= neighbors; k++) {
        int idx = (index + k) % menuSize;
        int itemCenterY = middle + k * rowPitch;
        int y = itemCenterY - neighborTextH / 2;
        tft.setTextColor(options[idx].enabled ? bruceConfig.secColor : TFT_DARKGREY);
        tft.fillRect(
            BORDER_OFFSET_FROM_SCREEN_EDGE + 1,
            itemCenterY - rowClearH / 2,
            tftWidth - 2 * (BORDER_OFFSET_FROM_SCREEN_EDGE + 1),
            rowClearH,
            bruceConfig.bgColor
        );
        {
            String arL = arTr(options[idx].label);
            if (arIsArabic(arL))
                arDrawLine(
                    arL, arSubX, itemCenterY - AR_LINE_H / 2, arSubW, 1,
                    options[idx].enabled ? bruceConfig.secColor : (uint16_t)TFT_DARKGREY, bruceConfig.bgColor,
                    AR_FONT_SMALL
                );
            else tft.drawCentreString(options[idx].label, tftWidth / 2, y, SMOOTH_FONT);
        }
    }

    tft.fillRect(
        tftWidth - BORDER_OFFSET_FROM_SCREEN_EDGE,
        0,
        BORDER_OFFSET_FROM_SCREEN_EDGE,
        tftHeight,
        bruceConfig.bgColor
    );
    tft.fillRect(
        tftWidth - BORDER_OFFSET_FROM_SCREEN_EDGE,
        index * tftHeight / menuSize,
        BORDER_OFFSET_FROM_SCREEN_EDGE,
        tftHeight / menuSize,
        bruceConfig.priColor
    );

#if defined(HAS_TOUCH)
    tft.setTextColor(getColorVariation(bruceConfig.priColor), bruceConfig.bgColor);
    // Top-right, matching the "[ x ]" loopOptions()/drawOptions() draw for regular lists, and matching
    // where touchHeatMap() (utils.cpp) now maps the EscPress zone.
    int escW = 5 * LW * FM + 4;
    tft.drawString(
        "[ x ]", tftWidth - BORDER_OFFSET_FROM_SCREEN_EDGE - 2 - escW, BORDER_OFFSET_FROM_SCREEN_EDGE + 2, 1
    );
    TouchFooter();
#endif
}

void drawStatusBar() {
    uint8_t bat = getBattery();
    if (bat > 0) drawBatteryStatus(bat);

    if (bruceConfig.theme.border) {
        tft.drawRoundRect(
            BORDER_OFFSET_FROM_SCREEN_EDGE,
            BORDER_OFFSET_FROM_SCREEN_EDGE,
            tftWidth - 2 * BORDER_OFFSET_FROM_SCREEN_EDGE,
            tftHeight - 2 * BORDER_OFFSET_FROM_SCREEN_EDGE,
            5,
            bruceConfig.priColor
        );
        tft.drawLine(
            BORDER_OFFSET_FROM_SCREEN_EDGE,
            STATUS_BAR_HEIGHT - 5,
            tftWidth - BORDER_OFFSET_FROM_SCREEN_EDGE - 1,
            STATUS_BAR_HEIGHT - 5,
            bruceConfig.priColor
        );
    }

    if (clock_set) {
        setTftDisplay(BORDER_PAD_X, BORDER_PAD_X, bruceConfig.priColor, FP, bruceConfig.bgColor);
        tft.fillRect(BORDER_PAD_X, BORDER_PAD_X, LW * FP * 10, LH * FP, bruceConfig.bgColor);
#if defined(HAS_RTC)
        updateTimeStr(_rtc.getTimeStruct());
#else
        updateTimeStr(rtc.getTimeStruct());
#endif
        tft.print(timeStr);
    } else {
        setTftDisplay(BORDER_PAD_X, BORDER_PAD_X, bruceConfig.priColor, FP, bruceConfig.bgColor);
        tft.print("BRUCE " + String(BRUCE_VERSION));
    }

    int iconCount = 0;
    bool showSD = sdcardMounted;
    bool showGPS = gpsConnected;
#ifdef CONFIG_IDF_TARGET_ESP32P4
    bool showWifi = WiFi.isConnected() || WiFi.AP.started();
#else
    bool showWifi = (WiFi.getMode() != 0);
#endif
    bool showWeb = isWebUIActive;
    bool showBLE = BLEConnected;
    bool showWG = isConnectedWireguard;
    if (showSD) iconCount++;
    if (showGPS) iconCount++;
    if (showWifi) iconCount++;
    if (showWeb) iconCount++;
    if (showBLE) iconCount++;
    if (showWG) iconCount++;

    if (iconCount > 0) {
        // Icon glyphs are fixed-size bitmaps (not text), so they don't scale with FP/FM/FG;
        // only their position within the status bar is kept relative.
        const int IW = 16;
        const int IH = 16;
        const int GAP = 6;
        int totalW = iconCount * IW + (iconCount - 1) * GAP;
        int sx = (tftWidth - totalW) / 2;
        int iy = BORDER_OFFSET_FROM_SCREEN_EDGE + 2;
        int idx = 0;

        if (showSD) {
            int x = sx + idx * (IW + GAP);
            tft.fillRect(x, iy, IW, IH, bruceConfig.bgColor);
            drawSdSmall(x, iy);
            idx++;
        }
        if (showGPS) {
            int x = sx + idx * (IW + GAP);
            tft.fillRect(x, iy, IW, IH, bruceConfig.bgColor);
            drawGpsSmall(x, iy);
            idx++;
        }
        if (showWifi) {
            int x = sx + idx * (IW + GAP);
            tft.fillRect(x, iy, IW, IH, bruceConfig.bgColor);
            drawWifiSmall(x, iy);
            idx++;
        }
        if (showWeb) {
            int x = sx + idx * (IW + GAP);
            tft.fillRect(x, iy, IW, IH, bruceConfig.bgColor);
            drawWebUISmall(x, iy);
            idx++;
        }
        if (showBLE) {
            int x = sx + idx * (IW + GAP);
            tft.fillRect(x, iy, IW, IH, bruceConfig.bgColor);
            drawBLESmall(x, iy);
            idx++;
        }
        if (showWG) {
            int x = sx + idx * (IW + GAP);
            tft.fillRect(x, iy, IW, IH, bruceConfig.bgColor);
            drawWireguardStatus(x, iy);
            idx++;
        }
    }
}

void drawMainBorder(bool clear) {
    if (clear) {
        tft.drawPixel(0, 0, 0);
        tft.fillScreen(bruceConfig.bgColor);
    }
    setTftDisplay(BORDER_PAD_X, BORDER_PAD_X, bruceConfig.priColor, FP, bruceConfig.bgColor);
    tft.setTextDatum(0);

    // if(wifiConnected) {tft.print(timeStr);} else {tft.print("BRUCE 1.0b");}

    drawStatusBar();

#if defined(HAS_TOUCH)
    TouchFooter();
#endif
}

void drawMainBorderWithTitle(const String &title, bool clear) {
    drawMainBorder(clear);
    printTitle(title);
}

void printTitle(const String &title) {
    {
        String arT = arTrMsg(title);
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
    String t = title;
    t.toUpperCase();
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);

    // Scale down title font if it doesn't fit the screen width
    int titleSize = FM;
    while (titleSize > FP && (int)(t.length() * titleSize * LW) > tftWidth - 2 * BORDER_PAD_X) {
        titleSize--;
    }

    tft.setTextSize(titleSize);
    tft.setCursor((tftWidth - (t.length() * titleSize * LW)) / 2, BORDER_PAD_Y);
    tft.println(t);

    tft.setTextSize(FP);
}

void printSubtitle(const String &subtitle, bool withLine) {
    {
        String arT = arTrMsg(subtitle);
        if (arIsArabic(arT)) {
            int y = BORDER_PAD_Y + FM * LH + 2;
            arDrawLine(
                arT, BORDER_PAD_X, y, tftWidth - 2 * BORDER_PAD_X, 1, bruceConfig.priColor, bruceConfig.bgColor,
                AR_FONT_SMALL
            );
            tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
            tft.setTextSize(FP);
            tft.setCursor(BORDER_PAD_X, y + AR_LINE_H + 2);
            if (withLine) {
                int width = min(arTextWidth(arT), tftWidth - 2 * BORDER_PAD_X);
                tft.drawFastHLine((tftWidth - width) / 2, y + AR_LINE_H + 1, width, bruceConfig.priColor);
                tft.setCursor(BORDER_PAD_X, y + AR_LINE_H + 4);
            }
            return;
        }
    }
    int16_t cursorX = (tftWidth - (subtitle.length() * FP * LW)) / 2;
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.setTextSize(FP);

    tft.setCursor(cursorX, BORDER_PAD_Y + FM * LH);
    tft.println(subtitle);

    if (withLine) {
        String line = "";
        for (byte i = 0; i < subtitle.length(); i++) line += "-";

        tft.setCursor(cursorX, tft.getCursorY());
        tft.println(line);
    }
}

void printFootnote(const String &text) {
    {
        String arT = arTrMsg(text);
        if (arIsArabic(arT)) {
            arDrawLine(
                arT, BORDER_PAD_X, tftHeight - BORDER_PAD_X - AR_LINE_H + 2, tftWidth - 2 * BORDER_PAD_X, 0,
                bruceConfig.priColor, bruceConfig.bgColor, AR_FONT_SMALL
            );
            return;
        }
    }
    tft.setTextSize(FP);
    tft.drawRightString(text, tftWidth - BORDER_PAD_X, tftHeight - BORDER_PAD_X - FP * LH, SMOOTH_FONT);
}

void printCenterFootnote(const String &text) {
    {
        String arT = arTrMsg(text);
        if (arIsArabic(arT)) {
            arDrawLine(
                arT, BORDER_PAD_X, tftHeight - BORDER_PAD_X - AR_LINE_H + 2, tftWidth - 2 * BORDER_PAD_X, 1,
                bruceConfig.priColor, bruceConfig.bgColor, AR_FONT_SMALL
            );
            return;
        }
    }
    tft.fillRect(
        BORDER_PAD_X,
        tftHeight - BORDER_PAD_X - FP * LH,
        tftWidth - 2 * BORDER_PAD_X,
        FP * LH,
        bruceConfig.bgColor
    );
    tft.setTextSize(FP);
    tft.drawCentreString(text, tftWidth / 2, tftHeight - BORDER_PAD_X - FP * LH, SMOOTH_FONT);
}

void drawBatteryStatus(uint8_t bat) {
    if (bat == 0) return;

    bool charging = isCharging();

    uint16_t color = bruceConfig.priColor;
    uint16_t barcolor = bruceConfig.priColor;
    if (bat < 16) barcolor = color = TFT_RED;

    const int battH = STATUS_BAR_HEIGHT - (5 + BORDER_OFFSET_FROM_SCREEN_EDGE + FP * 2);
    const int battW = 2 * battH;
    const int battY = BORDER_OFFSET_FROM_SCREEN_EDGE + FP;
    const int battX = tftWidth - BORDER_OFFSET_FROM_SCREEN_EDGE - battW - FP;
    const int insetX = FP;
    const int insetY = FP;
    const int barW = battW - 2 * insetX;
    const int barH = battH - 2 * insetY;
    const int textGap = FP + 3;
    const int textClearW = 4 * LW * FP + 4; // fits "100%" / "CHG"

    tft.fillRect(battX - textGap - textClearW, battY, textClearW, battH + 1, bruceConfig.bgColor);
    int textY = BORDER_PAD_X; // top-align with the clock/version text drawn at BORDER_PAD_X

    tft.setTextSize(FP);
    if (charging) {
        tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
        tft.drawRightString("CHG", battX - textGap, textY, 1);
    } else {
        tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
        tft.drawRightString((bat == 100 ? "" : " ") + String(bat) + "%", battX - textGap, textY, 1);
    }

    tft.drawRoundRect(battX, battY, battW, battH, 2, color);
    tft.fillRoundRect(battX + insetX, battY + insetY, barW * bat / 100, barH, 1, barcolor);
    tft.drawLine(
        battX + insetX + barW / 3,
        battY + insetY,
        battX + insetX + barW / 3,
        battY + insetY + barH,
        bruceConfig.bgColor
    );
    tft.drawLine(
        battX + insetX + 2 * barW / 3,
        battY + insetY,
        battX + insetX + 2 * barW / 3,
        battY + insetY + barH,
        bruceConfig.bgColor
    );
}

void drawWireguardStatus(int x, int y) {
    tft.fillRect(x, y, 16, 16, bruceConfig.bgColor);
    if (isConnectedWireguard) {
        tft.drawRoundRect(x + 4, y + 2, 8, 8, 3, bruceConfig.priColor);
        tft.fillRoundRect(x + 3, y + 7, 10, 7, 1, bruceConfig.priColor);
    } else {
        tft.drawRoundRect(x + 4, y + 2, 8, 8, 3, bruceConfig.priColor);
        tft.drawRoundRect(x + 3, y + 7, 10, 7, 1, bruceConfig.priColor);
    }
}

// desenhos do menu principal, sprite "draw" com 80x80 pixels

void drawSdSmall(int x, int y) {
    tft.fillRect(x, y, 16, 16, bruceConfig.bgColor);
    tft.drawLine(x + 3, y + 2, x + 3, y + 14, bruceConfig.priColor);
    tft.drawLine(x + 3, y + 14, x + 13, y + 14, bruceConfig.priColor);
    tft.drawLine(x + 13, y + 14, x + 13, y + 5, bruceConfig.priColor);
    tft.drawLine(x + 13, y + 5, x + 10, y + 2, bruceConfig.priColor);
    tft.drawLine(x + 10, y + 2, x + 3, y + 2, bruceConfig.priColor);

    tft.drawLine(x + 5, y + 4, x + 5, y + 6, bruceConfig.priColor);
    tft.drawLine(x + 7, y + 4, x + 7, y + 6, bruceConfig.priColor);
    tft.drawLine(x + 9, y + 4, x + 9, y + 6, bruceConfig.priColor);
    tft.drawLine(x + 11, y + 5, x + 11, y + 6, bruceConfig.priColor);
}

void drawWifiSmall(int x, int y) {
    tft.fillRect(x, y, 16, 16, bruceConfig.bgColor);
    tft.fillCircle(x + 8, y + 13, 1, bruceConfig.priColor);
    tft.drawArc(x + 8, y + 13, 4, 6, 135, 225, bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawArc(x + 8, y + 13, 9, 11, 135, 225, bruceConfig.priColor, bruceConfig.bgColor);
}

void drawWebUISmall(int x, int y) {
    tft.fillRect(x, y, 16, 16, bruceConfig.bgColor);
    tft.drawCircle(x + 8, y + 8, 6, bruceConfig.priColor);
    tft.drawLine(x + 3, y + 4, x + 13, y + 4, bruceConfig.priColor);
    tft.drawLine(x + 2, y + 8, x + 14, y + 8, bruceConfig.priColor);
    tft.drawLine(x + 3, y + 12, x + 13, y + 12, bruceConfig.priColor);
}

void drawBLESmall(int x, int y) {
    tft.fillRect(x, y, 16, 16, bruceConfig.bgColor);
    tft.drawWideLine(x + 8, y + 8, x + 4, y + 4, 2, bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawWideLine(x + 8, y + 8, x + 4, y + 12, 2, bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawTriangle(x + 8, y + 8, x + 8, y + 2, x + 12, y + 5, bruceConfig.priColor);
    tft.drawTriangle(x + 8, y + 8, x + 8, y + 14, x + 12, y + 11, bruceConfig.priColor);
}

void drawBLE_beacon(int x, int y, uint16_t color) {
    tft.fillRect(x, y, 40, 80, bruceConfig.bgColor);
    tft.drawWideLine(40 + x, 53 + y, 2 + x, 26 + y, 5, color, bruceConfig.bgColor);
    tft.drawWideLine(40 + x, 26 + y, 2 + x, 53 + y, 5, color, bruceConfig.bgColor);
    tft.drawWideLine(40 + x, 53 + y, 20 + x, 68 + y, 5, color, bruceConfig.bgColor);
    tft.drawWideLine(40 + x, 26 + y, 20 + x, 12 + y, 5, color, bruceConfig.bgColor);
    tft.drawWideLine(20 + x, 12 + y, 20 + x, 68 + y, 5, color, bruceConfig.bgColor);
    tft.fillTriangle(40 + x, 26 + y, 20 + x, 40 + y, 20 + x, 12 + y, color);
    tft.fillTriangle(40 + x, 53 + y, 20 + x, 40 + y, 20 + x, 68 + y, color);
}

void drawGPS(int x, int y) {
    tft.fillRect(x, y, 80, 80, bruceConfig.bgColor);
    tft.drawEllipse(40 + x, 70 + y, 15, 8, bruceConfig.priColor);
    tft.drawArc(40 + x, 25 + y, 23, 7, 0, 340, bruceConfig.priColor, bruceConfig.bgColor);
    tft.fillTriangle(40 + x, 70 + y, 20 + x, 64 + y, 60 + x, 64 + y, bruceConfig.priColor);
}

void drawGpsSmall(int x, int y) {
    tft.fillRect(x, y, 16, 16, bruceConfig.bgColor);
    tft.drawEllipse(x + 8, y + 13, 4, 3, bruceConfig.priColor);
    tft.drawArc(x + 8, y + 5, 5, 2, 0, 360, bruceConfig.priColor, bruceConfig.bgColor);
    tft.fillTriangle(x + 8, y + 14, x + 4, y + 8, x + 12, y + 8, bruceConfig.priColor);
}

void drawCreditCard(int x, int y) {
    tft.fillRect(x, y, 70, 50, bruceConfig.bgColor);
    tft.fillRoundRect(x + 5, y + 5, 60, 40, 5, bruceConfig.priColor);
    tft.fillRect(x + 5, y + 15, 60, 10, getColorVariation(bruceConfig.priColor, 3, -1));
    tft.fillRect(x + 10, y + 30, 12, 10, getColorVariation(bruceConfig.priColor, 3, 1));
    tft.drawRect(x + 10, y + 30, 12, 10, getColorVariation(bruceConfig.priColor, 5, -1));
    tft.drawRect(x + 10 + 4, y + 30, 4, 10, getColorVariation(bruceConfig.priColor, 5, -1));
    tft.drawRect(x + 10, y + 33, 5, 4, getColorVariation(bruceConfig.priColor, 5, -1));
    tft.drawRect(x + 17, y + 33, 5, 4, getColorVariation(bruceConfig.priColor, 5, -1));
    tft.fillRect(x + 30, y + 35, 30, 5, getColorVariation(bruceConfig.priColor, 5, 1));
}

void drawMfkey32Icon(int x, int y) {
    tft.drawRect(x + 2, y + 15, 24, 40, bruceConfig.priColor);
    tft.drawRect(x + 5, y + 18, 18, 12, bruceConfig.priColor);
    tft.drawRect(x + 5, y + 34, 18, 18, bruceConfig.priColor);
    tft.drawLine(x + 5, y + 40, x + 22, y + 40, bruceConfig.priColor);
    tft.drawLine(x + 5, y + 46, x + 22, y + 46, bruceConfig.priColor);
    tft.drawLine(x + 11, y + 34, x + 11, y + 51, bruceConfig.priColor);
    tft.drawLine(x + 17, y + 34, x + 17, y + 51, bruceConfig.priColor);
    tft.drawRect(x + 30, y + 10, 25, 35, bruceConfig.priColor);
    int startX = x + 32;
    int startY = y + 12;
    int endX = x + 52;
    int endY = y + 32;
    int step = 2;
    int turns = 0;

    while (startX <= endX && startY <= endY && turns < 3) {
        for (int i = startX; i <= endX; i++) { tft.drawPixel(i, startY, bruceConfig.priColor); }
        startY += step;
        for (int i = startY; i <= endY; i++) { tft.drawPixel(endX, i, bruceConfig.priColor); }
        endX -= step;
        for (int i = endX; i >= startX; i--) { tft.drawPixel(i, endY, bruceConfig.priColor); }
        endY -= step;
        for (int i = endY; i >= startY; i--) { tft.drawPixel(startX, i, bruceConfig.priColor); }
        startX += step;
        turns++;
    }
    tft.fillRect(x + 40, y + 36, 6, 6, getColorVariation(bruceConfig.priColor, 3, 1));
}

void drawMfkey64Icon(int x, int y) {
    drawMfkey32Icon(x, y);
    tft.fillRoundRect(x + 40, y + 6, 24, 14, 4, bruceConfig.bgColor);
    tft.drawRoundRect(x + 40, y + 6, 24, 14, 4, getColorVariation(bruceConfig.priColor, 3, -1));
    tft.drawCircle(x + 48, y + 12, 4, getColorVariation(bruceConfig.priColor, 3, -1));
}

// ####################################################################################################
//  Draw a JPEG on the TFT, images will be cropped on the right/bottom sides if they do not fit
// ####################################################################################################
//  from:
//  https://github.com/Bodmer/TFT_eSPI/blob/master/examples/Generic/ESP32_SDcard_jpeg/ESP32_SDcard_jpeg.ino
//  This function assumes xpos,ypos is a valid screen coordinate. For convenience images that do not
//  fit totally on the screen are cropped to the nearest MCU size and may leave right/bottom borders.
void jpegRender(int xpos, int ypos) {

    // jpegInfo(); // Print information from the JPEG file (could comment this line out)

    uint16_t *pImg;
    uint16_t mcu_w = JpegDec.MCUWidth;
    uint16_t mcu_h = JpegDec.MCUHeight;
    uint32_t max_x = JpegDec.width;
    uint32_t max_y = JpegDec.height;

    bool swapBytes = tft.getSwapBytes();
    tft.setSwapBytes(true);

    // Jpeg images are draw as a set of image block (tiles) called Minimum Coding Units (MCUs)
    // Typically these MCUs are 16x16 pixel blocks
    // Determine the width and height of the right and bottom edge image blocks
    uint32_t min_w = jpg_min(mcu_w, max_x % mcu_w);
    uint32_t min_h = jpg_min(mcu_h, max_y % mcu_h);

    // save the current image block size
    uint32_t win_w = mcu_w;
    uint32_t win_h = mcu_h;

    // save the coordinate of the right and bottom edges to assist image cropping
    // to the screen size
    max_x += xpos;
    max_y += ypos;

    // Fetch data from the file, decode and display
    tft.fillRect(xpos, ypos, JpegDec.width, JpegDec.height, TFT_BLACK);
    while (JpegDec.read()) {   // While there is more data in the file
        pImg = JpegDec.pImage; // Decode a MCU (Minimum Coding Unit, typically a 8x8 or 16x16 pixel block)

        // Calculate coordinates of top left corner of current MCU
        int mcu_x = JpegDec.MCUx * mcu_w + xpos;
        int mcu_y = JpegDec.MCUy * mcu_h + ypos;

        // check if the image block size needs to be changed for the right edge
        if (mcu_x + mcu_w <= max_x) win_w = mcu_w;
        else win_w = min_w;

        // check if the image block size needs to be changed for the bottom edge
        if (mcu_y + mcu_h <= max_y) win_h = mcu_h;
        else win_h = min_h;

        // copy pixels into a contiguous block
        if (win_w != mcu_w) {
            uint16_t *cImg;
            int p = 0;
            cImg = pImg + win_w;
            for (int h = 1; h < win_h; h++) {
                p += mcu_w;
                for (int w = 0; w < win_w; w++) {
                    *cImg = *(pImg + w + p);
                    cImg++;
                }
            }
        }

        // calculate how many pixels must be drawn
        uint32_t mcu_pixels = win_w * win_h;

        // draw image MCU block only if it will fit on the screen
        if ((mcu_x + win_w) <= tft.width() && (mcu_y + win_h) <= tft.height())
            tft.pushImage(mcu_x, mcu_y, win_w, win_h, pImg);
        else if ((mcu_y + win_h) > tft.height())
            JpegDec.abort(); // Image has run off bottom of screen so abort decoding
    }

    tft.setSwapBytes(swapBytes);
}

bool showJpeg(FS &fs, const String &filename, int x, int y, bool center) {
    // record the current time so we can measure how long it takes to draw an image
    uint32_t drawTime = millis();
    File picture;
    if (fs.exists(filename)) picture = fs.open(filename, FILE_READ);
    else return false;

    const size_t data_size = picture.size();

    // Alloc memory into heap
    uint8_t *data_array = new uint8_t[data_size];
    if (data_array == nullptr) {
        // Fail allocating memory
        picture.close();
        delete[] data_array;
        return false;
    }

    uint8_t data;
    int i = 0;
    byte line_len = 0;

    while (picture.available()) {
        data = picture.read();
        data_array[i] = data;
        i++;

        // print array on Serial
        /*
        Serial.print("0x");
        if (abs(data) < 16) {
          Serial.print("0");
        }

        Serial.print(data, HEX);
        Serial.print(","); // Add value and comma
        line_len++;
        if (line_len >= 32) {
          line_len = 0;
          Serial.println();
        }
        */
    }

    picture.close();

    bool decoded = false;
    if (data_array) {
        decoded = JpegDec.decodeArray(data_array, data_size);
    } else {
        displayError(filename + " Fail");
        delay(2500);
        delete[] data_array; // free heap before leaving
        return false;
    }

    if (decoded) {
        if (center) {
            x = x + (tftWidth - JpegDec.width) / 2;
            y = y + (tftHeight - JpegDec.height) / 2;
        }
        jpegRender(x, y);
    }
    // calculate how long it took to draw the image
    drawTime = millis() - drawTime; // Calculate the time it took

    // print the results to the serial port
    Serial.print("Total render time was    : ");
    Serial.print(drawTime);
    Serial.println(" ms");
    Serial.println("=====================================");

    delete[] data_array; // free heap before leaving
    return true;
}

bool showJpeg(const uint8_t *data_array, size_t data_size, int x, int y, bool center) {
    bool decoded = false;
    if (data_array) {
        decoded = JpegDec.decodeArray(data_array, data_size);
    } else {
        return false;
    }

    if (decoded) {
        if (center) {
            x = x + (tftWidth - JpegDec.width) / 2;
            y = y + (tftHeight - JpegDec.height) / 2;
        }
        jpegRender(x, y);
    }

    return true;
}

#if !defined(LITE_VERSION)
// ####################################################################################################
//  Draw a GIF on the TFT
//  derived from
//  https://github.com/bitbank2/AnimatedGIF/blob/master/examples/TFT_eSPI_memory/TFT_eSPI_memory.ino and
//  https://github.com/bitbank2/AnimatedGIF/blob/master/examples/best_practices_example/best_practices_example.ino
// ####################################################################################################

Gif::Gif() : gifPosition(0, 0) {}

Gif::~Gif() {
    if (gif != nullptr) {
        gif->close();
        delete gif;
        gif = nullptr;
    }
}

FS *Gif::GifFs = NULL;

void *Gif::openFile(const char *fname, int32_t *pSize) {
    File GifFile;

    if (GifFs != NULL) {
        GifFile = GifFs->open(fname);
    } else {
        if (SD.exists(fname)) GifFile = SD.open(fname);
        else if (LittleFS.exists(fname)) GifFile = LittleFS.open(fname);
    }

    File *FSGifFile = new File(GifFile);

    if (FSGifFile) {
        *pSize = FSGifFile->size();
        return (void *)FSGifFile;
    }
    return NULL;
}

void Gif::closeFile(void *pHandle) {
    File *f = static_cast<File *>(pHandle);
    if (f != NULL) { f->close(); }
    delete f;
}

int32_t Gif::readFile(GIFFILE *pFile, uint8_t *pBuf, int32_t iLen) {
    int32_t iBytesRead;
    iBytesRead = iLen;
    File *f = static_cast<File *>(pFile->fHandle);
    // Note: If you read a file all the way to the last byte, seek() stops working
    if ((pFile->iSize - pFile->iPos) < iLen)
        iBytesRead = pFile->iSize - pFile->iPos - 1; // <-- ugly work-around
    if (iBytesRead <= 0) return 0;
    iBytesRead = (int32_t)f->read(pBuf, iBytesRead);
    pFile->iPos = f->position();
    return iBytesRead;
}

int32_t Gif::seekFile(GIFFILE *pFile, int32_t iPosition) {
    int i = micros();
    File *f = static_cast<File *>(pFile->fHandle);
    f->seek(iPosition);
    pFile->iPos = (int32_t)f->position();
    i = micros() - i;
    return pFile->iPos;
}

void Gif::GIFDraw(GIFDRAW *pDraw) {
    uint8_t *s;
    uint16_t *d, *usPalette, usTemp[tftWidth];
    int x, y, iWidth;

    GifPosition *position = (GifPosition *)(pDraw->pUser);

    iWidth = pDraw->iWidth;
    if (iWidth > tftWidth) iWidth = tftWidth;
    usPalette = pDraw->pPalette;
    y = pDraw->iY + pDraw->y; // current line

    s = pDraw->pPixels;
    if (pDraw->ucDisposalMethod == 2) { // restore to background color
        for (x = 0; x < iWidth; x++) {
            if (s[x] == pDraw->ucTransparent) s[x] = pDraw->ucBackground;
        }
        pDraw->ucHasTransparency = 0;
    }
    // Apply the new pixels to the main image
    if (pDraw->ucHasTransparency) { // if transparency used
        uint8_t *pEnd, c, ucTransparent = pDraw->ucTransparent;
        int x, iCount;
        pEnd = s + iWidth;
        x = 0;
        iCount = 0; // count non-transparent pixels
        while (x < iWidth) {
            c = ucTransparent - 1;
            d = usTemp;
            while (c != ucTransparent && s < pEnd) {
                c = *s++;
                if (c == ucTransparent) { // done, stop
                    s--;                  // back up to treat it like transparent
                } else {                  // opaque
                    *d++ = usPalette[c];
                    iCount++;
                }
            } // while looking for opaque pixels
            if (iCount) { // any opaque pixels?
                tft.drawPixel(0, 0, 0);
                tft.pushImage(pDraw->iX + x + position->x, y + position->y, iCount, 1, (uint16_t *)usTemp);
                x += iCount;
                iCount = 0;
            }
            // no, look for a run of transparent pixels
            c = ucTransparent;
            while (c == ucTransparent && s < pEnd) {
                c = *s++;
                if (c == ucTransparent) iCount++;
                else s--;
            }
            if (iCount) {
                x += iCount; // skip these
                iCount = 0;
            }
        }
    } else {
        s = pDraw->pPixels;
        // Translate the 8-bit pixels through the RGB565 palette (already byte reversed)
        for (x = 0; x < iWidth; x++) usTemp[x] = usPalette[*s++];
        tft.drawPixel(0, 0, 0);
        tft.pushImage(pDraw->iX + position->x, y + position->y, iWidth, 1, (uint16_t *)usTemp);
    }
} /* GIFDraw() */

bool Gif::openGIF(FS *fs, const char *filename) {
    if (fs != NULL) {
        GifFs = fs;
        if (!fs->exists(filename)) return false;
    } else {
        GifFs = NULL;
    }

    gif = new AnimatedGIF();
    gif->begin(BIG_ENDIAN_PIXELS);
    if (gif->open(filename, openFile, closeFile, readFile, seekFile, GIFDraw)) { return true; }

    log_e("GIF opening error: %d\n", gif->getLastError());
    return false;
}

// Play a single frame
// returns:
// 2 = skipped waiting for another frame
// 1 = good result and more frames exist
// 0 = no more frames exist, a frame may or may not have been played: use getLastError() and look for
// GIF_SUCCESS to know if a frame was played -1 = error
int Gif::playFrame(int x, int y, bool bSync) {
    if (gif == nullptr) return -1;

    gifPosition.x = x;
    gifPosition.y = y;
    return gif->playFrame(bSync, nullptr, &gifPosition);
}

int Gif::getLastError() { return gif->getLastError(); }

/*
 * playDurationMs:
 *  -1 : Play the GIF in an infinite loop
 *  0  : Play the GIF once
 * >0  : Play the GIF for the specified duration in milliseconds
 *       (e.g., 1000 = play for 1 second)
 */
bool showGif(
    FS *fs, const char *filename, int x, int y, bool center, int playDurationMs, bool resetButtonStatus
) {
    if (!fs->exists(filename)) return false;

    Gif gif;
    bool success = gif.openGIF(fs, filename);
    if (!success) { return false; }

    if (center) {
        x = x + (tftWidth - gif.getCanvasWidth()) / 2;
        y = y + (tftHeight - gif.getCanvasHeight()) / 2;
    }

    int result = 0;
    long timeStart = millis();
    do {
        result = gif.playFrame(x, y);
        if (result == -1) log_e("GIF playFrame error: %d\n", gif.getLastError());

        if (check(AnyKeyPress, resetButtonStatus)) break;

        if (playDurationMs > 0 && (millis() - timeStart) > playDurationMs) break;
        if (playDurationMs == 0 && result == 0) break;
    } while (result >= 0);

    return true;
}
#endif
/***************************************************************************************
** Function name: getComplementaryColor2
** Description:   Get simple complementary color in RGB565 format
***************************************************************************************/
uint16_t getComplementaryColor2(uint16_t color) {
    int r = 31 - ((color >> 11) & 0x1F);
    int g = 63 - ((color >> 5) & 0x3F);
    int b = 31 - (color & 0x1F);
    return (r << 11) | (g << 5) | b;
}
/***************************************************************************************
** Function name: getComplementaryColor
** Description:   Get complementary color in RGB565 format
***************************************************************************************/
uint16_t getComplementaryColor(uint16_t color) {
    double r = ((color >> 11) & 0x1F) / 31.0;
    double g = ((color >> 5) & 0x3F) / 63.0;
    double b = (color & 0x1F) / 31.0;

    double cmax = fmax(r, fmax(g, b));
    double cmin = fmin(r, fmin(g, b));
    double delta = cmax - cmin;

    double hue = 0.0;
    if (delta == 0) hue = 0.0;
    else if (cmax == r) hue = 60 * fmod((g - b) / delta, 6);
    else if (cmax == g) hue = 60 * ((b - r) / delta + 2);
    else hue = 60 * ((r - g) / delta + 4);

    if (hue < 0) hue += 360;

    double lightness = (cmax + cmin) / 2;
    double saturation = (delta == 0) ? 0 : delta / (1 - std::abs(2 * lightness - 1));

    double compHue = fmod(hue + 180, 360);

    double c = (1 - std::abs(2 * lightness - 1)) * saturation;
    double x = c * (1 - std::abs(fmod(compHue / 60, 2) - 1));
    double m = lightness - c / 2;

    double compR = 0, compG = 0, compB = 0;
    if (compHue >= 0 && compHue < 60) {
        compR = c;
        compG = x;
    } else if (compHue >= 60 && compHue < 120) {
        compR = x;
        compG = c;
    } else if (compHue >= 120 && compHue < 180) {
        compG = c;
        compB = x;
    } else if (compHue >= 180 && compHue < 240) {
        compG = x;
        compB = c;
    } else if (compHue >= 240 && compHue < 300) {
        compB = c;
        compR = x;
    } else {
        compB = x;
        compR = c;
    }

    uint16_t compl_color = uint8_t(compR * 31) << 11 | uint8_t(compG * 63) << 5 | uint8_t(compB * 31);

    // change black color
    if (compl_color == 0) compl_color = color - 0x1111;

    return compl_color;
}

/***************************************************************************************
** Function name: getColorVariation
** Description:   Get a variation of color in RGB565 format
***************************************************************************************/
uint16_t getColorVariation(uint16_t color, int delta, int direction) {
    uint8_t r = ((color >> 11) & 0x1F);
    uint8_t g = ((color >> 5) & 0x3F);
    uint8_t b = (color & 0x1F);

    float brightness = 0.299 * r / 31 + 0.587 * g / 63 + 0.114 * b / 31;

    if (direction < 0 || (direction == 0 && brightness >= 0.5)) {
        r = max(0, r - delta);
        g = max(0, g - 2 * delta);
        b = max(0, b - delta);
    } else {
        r = min(31, r + delta);
        g = min(63, g + 2 * delta);
        b = min(31, b + delta);
    }

    uint16_t compl_color = r << 11 | g << 5 | b;

    return compl_color;
}

uint16_t blendColors(uint16_t a, uint16_t b, uint8_t t) {
    int ar = (a >> 11) & 0x1f, ag = (a >> 5) & 0x3f, ab = a & 0x1f;
    int br = (b >> 11) & 0x1f, bg = (b >> 5) & 0x3f, bb = b & 0x1f;
    int r = ar + (br - ar) * t / 255;
    int g = ag + (bg - ag) * t / 255;
    int bl = ab + (bb - ab) * t / 255;
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

void buildHeatPalette(uint16_t *lut, uint8_t n) {
    if (!lut || n < 2) return;
    uint16_t bg = bruceConfig.bgColor;
    uint16_t pri = bruceConfig.priColor;
    uint16_t hot = blendColors(pri, TFT_WHITE, 150);

    lut[0] = bg;
    for (uint8_t i = 1; i < n; i++) {
        int t = i * 255 / (n - 1);
        // ramp to the primary for the lower two thirds, then burn toward the
        // highlight so strong signals stay readable against a busy plot
        lut[i] = (t < 170) ? blendColors(bg, pri, 55 + t * 200 / 255)
                           : blendColors(pri, hot, (t - 170) * 255 / 85);
    }
}

// Draw BITMAP files
// These read 16- and 32-bit types from the SD card file.
// BMP data is stored little-endian, Arduino is little-endian too.
// May need to reverse subscript order if porting elsewhere.

uint16_t read16(fs::File &f) {
    uint16_t result = 0;                // Initialize to prevent undefined behavior
    ((uint8_t *)&result)[0] = f.read(); // LSB
    ((uint8_t *)&result)[1] = f.read(); // MSB
    return result;
}

uint32_t read32(fs::File &f) {
    uint32_t result = 0;                // Initialize to prevent undefined behavior
    ((uint8_t *)&result)[0] = f.read(); // LSB
    ((uint8_t *)&result)[1] = f.read();
    ((uint8_t *)&result)[2] = f.read();
    ((uint8_t *)&result)[3] = f.read(); // MSB
    return result;
}
bool drawBmp(FS &fs, const String &filename, int x, int y, bool center) {
    if ((x >= tft.width()) || (y >= tft.height())) return false;
    uint32_t startTime = millis();

    File bmpFS;

    // Open requested file on SD card
    bmpFS = fs.open(filename, "r");

    if (!bmpFS) {
        Serial.print("File not found");
        goto ERROR;
    }

    uint32_t seekOffset;
    uint16_t w, h, row, col;
    uint8_t r, g, b;

    if (read16(bmpFS) == 0x4D42) {
        read32(bmpFS);
        read32(bmpFS);
        seekOffset = read32(bmpFS);
        read32(bmpFS);
        w = read32(bmpFS);
        h = read32(bmpFS);
        if (center) {
            x = x + (tftWidth - w) / 2;
            y = y + (tftHeight - h) / 2;
        }

        if ((read16(bmpFS) == 1) && (read16(bmpFS) == 24) && (read32(bmpFS) == 0)) {
            y += h - 1;

            bool oldSwapBytes = tft.getSwapBytes();
            tft.setSwapBytes(true);
            bmpFS.seek(seekOffset);

            uint16_t padding = (4 - ((w * 3) & 3)) & 3;
            uint8_t lineBuffer[w * 3 + padding];

            for (row = 0; row < h; row++) {

                bmpFS.read(lineBuffer, sizeof(lineBuffer));
                uint8_t *bptr = lineBuffer;
                uint16_t *tptr = (uint16_t *)lineBuffer;
                // Convert 24 to 16-bit colours
                for (uint16_t col = 0; col < w; col++) {
                    b = *bptr++;
                    g = *bptr++;
                    r = *bptr++;
                    *tptr++ = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
                }

                // Push the pixel row to screen, pushImage will crop the line if needed
                // y is decremented as the BMP image is drawn bottom up
                tft.drawPixel(
                    0, 0, 0
                ); // shared TFT_Spi devices struggle to work, need call a line first sometimes
                tft.pushImage(x, y--, w, 1, (uint16_t *)lineBuffer);
            }
            tft.setSwapBytes(oldSwapBytes);
            Serial.print("BMP Loaded in ");
            Serial.print(millis() - startTime);
            Serial.println(" ms");
        } else {
            goto ERROR;
        }
    } else {
    ERROR:
        Serial.println("BMP format not recognized.");
        bmpFS.close();
        return false;
    }
    bmpFS.close();
    return true;
}

bool drawImg(
    FS &fs, const String &filename, int x, int y, bool center, int playDurationMs, bool resetButtonStatus
) {
    String ext = filename.substring(filename.lastIndexOf('.'));
    ext.toLowerCase();
    uint8_t fls = 2;         // 2 for Little FS
    if (&fs == &SD) fls = 0; // 0 for SD
    tft.imageToBin(fls, filename, x, y, center, playDurationMs);
    if (ext.endsWith("jpg")) return showJpeg(fs, filename, x, y, center);
    else if (ext.endsWith("bmp")) return drawBmp(fs, filename, x, y, center);
    else if (ext.endsWith("png")) return drawPNG(fs, filename, x, y, center);

#if !defined(LITE_VERSION)

    else if (ext.endsWith("gif"))
        return showGif(&fs, filename.c_str(), x, y, center, playDurationMs, resetButtonStatus);
#endif
    else log_e("Image not supported");

    return false;
}

#if !defined(LITE_VERSION)
/// Draw PNG files

#include <PNGdec.h>
#if TFT_WIDTH > TFT_HEIGHT
#define MAX_IMAGE_WIDTH TFT_WIDTH
#else
#define MAX_IMAGE_WIDTH TFT_HEIGHT
#endif
PNG *png = nullptr;
// Optional pointer to write decoded lines into a cached BIN file
static File *pngBinOut = nullptr;
static bool pngCacheWriteOk = true;
static bool pngCacheOnly = false;
// Versioned cache: both the PNG bytes and the alpha-compositing background must still match.
struct PngCacheHeader {
    uint32_t magic = 0x324B4D4E; // "NMK2", invalidates the old four-byte unversioned cache
    uint32_t sourceSize = 0;
    uint32_t sourceCrc = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    uint16_t background = 0;
    uint16_t reserved = 0;
};
static_assert(sizeof(PngCacheHeader) == 20, "Stable PNG cache header");

static bool pngSourceIdentity(FS &fs, const String &filename, PngCacheHeader &header) {
    File source = fs.open(filename, FILE_READ);
    if (!source || source.isDirectory()) return false;
    header.sourceSize = source.size();
    header.background = bruceConfig.bgColor;
    uint32_t crc = 0xFFFFFFFFu;
    uint8_t buffer[256];
    size_t total = 0;
    while (source.available()) {
        size_t n = source.read(buffer, sizeof(buffer));
        if (!n) break;
        total += n;
        for (size_t i = 0; i < n; ++i) {
            crc ^= buffer[i];
            for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    source.close();
    header.sourceCrc = ~crc;
    return header.sourceSize > 0 && total == header.sourceSize;
}

static bool validPngCache(const PngCacheHeader &saved, const PngCacheHeader &source, size_t fileSize) {
    return saved.magic == source.magic && saved.reserved == 0 &&
           saved.sourceSize == source.sourceSize && saved.sourceCrc == source.sourceCrc &&
           saved.background == source.background && saved.width > 0 && saved.width <= MAX_IMAGE_WIDTH &&
           saved.height > 0 && saved.height <= 4096 &&
           fileSize == sizeof(PngCacheHeader) + (size_t)saved.width * saved.height * sizeof(uint16_t);
}
// Optionally use heap capabilities on ESP32 to pick the best memory region for the decoder
#if defined(ESP32)
#include <esp_heap_caps.h>
#endif
// Functions to access a file on the SD card
File myfile;
FS *_fs;

void *myOpen(const char *filename, int32_t *size) {
    // Serial.printf("Attempting to open %s\n", filename);
    myfile = _fs->open(filename);
    *size = myfile.size();
    return &myfile;
}
void myClose(void *handle) {
    if (myfile) myfile.close();
}
int32_t myRead(PNGFILE *handle, uint8_t *buffer, int32_t length) {
    if (!myfile) return 0;
    return myfile.read(buffer, length);
}
int32_t mySeek(PNGFILE *handle, int32_t position) {
    if (!myfile) return 0;
    return myfile.seek(position);
}
// Function to draw pixels to the display
int16_t xpos = 0;
int16_t ypos = 0;
int PNGDraw(PNGDRAW *pDraw) {
    uint16_t usPixels[MAX_IMAGE_WIDTH];
    // static uint16_t dmaBuffer[MAX_IMAGE_WIDTH]; // static so buffer persists after fn exit
    uint8_t r = ((uint16_t)bruceConfig.bgColor & 0xF800) >> 8;
    uint8_t g = ((uint16_t)bruceConfig.bgColor & 0x07E0) >> 3;
    uint8_t b = ((uint16_t)bruceConfig.bgColor & 0x001F) << 3;
    png->getLineAsRGB565(pDraw, usPixels, PNG_RGB565_BIG_ENDIAN, b << 16 | g << 8 | r);
    if (!pngCacheOnly) {
        tft.drawPixel(0, 0, 0);
        tft.drawPixel(0, 0, 0);
        tft.pushImage(xpos, ypos + pDraw->y, pDraw->iWidth, 1, usPixels);
    }
    if (pngBinOut) {
        size_t bytes = pDraw->iWidth * sizeof(uint16_t);
        if (pngBinOut->write((uint8_t *)usPixels, bytes) != bytes) pngCacheWriteOk = false;
    }
    return 1;
}

// Build a cache path alongside the PNG: <dir>/tmp/<basename>.bin
static String buildPngBinPath(const String &pngPath) {
    int slash = pngPath.lastIndexOf('/');
    String dir = (slash >= 0) ? pngPath.substring(0, slash) : "";
    String name = pngPath.substring(slash + 1);
    int dot = name.lastIndexOf('.');
    if (dot > 0) name = name.substring(0, dot);

    String tmpDir = dir.length() ? dir + "/tmp" : "/tmp";
    if (!tmpDir.startsWith("/")) tmpDir = "/" + tmpDir;

    return tmpDir + "/" + name + ".bin";
}

static bool ensureTmpDir(FS &fs, const String &binPath) {
    int slash = binPath.lastIndexOf('/');
    if (slash < 0) return false;
    String dir = binPath.substring(0, slash);
    if (fs.exists(dir)) return true;
    return fs.mkdir(dir);
}

// The payload is RGB565 in PNG_RGB565_BIG_ENDIAN order; the native little-endian header is versioned.
static bool drawPngBin(FS &fs, const String &binPath, const PngCacheHeader &source, int x, int y, bool center) {
    File f = fs.open(binPath, FILE_READ);
    if (!f) return false;

    PngCacheHeader header;
    if (f.read((uint8_t *)&header, sizeof(header)) != sizeof(header) || !validPngCache(header, source, f.size())) {
        f.close();
        return false;
    }
    if (pngCacheOnly) { f.close(); return true; }
    const uint16_t w = header.width, h = header.height;

    if (center) {
        x = x + (tftWidth - w) / 2;
        y = y + (tftHeight - h) / 2;
    }

    if (x >= tft.width() || y >= tft.height()) {
        f.close();
        return false;
    }

    std::unique_ptr<uint16_t[]> line(new (std::nothrow) uint16_t[w]);
    if (!line) {
        f.close();
        return false;
    }

    size_t rowBytes = w * sizeof(uint16_t);
    for (uint16_t row = 0; row < h; ++row) {
        if (f.read((uint8_t *)line.get(), rowBytes) != rowBytes) {
            f.close();
            return false;
        }
        tft.pushImage(x, y + row, w, 1, line.get());
    }

    f.close();
    return true;
}

bool drawPNG(FS &fs, const String &filename, int x, int y, bool center) {
    if ((x >= tft.width()) || (y >= tft.height())) return false;
    _fs = &fs;
    uint32_t dt = millis();

    String binPath = buildPngBinPath(filename);
    PngCacheHeader source;
    if (!pngSourceIdentity(fs, filename, source)) return false;
    if (fs.exists(binPath)) {
        if (drawPngBin(fs, binPath, source, x, y, center)) return true;
        fs.remove(binPath); // stale cache, fall back to decode
    }

    // Allocate decoder only while drawing, then release to keep RAM available for Wi-Fi/AP usage
#if defined(ESP32)
    bool usedHeapCaps = true;
    void *mem = psramFound() ? heap_caps_malloc(sizeof(PNG), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
                             : heap_caps_malloc(sizeof(PNG), MALLOC_CAP_8BIT);
    if (!mem) {
        mem = malloc(sizeof(PNG));
        usedHeapCaps = false;
    }
#else
    void *mem = malloc(sizeof(PNG));
#endif
#if !defined(ESP32)
    bool usedHeapCaps = false;
#endif

    if (!mem) {
        Serial.println("Fail alloc PNG!");
        bruceConfig.theme.label = true;
        return false;
    }

    png = new (mem) PNG();
    int16_t rc = png->open(filename.c_str(), myOpen, myClose, myRead, mySeek, PNGDraw);
    if (rc == PNG_SUCCESS) {
        // Serial.printf("image specs: (%d x %d), %d bpp, pixel type: %d\n", png->getWidth(),
        // png->getHeight(), png->getBpp(), png->getPixelType());

        File binFile;
        const String pendingPath = binPath + ".new";
        source.width = png->getWidth();
        source.height = png->getHeight();
        const bool dimensionsOk = source.width > 0 && source.width <= MAX_IMAGE_WIDTH &&
                                  source.height > 0 && source.height <= 4096;
        pngCacheWriteOk = true;
        if (dimensionsOk && ensureTmpDir(fs, binPath)) {
            binFile = fs.open(pendingPath, FILE_WRITE);
            if (binFile) {
                pngCacheWriteOk = binFile.write((uint8_t *)&source, sizeof(source)) == sizeof(source);
                pngBinOut = &binFile;
            }
        }

        xpos = x;
        ypos = y;
        if (center) {
            xpos = x + (tftWidth - png->getWidth()) / 2;
            ypos = y + (tftHeight - png->getHeight()) / 2;
        }

        if (!dimensionsOk) {
            Serial.println("Invalid PNG dimensions!");
            rc = -1;
        } else {
            rc = png->decode(NULL, 0);
        }
        png->close();

        if (pngBinOut) {
            pngBinOut->close();
            pngBinOut = nullptr;
        }
        if (rc == PNG_SUCCESS && pngCacheWriteOk && fs.exists(pendingPath)) {
            File verify = fs.open(pendingPath, FILE_READ);
            bool complete = verify && validPngCache(source, source, verify.size());
            verify.close();
            if (!complete || !fs.rename(pendingPath, binPath)) fs.remove(pendingPath);
        } else if (fs.exists(pendingPath)) fs.remove(pendingPath);
        if (rc != PNG_SUCCESS && fs.exists(binPath)) { fs.remove(binPath); }

        // How long did rendering take...
        Serial.print("PNG Loaded in ");
        Serial.print(millis() - dt);
        Serial.println("ms");
    } else {
        // Decode/open failed, ensure no stale cache
        if (fs.exists(binPath)) fs.remove(binPath);
    }

    // Destroy placement-new object and free memory so RAM is available after rendering
    png->~PNG();
#if defined(ESP32)
    if (usedHeapCaps) heap_caps_free(mem);
    else free(mem);
#else
    free(mem);
#endif
    png = nullptr;

    return rc == PNG_SUCCESS;
}

// Prepare (or verify) the cached BIN for a PNG without rendering it on screen
bool preparePngBin(FS &fs, const String &filename) {
    bool previous = pngCacheOnly;
    pngCacheOnly = true;
    bool ok = drawPNG(fs, filename, 0, 0, false);
    pngCacheOnly = previous;
    return ok;
}
#else
bool preparePngBin(FS &fs, const String &filename) {
    log_w("PNG: Not supported in this version");
    return true;
}
bool drawPNG(FS &fs, const String &filename, int x, int y, bool center) {
    log_w("PNG: Not supported in this version");
    return false;
}
#endif
