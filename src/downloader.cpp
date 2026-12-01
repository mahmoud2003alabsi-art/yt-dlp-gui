// ============================================================
//  downloader.cpp — runs yt-dlp, captures stdout/stderr through
//  two pipes, parses progress lines and posts them to the GUI.
//
//  Design notes
//  ------------
//  * stdout and stderr are captured on separate pipes: stderr is
//    drained by its own thread, so a chatty yt-dlp can never block
//    the reader (and never corrupts the `-J` JSON on stdout).
//  * Progress messages are throttled (~8 per second): yt-dlp can
//    emit thousands of lines per second on fragmented streams.
//  * Cancelling is race-free: cancelRequested_ is always set, and
//    a worker that sees it after CreateProcess kills the child at
//    once instead of downloading the whole file.
// ============================================================
#include "downloader.h"

#include <cctype>
#include <memory>

#include "http.h"
#include "proc.h"

#include <string>
#include <vector>

namespace ytdlp_gui {
namespace {
void postDone(HWND hwnd, double sentinel, DWORD exitCode) {
    auto* p = new ProgressInfo{};
    p->percent = (sentinel == Downloader::ETA_SUCCESS) ? 100.0 : 0.0;
    p->etaSec = sentinel;
    if (!PostMessageW(hwnd, WM_APP_DONE, reinterpret_cast<WPARAM>(p),
                      (LPARAM)exitCode))
        delete p;   // the GUI thread owns the object once the post succeeds
} // NOSONAR(cpp:S3584): WM_APP_DONE hands p to the window procedure, which deletes it

void postFormatsFailure(HWND hwnd, LPARAM reason) {
    PostMessageW(hwnd, WM_APP_FORMATS, 0, reason);
}

} // namespace

// ---- command line -------------------------------------------------------

std::wstring buildArgs(const DownloadOptions& opts) {
    std::vector<std::wstring> args;
    args.push_back(L"--newline");     // one progress update per line
    args.push_back(L"--color");
    args.push_back(L"no");
    args.push_back(L"--progress");
    args.push_back(L"--retries");
    args.push_back(L"5");

    std::wstring dir = opts.outputDir.empty()
        ? std::wstring(L"%USERPROFILE%\\Videos\\yt-dlp-gui")
        : opts.outputDir;
    args.push_back(L"-P");
    args.push_back(proc::expandEnv(dir));
    args.push_back(L"-o");
    args.push_back(L"%(title)s [%(id)s].%(ext)s");

    const bool explicitId = !opts.formatId.empty();
    // Without ffmpeg nothing can be merged or re-encoded, so in that case we
    // ask for a single ready-made file instead of failing.
    const bool canMerge = opts.ffmpegAvailable;

    if (opts.audioOnlyMp3 && canMerge) {
        // Re-encode to MP3.
        args.push_back(L"-x");
        args.push_back(L"--audio-format");
        args.push_back(L"mp3");
        args.push_back(L"--audio-quality");
        args.push_back(L"0");
        args.push_back(L"-f");
        args.push_back(explicitId ? opts.formatId : std::wstring(L"bestaudio/best"));
    } else if (opts.audioOnly || opts.audioOnlyMp3) {
        // Audio-only row (also the MP3 row when ffmpeg is missing): keep the
        // stream exactly as offered (m4a/webm).
        args.push_back(L"-f");
        args.push_back(explicitId ? opts.formatId : std::wstring(L"bestaudio/best"));
    } else if (explicitId && canMerge) {
        // Video row: pair the chosen video stream with the best audio.
        args.push_back(L"-f");
        args.push_back(opts.formatId + L"+bestaudio/" + opts.formatId);
        args.push_back(L"--merge-output-format");
        args.push_back(L"mp4/mkv");
    } else if (!canMerge) {
        // Single progressive stream: no merge, no ffmpeg needed.
        args.push_back(L"-f");
        args.push_back(L"best");
    } else {
        args.push_back(L"-f");
        std::wstring sel;
        for (char c : formatSelectorFor(opts.quality)) sel += (wchar_t)c;
        args.push_back(sel);
        if (opts.quality != Quality::AudioOnly) {
            args.push_back(L"--merge-output-format");
            args.push_back(L"mp4/mkv");
        }
    }

    if (opts.playlist) {
        args.push_back(L"--yes-playlist");
        args.push_back(L"-i"); // skip broken entries, keep going
    } else {
        args.push_back(L"--no-playlist");
    }
    args.push_back(opts.url);

    std::wstring cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) cmd += L" ";
        cmd += proc::quoteArg(args[i]);
    }
    return cmd;
}

// ---- Downloader ---------------------------------------------------------

void Downloader::joinWorker() {
    if (worker_.joinable()) worker_.join();
}

void Downloader::killChildTree() {
    HANDLE h = nullptr;
    {
        std::lock_guard<std::mutex> lk(childMx_);
        if (child_) {
            DuplicateHandle(GetCurrentProcess(), child_, GetCurrentProcess(), &h,
                            PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION,
                            FALSE, 0);
        }
    }
    if (!h) return;
    DWORD pid = GetProcessId(h);
    CloseHandle(h);
    proc::killTree(pid);
}

bool Downloader::start(const DownloadOptions& opts, HWND hwnd) {
    if (running_.load()) return false; // already busy
    joinWorker(); // reap a previous run: a finished std::thread stays joinable
    if (running_.exchange(true)) return false;
    cancelRequested_ = false;
    worker_ = std::thread([this, opts, hwnd]() { run(opts, hwnd); });
    return true;
}

bool Downloader::fetchFormats(const std::wstring& url, const std::wstring& ytdlpPath,
                              HWND hwnd) {
    if (running_.load()) return false; // already busy
    joinWorker();
    if (running_.exchange(true)) return false;
    cancelRequested_ = false;
    worker_ = std::thread([this, url, ytdlpPath, hwnd]() {
        runFetch(url, ytdlpPath, hwnd);
    });
    return true;
}

void Downloader::stop() {
    cancelRequested_ = true;
    killChildTree();
    joinWorker();
    running_ = false;
}

void Downloader::run(DownloadOptions opts, HWND hwnd) {
    const std::wstring exe = proc::expandEnv(
        opts.ytdlpPath.empty() ? std::wstring(L"yt-dlp") : opts.ytdlpPath);
    const std::wstring cmd = L"\"" + exe + L"\" " + buildArgs(opts);

    proc::ChildProcess c;
    if (!proc::spawn(cmd, c)) {
        const std::string msg = (c.error == ERROR_FILE_NOT_FOUND)
            ? "yt-dlp not found. Put yt-dlp.exe next to this app or in PATH."
            : "Failed to start yt-dlp (CreateProcess error " +
              std::to_string(c.error) + ").";
        proc::postLog(hwnd, "[error] " + msg);
        postDone(hwnd, ETA_FAILED, 1);
        running_ = false;
        return;
    }

    {
        std::lock_guard<std::mutex> lk(childMx_);
        child_ = c.pi.hProcess;
    }
    // Cancellation may have arrived between start() and CreateProcess.
    if (cancelRequested_.load()) proc::killTree(c.pi.dwProcessId);

    std::thread errThread([hwnd, pipe = c.errRead]() {
        proc::readLines(pipe, [hwnd](const std::string& line) {
            if (!line.empty()) proc::postLog(hwnd, line);
        });
    });

    ULONGLONG lastProgressPost = 0;
    proc::readLines(c.outRead, [&](const std::string& line) {
        auto info = parseProgressLine(line);
        if (info) {
            const ULONGLONG now = GetTickCount64();
            // ~8 updates per second is plenty for a progress bar; the
            // 100% line is always forwarded.
            if (now - lastProgressPost >= 120 || info->percent >= 99.9) {
                lastProgressPost = now;
                auto* p = new ProgressInfo(*info);
                if (!PostMessageW(hwnd, WM_APP_PROGRESS,
                                  reinterpret_cast<WPARAM>(p), 0))
                    delete p;
            } // NOSONAR(cpp:S3584): WM_APP_PROGRESS hands p to the window procedure
        } else if (!line.empty()) {
            proc::postLog(hwnd, line);
        }
    });
    errThread.join();

    WaitForSingleObject(c.pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(c.pi.hProcess, &code);

    {
        std::lock_guard<std::mutex> lk(childMx_);
        child_ = nullptr;
    }
    CloseHandle(c.pi.hThread);
    CloseHandle(c.pi.hProcess);
    CloseHandle(c.outRead);
    CloseHandle(c.errRead);

    if (cancelRequested_.load())      postDone(hwnd, ETA_CANCELLED, code);
    else if (code == 0)               postDone(hwnd, ETA_SUCCESS, code);
    else                              postDone(hwnd, ETA_FAILED, code);
    running_ = false;
}

// ---- fetchFormats: `yt-dlp -J --no-playlist <url>` ---------------------
// stdout carries pure JSON (stderr is read on its own thread and shown
// in the log), so a stray warning can no longer break the parse.
void Downloader::runFetch(std::wstring url, std::wstring ytdlpPath, HWND hwnd) {
    const std::wstring exe = proc::expandEnv(
        ytdlpPath.empty() ? std::wstring(L"yt-dlp") : ytdlpPath);
    const std::wstring cmd = L"\"" + exe + L"\" --color no --newline "
                             L"-J --no-playlist " + proc::quoteArg(url);

    proc::ChildProcess c;
    if (!proc::spawn(cmd, c)) {
        proc::postLog(hwnd, c.error == ERROR_FILE_NOT_FOUND
            ? "[error] yt-dlp not found (looked next to the app and in PATH)"
            : "[error] failed to start yt-dlp (error " +
              std::to_string(c.error) + ")");
        postFormatsFailure(hwnd, 3);
        running_ = false;
        return;
    }

    {
        std::lock_guard<std::mutex> lk(childMx_);
        child_ = c.pi.hProcess;
    }
    if (cancelRequested_.load()) proc::killTree(c.pi.dwProcessId);

    std::thread errThread([hwnd, pipe = c.errRead]() {
        proc::readLines(pipe, [hwnd](const std::string& line) {
            if (!line.empty()) proc::postLog(hwnd, line);
        });
    });

    const std::string json = proc::readAll(c.outRead);
    errThread.join();

    WaitForSingleObject(c.pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(c.pi.hProcess, &code);

    {
        std::lock_guard<std::mutex> lk(childMx_);
        child_ = nullptr;
    }
    CloseHandle(c.pi.hThread);
    CloseHandle(c.pi.hProcess);
    CloseHandle(c.outRead);
    CloseHandle(c.errRead);

    if (cancelRequested_.load() || code != 0) {
        // 4 = the user pressed Cancel; anything else is a real failure
        // (bad URL, network error, unsupported site...).
        postFormatsFailure(hwnd, cancelRequested_.load() ? 4 : 0);
        running_ = false;
        return;
    }

    auto* info = new VideoInfo();
    if (!parseVideoInfoJson(json, *info) || info->formats.empty()) {
        // A playlist dump starts with '[' — tell the user clearly.
        size_t first = json.find_first_not_of(" \t\r\n");
        const bool isPlaylist = first != std::string::npos && json[first] == '[';
        delete info;
        postFormatsFailure(hwnd, isPlaylist ? 2 : 1);
        running_ = false;
        return;
    }
    if (!PostMessageW(hwnd, WM_APP_FORMATS, reinterpret_cast<WPARAM>(info), 0))
        delete info;
    running_ = false;
}

// ---- Google Drive ------------------------------------------------------
namespace {

std::string narrowAscii(const std::wstring& w) {
    std::string s;
    s.reserve(w.size());
    for (wchar_t c : w) s += (c < 128) ? static_cast<char>(c) : '?';
    return s;
}

std::wstring widenAscii(const std::string& s) {
    std::wstring w;
    w.reserve(s.size());
    for (char c : s) w += static_cast<wchar_t>(static_cast<unsigned char>(c));
    return w;
}

// True when a freshly written file starts with an HTML document marker.
bool looksLikeHtmlFile(const std::wstring& path) {
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    char head[80] = {};
    DWORD got = 0;
    const BOOL ok = ReadFile(h, head, sizeof(head) - 1, &got, nullptr);
    CloseHandle(h);
    if (!ok || got == 0) return false;
    std::string s(head, static_cast<size_t>(got));
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return false;
    s = s.substr(b);
    return s.rfind("<!doctype", 0) == 0 || s.rfind("<html", 0) == 0;
}

// Post from a worker thread; the window procedure owns the payload.
// Ownership only leaves the unique_ptr once the message is really queued,
// so a failed PostMessage cannot leak (and the analyser can see that).
template <typename T>
void postOwned(HWND hwnd, UINT msg, T* payload, LPARAM extra = 0) {
    std::unique_ptr<T> owned(payload);
    if (PostMessageW(hwnd, msg, reinterpret_cast<WPARAM>(owned.get()), extra))
        owned.release(); // handed over to the window procedure
}

} // namespace

bool Downloader::fetchDrive(const DriveRef& ref, HWND hwnd) {
    if (running_.load()) return false;
    joinWorker();
    if (running_.exchange(true)) return false;
    cancelRequested_ = false;
    const bool folder = ref.kind == DriveRef::Kind::Folder;
    worker_ = std::thread([this, id = ref.id, folder, hwnd]() {
        runFetchDrive(id, folder, hwnd);
    });
    return true;
}

// Reads the public folder page. Google serves the file list inside the page
// itself, so no API key, no OAuth and no account are involved: this is the
// same request a browser makes when you open the shared link.
void Downloader::runFetchDrive(std::string id, bool folder, HWND hwnd) {
    auto* result = new DriveFetchResult();

    if (!folder) {
        const http::Response r = http::getText(widenAscii(driveFilePageUrl(id)));
        DriveFile f;
        if (!r.ok) {
            result->error = r.error;
        } else if (!parseDriveFileHtml(r.body, id, f)) {
            result->httpStatus = r.status;
            if (r.status == 404) result->error = L"الملف غير موجود أو الرابط غير صحيح";
            else if (r.status == 200) result->error = L"لم أتمكّن من قراءة اسم الملف من الصفحة";
            else result->error = L"Google رفض الطلب (رمز " + std::to_wstring(r.status) + L")";
        } else {
            result->files.push_back(std::move(f));
        }
        postOwned(hwnd, WM_APP_DRIVE, result);
        running_ = false;
        return;
    }

    // 1) the folder page itself: names, types and sizes, but only the first
    //    batch of files;
    // 2) the very light embedded view: every file in the folder, names only.
    // Merging both gives the most complete list Google is willing to show
    // without credentials.
    std::vector<DriveFile> merged;
    const std::string pages[] = {driveFolderPageUrl(id), driveEmbeddedFolderUrl(id)};
    for (const std::string& pageUrl : pages) {
        if (cancelRequested_.load()) break;
        const http::Response r = http::getText(widenAscii(pageUrl));
        if (!r.ok) {
            if (result->error.empty()) result->error = r.error;
            continue;
        }
        if (r.status == 404) result->httpStatus = 404;
        if (r.status != 200) continue;
        std::vector<DriveFile> files;
        parseDriveFolderHtml(r.body, files);
        for (auto& f : files) {
            bool seen = false;
            for (const auto& m : merged)
                if (m.id == f.id) { seen = true; break; }
            if (!seen) merged.push_back(std::move(f));
        }
    }
    if (!merged.empty()) result->error.clear();
    result->files = std::move(merged);

    if (cancelRequested_.load()) {
        delete result;
        running_ = false;
        return;
    }
    postOwned(hwnd, WM_APP_DRIVE, result);
    running_ = false;  // NOSONAR(cpp:S3584): the payload was handed to the window procedure by postOwned above
}

bool Downloader::startUrlDownload(const std::wstring& url, const std::wstring& destPath,
                                  HWND hwnd) {
    if (running_.load()) return false;
    joinWorker();
    if (running_.exchange(true)) return false;
    cancelRequested_ = false;
    worker_ = std::thread([this, url, destPath, hwnd]() {
        runUrl(url, destPath, hwnd);
    });
    return true;
}

void Downloader::runUrl(std::wstring url, std::wstring destPath, HWND hwnd) {
    auto progress = [hwnd](long long got, long long total) {
        auto* p = new ProgressInfo{};
        p->downloaded = got;
        p->totalSize = total;
        p->percent = total > 0 ? (static_cast<double>(got) * 100.0 / static_cast<double>(total))
                               : -1.0;   // -1 = length unknown
        postOwned(hwnd, WM_APP_PROGRESS, p);
    };  // NOSONAR(cpp:S3584): postOwned hands the payload to the window procedure

    http::DownloadResult r =
        http::downloadToFile(url, destPath, progress, cancelRequested_);

    // Google sometimes answers with an HTML page ("can't scan this file")
    // instead of the bytes; never keep that as if it were the video.
    if (r.ok && looksLikeHtmlFile(destPath)) {
        DeleteFileW(destPath.c_str());
        r.ok = false;
        r.error = L"Google أعاد صفحة تحذير بدل الفيديو — افتح الرابط في المتصفح "
                  L"ونزّل الملف مباشرة مرة واحدة، ثم أعد المحاولة";
    }

    if (r.cancelled)      postDone(hwnd, ETA_CANCELLED, 0);
    else if (r.ok)        postDone(hwnd, ETA_SUCCESS, 0);
    else {
        proc::postLog(hwnd, "[error] drive download failed: " + narrowAscii(r.error));
        postDone(hwnd, ETA_FAILED, 1);
    }
    running_ = false;
}

} // namespace ytdlp_gui
