// ============================================================
//  http.cpp — WinHTTP implementation of http.h.
// ============================================================
#include "http.h"

#include <windows.h>
#include <winhttp.h>

#include <vector>

namespace ytdlp_gui::http {
namespace {

std::wstring lastErrorText(DWORD code) {
    wchar_t* buf = nullptr;
    const DWORD n = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
    std::wstring text = (n && buf) ? std::wstring(buf, n) : L"error " + std::to_wstring(code);
    if (buf) LocalFree(buf);
    while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r' || text.back() == L' '))
        text.pop_back();
    return text;
}

// RAII for the three WinHTTP handles.
struct Session {
    HINTERNET session = nullptr;
    HINTERNET connect = nullptr;
    HINTERNET request = nullptr;

    ~Session() {
        if (request) WinHttpCloseHandle(request);
        if (connect) WinHttpCloseHandle(connect);
        if (session) WinHttpCloseHandle(session);
    }
};

// Opens the request for `url`. Returns false with `err` filled in.
bool openRequest(Session& s, const std::wstring& url, int timeoutMs, std::wstring& err) {
    std::vector<wchar_t> buf(url.begin(), url.end());
    buf.push_back(L'\0');

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = (DWORD)-1;
    uc.dwHostNameLength = (DWORD)-1;
    uc.dwUrlPathLength = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(buf.data(), 0, 0, &uc)) {
        err = L"رابط غير صالح: " + url;
        return false;
    }

    const bool secure = uc.nScheme == INTERNET_SCHEME_HTTPS;
    const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength > 0)
        path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    if (path.empty()) path = L"/";

    s.session = WinHttpOpen(L"yt-dlp-gui/1.0",
                            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s.session) {
        err = lastErrorText(GetLastError());
        return false;
    }
    WinHttpSetTimeouts(s.session, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

    s.connect = WinHttpConnect(s.session, host.c_str(), uc.nPort, 0);
    if (!s.connect) {
        err = lastErrorText(GetLastError());
        return false;
    }

    s.request = WinHttpOpenRequest(s.connect, L"GET", path.c_str(), nullptr,
                                   WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                   secure ? WINHTTP_FLAG_SECURE : 0);
    if (!s.request) {
        err = lastErrorText(GetLastError());
        return false;
    }

    // Drive answers with 302 to a different host (usercontent).
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(s.request, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));

    // Drive only serves the real folder page (the one that carries the file
    // list) to a normal desktop browser, so present one.  No other header is
    // needed and nothing secret is sent.
    static const wchar_t kHeaders[] =
        L"User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
        L"(KHTML, like Gecko) Chrome/122.0.0.0 Safari/537.36\r\n"
        L"Accept: text/html,application/xhtml+xml,application/json;q=0.9,*/*;q=0.8\r\n"
        L"Accept-Language: ar,en-US;q=0.8,en;q=0.7\r\n";
    if (!WinHttpSendRequest(s.request, kHeaders, (DWORD)-1,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        err = lastErrorText(GetLastError());
        return false;
    }
    if (!WinHttpReceiveResponse(s.request, nullptr)) {
        err = lastErrorText(GetLastError());
        return false;
    }
    return true;
}

int statusCode(HINTERNET request) {
    DWORD code = 0;
    DWORD len = sizeof(code);
    if (!WinHttpQueryHeaders(request,
                             WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &code, &len,
                             WINHTTP_NO_HEADER_INDEX))
        return 0;
    return static_cast<int>(code);
}

long long contentLength(HINTERNET request) {
    wchar_t buf[64] = L"";
    DWORD len = sizeof(buf) - sizeof(wchar_t);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH,
                             WINHTTP_HEADER_NAME_BY_INDEX, buf, &len,
                             WINHTTP_NO_HEADER_INDEX))
        return 0;
    return _wtoi64(buf);
}

} // namespace

// ---- getText -----------------------------------------------------------
Response getText(const std::wstring& url, int timeoutMs) {
    Response r;
    Session s;
    if (!openRequest(s, url, timeoutMs, r.error)) return r;

    r.ok = true;
    r.status = statusCode(s.request);

    DWORD avail = 0;
    std::vector<char> chunk(16 * 1024);
    while (WinHttpQueryDataAvailable(s.request, &avail) && avail > 0) {
        DWORD read = 0;
        const DWORD want = avail < chunk.size() ? avail : (DWORD)chunk.size();
        if (!WinHttpReadData(s.request, chunk.data(), want, &read) || read == 0) break;
        r.body.append(chunk.data(), read);
        if (r.body.size() > 8 * 1024 * 1024) break;   // sanity cap
    }
    return r;
}

// ---- downloadToFile ----------------------------------------------------
DownloadResult downloadToFile(
    const std::wstring& url,
    const std::wstring& path,
    const std::function<void(long long, long long)>& progress,
    const std::atomic<bool>& cancel) {
    DownloadResult out;
    Session s;
    if (!openRequest(s, url, 20000, out.error)) return out;

    const int status = statusCode(s.request);
    if (status != 200 && status != 206) {
        out.error = L"HTTP " + std::to_wstring(status);
        return out;
    }

    const long long total = contentLength(s.request);

    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        out.error = L"تعذّر إنشاء الملف: " + path;
        return out;
    }

    std::vector<char> chunk(64 * 1024);
    DWORD avail = 0;
    ULONGLONG lastTick = GetTickCount64();

    while (WinHttpQueryDataAvailable(s.request, &avail) && avail > 0) {
        if (cancel.load()) {
            out.cancelled = true;
            break;
        }
        DWORD read = 0;
        const DWORD want = avail < chunk.size() ? avail : (DWORD)chunk.size();
        if (!WinHttpReadData(s.request, chunk.data(), want, &read) || read == 0) break;

        DWORD written = 0;
        if (!WriteFile(f, chunk.data(), read, &written, nullptr) || written != read) {
            out.error = L"تعذّرت الكتابة على القرص";
            break;
        }
        out.bytes += read;

        const ULONGLONG now = GetTickCount64();
        if (progress && now - lastTick >= 250) {
            lastTick = now;
            progress(out.bytes, total);
        }
    }

    CloseHandle(f);

    if (out.cancelled) {
        DeleteFileW(path.c_str());
        return out;
    }
    if (!out.error.empty()) {
        DeleteFileW(path.c_str());
        return out;
    }
    out.ok = true;
    if (progress) progress(out.bytes, total);
    return out;
}

} // namespace ytdlp_gui::http
