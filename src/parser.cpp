// ============================================================
//  parser.cpp — implementation of yt-dlp output parsing
//  (progress lines + a minimal JSON reader for `yt-dlp -J`)
// ============================================================
#include "parser.h"

#include "json.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ytdlp_gui {
namespace {

// ---- progress-line helpers ---------------------------------------------

// Case-insensitive substring search (both ASCII).
bool containsCI(const std::string& hay, const char* needle) {
    const size_t n = std::strlen(needle);
    if (n == 0 || hay.size() < n) return false;
    for (size_t i = 0; i + n <= hay.size(); ++i) {
        size_t j = 0;
        while (j < n &&
               std::tolower(static_cast<unsigned char>(hay[i + j])) ==
               std::tolower(static_cast<unsigned char>(needle[j])))
            ++j;
        if (j == n) return true;
    }
    return false;
}

// Multiplier for a byte-unit suffix used by yt-dlp (IEC units).
double unitMultiplier(const std::string& unit) {
    if (unit == "B")   return 1.0;
    if (unit == "KiB") return 1024.0;
    if (unit == "MiB") return 1024.0 * 1024.0;
    if (unit == "GiB") return 1024.0 * 1024.0 * 1024.0;
    if (unit == "TiB") return 1024.0 * 1024.0 * 1024.0 * 1024.0;
    return 0.0; // unknown unit, e.g. "Unknown"
}

// Parses "45.67MiB" -> {45.67, "MiB"}; returns false on mismatch.
// The unit is cut at the first character that is not a letter, so trailing
// text ("45.67MiB at ...") does not leak into the unit.
bool parseSizeToken(const std::string& tok, double& value, std::string& unit) {
    size_t i = 0;
    while (i < tok.size() && (std::isdigit(static_cast<unsigned char>(tok[i])) ||
                              tok[i] == '.' || tok[i] == ','))
        ++i;
    if (i == 0) return false;
    std::string num = tok.substr(0, i);
    for (char& c : num) if (c == ',') c = '.'; // locale safety
    size_t j = i;
    while (j < tok.size() && std::isalpha(static_cast<unsigned char>(tok[j])))
        ++j;
    unit = tok.substr(i, j - i);
    if (sscanf(num.c_str(), "%lf", &value) != 1) return false;
    return !unit.empty();
}

// Parses "00:30" / "01:02:03" into seconds. Returns -1 on failure.
double parseClock(const std::string& tok) {
    int h = 0, m = 0, s = 0;
    if (tok.size() >= 5 &&
        sscanf(tok.c_str(), "%d:%d:%d", &h, &m, &s) == 3)
        return h * 3600.0 + m * 60.0 + s;
    if (tok.size() >= 4 &&
        sscanf(tok.c_str(), "%d:%d", &m, &s) == 2)
        return m * 60.0 + s;
    return -1.0;
}

} // namespace

// ---- public: format selectors ------------------------------------------
std::string formatSelectorFor(Quality q) {
    switch (q) {
        case Quality::Best:      return "bestvideo+bestaudio/best";
        case Quality::FHD1080:   return "bestvideo[height<=1080]+bestaudio/best[height<=1080]";
        case Quality::HD720:     return "bestvideo[height<=720]+bestaudio/best[height<=720]";
        case Quality::SD480:     return "bestvideo[height<=480]+bestaudio/best[height<=480]";
        case Quality::AudioOnly: return "bestaudio/best";
    }
    return "bestvideo+bestaudio/best";
}

// ---- public: parseVideoInfoJson ----------------------------------------
bool parseVideoInfoJson(const std::string& json, VideoInfo& out) {
    out = VideoInfo{};
    Json j(json);
    if (!j.skipWs()) return false;

    // A playlist export is an array of entries; not supported by the
    // simple "pick one quality" flow — the caller shows a hint instead.
    if (j.peek('[')) return false;
    if (!j.enterObject()) return false;

    std::string key;
    bool sawFormats = false;
    while (j.nextKey(key)) {
        if (key == "title") {
            if (!j.parseString(out.title)) return false;
        } else if (key == "id") {
            if (!j.parseString(out.id)) return false;
        } else if (key == "formats") {
            if (!j.enterArray()) { if (!j.skipValue()) return false; continue; }
            sawFormats = true;
            while (!j.arrayEnd()) {
                if (!j.enterObject()) return false;
                FormatInfo f;
                std::string fkey;
                while (j.nextKey(fkey)) {
                    if (fkey == "format_id") {
                        if (!j.parseString(f.id)) return false;
                    } else if (fkey == "ext") {
                        if (!j.parseString(f.ext)) return false;
                    } else if (fkey == "format_note") {
                        if (!j.parseString(f.note)) return false;
                    } else if (fkey == "resolution") {
                        if (!j.parseString(f.resolution)) return false;
                    } else if (fkey == "vcodec") {
                        if (!j.parseString(f.vcodec)) return false;
                    } else if (fkey == "acodec") {
                        if (!j.parseString(f.acodec)) return false;
                    } else if (fkey == "height") {
                        double d;
                        if (j.parseNumber(d)) f.height = static_cast<int>(d);
                        else { std::string lit; if (!j.parseLiteral(lit)) return false; }
                    } else if (fkey == "fps") {
                        double d;
                        if (j.parseNumber(d)) f.fps = static_cast<int>(d);
                        else { std::string lit; if (!j.parseLiteral(lit)) return false; }
                    } else if (fkey == "filesize" || fkey == "filesize_approx") {
                        double d;
                        if (j.parseNumber(d)) {
                            if (d > 0 && f.filesize == 0)
                                f.filesize = static_cast<int64_t>(d);
                        } else {
                            std::string lit;
                            if (!j.parseLiteral(lit)) return false;
                        }
                    } else if (fkey == "tbr") {
                        double d;
                        if (j.parseNumber(d)) f.tbr = d;
                        else { std::string lit; if (!j.parseLiteral(lit)) return false; }
                    } else {
                        if (!j.skipValue()) return false;
                    }
                }
                out.formats.push_back(f);
            }
        } else {
            if (!j.skipValue()) return false;
        }
    }
    return sawFormats;
}

// ---- public: parseProgressLine -----------------------------------------
std::optional<ProgressInfo> parseProgressLine(const std::string& line) {
    if (line.find("[download]") == std::string::npos) return std::nullopt;
    if (!containsCI(line, "%")) return std::nullopt;

    ProgressInfo info;

    // ---- percent: first "NN.N%" occurrence ------------------------------
    size_t pp = line.find('%');
    if (pp == std::string::npos || pp == 0) return std::nullopt;
    size_t ps = pp;
    while (ps > 0 && (std::isdigit(static_cast<unsigned char>(line[ps - 1])) ||
                      line[ps - 1] == '.'))
        --ps;
    if (sscanf(line.c_str() + ps, "%lf", &info.percent) != 1) return std::nullopt;

    // ---- total size: first size token after " of " ----------------------
    // ("of 45.67MiB" / "of ~ 45.67MiB" / "of Unknown size")
    size_t ofPos = line.find(" of ");
    if (ofPos != std::string::npos) {
        std::string rest = line.substr(ofPos + 4);
        // strip a leading '~'
        size_t ns = rest.find_first_not_of(" ~");
        if (ns != std::string::npos) rest = rest.substr(ns);
        double value = 0; std::string unit;
        if (parseSizeToken(rest, value, unit)) {
            double mult = unitMultiplier(unit);
            if (mult > 0) {
                info.totalSize = static_cast<int64_t>(value * mult);
            }
        }
        // "Unknown" leaves totalSize == 0 (unknown)
    }
    info.downloaded = static_cast<int64_t>(info.totalSize * info.percent / 100.0);

    // ---- speed: token ending in "iB/s" or "B/s" --------------------------
    {
        size_t sp = line.find("/s");
        if (sp != std::string::npos) {
            // walk back to the start of the speed token
            size_t start = line.find_last_of(' ', sp);
            if (start == std::string::npos) start = 0; else ++start;
            // token looks like "1.23MiB/s": the unit is chars before "/s"
            std::string tok = line.substr(start, sp - start); // e.g. "1.23MiB"
            double value = 0; std::string unit;
            if (parseSizeToken(tok, value, unit)) {
                double mult = unitMultiplier(unit);
                if (mult > 0) info.speedBps = value * mult;
            }
        }
    }

    // ---- ETA --------------------------------------------------------------
    // The token *right after* "ETA": fragmented downloads append extra
    // text ("... ETA 00:30 (frag 5/10)"), so the last token is wrong.
    {
        size_t ep = line.find("ETA");
        if (ep != std::string::npos) {
            size_t i = ep + 3;
            while (i < line.size() &&
                   std::isspace(static_cast<unsigned char>(line[i])))
                ++i;
            size_t j = i;
            while (j < line.size() &&
                   !std::isspace(static_cast<unsigned char>(line[j])))
                ++j;
            std::string tok = line.substr(i, j - i);
            if (!tok.empty() && tok != "--:--" && tok != "Unknown")
                info.etaSec = parseClock(tok);
        }
    }
    return info;
}

// ---- public: helpers -----------------------------------------------------
std::string humanSize(double bytes) {
    char buf[64];
    const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double v = bytes < 0 ? 0 : bytes;
    int u = 0;
    while (v >= 1024.0 && u < 4) { v /= 1024.0; ++u; }
    if (u == 0) snprintf(buf, sizeof buf, "%.0f %s", v, units[u]);
    else        snprintf(buf, sizeof buf, "%.2f %s", v, units[u]);
    return buf;
}

std::string humanTime(double seconds) {
    if (seconds < 0) return "--:--";
    long long total = static_cast<long long>(seconds + 0.5);
    long long h = total / 3600, m = (total % 3600) / 60, s = total % 60;
    char buf[32];
    if (h > 0) snprintf(buf, sizeof buf, "%02lld:%02lld:%02lld", h, m, s);
    else       snprintf(buf, sizeof buf, "%02lld:%02lld", m, s);
    return buf;
}

} // namespace ytdlp_gui
