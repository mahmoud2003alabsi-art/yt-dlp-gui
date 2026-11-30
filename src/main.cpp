// ============================================================
//  main.cpp — Win32 GUI front-end for yt-dlp
//  Simple flow (as requested):
//    1. paste the link
//    2. fetch the available qualities of that exact video
//    3. pick one and press Download
//  Arabic RTL UI, pure Win32 API, no external GUI libraries.
// ============================================================
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <windowsx.h>   // ComboBox_*/Button_* macros
#include <commctrl.h>
#include <shlobj.h>

#include <string>
#include <vector>

#include "downloader.h"
#include "parser.h"

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#endif

// ------------------------------------------------------------
//  IDs
// ------------------------------------------------------------
enum {
    IDC_URL       = 1001,
    IDC_FETCH     = 1002,   // "جلب الجودات"
    IDC_DOWNLOAD  = 1003,   // "تنزيل"
    IDC_CANCEL    = 1004,
    IDC_QUALITY   = 1005,   // list of available formats
    IDC_PROGRESS  = 1008,
    IDC_STATUS    = 1009,
    IDC_LOG       = 1010,
    IDC_TITLE     = 1013,   // fetched video title (static text)
    IDC_DIR       = 1014,
    IDC_BROWSE    = 1015
};

// ------------------------------------------------------------
//  Globals
// ------------------------------------------------------------
static HINSTANCE g_hInst;
static HWND g_hUrl, g_hFetch, g_hDownload, g_hCancel, g_hQuality;
static HWND g_hProgress, g_hStatus, g_hLog, g_hTitle, g_hDir, g_hBrowse;
static ytdlp_gui::Downloader g_downloader;
static ytdlp_gui::VideoInfo g_video;   // last fetched formats
// The format id / audio flag for each combo index (parallel arrays).
static std::vector<std::string> g_comboIds;
static std::vector<bool>        g_comboAudio;
static HFONT g_font = nullptr;
static HFONT g_fontMono = nullptr;
static HBRUSH g_hbrBkg = nullptr;

// ------------------------------------------------------------
//  Helpers
// ------------------------------------------------------------
static std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

static std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

static void appendLog(const std::wstring& line) {
    int len = GetWindowTextLengthW(g_hLog);
    SendMessageW(g_hLog, EM_SETSEL, len, len);
    SendMessageW(g_hLog, EM_REPLACESEL, FALSE, (LPARAM)line.c_str());
    SendMessageW(g_hLog, EM_SCROLLCARET, 0, 0);
}

static void setStatus(const std::wstring& text) {
    SetWindowTextW(g_hStatus, text.c_str());
}

// Appends a timestamped line to the log control.
static void logLine(const std::string& utf8) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t stamp[16];
    swprintf(stamp, 16, L"[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);
    appendLog(std::wstring(stamp) + utf8ToWide(utf8) + L"\r\n");
}

// ------------------------------------------------------------
//  Combo-box population from a VideoInfo
// ------------------------------------------------------------

// One user-visible row in the qualities combo.
struct QualityRow {
    std::wstring label;    // shown to the user
    std::string  formatId; // passed to yt-dlp -f
    bool         audio;    // audio-only row?
};

// Builds the visible rows: best-combined entry, one per video height
// (best format at that height), then audio-only formats.
static std::vector<QualityRow> buildQualityRows(const ytdlp_gui::VideoInfo& v) {
    using namespace ytdlp_gui;
    std::vector<QualityRow> rows;

    // 1) "best available" row (no explicit id).
    rows.push_back({ L"أفضل جودة متاحة", "", false });

    // 2) one row per distinct video height, best format per height.
    //    Walk formats from best (usually last) to worst, keep the first
    //    format seen for every height so the label is the best variant.
    std::vector<int> seenHeights;
    for (size_t i = v.formats.size(); i-- > 0; ) {
        const FormatInfo& f = v.formats[i];
        if (!f.hasVideo()) continue;
        if (f.height <= 0) continue;
        bool seen = false;
        for (int h : seenHeights) if (h == f.height) { seen = true; break; }
        if (seen) continue;
        seenHeights.push_back(f.height);

        std::wstring label = std::to_wstring(f.height) + L"p";
        if (f.fps > 30) label += L" " + std::to_wstring(f.fps) + L"fps";
        if (!f.ext.empty())
            label += L" (" + utf8ToWide(f.ext) + L")";
        if (f.filesize > 0)
            label += L" — " + utf8ToWide(humanSize((double)f.filesize));
        else if (f.tbr > 0) {
            wchar_t buf[32];
            swprintf(buf, 32, L" — %.0f kbps", f.tbr);
            label += buf;
        }
        if (!f.hasAudio()) label += L" + صوت";
        rows.push_back({ label, f.id, false });
    }

    // 3) audio-only rows (skip duplicates of the same ext+tbr bucket).
    for (size_t i = v.formats.size(); i-- > 0; ) {
        const FormatInfo& f = v.formats[i];
        if (!f.hasAudio() || f.hasVideo()) continue;
        std::wstring label = L"صوت فقط ";
        if (!f.ext.empty()) label += utf8ToWide(f.ext) + L" ";
        if (f.tbr > 0) {
            wchar_t buf[32];
            swprintf(buf, 32, L"%.0f kbps", f.tbr);
            label += buf;
        }
        if (f.filesize > 0)
            label += L" — " + utf8ToWide(humanSize((double)f.filesize));
        rows.push_back({ label, f.id, true });
    }
    return rows;
}

static void fillQualityCombo(const ytdlp_gui::VideoInfo& v) {
    SendMessageW(g_hQuality, CB_RESETCONTENT, 0, 0);
    g_comboIds.clear();
    g_comboAudio.clear();
    for (const QualityRow& r : buildQualityRows(v)) {
        ComboBox_AddString(g_hQuality, r.label.c_str());
        g_comboIds.push_back(r.formatId);
        g_comboAudio.push_back(r.audio);
    }
    ComboBox_SetCurSel(g_hQuality, 0);
}

// ------------------------------------------------------------
//  Busy state
// ------------------------------------------------------------
static void setBusy(bool busy) {
    EnableWindow(g_hFetch, !busy);
    EnableWindow(g_hDownload, !busy);
    EnableWindow(g_hUrl, !busy);
    EnableWindow(g_hQuality, !busy);
    EnableWindow(g_hBrowse, !busy);
    EnableWindow(g_hDir, !busy);
    EnableWindow(g_hCancel, busy);
}

static std::wstring defaultDownloadDir() {
    PWSTR path = nullptr;
    std::wstring out = L"%USERPROFILE%\\Videos";
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &path))) {
        out = path;
        out += L"\\yt-dlp-gui";
        CoTaskMemFree(path);
    }
    return out;
}

// ------------------------------------------------------------
//  Control creation helpers
// ------------------------------------------------------------
static HWND makeButton(HWND parent, const wchar_t* text, int id,
                       int x, int y, int w, int h, bool def = false) {
    return CreateWindowW(L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON |
        (def ? BS_DEFPUSHBUTTON : 0),
        x, y, w, h, parent, (HMENU)(INT_PTR)id, g_hInst, nullptr);
}

// EnumChildWindows callback: applies g_font to every child control.
static BOOL CALLBACK setFontProc(HWND h, LPARAM lp) {
    SendMessageW(h, WM_SETFONT, (WPARAM)lp, TRUE);
    return TRUE;
}

// SHBrowseForFolder callback: pre-selects the current folder.
static int CALLBACK browseCallback(HWND h, UINT msg, LPARAM, LPARAM data) {
    if (msg == BFFM_INITIALIZED && data)
        SendMessageW(h, BFFM_SETSELECTION, TRUE, data);
    return 0;
}

// ------------------------------------------------------------
//  Window procedure
// ------------------------------------------------------------
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {

    case WM_CREATE: {
        // Row 1: link + fetch button
        CreateWindowW(L"STATIC", L"رابط الفيديو:",
            WS_CHILD | WS_VISIBLE | SS_RIGHT,
            480, 18, 100, 20, hwnd, nullptr, g_hInst, nullptr);
        g_hUrl = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL,
            90, 15, 380, 26, hwnd, (HMENU)(INT_PTR)IDC_URL, g_hInst, nullptr);
        g_hFetch = makeButton(hwnd, L"جلب الجودات ⟳", IDC_FETCH, 10, 13, 74, 30, true);

        // Row 2: fetched title (read-only)
        g_hTitle = CreateWindowW(L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_ENDELLIPSIS,
            10, 52, 570, 22, hwnd, (HMENU)(INT_PTR)IDC_TITLE, g_hInst, nullptr);

        // Row 3: quality combo + download button
        CreateWindowW(L"STATIC", L"الجودة:",
            WS_CHILD | WS_VISIBLE | SS_RIGHT,
            490, 92, 90, 20, hwnd, nullptr, g_hInst, nullptr);
        g_hQuality = CreateWindowW(L"COMBOBOX", L"",
            CBS_DROPDOWNLIST | WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL,
            220, 89, 260, 300, hwnd, (HMENU)(INT_PTR)IDC_QUALITY, g_hInst, nullptr);
        ComboBox_AddString(g_hQuality, L"الصق الرابط ثم اضغط «جلب الجودات»");
        ComboBox_SetCurSel(g_hQuality, 0);
        EnableWindow(g_hDownload, FALSE);

        g_hDownload = makeButton(hwnd, L"⬇ تنزيل", IDC_DOWNLOAD, 10, 84, 200, 34, true);
        g_hCancel   = makeButton(hwnd, L"إلغاء", IDC_CANCEL, 10, 122, 200, 28);
        EnableWindow(g_hCancel, FALSE);

        // Row 4: output folder
        CreateWindowW(L"STATIC", L"مجلد الحفظ:",
            WS_CHILD | WS_VISIBLE | SS_RIGHT,
            490, 148, 90, 20, hwnd, nullptr, g_hInst, nullptr);
        g_hDir = CreateWindowW(L"EDIT", defaultDownloadDir().c_str(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL,
            90, 145, 390, 26, hwnd, (HMENU)(INT_PTR)IDC_DIR, g_hInst, nullptr);
        g_hBrowse = makeButton(hwnd, L"استعراض…", IDC_BROWSE, 10, 143, 74, 30);

        // Row 5: progress
        g_hProgress = CreateWindowW(PROGRESS_CLASSW, nullptr,
            WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
            10, 184, 570, 22, hwnd, (HMENU)(INT_PTR)IDC_PROGRESS, g_hInst, nullptr);
        SendMessageW(g_hProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));

        g_hStatus = CreateWindowW(L"STATIC", L"الصق الرابط واضغط Enter",
            WS_CHILD | WS_VISIBLE | SS_RIGHT,
            10, 212, 570, 22, hwnd, (HMENU)(INT_PTR)IDC_STATUS, g_hInst, nullptr);

        // Row 6: log
        g_hLog = CreateWindowW(L"EDIT", nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_BORDER |
            ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
            10, 240, 570, 166, hwnd, (HMENU)(INT_PTR)IDC_LOG, g_hInst, nullptr);

        // Fonts
        g_font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        g_fontMono = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
        EnumChildWindows(hwnd, setFontProc, (LPARAM)g_font);
        SendMessageW(g_hLog, WM_SETFONT, (WPARAM)g_fontMono, TRUE);
        SendMessageW(g_hUrl, WM_SETFONT, (WPARAM)g_fontMono, TRUE);

        g_hbrBkg = CreateSolidBrush(RGB(245, 245, 248));
        return 0;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(30, 30, 40));
        return (LRESULT)g_hbrBkg;
    }

    case WM_ERASEBKGND: {
        HDC hdc = (HDC)wParam;
        RECT rc; GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, g_hbrBkg);
        return 1;
    }

    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = 620;
        mmi->ptMinTrackSize.y = 460;
        return 0;
    }

    // ---- worker-thread notifications ------------------------------
    case ytdlp_gui::WM_APP_PROGRESS: {
        auto* p = reinterpret_cast<ytdlp_gui::ProgressInfo*>(wParam);
        SendMessageW(g_hProgress, PBM_SETPOS, (int)(p->percent + 0.5), 0);
        std::wstring s = std::to_wstring((int)(p->percent + 0.5)) + L"٪  •  " +
            utf8ToWide(ytdlp_gui::humanSize(p->speedBps)) + L"/ث  •  المتبقي: " +
            utf8ToWide(ytdlp_gui::humanTime(p->etaSec));
        if (p->totalSize > 0)
            s += L"  •  " + utf8ToWide(ytdlp_gui::humanSize(p->totalSize));
        setStatus(s);
        delete p;
        return 0;
    }

    case ytdlp_gui::WM_APP_LOG: {
        auto* m = reinterpret_cast<std::string*>(wParam);
        logLine(*m);
        delete m;
        return 0;
    }

    case ytdlp_gui::WM_APP_FORMATS: {
        auto* v = reinterpret_cast<ytdlp_gui::VideoInfo*>(wParam);
        LPARAM err = lParam;
        setBusy(false);
        if (!v) {
            setStatus(L"تعذّر جلب الجودات");
            if (err == 1)
                logLine("[error] no downloadable formats found for this URL");
            else if (err == 2)
                logLine("[error] playlist URLs are not supported — open a single video");
            else
                logLine("[error] yt-dlp failed — is it installed and in PATH? is the URL valid?");
            MessageBoxW(hwnd,
                L"تعذّر جلب الجودات.\n\n"
                L"تأكد من أن:\n"
                L"• الرابط صحيح (رابط فيديو واحد، وليس قائمة تشغيل)\n"
                L"• yt-dlp مثبت وموجود في PATH\n"
                L"• الاتصال بالإنترنت يعمل",
                L"خطأ", MB_ICONERROR | MB_OK | MB_RTLREADING);
            return 0;
        }
        g_video = *v;
        SetWindowTextW(g_hTitle, (L"العنوان: " + utf8ToWide(v->title)).c_str());
        fillQualityCombo(*v);
        EnableWindow(g_hDownload, TRUE);
        setStatus(L"اختر الجودة ثم اضغط تنزيل");
        logLine("[info] fetched " + std::to_string(v->formats.size()) + " formats: " + v->title);
        delete v;
        return 0;
    }

    case ytdlp_gui::WM_APP_DONE: {
        auto* p = reinterpret_cast<ytdlp_gui::ProgressInfo*>(wParam);
        DWORD exitCode = (DWORD)lParam;
        bool failed    = (p->etaSec == ytdlp_gui::Downloader::ETA_FAILED);
        bool cancelled = (p->etaSec == ytdlp_gui::Downloader::ETA_CANCELLED);
        delete p;

        if (failed) {
            setStatus(L"فشل التنزيل — راجع السجل");
            logLine("[error] download failed (exit " + std::to_string(exitCode) + ")");
            MessageBoxW(hwnd,
                L"فشل التنزيل.\nراجع السجل أدناه لتفاصيل الخطأ من yt-dlp.",
                L"خطأ", MB_ICONERROR | MB_OK | MB_RTLREADING);
        } else if (cancelled) {
            setStatus(L"أُلغي التنزيل");
            logLine("[info] download cancelled by user");
        } else {
            setStatus(L"اكتمل التنزيل ✔");
            logLine("[done] download finished successfully");
        }
        SendMessageW(g_hProgress, PBM_SETPOS, failed ? 0 : 100, 0);

        setBusy(false);
        EnableWindow(g_hDownload, TRUE);
        return 0;
    }

    // ---- commands ---------------------------------------------------
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        // Note: "fetch" is the default push button, so pressing Enter in
        // the URL edit box triggers it automatically via IsDialogMessage.
        if (id == IDC_FETCH && code == BN_CLICKED) {
            wchar_t url[2048];
            GetWindowTextW(g_hUrl, url, 2048);
            if (!url[0]) {
                MessageBoxW(hwnd, L"الصق رابط الفيديو أولًا.", L"تنبيه",
                            MB_ICONWARNING | MB_OK | MB_RTLREADING);
                SetFocus(g_hUrl);
                return 0;
            }
            // Reset previous state.
            SendMessageW(g_hQuality, CB_RESETCONTENT, 0, 0);
            ComboBox_AddString(g_hQuality, L"جارٍ الجلب…");
            ComboBox_SetCurSel(g_hQuality, 0);
            g_comboIds.clear();
            EnableWindow(g_hDownload, FALSE);
            SetWindowTextW(g_hTitle, L"");
            logLine("[fetch] " + wideToUtf8(url));
            if (!g_downloader.fetchFormats(url, hwnd)) {
                setBusy(false);
                MessageBoxW(hwnd, L"هناك عملية قيد التنفيذ بالفعل.", L"تنبيه",
                            MB_ICONWARNING | MB_OK | MB_RTLREADING);
                return 0;
            }
            setBusy(true);
            setStatus(L"جارٍ جلب الجودات…");
            return 0;
        }
        if (id == IDC_DOWNLOAD && code == BN_CLICKED) {
            wchar_t url[2048];
            GetWindowTextW(g_hUrl, url, 2048);
            if (!url[0]) {
                MessageBoxW(hwnd, L"الصق رابط الفيديو أولًا.", L"تنبيه",
                            MB_ICONWARNING | MB_OK | MB_RTLREADING);
                SetFocus(g_hUrl);
                return 0;
            }
            wchar_t dir[MAX_PATH];
            GetWindowTextW(g_hDir, dir, MAX_PATH);
            CreateDirectoryW(dir, nullptr); // best effort; may already exist

            ytdlp_gui::DownloadOptions opts;
            opts.url = url;
            opts.outputDir = dir;
            int sel = ComboBox_GetCurSel(g_hQuality);
            if (sel >= 0 && sel < (int)g_comboIds.size() &&
                !g_comboIds[sel].empty()) {
                std::wstring fid;
                for (char c : g_comboIds[sel]) fid += (wchar_t)c;
                opts.formatId = fid;
                // Audio-only rows download audio without video.
                opts.audioOnlyMp3 = g_comboAudio[sel];
            }

            logLine("[start] " + wideToUtf8(opts.url));
            if (!g_downloader.start(opts, hwnd)) {
                setBusy(false);
                MessageBoxW(hwnd, L"هناك عملية قيد التنفيذ بالفعل.", L"تنبيه",
                            MB_ICONWARNING | MB_OK | MB_RTLREADING);
                return 0;
            }
            setBusy(true);
            setStatus(L"جارٍ التنزيل…");
            return 0;
        }
        if (id == IDC_CANCEL) {
            logLine("[info] cancellation requested");
            g_downloader.stop();
            setBusy(false);
            setStatus(L"أُلغي التنزيل");
            return 0;
        }
        if (id == IDC_BROWSE) {
            wchar_t dir[MAX_PATH];
            GetWindowTextW(g_hDir, dir, MAX_PATH);
            BROWSEINFOW bi{};
            bi.hwndOwner = hwnd;
            bi.lpszTitle = L"اختر مجلد الحفظ";
            bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_USENEWUI | BIF_NEWDIALOGSTYLE;
            bi.lpfn = browseCallback;
            bi.lParam = (LPARAM)dir;
            PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
            if (pidl) {
                wchar_t chosen[MAX_PATH];
                if (SHGetPathFromIDListW(pidl, chosen))
                    SetWindowTextW(g_hDir, chosen);
                CoTaskMemFree(pidl);
            }
            return 0;
        }
        return 0;
    }

    case WM_DESTROY:
        g_downloader.stop();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ------------------------------------------------------------
//  wWinMain
// ------------------------------------------------------------
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    g_hInst = hInst;

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_WIN95_CLASSES | ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&icc);

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = nullptr; // we paint in WM_ERASEBKGND
    wc.lpszClassName = L"YtDlpGuiWnd";
    RegisterClassW(&wc);

    // Right-to-left layout: WS_EX_LAYOUTRTL mirrors the whole client area.
    HWND hwnd = CreateWindowExW(
        WS_EX_LAYOUTRTL | WS_EX_RIGHT | WS_EX_APPWINDOW,
        L"YtDlpGuiWnd",
        L"محمّل الفيديوهات — yt-dlp GUI",
        WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 610, 470,
        nullptr, nullptr, hInst, nullptr);

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    // Inform the user when yt-dlp is missing (once, at startup).
    wchar_t cmd[64];
    if (!SearchPathW(nullptr, L"yt-dlp", L".exe", 64, cmd, nullptr)) {
        MessageBoxW(hwnd,
            L"لم يتم العثور على yt-dlp في النظام.\n"
            L"ثبّته من https://github.com/yt-dlp/yt-dlp/releases "
            L"وأعد تشغيل البرنامج.",
            L"تحذير", MB_ICONWARNING | MB_OK | MB_RTLREADING);
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return (int)msg.wParam;
}
