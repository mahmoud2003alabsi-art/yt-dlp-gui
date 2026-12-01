#pragma once
// ============================================================
//  http.h — tiny WinHTTP helpers used for Google Drive.
//  Only two operations: fetch a small text/JSON body, and stream
//  a URL to a file with progress + cancellation.
// ============================================================
#include <atomic>
#include <functional>
#include <string>

namespace ytdlp_gui::http {

struct Response {
    bool         ok = false;   // transport succeeded (any HTTP status)
    int          status = 0;   // HTTP status code
    std::string  body;         // response body (usually JSON)
    std::wstring error;        // human readable transport error
};

// GET the URL and return its body. Redirects are followed.
Response getText(const std::wstring& url, int timeoutMs = 25000);

struct DownloadResult {
    bool         ok = false;
    bool         cancelled = false;
    long long    bytes = 0;
    std::wstring error;
};

// GET the URL and write the body to `path`.
// `progress` is called from the worker thread roughly every 250 ms with
// (downloaded, total) where total is 0 when the server sends no length.
DownloadResult downloadToFile(
    const std::wstring& url,
    const std::wstring& path,
    const std::function<void(long long, long long)>& progress,
    const std::atomic<bool>& cancel);

} // namespace ytdlp_gui::http
