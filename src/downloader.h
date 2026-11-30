#pragma once
// ============================================================
//  downloader.h — yt-dlp process engine (Windows)
//  Two operations, both running yt-dlp in a background thread
//  and reporting to the GUI via window messages:
//    1. fetchFormats: `yt-dlp -J` to list available qualities
//    2. download: the actual download with progress parsing
// ============================================================
#include <windows.h>
#include <string>
#include <atomic>
#include <thread>

#include "parser.h"

namespace ytdlp_gui {

// Messages posted to the GUI window. The receiver owns (deletes) the
// heap-allocated payload in wParam.
inline constexpr UINT WM_APP_PROGRESS  = WM_APP + 1; // ProgressInfo*
inline constexpr UINT WM_APP_DONE      = WM_APP + 2; // ProgressInfo* (sentinels)
inline constexpr UINT WM_APP_LOG       = WM_APP + 3; // std::string* (line)
inline constexpr UINT WM_APP_FORMATS   = WM_APP + 4; // VideoInfo* (or null on failure)

struct DownloadOptions {
    std::wstring url;
    std::wstring outputDir;   // L"%USERPROFILE%\\Videos\\yt-dlp-gui" by default
    Quality      quality = Quality::Best;
    bool         audioOnlyMp3 = false;  // -x --audio-format mp3
    bool         playlist = false;      // -i --yes-playlist
    bool         audioOnly = false;     // video with sound only, no MP3 re-encode
    std::wstring formatId;              // explicit format_id when non-empty
    std::wstring ytdlpPath = L"yt-dlp"; // where to find the binary
};

class Downloader {
public:
    Downloader() = default;
    ~Downloader() { stop(); }

    // Starts an asynchronous download. Returns false if already busy.
    bool start(const DownloadOptions& opts, HWND hwnd);

    // Starts `yt-dlp -J` to fetch the available formats of a URL.
    // Returns false if already busy. On success the GUI receives
    // WM_APP_FORMATS with a VideoInfo* (wParam), null on failure.
    bool fetchFormats(const std::wstring& url, HWND hwnd);

    // Requests cancellation (kills the yt-dlp process) and joins the worker.
    void stop();

    bool running() const { return running_.load(); }

    // Sentinel values for ProgressInfo::etaSec in WM_APP_DONE messages.
    static constexpr double ETA_FAILED    = -2.0;
    static constexpr double ETA_SUCCESS   = -3.0;
    static constexpr double ETA_CANCELLED = -4.0;

private:
    void run(DownloadOptions opts, HWND hwnd);
    void runFetch(std::wstring url, HWND hwnd);

    std::thread         worker_;
    std::atomic<bool>   running_{false};
    std::atomic<bool>   cancelRequested_{false};
    // Handle of the live yt-dlp process, used to kill it on cancel.
    HANDLE              child_ = nullptr;
};

// Builds the full yt-dlp argument list for the given options.
// Exposed for testing / logging.
std::wstring buildArgs(const DownloadOptions& opts);

} // namespace ytdlp_gui
