// ============================================================
//  tools.cpp — downloads and unpacks yt-dlp / ffmpeg on demand.
//
//  * Downloads use URLDownloadToFileW (urlmon): one call, follows the
//    GitHub redirects, no HTTP code to maintain.
//  * ffmpeg ships as a .zip; it is unpacked with the tar.exe that is
//    part of Windows 10+, falling back to PowerShell's Expand-Archive.
//    Only ffmpeg.exe is kept, everything else is deleted.
// ============================================================
#include "tools.h"

#include <urlmon.h>
#include <string.h>   // _wcsicmp

#include <atomic>
#include <thread>

#include "proc.h"

namespace ytdlp_gui {
namespace {

constexpr wchar_t kYtdlpUrl[] =
    L"https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe";

// BtbN's "latest" build is a stable URL with a fixed asset name.
constexpr wchar_t kFfmpegZipUrl[] =
    L"https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/"
    L"ffmpeg-master-latest-win64-gpl.zip";

// MSVC: pull in urlmon automatically (MinGW links it from CMake/CI).
#ifdef _MSC_VER
#pragma comment(lib, "urlmon.lib")
#endif

std::atomic<bool> g_setupRunning{false};

std::wstring envVar(const wchar_t* name) {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH * 4);
    return (n == 0 || n >= MAX_PATH * 4) ? std::wstring() : std::wstring(buf, n);
}

bool fileExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

long long fileSize(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) return -1;
    LARGE_INTEGER li;
    li.HighPart = (LONG)fad.nFileSizeHigh;
    li.LowPart  = fad.nFileSizeLow;
    return li.QuadPart;
}

bool ensureDir(const std::wstring& dir) {
    if (dir.empty()) return false;
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    const size_t slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos && slash > 2)
        ensureDir(dir.substr(0, slash)); // parents first (best effort)
    return CreateDirectoryW(dir.c_str(), nullptr) != 0 ||
           GetLastError() == ERROR_ALREADY_EXISTS;
}

void removeTree(const std::wstring& dir) {
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            const std::wstring full = dir + L"\\" + name;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                removeTree(full);
            } else {
                SetFileAttributesW(full.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(full.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

// Breadth-first-ish recursive search for one file name.
std::wstring findFile(const std::wstring& dir, const std::wstring& name, int depth = 0) {
    if (depth > 8) return L"";
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return L"";
    std::wstring found;
    do {
        const std::wstring entry = fd.cFileName;
        if (entry == L"." || entry == L"..") continue;
        const std::wstring full = dir + L"\\" + entry;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            found = findFile(full, name, depth + 1);
            if (!found.empty()) break;
        } else if (_wcsicmp(entry.c_str(), name.c_str()) == 0) {
            found = full;
            break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

// One HTTPS download; returns false and removes the partial file on error.
bool download(const std::wstring& url, const std::wstring& dest,
              long long minimumBytes) {
    DeleteFileW(dest.c_str());
    const HRESULT hr = URLDownloadToFileW(nullptr, url.c_str(), dest.c_str(), 0, nullptr);
    if (FAILED(hr)) {
        DeleteFileW(dest.c_str());
        return false;
    }
    const long long size = fileSize(dest);
    if (size < minimumBytes) {
        DeleteFileW(dest.c_str());
        return false;
    }
    return true;
}

// Unpacks a .zip into dest using tools that ship with Windows.
bool extractZip(const std::wstring& zip, const std::wstring& dest) {
    ensureDir(dest);
    // tar.exe is bsdtar on Windows 10 1803+: `tar -xf file.zip -C dir`.
    if (proc::runQuiet(L"tar.exe -xf " + proc::quoteArg(zip) + L" -C " +
                       proc::quoteArg(dest)))
        return true;
    // Fallback: PowerShell.
    const std::wstring psCmd =
        L"powershell -NoProfile -ExecutionPolicy Bypass -Command \""
        L"Expand-Archive -LiteralPath '" + zip + L"' -DestinationPath '" + dest +
        L"' -Force\"";
    if (proc::runQuiet(psCmd))
        return true;
    return false;
}

// True when `file` lives inside `dir` (case-insensitive prefix test).
bool insideDir(const std::wstring& file, const std::wstring& dir) {
    if (file.empty() || dir.empty() || file.size() <= dir.size()) return false;
    return _wcsnicmp(file.c_str(), dir.c_str(), dir.size()) == 0;
}

// Where to write an installed/updated tool: overwrite the copy that is
// actually in use (portable package beside the EXE, or the app tool folder),
// and use the app tool folder otherwise (it wins over PATH).
std::wstring toolTarget(const wchar_t* baseName) {
    const std::wstring fallback = toolsDir() + L"\\" + baseName + L".exe";
    const std::wstring current = resolveTool(baseName);
    if (current.empty()) return fallback;
    if (insideDir(current, executableDir()) || insideDir(current, toolsDir()))
        return current;
    return fallback;
}

bool installYtdlp(HWND hwnd) {
    const std::wstring dest = toolTarget(L"yt-dlp");
    const std::wstring fallback = toolsDir() + L"\\yt-dlp.exe";
    if (!ensureDir(toolsDir())) {
        proc::postLog(hwnd, "[error] cannot create the tools folder");
        return false;
    }
    proc::postLog(hwnd, "[setup] downloading yt-dlp ...");
    // yt-dlp.exe is ~17 MB; anything smaller means an error page.
    if (!download(kYtdlpUrl, dest, 4 * 1024 * 1024)) {
        // The copy beside the EXE may be read-only: fall back to the app folder.
        if (dest != fallback && download(kYtdlpUrl, fallback, 4 * 1024 * 1024)) {
            proc::postLog(hwnd, "[warn] the bundled yt-dlp.exe could not be "
                                "replaced (read-only folder). An updated copy was "
                                "saved to the app tools folder; delete the bundled "
                                "yt-dlp.exe so the new one is used.");
        } else {
            proc::postLog(hwnd, "[error] yt-dlp download failed");
            return false;
        }
    }
    proc::postLog(hwnd, "[setup] yt-dlp installed");
    return true;
}

bool installFfmpeg(HWND hwnd) {
    const std::wstring dir = toolsDir();
    if (!ensureDir(dir)) return false;

    const std::wstring tempRoot = envVar(L"TEMP");
    if (tempRoot.empty()) return false;
    const std::wstring tempDir =
        tempRoot + L"\\yt-dlp-gui-setup-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring zipPath = tempDir + L"\\ffmpeg.zip";
    const std::wstring unpackDir = tempDir + L"\\unpacked";

    removeTree(tempDir);
    if (!ensureDir(tempDir)) return false;

    proc::postLog(hwnd, "[setup] downloading ffmpeg (about 200 MB archive, once) ...");
    if (!download(kFfmpegZipUrl, zipPath, 20 * 1024 * 1024)) {
        proc::postLog(hwnd, "[error] ffmpeg download failed");
        removeTree(tempDir);
        return false;
    }

    proc::postLog(hwnd, "[setup] unpacking ffmpeg ...");
    if (!extractZip(zipPath, unpackDir)) {
        proc::postLog(hwnd, "[error] could not unpack ffmpeg (zip)");
        removeTree(tempDir);
        return false;
    }

    const std::wstring found = findFile(unpackDir, L"ffmpeg.exe");
    if (found.empty()) {
        proc::postLog(hwnd, "[error] ffmpeg.exe not found inside the archive");
        removeTree(tempDir);
        return false;
    }

    // Overwrite the copy the app actually uses (portable package or app folder).
    std::wstring dest = toolTarget(L"ffmpeg");
    const std::wstring fallback = dir + L"\\ffmpeg.exe";
    auto place = [&](const std::wstring& target) {
        DeleteFileW(target.c_str());
        if (MoveFileExW(found.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING))
            return true;
        // Different volume or a lock: copy instead.
        return CopyFileW(found.c_str(), target.c_str(), FALSE) != 0;
    };
    if (!place(dest)) {
        if (dest == fallback || !place(fallback)) {
            proc::postLog(hwnd, "[error] could not place ffmpeg.exe");
            removeTree(tempDir);
            return false;
        }
    }
    removeTree(tempDir);
    proc::postLog(hwnd, "[setup] ffmpeg installed");
    return true;
}

void setupThread(HWND hwnd, bool needYtdlp, bool needFfmpeg) {
    // urlmon/URLDownloadToFile is happiest with COM initialised on this thread.
    const HRESULT comInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    if (needYtdlp) installYtdlp(hwnd);
    if (needFfmpeg) installFfmpeg(hwnd);

    auto* result = new ToolsResult();
    result->ytdlpPath  = resolveTool(L"yt-dlp");
    result->ffmpegPath = resolveTool(L"ffmpeg");
    result->ytdlpOk  = !result->ytdlpPath.empty();
    result->ffmpegOk = !result->ffmpegPath.empty();

    if (result->ytdlpOk && result->ffmpegOk)
        result->message = L"تم تجهيز الأدوات بنجاح ✔";
    else if (result->ytdlpOk)
        result->message = L"تم تجهيز yt-dlp ✔ — لكن ffmpeg غير متوفر، لذلك "
                          L"ستُحمَّل جودة واحدة جاهزة (بدون دمج 1080p+ ولا MP3).\n"
                          L"اضغط «⚙ الأدوات» لإعادة المحاولة.";
    else
        result->message = L"تعذّر تجهيز الأدوات. تحقّق من اتصال الإنترنت "
                          L"أو نزّل الأدوات يدويًا وضعها بجانب البرنامج.";

    if (!PostMessageW(hwnd, WM_APP_TOOLS, reinterpret_cast<WPARAM>(result), 0))
        delete result;
    g_setupRunning = false;
    if (SUCCEEDED(comInit)) CoUninitialize();
}

} // namespace

// ---- paths --------------------------------------------------------------

std::wstring executableDir() {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 4);
    if (n == 0 || n >= MAX_PATH * 4) return L"";
    std::wstring p(buf, n);
    const size_t slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : p.substr(0, slash);
}

std::wstring toolsDir() {
    std::wstring base = envVar(L"LOCALAPPDATA");
    if (base.empty()) base = envVar(L"USERPROFILE");
    if (base.empty()) return L"";
    return base + L"\\yt-dlp-gui\\bin";
}

std::wstring resolveTool(const wchar_t* baseName) {
    if (!baseName || !*baseName) return L"";
    const std::wstring name(baseName);

    // 1) next to the EXE (portable package / manual copy)
    const std::wstring appDir = executableDir();
    if (!appDir.empty()) {
        const std::wstring candidate = appDir + L"\\" + name + L".exe";
        if (fileExists(candidate)) return candidate;
    }
    // 2) the folder this app installs its tools into
    const std::wstring tools = toolsDir();
    if (!tools.empty()) {
        const std::wstring candidate = tools + L"\\" + name + L".exe";
        if (fileExists(candidate)) return candidate;
    }
    // 3) PATH
    wchar_t found[MAX_PATH * 4];
    if (SearchPathW(nullptr, name.c_str(), L".exe", MAX_PATH * 4, found, nullptr))
        return found;
    return L"";
}

// ---- setup --------------------------------------------------------------

bool setupRunning() { return g_setupRunning.load(); }

bool setupToolsAsync(HWND hwnd, bool needYtdlp, bool needFfmpeg) {
    if (g_setupRunning.exchange(true)) return false;
    std::thread([hwnd, needYtdlp, needFfmpeg]() {
        setupThread(hwnd, needYtdlp, needFfmpeg);
    }).detach();
    return true;
}

} // namespace ytdlp_gui
