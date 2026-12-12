#pragma once
// Text formats used by Bruce are ASCII, independent of the C++ global locale.
// Keep their integer/token formatting without pulling locale facets into firmware.
#include <charconv>
#include <limits>
#include <string>
#include <type_traits>

namespace bruce_ascii {
inline bool space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

class Reader {
    std::string text_;
    size_t pos_ = 0;
    bool failed_ = false;
    bool eof_ = false;
    bool sentry() {
        if (failed_ || eof_) { failed_ = true; return false; }
        while (pos_ < text_.size() && space(static_cast<unsigned char>(text_[pos_]))) ++pos_;
        if (pos_ == text_.size()) { failed_ = true; eof_ = true; }
        return !failed_;
    }
public:
    explicit Reader(const std::string &text) : text_(text) {}
    explicit Reader(const char *text) : text_(text ? text : "") {}
    explicit operator bool() const { return !failed_; }
    bool eof() const { return eof_; }
    bool line(std::string &out, char delimiter = '\n') {
        if (failed_ || eof_) { failed_ = true; return false; }
        out.clear();
        if (pos_ == text_.size()) { failed_ = true; eof_ = true; return false; }
        size_t end = text_.find(delimiter, pos_);
        if (end == std::string::npos) { end = text_.size(); eof_ = true; }
        out.assign(text_, pos_, end - pos_);
        pos_ = end < text_.size() ? end + 1 : end;
        return true;
    }
    Reader &operator>>(std::string &out) {
        if (!sentry()) return *this;
        size_t start = pos_;
        while (pos_ < text_.size() && !space(static_cast<unsigned char>(text_[pos_]))) ++pos_;
        out.assign(text_, start, pos_ - start);
        if (pos_ == text_.size()) eof_ = true;
        return *this;
    }
    Reader &operator>>(char &out) {
        if (sentry()) out = text_[pos_++];
        return *this;
    }
    template <typename T> bool integer(T &out, unsigned base = 10) {
        static_assert(std::is_integral<T>::value && !std::is_same<T, bool>::value, "integer required");
        if (!sentry()) return false;
        bool negative = false;
        if (text_[pos_] == '+' || text_[pos_] == '-') negative = text_[pos_++] == '-';
        if (base == 16 && pos_ + 1 < text_.size() && text_[pos_] == '0' &&
            (text_[pos_ + 1] == 'x' || text_[pos_ + 1] == 'X')) pos_ += 2;
        using U = typename std::make_unsigned<T>::type;
        U limit = static_cast<U>(std::numeric_limits<T>::max());
        if (std::is_signed<T>::value && negative) ++limit;
        U value = 0;
        bool any = false, overflow = false;
        while (pos_ < text_.size()) {
            unsigned char c = static_cast<unsigned char>(text_[pos_]);
            unsigned digit = c >= '0' && c <= '9' ? c - '0' :
                             c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                             c >= 'A' && c <= 'F' ? c - 'A' + 10 : 16;
            if (digit >= base) break;
            any = true;
            if (value > limit / base || (value == limit / base && digit > limit % base)) overflow = true;
            else if (!overflow) value = static_cast<U>(value * base + digit);
            ++pos_;
        }
        if (pos_ == text_.size()) eof_ = true;
        if (!any) { out = 0; failed_ = true; return false; }
        if (overflow) {
            out = std::is_signed<T>::value && negative ? std::numeric_limits<T>::min() : std::numeric_limits<T>::max();
            failed_ = true;
            return false;
        }
        // Work in the unsigned type so the signed minimum never overflows.
        out = negative ? static_cast<T>(U(0) - value) : static_cast<T>(value);
        return true;
    }
    template <typename T, typename std::enable_if<std::is_integral<T>::value, int>::type = 0>
    Reader &operator>>(T &out) { integer(out); return *this; }
};

inline bool getline(Reader &reader, std::string &out, char delimiter = '\n') {
    return reader.line(out, delimiter);
}

class Writer {
    std::string text_;
public:
    Writer &operator<<(const char *text) { text_ += text; return *this; }
    Writer &operator<<(const std::string &text) { text_ += text; return *this; }
    Writer &operator<<(char c) { text_ += c; return *this; }
    template <typename T, typename std::enable_if<std::is_integral<T>::value && !std::is_same<T, char>::value, int>::type = 0>
    Writer &operator<<(T value) {
        char buffer[3 * sizeof(T) + 3];
        auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
        text_.append(buffer, static_cast<size_t>(result.ptr - buffer));
        return *this;
    }
    const std::string &str() const { return text_; }
};
} // namespace bruce_ascii
