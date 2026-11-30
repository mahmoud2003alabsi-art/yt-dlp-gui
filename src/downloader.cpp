// ============================================================
//  downloader.cpp — runs yt-dlp, captures stdout via a pipe,
//  parses progress lines and posts them to the GUI thread.
// ============================================================
#include "downloader.h"

#include <vector>

namespace ytdlp_gui {
namespace {

// Quotes one argument for CreateProcessW command line (not shell!).
std::wstring quoteArg(const std::wstring& arg) {
    std::wstring out = L"\"";
    for (size_t i = 0; i < arg.size(); ++i) {
        size_t backslashes = 0;
        while (i < arg.size() && arg[i] == L'\\') { ++backslashes; ++i; }
        if (i < arg.size() && arg[i] == L'"') {
            // 2n+1 backslashes before a quote, then the escaped quote
            out.append(backslashes * 2 + 1, L'\\');
            out += L'"';
        } else {
            out.append(backslashes, L'\\');
            if (i < arg.size()) out += arg[i];
        }
    }
    // trailing backslashes must be doubled
    size_t trailing = out.size();
    size_t count = 0;
    while (trailing > 1 && out[trailing - 1] == L'\\') { ++count; --trailing; }
    // (only paths end with backslash; keep it simple and correct)
    if (count > 0) out.append(count, L'\\');
    out += L"\"";
    return out;
}

// Expands %USERPROFILE%-style env vars into a real path.
std::wstring expandEnv(const std::wstring& s) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = ExpandEnvironmentStringsW(s.c_str(), buf, MAX_PATH * 2);
    if (n == 0 || n > MAX_PATH * 2) return s;
    return std::wstring(buf);
}

} // namespace

std::wstring buildArgs(const DownloadOptions& opts) {
    std::vector<std::wstring> args;
    args.push_back(L"--newline");          // one progress line per update
    args.push_back(L"--no-colors");
    args.push_back(L"--progress");
    args.push_back(L"--restrict-filenames"); // ASCII-safe file names
    args.push_back(L"-P");
    args.push_back(expandEnv(opts.outputDir));
    args.push_back(L"-o");
    args.push_back(L"%(title)s [%(id)s].%(ext)s");

    if (opts.audioOnlyMp3) {
        args.push_back(L"-x");
        args.push_back(L"--audio-format");
        args.push_back(L"mp3");
        args.push_back(L"--audio-quality");
        args.push_back(L"0");
        // Explicit format id wins (e.g. a specific m4a stream).
        if (!opts.formatId.empty()) {
            args.push_back(L"-f");
            args.push_back(opts.formatId);
        }
    } else if (!opts.formatId.empty()) {
        // Explicit format picked from the available-qualities list:
        // "id+bestaudio" gives the best matching audio for video-only
        // streams, and plain "id" for already-merged formats.
        args.push_back(L"-f");
        args.push_back(opts.formatId + L"+bestaudio/" + opts.formatId);
        args.push_back(L"--merge-output-format");
        args.push_back(L"mp4");
    } else {
        args.push_back(L"-f");
        std::wstring sel;
        for (char c : formatSelectorFor(opts.quality)) sel += (wchar_t)c;
        args.push_back(sel);
        args.push_back(L"--merge-output-format");
        args.push_back(L"mp4");
    }
    if (opts.playlist) {
        args.push_back(L"--yes-playlist");
        args.push_back(L"-i");                 // skip errors, keep going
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

bool Downloader::start(const DownloadOptions& opts, HWND hwnd) {
    if (running_.exchange(true)) return false; // already busy

    cancelRequested_ = false;
    worker_ = std::thread([this, opts, hwnd]() { run(opts, hwnd); });
    return true;
}

bool Downloader::fetchFormats(const std::wstring& url, HWND hwnd) {
    if (running_.exchange(true)) return false; // already busy

    cancelRequested_ = false;
    worker_ = std::thread([this, url, hwnd]() { runFetch(url, hwnd); });
    return true;
}

void Downloader::stop() {
    if (child_) {
        cancelRequested_ = true;
        // Kill the whole process tree (yt-dlp may spawn ffmpeg children).
        DWORD pid = GetProcessId(child_);
        if (pid) {
            // taskkill /T /F is the simplest reliable tree-kill on Windows.
            std::wstring cmd = L"taskkill /T /F /PID " + std::to_wstring(pid);
            STARTUPINFOW si{}; si.cb = sizeof si;
            PROCESS_INFORMATION pi{};
            std::wstring full = L"cmd.exe /c " + cmd;
            if (CreateProcessW(nullptr, full.data(), nullptr, nullptr, FALSE,
                               CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                WaitForSingleObject(pi.hProcess, 5000);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        }
    }
    if (worker_.joinable()) worker_.join();
    running_ = false;
}

void Downloader::run(DownloadOptions opts, HWND hwnd) {
    SECURITY_ATTRIBUTES sa{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };

    HANDLE outRead = nullptr, outWrite = nullptr;
    if (!CreatePipe(&outRead, &outWrite, &sa, 0)) {
        running_ = false;
        return;
    }
    // The child's stdout handle must not be inherited by us.
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = outWrite;
    si.hStdError  = outWrite;   // yt-dlp logs errors to stderr
    si.hStdInput  = nullptr;

    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + expandEnv(opts.ytdlpPath) + L"\" " + buildArgs(opts);

    BOOL ok = CreateProcessW(
        nullptr, cmd.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);

    // The parent must close its copy of the write end, otherwise
    // ReadFile never returns EOF after the child exits.
    CloseHandle(outWrite);

    if (!ok) {
        CloseHandle(outRead);
        DWORD err = GetLastError();
        std::string msg = (err == ERROR_FILE_NOT_FOUND)
            ? "yt-dlp not found. Install it and make sure it is in PATH."
            : "Failed to start yt-dlp (CreateProcess error " + std::to_string(err) + ").";
        // Report as a log line + done-with-failure.
        {
            std::string* m = new std::string("[error] " + msg);
            PostMessageW(hwnd, WM_APP_LOG, reinterpret_cast<WPARAM>(m), 0);
        }
        {
            ProgressInfo* p = new ProgressInfo{};
            p->etaSec = ETA_FAILED; // sentinel: failure
            PostMessageW(hwnd, WM_APP_DONE, reinterpret_cast<WPARAM>(p), 1);
        }
        running_ = false;
        return;
    }

    child_ = pi.hProcess;

    // ---- read child stdout line by line --------------------------------
    std::string buf;
    char chunk[4096];
    DWORD n = 0;
    while (ReadFile(outRead, chunk, sizeof chunk, &n, nullptr) && n > 0) {
        buf.append(chunk, n);
        size_t pos;
        while ((pos = buf.find('\n')) != std::string::npos) {
            std::string line = buf.substr(0, pos);
            buf.erase(0, pos + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();

            auto info = parseProgressLine(line);
            if (info) {
                ProgressInfo* p = new ProgressInfo(*info);
                PostMessageW(hwnd, WM_APP_PROGRESS,
                             reinterpret_cast<WPARAM>(p), 0);
            } else if (!line.empty()) {
                std::string* m = new std::string(line);
                PostMessageW(hwnd, WM_APP_LOG, reinterpret_cast<WPARAM>(m), 0);
            }
        }
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(outRead);
    child_ = nullptr;

    ProgressInfo* p = new ProgressInfo{};
    p->percent = 100.0;
    if (cancelRequested_.load())   p->etaSec = ETA_CANCELLED;
    else if (code == 0)            p->etaSec = ETA_SUCCESS;
    else                           p->etaSec = ETA_FAILED;
    PostMessageW(hwnd, WM_APP_DONE, reinterpret_cast<WPARAM>(p), code);
    running_ = false;
}

// ---- fetchFormats: `yt-dlp -J --no-playlist <url>` ---------------------
// Captures the whole JSON dump into one string, parses it and posts
// WM_APP_FORMATS with a VideoInfo* (or nullptr on any failure).
void Downloader::runFetch(std::wstring url, HWND hwnd) {
    SECURITY_ATTRIBUTES sa{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };

    HANDLE outRead = nullptr, outWrite = nullptr;
    if (!CreatePipe(&outRead, &outWrite, &sa, 0)) {
        PostMessageW(hwnd, WM_APP_FORMATS, 0, 0);
        running_ = false;
        return;
    }
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = outWrite;
    si.hStdError  = outWrite;
    si.hStdInput  = nullptr;

    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + expandEnv(L"yt-dlp") +
        L"\" --newline --no-colors -J --no-playlist " + quoteArg(url);

    BOOL ok = CreateProcessW(
        nullptr, cmd.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(outWrite);

    if (!ok) {
        CloseHandle(outRead);
        PostMessageW(hwnd, WM_APP_FORMATS, 0, 0);
        running_ = false;
        return;
    }

    child_ = pi.hProcess;

    // Read the entire JSON document from stdout.
    std::string json;
    char chunk[8192];
    DWORD n = 0;
    while (ReadFile(outRead, chunk, sizeof chunk, &n, nullptr) && n > 0)
        json.append(chunk, n);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(outRead);
    child_ = nullptr;

    if (code != 0) {
        // Non-zero exit: bad URL, network error, or missing yt-dlp.
        PostMessageW(hwnd, WM_APP_FORMATS, 0, (LPARAM)code);
        running_ = false;
        return;
    }

    VideoInfo* info = new VideoInfo();
    if (!parseVideoInfoJson(json, *info) || info->formats.empty()) {
        delete info;
        PostMessageW(hwnd, WM_APP_FORMATS, 0, 1);
        running_ = false;
        return;
    }
    PostMessageW(hwnd, WM_APP_FORMATS, reinterpret_cast<WPARAM>(info), 0);
    running_ = false;
}

} // namespace ytdlp_gui
