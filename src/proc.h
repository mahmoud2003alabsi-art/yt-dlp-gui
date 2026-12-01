#pragma once
// ============================================================
//  proc.h — small helpers for running child processes on Windows
//  and capturing their output. Shared by the downloader (yt-dlp)
//  and the tool installer (curl-less downloads, tar, PowerShell).
// ============================================================
#include <windows.h>

#include <string>
#include <utility>

#include "messages.h"

namespace ytdlp_gui::proc {

// Expands %USERPROFILE%-style env vars into a real path.
inline std::wstring expandEnv(const std::wstring& s) {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = ExpandEnvironmentStringsW(s.c_str(), buf, MAX_PATH * 4);
    if (n == 0 || n > MAX_PATH * 4) return s;
    return std::wstring(buf);
}

// Quotes one argument for a CreateProcessW command line (not a shell).
inline std::wstring quoteArg(const std::wstring& arg) {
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

// Posts one UTF-8 log line to the GUI thread.
inline void postLog(HWND hwnd, const std::string& utf8Line) {
    auto* m = new std::string(utf8Line);
    // Ownership moves to the GUI thread, which deletes it while handling
    // WM_APP_LOG. If the message cannot be queued (window already gone),
    // the object has to be freed here instead.
    if (!PostMessageW(hwnd, WM_APP_LOG, reinterpret_cast<WPARAM>(m), 0))
        delete m;
} // NOSONAR(cpp:S3584): WM_APP_LOG hands m to the window procedure, which deletes it

// Reads the whole pipe into one string (used for `yt-dlp -J`).
inline std::string readAll(HANDLE h) {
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

// A readable NUL device for the child's stdin: a background process must
// never wait for keyboard input.
inline HANDLE openNulRead() {
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    return CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       &sa, OPEN_EXISTING, 0, nullptr);
}

// A writable NUL device, used to swallow output we do not need.
inline HANDLE openNulWrite() {
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    return CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       &sa, OPEN_EXISTING, 0, nullptr);
}

struct ChildProcess {
    HANDLE outRead = nullptr;
    HANDLE errRead = nullptr;
    PROCESS_INFORMATION pi{};
    DWORD error = 0;
};

// Spawns `cmd` with stdout and stderr on two anonymous pipes.
inline bool spawn(const std::wstring& cmd, ChildProcess& c) {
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

    HANDLE nul = openNulRead();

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

// Runs `cmd` and waits for it, throwing its output away. Returns true when
// the process exits with code 0. Used for tar / PowerShell helpers.
inline bool runQuiet(const std::wstring& cmd, DWORD timeoutMs = 20 * 60 * 1000) {
    HANDLE nulIn = openNulRead();
    HANDLE nulOut = openNulWrite();

    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nulIn;
    si.hStdOutput = nulOut;
    si.hStdError = nulOut;

    PROCESS_INFORMATION pi{};
    std::wstring mutableCmd = cmd;
    BOOL ok = CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (nulIn) CloseHandle(nulIn);
    if (nulOut) CloseHandle(nulOut);
    if (!ok) return false;

    WaitForSingleObject(pi.hProcess, timeoutMs);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

// Kills a whole process tree (the child may have spawned helpers).
inline void killTree(DWORD pid) {
    if (!pid) return;
    runQuiet(L"taskkill /T /F /PID " + std::to_wstring(pid), 5000);
}

} // namespace ytdlp_gui::proc
