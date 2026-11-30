#pragma once
// ============================================================
//  tools.h — self-setup of the external tools (yt-dlp, ffmpeg).
//
//  The app is meant to be one thing the user runs: if yt-dlp or
//  ffmpeg are missing, it downloads them itself into
//      %LOCALAPPDATA%\yt-dlp-gui\bin
//  and uses them from there. No PATH editing, no manual downloads.
//
//  Lookup order for a tool:
//    1. next to the EXE            (portable package)
//    2. %LOCALAPPDATA%\yt-dlp-gui\bin (auto-installed)
//    3. PATH                       (system install)
// ============================================================
#include <windows.h>

#include <string>

#include "messages.h"

namespace ytdlp_gui {

// Result of an in-app setup run; posted as WM_APP_TOOLS (wParam).
struct ToolsResult {
    bool         ytdlpOk  = false;
    bool         ffmpegOk = false;
    std::wstring ytdlpPath;   // resolved after setup ("" = still missing)
    std::wstring ffmpegPath;
    std::wstring message;     // one-line summary in Arabic
};

// Directory of the running EXE ("" when it cannot be resolved).
std::wstring executableDir();

// %LOCALAPPDATA%\yt-dlp-gui\bin (created when needed by setup).
std::wstring toolsDir();

// Resolves "<baseName>.exe" using the lookup order above. "" = not found.
std::wstring resolveTool(const wchar_t* baseName);

// Downloads the missing tools on a background thread. Progress goes to the
// log (WM_APP_LOG) and WM_APP_TOOLS arrives at the end. Returns false when
// a setup is already running.
bool setupToolsAsync(HWND hwnd, bool needYtdlp, bool needFfmpeg);

bool setupRunning();

} // namespace ytdlp_gui
