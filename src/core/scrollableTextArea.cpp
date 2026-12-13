#include "scrollableTextArea.h"
#define _scrollBuffer tft
ScrollableTextArea::ScrollableTextArea(const String &title)
    : firstVisibleLine{0}, _redraw{true}, _title(title), _fontSize(FP), _startX(BORDER_PAD_X),
      _startY(BORDER_PAD_Y), _width(tftWidth - 2 * BORDER_PAD_X),
      _height(tftHeight - BORDER_OFFSET_FROM_SCREEN_EDGE - BORDER_PAD_X - BORDER_PAD_Y) {
    drawMainBorder();

    if (!_title.isEmpty()) {
        printTitle(_title);
        _startY = tft.getCursorY();
        _height -= (_startY - BORDER_PAD_Y);
    }

    setup();
}

ScrollableTextArea::ScrollableTextArea(
    uint8_t fontSize, int16_t startX, int16_t startY, int32_t width, int32_t height, bool drawBorders,
    bool indentWrappedLines
)
    : firstVisibleLine{0}, _redraw{true}, _title(""), _fontSize(fontSize), _startX(startX), _startY(startY),
      _width(width), _height(height), _indentWrappedLines(indentWrappedLines) {
    if (drawBorders) { drawMainBorder(); }
    setup();
}

ScrollableTextArea::~ScrollableTextArea() {
    // We don't use Sprites for big things, unfortunetly theres no much RAM in all devices
}

void ScrollableTextArea::setup() {
    _scrollBuffer.setTextColor(bruceConfig.priColor);
    _scrollBuffer.setTextSize(_fontSize);
    _scrollBuffer.fillRect(_startX, _startY, _width, _height, bruceConfig.bgColor);

    _maxCharactersPerLine = max(1, (int)(_width / max(1, (int)_scrollBuffer.textWidth("w", _fontSize))));
    _pixelsPerLine = max(AR_LINE_H, (int)_scrollBuffer.fontHeight()) + 2;
    _maxVisibleLines = max(1, (int)(_height / _pixelsPerLine));
}

void ScrollableTextArea::scrollUp() {
    if (firstVisibleLine) {
        firstVisibleLine--;
        _redraw = true;
    }
}

void ScrollableTextArea::scrollDown() {
    if (firstVisibleLine + 1 < linesBuffer.size()) {
        firstVisibleLine++;
        _redraw = true;
    }
}

void ScrollableTextArea::scrollToLine(size_t lineNumber) {
    if (linesBuffer.empty()) return; // Ensure there's content to scroll

    if (linesBuffer.size() <= _maxVisibleLines || lineNumber > linesBuffer.size() - _maxVisibleLines) {
        firstVisibleLine =
            (linesBuffer.size() > _maxVisibleLines) ? linesBuffer.size() - _maxVisibleLines : 0;
    } else {
        firstVisibleLine = lineNumber;
    }
    _redraw = true;
}

String ScrollableTextArea::getLine(size_t lineNumber) {
    return lineNumber < linesBuffer.size() ? linesBuffer[lineNumber] : String();
}

size_t ScrollableTextArea::getMaxLines() { return linesBuffer.size(); }

void ScrollableTextArea::show(bool force) {
    draw(force);

    while (check(SelPress)) {
        if (check(EscPress)) return;
        update();
        yield();
    }
    while (!check(SelPress)) {
        if (check(EscPress)) return;
        update();
        yield();
    }
}

uint32_t ScrollableTextArea::getMaxVisibleTextLength() { return _maxVisibleLines * _maxCharactersPerLine; }

void ScrollableTextArea::update(bool force) {
#ifdef HAS_ENCODER
    int32_t rotarySteps = drainRotarySteps();
    if (rotarySteps != 0) {
        check(PrevPress);
        check(NextPress);
        check(UpPress);
        check(DownPress);
        while (rotarySteps > 0) {
            scrollUp();
            rotarySteps--;
        }
        while (rotarySteps < 0) {
            scrollDown();
            rotarySteps++;
        }
        vTaskDelay(4 / portTICK_PERIOD_MS);
        PrevPress = false;
        NextPress = false;
        UpPress = false;
        DownPress = false;
    }
#endif

    if (check(PrevPress) || check(UpPress)) scrollUp();
    else if (check(NextPress) || check(DownPress)) scrollDown();

    draw(force);
}

void ScrollableTextArea::fromFile(File file) {
    clear();
    while (file.available()) addLine(file.readStringUntil('\n'));

    draw(true);
    delay(100);
    draw(true);
}

void ScrollableTextArea::clear() {
    firstVisibleLine = 0;
    linesBuffer.clear();
    _redraw = true;
}

void ScrollableTextArea::fromUiString(const String &text) {
    clear();
    size_t start = 0;
    while (start < text.length()) {
        int end = text.indexOf('\n', start);
        if (end < 0) end = text.length();
        addUiLine(text.substring(start, end));
        start = end + 1;
    }
}

void ScrollableTextArea::fromString(const String &text) {
    clear();
    int startIdx = 0;
    int endIdx = 0;

    while (endIdx < text.length()) {
        if (text[endIdx] == '\n') {
            addLine(text.substring(startIdx, endIdx));
            startIdx = endIdx + 1;
        }

        endIdx++;
    }

    // Add the last line if there's remaining text (text does not ends with \n)
    if (startIdx < text.length()) { addLine(text.substring(startIdx, endIdx)); }
}

// for devices it will act as a scrollable text area
void ScrollableTextArea::addLine(const String &text) {
    if (text.isEmpty()) {
        linesBuffer.emplace_back("");
        _redraw = true;
        return;
    }

    String buff;
    size_t start = 0;
    bool firstLine = true;

    // Automatically split into multiple lines
    while (start < text.length()) {
        buff = (!firstLine && _indentWrappedLines) ? " " : "";
        size_t end = start, count = 0;
        const bool arabic = arIsArabic(text);
        while (end < text.length()) {
            // Arduino String can contain NUL bytes when viewing a binary file.
            const size_t next = max(end + 1, arUtf8Next(text.c_str(), end));
            String candidate = buff + text.substring(start, next);
            const int pixels = arabic ? arTextWidth(candidate) : _scrollBuffer.textWidth(candidate);
            if (end > start && (pixels > _width || count >= AR_MAX_CP - 1)) break;
            end = next;
            ++count;
        }
        buff += text.substring(start, end);
        start = end;
        if (buff.endsWith("\r")) buff.remove(buff.length() - 1);

        linesBuffer.emplace_back(buff);
        firstLine = false;
    }

    _redraw = true;
}

void ScrollableTextArea::draw(bool force) {
    if (!_redraw && !force) return;

    // Paint opaque rows instead of blanking the whole view before
    // every scroll. Idle views are drawn once, including show(true) callers.
    _scrollBuffer.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    uint8_t _fSize = tft.getTextSize();
    uint8_t oldDatum = tft.getTextDatum();
    tft.setTextSize(_fontSize);
    tft.setTextDatum(TL_DATUM);
    auto drawRow = [&](const String &text, int32_t y) {
        if (arIsArabic(text)) {
            _scrollBuffer.fillRect(_startX, y, _width, _pixelsPerLine, bruceConfig.bgColor);
            arDrawLine(text, _startX, y, _width, 0, bruceConfig.priColor, bruceConfig.bgColor);
            return;
        }
        int32_t width = _scrollBuffer.drawString(text, _startX, y);
        if (width < _width)
            _scrollBuffer.fillRect(_startX + width, y, _width - width, _pixelsPerLine, bruceConfig.bgColor);
    };

    uint16_t yOffset = 0;
    size_t lines = 0;

    // if there is text above
    if (firstVisibleLine) {
        drawRow("...", _startY + yOffset);
        yOffset += _pixelsPerLine;
        lines++;
    }

    int32_t tmpHeight = _height;
    // if there is text below
    if (linesBuffer.size() - firstVisibleLine >= _maxVisibleLines) {
        drawRow("...", _startY + _height - _pixelsPerLine);
        tmpHeight -= _pixelsPerLine;
        lines++;
    }

    size_t idx{firstVisibleLine};
    while (yOffset < tmpHeight && lines < _maxVisibleLines && idx < linesBuffer.size()) {
        drawRow(linesBuffer[idx], _startY + yOffset);
        yOffset += _pixelsPerLine;
        lines++;
        idx++;
    }

    if (yOffset < tmpHeight)
        _scrollBuffer.fillRect(_startX, _startY + yOffset, _width, tmpHeight - yOffset, bruceConfig.bgColor);
    lastVisibleLine = firstVisibleLine + lines;
    tft.setTextSize(_fSize);
    tft.setTextDatum(oldDatum);

    _redraw = false;
}
