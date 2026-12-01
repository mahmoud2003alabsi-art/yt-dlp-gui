#pragma once
// ============================================================
//  downloader.h — yt-dlp process engine (Windows)
//  Two operations, both running yt-dlp in a background thread
//  and reporting to the GUI via window messages:
//    1. fetchFormats: `yt-dlp -J` to list available qualities
//    2. download: the actual download with progress parsing
// ============================================================
#include <windows.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include "drive.h"
#include "messages.h"
#include "parser.h"

namespace ytdlp_gui {

struct DownloadOptions {
    std::wstring url;
    std::wstring outputDir;             // L"%USERPROFILE%\\Videos\\yt-dlp-gui" by default
    Quality      quality = Quality::Best;
    bool         audioOnlyMp3 = false;  // -x --audio-format mp3
    bool         playlist = false;      // -i --yes-playlist
    bool         audioOnly = false;     // audio stream as-is, no re-encode
    std::wstring formatId;              // explicit format_id when non-empty
    std::wstring ytdlpPath = L"yt-dlp"; // full path, or just "yt-dlp" for PATH
    bool ffmpegAvailable = true;        // false: fall back to non-merging formats
};

class Downloader {
public:
    Downloader() = default;
    ~Downloader() { stop(); }

    // Starts an asynchronous download. Returns false if already busy.
    bool start(const DownloadOptions& opts, HWND hwnd);

    // Starts `yt-dlp -J` to fetch the available formats of a URL.
    // Returns false if already busy. On completion the GUI receives
    // WM_APP_FORMATS with a VideoInfo* (wParam), null on failure.
    bool fetchFormats(const std::wstring& url, const std::wstring& ytdlpPath,
                      HWND hwnd);

    // Reads a link-shared Google Drive folder (or a single Drive file) with
    // an API key. Posts WM_APP_DRIVE with a DriveFetchResult*.
    bool fetchDrive(const DriveRef& ref, const std::wstring& apiKey, HWND hwnd);

    // Streams a direct URL (e.g. a Drive media link) straight to disk.
    bool startUrlDownload(const std::wstring& url, const std::wstring& destPath,
                          HWND hwnd);

    // Requests cancellation (kills the whole yt-dlp process tree) and
    // joins the worker thread.
    void stop();

    bool running() const { return running_.load(); }

    // Sentinel values for ProgressInfo::etaSec in WM_APP_DONE messages.
    static constexpr double ETA_FAILED    = -2.0;
    static constexpr double ETA_SUCCESS   = -3.0;
    static constexpr double ETA_CANCELLED = -4.0;

private:
    void run(DownloadOptions opts, HWND hwnd);
    void runFetch(std::wstring url, std::wstring ytdlpPath, HWND hwnd);
    void runFetchDrive(std::string id, bool folder, std::wstring apiKey, HWND hwnd);
    void runUrl(std::wstring url, std::wstring destPath, HWND hwnd);
    // Joins the previous worker; a finished thread object is still
    // "joinable", and assigning to it would call std::terminate().
    void joinWorker();
    // Kills the live yt-dlp process tree (yt-dlp + ffmpeg children).
    void killChildTree();

    std::thread         worker_;
    std::atomic<bool>   running_{false};
    std::atomic<bool>   cancelRequested_{false};
    std::mutex          childMx_;   // guards child_
    HANDLE              child_ = nullptr;
};

// Builds the full yt-dlp argument list for the given options.
// Exposed for testing / logging.
std::wstring buildArgs(const DownloadOptions& opts);

} // namespace ytdlp_gui
