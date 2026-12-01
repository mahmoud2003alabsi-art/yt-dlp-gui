#pragma once
// ============================================================
//  drive.h — Google Drive support without any credentials.
//
//  A folder shared as “anyone with the link” is readable by simply
//  reading the same public page a browser reads, so this file has no
//  API key, no OAuth and no Google Cloud project: it parses the
//  folder page (and, as a fallback, the lightweight
//  `embeddedfolderview` page) into a list of files.
//
//  Everything here is a pure function so it can be unit-tested on
//  any OS.
// ============================================================
#include <string>
#include <vector>

namespace ytdlp_gui {

// What a Drive link points at.
struct DriveRef {
    enum class Kind { None, Folder, File };
    Kind        kind = Kind::None;
    std::string id;                 // Drive file/folder id
    bool valid() const { return kind != Kind::None; }
};

// Recognises drive.google.com folder/file links (and drive.usercontent ones).
DriveRef parseDriveUrl(const std::string& url);

// One file inside a folder listing.
struct DriveFile {
    std::string id;
    std::string name;
    std::string mime;
    long long   size = 0;       // bytes, 0 = Google did not show it
    std::string quality;        // "1080p" / "4K" when the name says so
    bool        video = false;  // mime or extension says video
};

// Public pages we read (no credentials involved).
std::string driveFolderPageUrl(const std::string& folderId);
std::string driveEmbeddedFolderUrl(const std::string& folderId);
std::string driveFilePageUrl(const std::string& fileId);

// The bytes of a file; `confirm=t` skips Drive's “scan” interstitial.
std::string driveMediaUrl(const std::string& fileId);

// Decodes a JavaScript string literal (\xHH, \uHHHH, \/ ...) to UTF-8.
std::string jsUnescape(const std::string& s);
// Decodes the five HTML entities Drive uses in titles (&amp; &lt; &gt; &quot; &#39;).
std::string htmlUnescape(const std::string& s);

// Pulls every file out of a folder page. `out` is filled with whatever was
// recognised (may be empty); the return value tells whether the page
// contained a listing at all.
bool parseDriveFolderHtml(const std::string& html, std::vector<DriveFile>& out);

// Reads the name of a single file page (`<title>name - Google Drive</title>`).
bool parseDriveFileHtml(const std::string& html, const std::string& id, DriveFile& out);

// True when the mime type or the extension looks like a video.
bool looksLikeVideo(const std::string& mime, const std::string& name);

// "1080p" / "1440p" / "4K" / "8K" found in the file name, else "".
std::string qualityFromName(const std::string& name);

// The quality text shown in the list; "" when the name does not say.
std::string driveQualityLabel(const DriveFile& f);

// Payload of one listing request (posted to the GUI thread).
struct DriveFetchResult {
    std::vector<DriveFile> files;
    int          httpStatus = 0;
    std::wstring error;        // transport/parse error, empty on success
};

// File name safe for the local disk (Windows reserved characters removed).
std::string sanitizeFileName(const std::string& name);

} // namespace ytdlp_gui
