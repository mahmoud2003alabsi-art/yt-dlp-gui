#pragma once
// ============================================================
//  messages.h — window messages posted by worker threads.
//  The receiver owns (and must delete) the heap payload in wParam.
// ============================================================
#include <windows.h>

namespace ytdlp_gui {

inline constexpr UINT WM_APP_PROGRESS = WM_APP + 1; // ProgressInfo*
inline constexpr UINT WM_APP_DONE     = WM_APP + 2; // ProgressInfo* (etaSec = sentinel)
inline constexpr UINT WM_APP_LOG      = WM_APP + 3; // std::string* (UTF-8 line)
inline constexpr UINT WM_APP_FORMATS  = WM_APP + 4; // VideoInfo* (null = failure)
inline constexpr UINT WM_APP_TOOLS    = WM_APP + 5; // ToolsResult*
inline constexpr UINT WM_APP_DRIVE    = WM_APP + 6; // DriveFetchResult*

} // namespace ytdlp_gui
