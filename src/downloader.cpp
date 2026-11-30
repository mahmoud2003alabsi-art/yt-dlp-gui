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

#include <string>
#include <vector>

namespace ytdlp_gui {
namespace {

// Quotes one argument for a CreateProcessW command line (not a shell).
std::wstring quoteArg(const std::wstring& arg) {
    if (arg.empty()) return L"\"\"";
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (char16_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
            out += c;
            continue;
        }
        if (c == L'"') {
            // 2n+1 backslashes before a quote, then the escaped quote
            // (n of them are already in `out`).
            out.append(backslashes + 1, L'\\');
            out += L'"';
        }
        backslashes = 0;
        out += c;
    }
    // Trailing backslashes must be doubled so the closing quote is not
    // escaped by them (only matters for paths, e.g. "C:\dir\").
    out.append(backslashes, L'\\');
    out += L'"';
    return out;
}

// Expands %USERPROFILE%-style env vars into a real path.
std::wstring expandEnv(const std::wstring& s) {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = ExpandEnvironmentStringsW(s.c_str(), buf, MAX_PATH * 4);
    if (n == 0 || n > MAX_PATH * 4) return s;
    return std::wstring(buf);
}

void postLog(HWND hwnd, const std::string& utf8Line) {
    auto* m = new std::string(utf8Line);
    PostMessageW(hwnd, WM_APP_LOG, reinterpret_cast<WPARAM>(m), 0);
}

void postDone(HWND hwnd, double sentinel, DWORD exitCode) {
    auto* p = new ProgressInfo{};
    p->percent = (sentinel == Downloader::ETA_SUCCESS) ? 100.0 : 0.0;
    p->etaSec = sentinel;
    PostMessageW(hwnd, WM_APP_DONE, reinterpret_cast<WPARAM>(p), (LPARAM)exitCode);
}

void postFormatsFailure(HWND hwnd, LPARAM reason) {
    PostMessageW(hwnd, WM_APP_FORMATS, 0, reason);
}

// Reads the whole pipe into one string (used for `yt-dlp -J`).
std::string readAll(HANDLE h) {
    std::string out;
    char buf[8192];
    DWORD n = 0;
    while (ReadFile(h, buf, sizeof buf, &n, nullptr) && n > 0)
        out.append(buf, n);
    return out;
}

// Splits a pipe into lines and calls onLine for each one. Handles both
// "\n" and "\r\n" line endings, and flushes a final unterminated line.
template <typename F>
void readLines(HANDLE h, F onLine) {
    std::string buf;
    char chunk[4096];
    DWORD n = 0;
    while (ReadFile(h, chunk, sizeof chunk, &n, nullptr) && n > 0) {
        buf.append(chunk, n);
        size_t pos;
        while ((pos = buf.find('\n')) != std::string::npos) {
            std::string line = buf.substr(0, pos);
            buf.erase(0, pos + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            onLine(line);
        }
        // Never let one pathological line grow without bound.
        if (buf.size() > (1u << 20)) {
            onLine(buf);
            buf.clear();
        }
    }
    if (!buf.empty()) onLine(buf);
}

// A readable NUL device for the child's stdin: yt-dlp must never wait
// for keyboard input in a background process.
HANDLE openNulDevice() {
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    return CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       &sa, OPEN_EXISTING, 0, nullptr);
}

struct ChildProcess {
    HANDLE outRead = nullptr;
    HANDLE errRead = nullptr;
    PROCESS_INFORMATION pi{};
    DWORD error = 0;
};

// Spawns `cmd` with stdout/stderr on two anonymous pipes.
bool spawn(const std::wstring& cmd, ChildProcess& c) {
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE outW = nullptr, outR = nullptr, errW = nullptr, errR = nullptr;

    if (!CreatePipe(&outR, &outW, &sa, 0)) { c.error = GetLastError(); return false; }
    if (!CreatePipe(&errR, &errW, &sa, 0)) {
        c.error = GetLastError();
        CloseHandle(outR); CloseHandle(outW);
        return false;
    }
    // Our read ends must not be inherited by the child.
    SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errR, HANDLE_FLAG_INHERIT, 0);

    HANDLE nul = openNulDevice();

    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = outW;
    si.hStdError  = errW;
    si.hStdInput  = nul;

    std::wstring mutableCmd = cmd; // CreateProcessW may modify the buffer
    BOOL ok = CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &c.pi);
    c.error = ok ? 0 : GetLastError();

    if (nul) CloseHandle(nul);
    // The parent must close its copies of the write ends, otherwise
    // ReadFile never sees EOF after the child exits.
    CloseHandle(outW);
    CloseHandle(errW);

    if (!ok) {
        CloseHandle(outR);
        CloseHandle(errR);
        return false;
    }
    c.outRead = outR;
    c.errRead = errR;
    return true;
}

// Kills the whole process tree (yt-dlp may have an ffmpeg child).
void killTree(DWORD pid) {
    if (!pid) return;
    std::wstring cmd = L"taskkill /T /F /PID " + std::to_wstring(pid);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring full = L"cmd.exe /c " + cmd;
    if (CreateProcessW(nullptr, full.data(), nullptr, nullptr, FALSE,
                       CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

} // namespace

// ---- executable discovery ----------------------------------------------

std::wstring executableDir() {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 4);
    if (n == 0 || n >= MAX_PATH * 4) return L"";
    std::wstring p(buf, n);
    size_t slash = p.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L"";
    return p.substr(0, slash);
}

std::wstring findExecutable(const std::wstring& baseName) {
    if (baseName.empty()) return L"";
    // 1) next to the EXE — the portable "drop yt-dlp.exe beside the app" case
    const std::wstring dir = executableDir();
    if (!dir.empty()) {
        const std::wstring candidates[] = {
            dir + L"\\" + baseName + L".exe",
            dir + L"\\" + baseName
        };
        for (const std::wstring& cand : candidates) {
            DWORD attr = GetFileAttributesW(cand.c_str());
            if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY))
                return cand;
        }
    }
    // 2) PATH (and the other standard search locations)
    wchar_t found[MAX_PATH * 4];
    if (SearchPathW(nullptr, baseName.c_str(), L".exe", MAX_PATH * 4, found, nullptr))
        return found;
    return L"";
}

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
    args.push_back(expandEnv(dir));
    args.push_back(L"-o");
    args.push_back(L"%(title)s [%(id)s].%(ext)s");

    const bool explicitId = !opts.formatId.empty();

    if (opts.audioOnlyMp3) {
        // Re-encode to MP3.
        args.push_back(L"-x");
        args.push_back(L"--audio-format");
        args.push_back(L"mp3");
        args.push_back(L"--audio-quality");
        args.push_back(L"0");
        args.push_back(L"-f");
        args.push_back(explicitId ? opts.formatId : std::wstring(L"bestaudio/best"));
    } else if (opts.audioOnly) {
        // Audio-only row: keep the stream exactly as offered (m4a/webm).
        args.push_back(L"-f");
        args.push_back(explicitId ? opts.formatId : std::wstring(L"bestaudio/best"));
    } else if (explicitId) {
        // Video row: pair the chosen video stream with the best audio.
        args.push_back(L"-f");
        args.push_back(opts.formatId + L"+bestaudio/" + opts.formatId);
        args.push_back(L"--merge-output-format");
        args.push_back(L"mp4/mkv");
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
        cmd += quoteArg(args[i]);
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
    killTree(pid);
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
    const std::wstring exe = expandEnv(
        opts.ytdlpPath.empty() ? std::wstring(L"yt-dlp") : opts.ytdlpPath);
    const std::wstring cmd = L"\"" + exe + L"\" " + buildArgs(opts);

    ChildProcess c;
    if (!spawn(cmd, c)) {
        const std::string msg = (c.error == ERROR_FILE_NOT_FOUND)
            ? "yt-dlp not found. Put yt-dlp.exe next to this app or in PATH."
            : "Failed to start yt-dlp (CreateProcess error " +
              std::to_string(c.error) + ").";
        postLog(hwnd, "[error] " + msg);
        postDone(hwnd, ETA_FAILED, 1);
        running_ = false;
        return;
    }

    {
        std::lock_guard<std::mutex> lk(childMx_);
        child_ = c.pi.hProcess;
    }
    // Cancellation may have arrived between start() and CreateProcess.
    if (cancelRequested_.load()) killTree(c.pi.dwProcessId);

    std::thread errThread([hwnd, pipe = c.errRead]() {
        readLines(pipe, [hwnd](const std::string& line) {
            if (!line.empty()) postLog(hwnd, line);
        });
    });

    ULONGLONG lastProgressPost = 0;
    readLines(c.outRead, [&](const std::string& line) {
        auto info = parseProgressLine(line);
        if (info) {
            const ULONGLONG now = GetTickCount64();
            // ~8 updates per second is plenty for a progress bar; the
            // 100% line is always forwarded.
            if (now - lastProgressPost >= 120 || info->percent >= 99.9) {
                lastProgressPost = now;
                auto* p = new ProgressInfo(*info);
                PostMessageW(hwnd, WM_APP_PROGRESS, reinterpret_cast<WPARAM>(p), 0);
            }
        } else if (!line.empty()) {
            postLog(hwnd, line);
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
    const std::wstring exe = expandEnv(
        ytdlpPath.empty() ? std::wstring(L"yt-dlp") : ytdlpPath);
    const std::wstring cmd = L"\"" + exe + L"\" --color no --newline "
                             L"-J --no-playlist " + quoteArg(url);

    ChildProcess c;
    if (!spawn(cmd, c)) {
        postLog(hwnd, c.error == ERROR_FILE_NOT_FOUND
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
    if (cancelRequested_.load()) killTree(c.pi.dwProcessId);

    std::thread errThread([hwnd, pipe = c.errRead]() {
        readLines(pipe, [hwnd](const std::string& line) {
            if (!line.empty()) postLog(hwnd, line);
        });
    });

    const std::string json = readAll(c.outRead);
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
        // Non-zero exit: bad URL, network error, unsupported site...
        postFormatsFailure(hwnd, 0);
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
    PostMessageW(hwnd, WM_APP_FORMATS, reinterpret_cast<WPARAM>(info), 0);
    running_ = false;
}

} // namespace ytdlp_gui
