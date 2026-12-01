#pragma once
// ============================================================
//  drive.h — Google Drive support (link-shared folders/files).
//
//  The parsers and URL builders here are pure functions so they
//  can be unit-tested on any OS; only the API-key storage needs
//  Windows.
//
//  Drive is reached through the official REST API v3 with an API
//  key: that key can read anything shared with "anyone with the
//  link", and it is the only way Google offers to list a folder
//  from a desktop app without an OAuth login.
// ============================================================
#include <string>
#include <vector>

namespace ytdlp_gui {

// What a Drive link points at.
struct DriveRef {
    enum class Kind { None, Folder, File };
    Kind kind = Kind::None;
    std::string id;                 // Drive file/folder id
    bool valid() const { return kind != Kind::None; }
};

// Recognises drive.google.com folder/file links (and drive.usercontent ones).
DriveRef parseDriveUrl(const std::string& url);

// A Google API key looks like "AIza" + 35 url-safe characters.
bool isGoogleApiKey(const std::string& text);

// One file inside a folder listing.
struct DriveFile {
    std::string id;
    std::string name;
    std::string mime;
    long long   size = 0;           // bytes, 0 = unknown
    int         width = 0;          // video only
    int         height = 0;         // video only
    double      durationSec = 0.0;  // video only, 0 = unknown
    bool        video = false;      // mime/extension says video
};

// files.list for one folder, restricted to the fields we display.
// pageToken is opaque; pass an empty string for the first page.
std::string driveListUrl(const std::string& folderId, const std::string& apiKey,
                         const std::string& pageToken = std::string());

// files.get for a single file (metadata only).
std::string driveFileUrl(const std::string& fileId, const std::string& apiKey);

// The raw bytes of a file (redirects to usercontent; Range supported).
std::string driveMediaUrl(const std::string& fileId, const std::string& apiKey);

// Parses the files.list response. Returns false on malformed JSON.
bool parseDriveListJson(const std::string& json,
                        std::vector<DriveFile>& out,
                        std::string& nextPageToken);

// Parses one files.get response.
bool parseDriveFileJson(const std::string& json, DriveFile& out);

// True when the mime type or the extension looks like a video.
bool looksLikeVideo(const std::string& mime, const std::string& name);

// "1080p", "4K", "" when unknown.
std::string driveQualityLabel(const DriveFile& f);

// Payload of one listing request (posted to the GUI thread).
struct DriveFetchResult {
    std::vector<DriveFile> files;
    std::wstring title;        // folder name when the API returned one
    int          httpStatus = 0;
    std::wstring error;        // transport/parse error, empty on success
};

// Extracts error.message from a Drive API error body ("" when absent).
std::string driveErrorMessage(const std::string& json);

// File name safe for the local disk (Windows reserved characters removed).
std::string sanitizeFileName(const std::string& name);

// ---- API-key storage (Windows) ---------------------------------------
std::wstring driveKeyPath();          // %LOCALAPPDATA%\yt-dlp-gui\drive.key
std::wstring loadDriveKey();          // empty when not configured
bool         saveDriveKey(const std::wstring& key);

} // namespace ytdlp_gui
