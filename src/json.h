#pragma once
// ============================================================
//  json.h — minimal JSON reader shared by the yt-dlp and Google
//  Drive parsers. Objects, arrays, strings (with \uXXXX escapes
//  and surrogate pairs), numbers and true/false/null.
//  Header-only, no external dependencies, no Windows headers.
// ============================================================
#include <cctype>
#include <cstdlib>
#include <string>

namespace ytdlp_gui {

class Json {
public:
    explicit Json(const std::string& text) : s_(text) {}

    // Skips whitespace; returns false at end of input.
    bool skipWs() {
        while (pos_ < s_.size() &&
               std::isspace(static_cast<unsigned char>(s_[pos_])))
            ++pos_;
        return pos_ < s_.size();
    }

    // Consumes one literal character (after skipWs).
    bool eat(char c) {
        if (!skipWs() || s_[pos_] != c) return false;
        ++pos_;
        return true;
    }

    bool peek(char c) {
        return skipWs() && s_[pos_] == c;
    }

    // Parses a JSON string into out. Assumes cursor at '"'.
    bool parseString(std::string& out) {
        out.clear();
        if (!eat('"')) return false;
        while (pos_ < s_.size()) {
            unsigned char c = static_cast<unsigned char>(s_[pos_]);
            if (c == '"') { ++pos_; return true; }
            if (c == '\\') {
                ++pos_;
                if (pos_ >= s_.size()) return false;
                char e = s_[pos_++];
                switch (e) {
                    case '"':  out += '"';  break;
                    case '\\': out += '\\'; break;
                    case '/':  out += '/';  break;
                    case 'b':  out += '\b'; break;
                    case 'f':  out += '\f'; break;
                    case 'n':  out += '\n'; break;
                    case 'r':  out += '\r'; break;
                    case 't':  out += '\t'; break;
                    case 'u': {
                        unsigned cp = 0;
                        if (!readHex4(cp)) return false;
                        // Surrogate pair?
                        if (cp >= 0xD800 && cp <= 0xDBFF &&
                            pos_ + 6 <= s_.size() &&
                            s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
                            size_t save = pos_;
                            pos_ += 2;
                            unsigned lo = 0;
                            if (readHex4(lo) && lo >= 0xDC00 && lo <= 0xDFFF)
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            else
                                pos_ = save;
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: return false;
                }
            } else {
                out += static_cast<char>(c);
                ++pos_;
            }
        }
        return false; // unterminated
    }

    // Parses a number into out.
    bool parseNumber(double& out) {
        if (!skipWs()) return false;
        size_t start = pos_;
        if (pos_ < s_.size() && s_[pos_] == '-') ++pos_;
        while (pos_ < s_.size() &&
               (std::isdigit(static_cast<unsigned char>(s_[pos_])) ||
                s_[pos_] == '.' || s_[pos_] == 'e' || s_[pos_] == 'E' ||
                s_[pos_] == '-' || s_[pos_] == '+'))
            ++pos_;
        if (pos_ == start) return false;
        out = std::strtod(s_.substr(start, pos_ - start).c_str(), nullptr);
        return true;
    }

    // Parses true/false/null into out ("true"/"false"/"null").
    bool parseLiteral(std::string& out) {
        if (!skipWs()) return false;
        size_t start = pos_;
        while (pos_ < s_.size() &&
               std::isalpha(static_cast<unsigned char>(s_[pos_])))
            ++pos_;
        out = s_.substr(start, pos_ - start);
        return out == "true" || out == "false" || out == "null";
    }

    // Skips any JSON value (object/array/string/number/literal).
    bool skipValue() {
        if (!skipWs()) return false;
        char c = s_[pos_];
        if (c == '"') { std::string tmp; return parseString(tmp); }
        if (c == '{') return skipObject();
        if (c == '[') return skipArray();
        if (c == 't' || c == 'f' || c == 'n') { std::string tmp; return parseLiteral(tmp); }
        double d; return parseNumber(d);
    }

    bool enterObject() { return eat('{'); }
    bool enterArray()  { return eat('['); }

    // Reads the next "key": of the current object. Returns false at
    // '}' (consumed) or on syntax error.
    bool nextKey(std::string& key) {
        if (!skipWs()) return false;
        if (s_[pos_] == '}') { ++pos_; return false; }
        if (s_[pos_] == ',') ++pos_; // separator after previous pair
        if (!parseString(key)) return false;
        if (!eat(':')) return false;
        return true;
    }

    // True when the array cursor is at ']' (consumed) or at ',' (consumed).
    bool arrayEnd() {
        if (!skipWs()) return true;
        if (s_[pos_] == ']') { ++pos_; return true; }
        if (s_[pos_] == ',') { ++pos_; return false; }
        return false;
    }

private:
    bool readHex4(unsigned& cp) {
        if (pos_ + 4 > s_.size()) return false;
        cp = 0;
        for (int i = 0; i < 4; ++i) {
            char h = s_[pos_++];
            cp <<= 4;
            if (h >= '0' && h <= '9') cp |= unsigned(h - '0');
            else if (h >= 'a' && h <= 'f') cp |= unsigned(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') cp |= unsigned(h - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool skipObject() {
        if (!eat('{')) return false;
        std::string key;
        while (nextKey(key))
            if (!skipValue()) return false;
        return true;
    }
    bool skipArray() {
        if (!eat('[')) return false;
        while (!arrayEnd())
            if (!skipValue()) return false;
        return true;
    }
    static void appendUtf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    const std::string& s_;
    size_t pos_ = 0;
};

} // namespace ytdlp_gui
