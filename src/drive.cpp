// ============================================================
//  drive.cpp — Google Drive links, public page URLs and the
//  credential-free parsers.  No API key and no OAuth anywhere:
//  a folder shared as “anyone with the link” is read by parsing
//  the public page Google serves to any browser.
// ============================================================
#include "drive.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

namespace ytdlp_gui {
namespace {

bool isIdChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_';
}

// Reads the id that follows `marker` (ids are >= 10 url-safe chars).
bool idAfter(const std::string& url, const std::string& marker, std::string& out) {
    size_t p = url.find(marker);
    if (p == std::string::npos) return false;
    p += marker.size();
    size_t e = p;
    while (e < url.size() && isIdChar(url[e])) ++e;
    if (e - p < 10) return false;
    out = url.substr(p, e - p);
    return true;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool startsWith(const std::string& s, const char* prefix) {
    return s.rfind(prefix, 0) == 0;
}

bool endsWithNoCase(const std::string& s, const char* suffix) {
    const size_t n = std::strlen(suffix);
    if (s.size() < n) return false;
    return lower(s.substr(s.size() - n)) == suffix;
}

bool isVideoName(const std::string& name) {
    static const char* const kExts[] = {
        ".mp4", ".mkv", ".webm", ".mov",  ".avi", ".m4v", ".wmv",
        ".flv", ".mpg", ".mpeg", ".ts",  ".m2ts", ".3gp", ".ogv", ".rmvb"};
    const std::string l = lower(name);
    for (const char* e : kExts)
        if (endsWithNoCase(l, e)) return true;
    return false;
}

// A Drive id: long, url-safe, and realistically contains a digit.
bool looksLikeDriveId(const std::string& s) {
    if (s.size() < 15 || s.size() > 64) return false;
    bool digit = false;
    for (char c : s) {
        if (!isIdChar(c)) return false;
        if (std::isdigit(static_cast<unsigned char>(c))) digit = true;
    }
    return digit;
}

// "video/mp4", "application/vnd.google-apps.folder" ...
bool looksLikeMime(const std::string& s) {
    if (s.size() < 3 || s.size() > 80) return false;
    if (s.find('/') == std::string::npos) return false;
    if (s.find(' ') != std::string::npos) return false;
    if (s.find('.') != std::string::npos) return false;   // "movie.mp4" is not a mime
    return true;
}

// A file name carries an extension and is not a URL or an id.
bool looksLikeName(const std::string& s) {
    if (s.size() < 3 || s.size() > 400) return false;
    if (startsWith(lower(s), "http")) return false;
    if (s.find('/') != std::string::npos) return false;
    const size_t dot = s.rfind('.');
    if (dot == std::string::npos || dot + 1 >= s.size()) return false;
    if (dot == 0) return false;
    return true;
}

bool hasSizeUnit(const std::string& s) {
    static const char* const kUnits[] = {"KB", "MB", "GB", "TB", "kb", "mb", "gb", "tb"};
    for (const char* u : kUnits)
        if (s.find(u) != std::string::npos) return true;
    return false;
}

// "12.5 MB", "800 KB", "1.2 gb" -> bytes. 0 when it does not parse.
long long sizeFromText(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && !std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
    if (i >= s.size()) return 0;
    double v = std::atof(s.c_str() + i);
    if (v <= 0) return 0;
    while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '.')) ++i;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    const std::string unit = lower(s.substr(i, 2));
    long long mul = 1;
    if (unit == "kb") mul = 1024LL;
    else if (unit == "mb") mul = 1024LL * 1024;
    else if (unit == "gb") mul = 1024LL * 1024 * 1024;
    else if (unit == "tb") mul = 1024LL * 1024 * 1024 * 1024;
    else if (unit == "b" || unit.empty()) mul = 1;
    else return 0;                       // some other unit: ignore
    return static_cast<long long>(v * static_cast<double>(mul));
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

void appendUtf8(std::string& out, unsigned cp) {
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

// The folder page stores its listing as
//     window['_DRIVE_ivd'] = '[[...]]';
// where every quote is written as \x22.  This pulls the literal out.
bool extractScriptLiteral(const std::string& html, const char* marker,
                          std::string& out) {
    size_t p = html.find(marker);
    if (p == std::string::npos) return false;
    // The marker itself sits inside brackets ("window['_DRIVE_ivd']"), so the
    // literal starts after the '=' that follows it, not after the next quote.
    const size_t eq = html.find('=', p);
    if (eq == std::string::npos || eq - p > 80) return false;
    const size_t sq = html.find('\'', eq);
    const size_t dq = html.find('"', eq);
    if (sq == std::string::npos && dq == std::string::npos) return false;
    size_t start;
    char quote;
    if (sq != std::string::npos && (dq == std::string::npos || sq < dq)) {
        start = sq + 1;
        quote = '\'';
    } else {
        start = dq + 1;
        quote = '"';
    }
    if (start - eq > 8) return false;    // not the assignment we expect

    std::string raw;
    for (size_t i = start; i < html.size(); ++i) {
        const char c = html[i];
        if (c == '\\' && i + 1 < html.size()) {
            raw += c;
            raw += html[++i];
            continue;
        }
        if (c == quote) {
            out = jsUnescape(raw);
            return !out.empty();
        }
        raw += c;
    }
    return false;
}

// One string / number found inside the listing JSON.
struct Token {
    bool        isString = false;
    std::string text;
};

void tokenize(const std::string& js, std::vector<Token>& out) {
    for (size_t i = 0; i < js.size(); ++i) {
        const char c = js[i];
        if (c == '"') {
            std::string s;
            for (++i; i < js.size(); ++i) {
                if (js[i] == '\\' && i + 1 < js.size()) {
                    const char e = js[++i];
                    switch (e) {
                        case 'n': s += '\n'; break;
                        case 't': s += '\t'; break;
                        case 'r': s += '\r'; break;
                        case 'b': s += '\b'; break;
                        case 'f': s += '\f'; break;
                        case 'u': {
                            if (i + 4 < js.size()) {
                                unsigned cp = 0;
                                bool ok = true;
                                for (int k = 1; k <= 4; ++k) {
                                    const int h = hexDigit(js[i + k]);
                                    if (h < 0) { ok = false; break; }
                                    cp = cp * 16 + static_cast<unsigned>(h);
                                }
                                if (ok) {
                                    i += 4;
                                    appendUtf8(s, cp);
                                    break;
                                }
                            }
                            s += e;
                            break;
                        }
                        default: s += e; break;
                    }
                    continue;
                }
                if (js[i] == '"') break;
                s += js[i];
            }
            out.push_back({true, s});
        } else if (std::isdigit(static_cast<unsigned char>(c)) || c == '-') {
            size_t e = i;
            while (e < js.size() &&
                   (std::isdigit(static_cast<unsigned char>(js[e])) || js[e] == '.' ||
                    js[e] == '-' || js[e] == 'e' || js[e] == 'E' || js[e] == '+'))
                ++e;
            out.push_back({false, js.substr(i, e - i)});
            i = e - 1;
        }
    }
}

// Turns the token stream into records: id, name, mime, size.
void recordsFromTokens(const std::vector<Token>& tokens, std::vector<DriveFile>& out) {
    size_t skipUntil = 0;   // tokens already consumed by the previous record
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (i < skipUntil) continue;
        if (!tokens[i].isString || !looksLikeDriveId(tokens[i].text)) continue;

        DriveFile f;
        f.id = tokens[i].text;
        const size_t limit = i + 18 < tokens.size() ? i + 18 : tokens.size();
        skipUntil = limit;

        for (size_t j = i + 1; j < limit; ++j) {
            if (!tokens[j].isString) continue;
            const std::string& t = tokens[j].text;
            if (looksLikeDriveId(t)) {
                // The parent folder id follows the file id; once the name is
                // known the next id marks the start of the following record.
                if (!f.name.empty()) {
                    skipUntil = j;
                    break;
                }
                continue;
            }
            if (f.mime.empty() && looksLikeMime(t)) {
                f.mime = t;
            } else if (f.name.empty() && looksLikeName(t)) {
                f.name = t;
            } else if (f.size == 0 && t.size() <= 20 && hasSizeUnit(t)) {
                f.size = sizeFromText(t);
            }
        }
        if (f.name.empty()) continue;          // an id without a name is not a file row
        f.video = looksLikeVideo(f.mime, f.name);
        f.quality = qualityFromName(f.name);
        out.push_back(std::move(f));
    }

    // Drop duplicates: the same file can be listed by more than one page block.
    std::vector<DriveFile> unique;
    for (auto& f : out) {
        bool seen = false;
        for (const auto& u : unique)
            if (u.id == f.id) { seen = true; break; }
        if (!seen) unique.push_back(std::move(f));
    }
    out.swap(unique);
}

// The old, very light "embedded folder view" page:
//   <div class="flip-entry" id="entry-<ID>"> ... <div class="flip-entry-title">NAME</div>
bool parseFlipEntries(const std::string& html, std::vector<DriveFile>& out) {
    size_t pos = 0;
    bool found = false;
    while (true) {
        const size_t e = html.find("id=\"entry-", pos);
        if (e == std::string::npos) break;
        found = true;
        size_t p = e + 10;
        std::string id;
        while (p < html.size() && isIdChar(html[p])) id += html[p++];
        pos = p;

        DriveFile f;
        if (!looksLikeDriveId(id)) continue;
        f.id = id;
        const size_t t = html.find("flip-entry-title", pos);
        if (t != std::string::npos && t - pos < 4000) {
            const size_t gt = html.find('>', t);
            const size_t lt = gt == std::string::npos ? std::string::npos : html.find('<', gt);
            if (gt != std::string::npos && lt != std::string::npos && lt > gt) {
                f.name = htmlUnescape(html.substr(gt + 1, lt - gt - 1));
            }
        }
        if (f.name.empty()) continue;
        f.video = looksLikeVideo(f.mime, f.name);
        f.quality = qualityFromName(f.name);
        out.push_back(std::move(f));
    }
    return found;
}

} // namespace

// ---- link parsing ------------------------------------------------------
DriveRef parseDriveUrl(const std::string& url) {
    DriveRef ref;
    const bool isDrive =
        url.find("drive.google.com") != std::string::npos ||
        url.find("drive.usercontent.google.com") != std::string::npos ||
        url.find("docs.google.com") != std::string::npos;
    if (!isDrive) return ref;

    if (idAfter(url, "/folders/", ref.id)) {
        ref.kind = DriveRef::Kind::Folder;
        return ref;
    }
    if (idAfter(url, "/file/d/", ref.id)) {
        ref.kind = DriveRef::Kind::File;
        return ref;
    }
    if (idAfter(url, "id=", ref.id)) {           // open?id=… / uc?id=… / download?id=…
        ref.kind = DriveRef::Kind::File;
        return ref;
    }
    return ref;
}

// ---- public URLs -------------------------------------------------------
std::string driveFolderPageUrl(const std::string& folderId) {
    return "https://drive.google.com/drive/folders/" + folderId + "?usp=sharing";
}

std::string driveEmbeddedFolderUrl(const std::string& folderId) {
    return "https://drive.google.com/embeddedfolderview?id=" + folderId + "#list";
}

std::string driveFilePageUrl(const std::string& fileId) {
    return "https://drive.google.com/file/d/" + fileId + "/view";
}

std::string driveMediaUrl(const std::string& fileId) {
    // confirm=t answers Drive's "scan for viruses" question for big files.
    return "https://drive.usercontent.google.com/download?id=" + fileId +
           "&export=download&confirm=t";
}

// ---- escaping ----------------------------------------------------------
std::string jsUnescape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c != '\\' || i + 1 >= s.size()) {
            out += c;
            continue;
        }
        const char e = s[++i];
        switch (e) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case '\\': out += '\\'; break;
            case '\'': out += '\''; break;
            case '"': out += '"'; break;
            case '/': out += '/'; break;
            case 'x': {
                if (i + 2 < s.size() && hexDigit(s[i + 1]) >= 0 && hexDigit(s[i + 2]) >= 0) {
                    out += static_cast<char>(hexDigit(s[i + 1]) * 16 + hexDigit(s[i + 2]));
                    i += 2;
                } else {
                    out += e;
                }
                break;
            }
            case 'u': {
                unsigned cp = 0;
                bool ok = i + 4 < s.size();
                for (int k = 1; ok && k <= 4; ++k) {
                    const int h = hexDigit(s[i + k]);
                    if (h < 0) ok = false;
                    else cp = cp * 16 + static_cast<unsigned>(h);
                }
                if (ok) {
                    i += 4;
                    appendUtf8(out, cp);
                } else {
                    out += e;
                }
                break;
            }
            default: out += e; break;
        }
    }
    return out;
}

std::string htmlUnescape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out += s[i];
            continue;
        }
        if (s.compare(i, 5, "&amp;") == 0) { out += '&'; i += 4; }
        else if (s.compare(i, 4, "&lt;") == 0) { out += '<'; i += 3; }
        else if (s.compare(i, 4, "&gt;") == 0) { out += '>'; i += 3; }
        else if (s.compare(i, 6, "&quot;") == 0) { out += '"'; i += 5; }
        else if (s.compare(i, 5, "&#39;") == 0) { out += '\''; i += 4; }
        else out += s[i];
    }
    return out;
}

// ---- page parsing ------------------------------------------------------
bool parseDriveFolderHtml(const std::string& html, std::vector<DriveFile>& out) {
    out.clear();
    std::string js;
    if (extractScriptLiteral(html, "_DRIVE_ivd", js)) {
        std::vector<Token> tokens;
        tokenize(js, tokens);
        recordsFromTokens(tokens, out);
        return true;
    }
    if (parseFlipEntries(html, out)) return true;
    return false;
}

bool parseDriveFileHtml(const std::string& html, const std::string& id, DriveFile& out) {
    std::string title;
    const size_t t0 = html.find("<title>");
    if (t0 != std::string::npos) {
        const size_t t1 = html.find("</title>", t0);
        if (t1 != std::string::npos)
            title = html.substr(t0 + 7, t1 - t0 - 7);
    }
    if (title.empty()) {
        const size_t m = html.find("property=\"og:title\" content=\"");
        if (m != std::string::npos) {
            const size_t s0 = m + 28;
            const size_t s1 = html.find('"', s0);
            if (s1 != std::string::npos) title = html.substr(s0, s1 - s0);
        }
    }
    title = htmlUnescape(jsUnescape(title));
    // "<name> - Google Drive" / "<name> - Google Drive"
    const std::string suffix = " - Google Drive";
    if (title.size() > suffix.size() &&
        title.compare(title.size() - suffix.size(), suffix.size(), suffix) == 0)
        title = title.substr(0, title.size() - suffix.size());
    if (title.empty() || title == "Google Drive") return false;

    out = DriveFile{};
    out.id = id;
    out.name = title;
    out.video = looksLikeVideo(out.mime, out.name);
    out.quality = qualityFromName(out.name);
    return true;
}

// ---- helpers -----------------------------------------------------------
bool looksLikeVideo(const std::string& mime, const std::string& name) {
    if (startsWith(lower(mime), "video/")) return true;
    return isVideoName(name);
}

std::string qualityFromName(const std::string& name) {
    const std::string l = lower(name);
    // Highest first so "2160p" is not reported as "160p".
    static const struct { const char* token; const char* label; } kTokens[] = {
        {"2160p", "4K"},  {"8k", "8K"},   {"4k", "4K"},    {"1440p", "2K"},
        {"1080p", "1080p"}, {"720p", "720p"}, {"480p", "480p"}, {"360p", "360p"},
        {"240p", "240p"},
    };
    for (const auto& t : kTokens) {
        const std::string token = t.token;
        size_t p = l.find(token);
        while (p != std::string::npos) {
            // Word-ish boundaries so "4kids.mp4" does not become 4K.
            const bool leftOk = p == 0 || !std::isalnum(static_cast<unsigned char>(l[p - 1]));
            const size_t after = p + token.size();
            const bool rightOk = after >= l.size() ||
                                 !std::isalnum(static_cast<unsigned char>(l[after]));
            if (leftOk && rightOk) return t.label;
            p = l.find(token, p + 1);
        }
    }
    return "";
}

std::string driveQualityLabel(const DriveFile& f) {
    return f.quality.empty() ? qualityFromName(f.name) : f.quality;
}

std::string sanitizeFileName(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20) continue;
        switch (c) {
            case '<': case '>': case ':': case '"': case '/': case '\\':
            case '|': case '?': case '*':
                out += '_';
                break;
            default:
                out += c;
        }
    }
    // Windows dislikes a trailing dot or space.
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    if (out.empty()) out = "drive-file";
    return out;
}

} // namespace ytdlp_gui
