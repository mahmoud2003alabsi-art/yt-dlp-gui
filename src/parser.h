#pragma once
// ============================================================
//  parser.h — Pure functions for parsing yt-dlp output
//  (progress lines and format listings). No Windows
//  dependencies: fully unit-testable on any OS.
// ============================================================
#include <cstdint>
#include <string>
#include <optional>
#include <vector>

namespace ytdlp_gui {

// A snapshot of download progress extracted from a yt-dlp progress line.
struct ProgressInfo {
    double  percent   = 0.0;   // 0..100
    double  speedBps  = 0.0;   // bytes per second
    double  etaSec    = -1.0;  // seconds, -1 = unknown
    int64_t downloaded = 0;    // bytes so far
    int64_t totalSize  = 0;    // total bytes, 0 = unknown
};

// Quality preset (used when no explicit format was picked).
enum class Quality {
    Best,      // bestvideo+bestaudio/best
    FHD1080,   // <=1080p
    HD720,     // <=720p
    SD480,     // <=480p
    AudioOnly  // bestaudio/best
};

// Returns the yt-dlp -f selector string for a quality preset.
std::string formatSelectorFor(Quality q);

// One downloadable format of a video (one row of `yt-dlp -J` formats[]).
struct FormatInfo {
    std::string id;          // format_id, e.g. "137"
    std::string ext;         // "mp4", "webm", "m4a"...
    std::string note;        // format_note, e.g. "1080p60"
    std::string resolution;  // "1920x1080" ("" for audio)
    std::string vcodec;      // "none" when absent
    std::string acodec;      // "none" when absent
    int     height   = 0;    // pixels, 0 = unknown
    int     fps      = 0;
    int64_t filesize = 0;    // bytes, 0 = unknown
    double  tbr      = 0.0;  // total bitrate in kbps

    bool hasVideo() const { return !vcodec.empty() && vcodec != "none"; }
    bool hasAudio() const { return !acodec.empty() && acodec != "none"; }
};

// Everything the GUI needs about one video.
struct VideoInfo {
    std::string title;
    std::string id;                 // video id
    std::vector<FormatInfo> formats;
};

// Parses `yt-dlp -J --no-playlist` output (a single video JSON object,
// or a playlist array whose first entry is used). Returns false on a
// JSON syntax error; an empty formats list is still "true".
bool parseVideoInfoJson(const std::string& json, VideoInfo& out);

// Parses a "[download]  12.3% of ~ 45.67MiB at 1.23MiB/s ETA 00:30" line.
// Returns nullopt when the line carries no progress information.
std::optional<ProgressInfo> parseProgressLine(const std::string& line);

// Human readable byte count: 1536 -> "1.50 KiB".
std::string humanSize(double bytes);

// Human readable duration: 75 -> "01:15".
std::string humanTime(double seconds);

} // namespace ytdlp_gui
