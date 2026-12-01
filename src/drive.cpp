// ============================================================
//  drive.cpp — Google Drive links, API URLs and JSON parsing.
//  Everything except the key storage is platform independent.
// ============================================================
#include "drive.h"

#include "json.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif

namespace ytdlp_gui {
namespace {

const char* const kApiBase = "https://www.googleapis.com/drive/v3";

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

std::string percentEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 3);
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

// Fields string shared by both metadata calls.
const char* const kFileFields =
    "id,name,mimeType,size,videoMediaMetadata(width,height,durationMillis)";

// Reads the members of one file object (cursor already inside '{').
bool readFileBody(Json& j, DriveFile& f) {
    std::string key;
    while (j.nextKey(key)) {
        if (key == "id") {
            if (!j.parseString(f.id)) return false;
        } else if (key == "name") {
            if (!j.parseString(f.name)) return false;
        } else if (key == "mimeType") {
            if (!j.parseString(f.mime)) return false;
        } else if (key == "size") {
            std::string v;
            if (!j.parseString(v)) return false;   // the API sends it as a string
            f.size = std::atoll(v.c_str());
        } else if (key == "videoMediaMetadata") {
            if (!j.enterObject()) return false;
            std::string k2;
            while (j.nextKey(k2)) {
                if (k2 == "width") {
                    double d = 0;
                    if (!j.parseNumber(d)) return false;
                    f.width = static_cast<int>(d);
                } else if (k2 == "height") {
                    double d = 0;
                    if (!j.parseNumber(d)) return false;
                    f.height = static_cast<int>(d);
                } else if (k2 == "durationMillis") {
                    std::string v;
                    if (!j.parseString(v)) return false;
                    f.durationSec = std::atof(v.c_str()) / 1000.0;
                } else if (!j.skipValue()) {
                    return false;
                }
            }
        } else if (!j.skipValue()) {
            return false;
        }
    }
    f.video = looksLikeVideo(f.mime, f.name);
    return true;
}

// Reads one file object (cursor at '{').
bool readFileObject(Json& j, DriveFile& f) {
    if (!j.enterObject()) return false;
    return readFileBody(j, f);
}

} // namespace

// ---- links -------------------------------------------------------------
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
    // open?id=..., uc?id=..., usercontent/download?id=...
    if (idAfter(url, "id=", ref.id)) {
        ref.kind = DriveRef::Kind::File;
        return ref;
    }
    return ref;
}

bool isGoogleApiKey(const std::string& text) {
    if (text.size() != 39) return false;
    if (text.compare(0, 4, "AIza") != 0) return false;
    for (char c : text)
        if (!isIdChar(c)) return false;
    return true;
}

// ---- API URLs ----------------------------------------------------------
std::string driveListUrl(const std::string& folderId, const std::string& apiKey,
                         const std::string& pageToken) {
    const std::string q = "'" + folderId + "' in parents and trashed = false";
    std::string url = std::string(kApiBase) + "/files?q=" + percentEncode(q) +
                      "&pageSize=1000&orderBy=name&fields=" +
                      percentEncode(std::string("nextPageToken,files(") +
                                    kFileFields + ")") +
                      "&key=" + apiKey;
    if (!pageToken.empty()) url += "&pageToken=" + percentEncode(pageToken);
    return url;
}

std::string driveFileUrl(const std::string& fileId, const std::string& apiKey) {
    return std::string(kApiBase) + "/files/" + fileId + "?fields=" +
           percentEncode(kFileFields) + "&key=" + apiKey;
}

std::string driveMediaUrl(const std::string& fileId, const std::string& apiKey) {
    // alt=media streams the bytes; public files allow the API key.
    return std::string(kApiBase) + "/files/" + fileId + "?alt=media&key=" + apiKey;
}

// ---- JSON --------------------------------------------------------------
bool parseDriveListJson(const std::string& json,
                        std::vector<DriveFile>& out,
                        std::string& nextPageToken) {
    out.clear();
    nextPageToken.clear();
    Json j(json);
    if (!j.enterObject()) return false;
    std::string key;
    while (j.nextKey(key)) {
        if (key == "files") {
            if (!j.enterArray()) return false;
            while (!j.arrayEnd()) {
                DriveFile f;
                if (!readFileObject(j, f)) return false;
                if (!f.id.empty()) out.push_back(f);
            }
        } else if (key == "nextPageToken") {
            if (!j.parseString(nextPageToken)) return false;
        } else if (!j.skipValue()) {
            return false;
        }
    }
    return true;
}

bool parseDriveFileJson(const std::string& json, DriveFile& out) {
    out = DriveFile{};
    Json j(json);
    if (!j.enterObject()) return false;
    return readFileBody(j, out);
}

std::string driveErrorMessage(const std::string& json) {
    Json j(json);
    if (!j.enterObject()) return std::string();
    std::string key;
    while (j.nextKey(key)) {
        if (key == "error") {
            if (!j.enterObject()) return std::string();
            std::string k2;
            while (j.nextKey(k2)) {
                if (k2 == "message") {
                    std::string msg;
                    if (j.parseString(msg)) return msg;
                    return std::string();
                }
                if (!j.skipValue()) return std::string();
            }
        } else if (!j.skipValue()) {
            return std::string();
        }
    }
    return std::string();
}

bool looksLikeVideo(const std::string& mime, const std::string& name) {
    if (mime.compare(0, 6, "video/") == 0) return true;
    const size_t dot = name.find_last_of('.');
    if (dot == std::string::npos) return false;
    std::string ext = name.substr(dot + 1);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    static const char* const kVideoExt[] = {"mp4", "mkv", "webm", "mov", "m4v",
                                            "avi", "flv", "ts",  "m2ts", "wmv",
                                            "3gp", "mpg", "mpeg", "ogv"};
    for (const char* e : kVideoExt)
        if (ext == e) return true;
    return false;
}

std::string driveQualityLabel(const DriveFile& f) {
    if (f.height <= 0) return "";
    if (f.height >= 2000) return "4K";
    if (f.height >= 1400) return "1440p";
    if (f.height >= 1000) return "1080p";
    if (f.height >= 700)  return "720p";
    if (f.height >= 460)  return "480p";
    if (f.height >= 340)  return "360p";
    return std::to_string(f.height) + "p";
}

std::string sanitizeFileName(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || c == '<' || c == '>' || c == ':' || c == '"' ||
            c == '/' || c == '\\' || c == '|' || c == '?' || c == '*') {
            out += '_';
        } else if (c == '\t' || c == '\n' || c == '\r') {
            out += ' ';
        } else {
            out += c;
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    if (out.size() > 180) out.resize(180);
    if (out.empty()) out = "video";
    return out;
}

// ---- API key storage ---------------------------------------------------
#ifdef _WIN32

std::wstring driveKeyPath() {
    PWSTR base = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
        dir = base;
        CoTaskMemFree(base);
    } else {
        wchar_t buf[MAX_PATH] = L"";
        if (GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH))
            dir = buf;
    }
    if (dir.empty()) return std::wstring();
    dir += L"\\yt-dlp-gui";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\drive.key";
}

std::wstring loadDriveKey() {
    const std::wstring path = driveKeyPath();
    if (path.empty()) return std::wstring();
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return std::wstring();
    char buf[256] = {0};
    DWORD read = 0;
    ReadFile(f, buf, sizeof(buf) - 1, &read, nullptr);
    CloseHandle(f);
    std::string key(buf, read);
    while (!key.empty() && (key.back() == '\n' || key.back() == '\r' || key.back() == ' '))
        key.pop_back();
    size_t start = key.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return std::wstring();
    key = key.substr(start);
    if (!isGoogleApiKey(key)) return std::wstring();
    std::wstring wide(key.begin(), key.end());
    return wide;
}

bool saveDriveKey(const std::wstring& key) {
    const std::wstring path = driveKeyPath();
    if (path.empty()) return false;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    const std::string text(key.begin(), key.end());
    DWORD written = 0;
    const bool ok = WriteFile(f, text.data(), (DWORD)text.size(), &written, nullptr) != 0;
    CloseHandle(f);
    return ok;
}

#else  // !_WIN32 — the unit tests do not exercise the storage layer.

std::wstring driveKeyPath() { return std::wstring(); }
std::wstring loadDriveKey() { return std::wstring(); }
bool saveDriveKey(const std::wstring&) { return false; }

#endif

} // namespace ytdlp_gui
