// ============================================================
//  main.cpp — Win32 GUI front-end for yt-dlp
//  Simple flow:
//    1. paste the link
//    2. fetch the available qualities of that exact video
//    3. pick one and press Download
//  Arabic RTL UI, pure Win32 API, no external GUI libraries.
//
//  Layout notes
//  ------------
//  * The window is resizable: every control is positioned by
//    layoutChildren() from the current client size, in logical
//    (96-DPI) units scaled by the monitor DPI.
//  * RTL layout is done explicitly (right-to-left rows) instead of
//    WS_EX_LAYOUTRTL, so coordinates stay predictable and text in
//    edit/combo boxes keeps its natural bidi ordering.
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
#include "tools.h"

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#endif

// ------------------------------------------------------------
//  IDs
// ------------------------------------------------------------
enum {
    IDC_URL        = 1001,
    IDC_FETCH      = 1002,   // "جلب الجودات"
    IDC_DOWNLOAD   = 1003,   // "تنزيل"
    IDC_CANCEL     = 1004,
    IDC_QUALITY    = 1005,   // list of available formats
    IDC_PROGRESS   = 1008,
    IDC_STATUS     = 1009,
    IDC_LOG        = 1010,
    IDC_TITLE      = 1013,   // fetched video title (static text)
    IDC_DIR        = 1014,
    IDC_BROWSE     = 1015,
    IDC_LBL_URL    = 1016,
    IDC_LBL_QUALITY= 1017,
    IDC_LBL_DIR    = 1018,
    IDC_SETUP      = 1019    // "⚙ الأدوات" — download/update yt-dlp + ffmpeg
};

// ------------------------------------------------------------
//  Globals
// ------------------------------------------------------------
static HINSTANCE g_hInst;
static HWND g_hUrl, g_hFetch, g_hDownload, g_hCancel, g_hQuality;
static HWND g_hProgress, g_hStatus, g_hLog, g_hTitle, g_hDir, g_hBrowse;
static HWND g_hSetup;
static HWND g_lblUrl, g_lblQuality, g_lblDir;
static ytdlp_gui::Downloader g_downloader;
static ytdlp_gui::VideoInfo g_video;   // last fetched formats
// The format id / flags for each combo index (parallel arrays).
static std::vector<std::string> g_comboIds;
static std::vector<bool>        g_comboAudio;
static std::vector<bool>        g_comboMp3;
static HFONT g_font = nullptr;
static HFONT g_fontMono = nullptr;
static HBRUSH g_hbrBkg = nullptr;
static UINT g_dpi = 96;
static std::wstring g_ytdlp;    // resolved yt-dlp path ("" = not found)
static std::wstring g_ffmpeg;   // resolved ffmpeg path ("" = not found)

// Scales a 96-DPI (logical) value to the current monitor DPI.
static int S(int v) { return MulDiv(v, (int)g_dpi, 96); }

// ------------------------------------------------------------
//  Encoding helpers
// ------------------------------------------------------------
static std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

static std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(),
                                nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n,
                        nullptr, nullptr);
    return s;
}

// ------------------------------------------------------------
//  Log / status
// ------------------------------------------------------------
static void appendLog(const std::wstring& line) {
    int len = GetWindowTextLengthW(g_hLog);
    // Keep the read-only log bounded: a long download can print a lot.
    if (len > 300000) {
        SendMessageW(g_hLog, EM_SETSEL, 0, 120000);
        SendMessageW(g_hLog, EM_REPLACESEL, FALSE, (LPARAM)L"");
        len = GetWindowTextLengthW(g_hLog);
    }
    SendMessageW(g_hLog, EM_SETSEL, len, len);
    SendMessageW(g_hLog, EM_REPLACESEL, FALSE, (LPARAM)line.c_str());
    SendMessageW(g_hLog, EM_SCROLLCARET, 0, 0);
}

// Appends a timestamped line to the log control.
static void logLine(const std::string& utf8) {
    if (!g_hLog) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t stamp[24];
    swprintf(stamp, 24, L"[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);
    appendLog(std::wstring(stamp) + utf8ToWide(utf8) + L"\r\n");
}

static void logLineW(const std::wstring& text) { logLine(wideToUtf8(text)); }

static void setStatus(const std::wstring& text) {
    if (g_hStatus) SetWindowTextW(g_hStatus, text.c_str());
}

// ------------------------------------------------------------
//  Combo-box population from a VideoInfo
// ------------------------------------------------------------

// One user-visible row in the qualities combo.
struct QualityRow {
    std::wstring label;    // shown to the user
    std::string  formatId; // passed to yt-dlp -f ("" = let yt-dlp decide)
    bool         audio;    // audio-only row (no re-encode)?
    bool         mp3;      // convert to MP3?
};

// Builds the visible rows: best-combined entry, one per video height
// (best format at that height), audio-only formats, then MP3.
static std::vector<QualityRow> buildQualityRows(const ytdlp_gui::VideoInfo& v) {
    using namespace ytdlp_gui;
    std::vector<QualityRow> rows;

    // 1) "best available" row (no explicit id).
    rows.push_back({ L"أفضل جودة متاحة (تلقائي)", "", false, false });

    // 2) one row per distinct video height, best format per height.
    //    yt-dlp lists formats worst -> best, so walking backwards finds
    //    the best variant of every height first.
    std::vector<int> seenHeights;
    for (size_t i = v.formats.size(); i-- > 0; ) {
        const FormatInfo& f = v.formats[i];
        if (!f.hasVideo() || f.height <= 0) continue;
        if (f.id.empty()) continue; // unusable without a format id
        bool seen = false;
        for (int h : seenHeights) if (h == f.height) { seen = true; break; }
        if (seen) continue;
        seenHeights.push_back(f.height);

        std::wstring label = std::to_wstring(f.height) + L"p";
        if (f.fps > 30) label += L" " + std::to_wstring(f.fps) + L"fps";
        if (!f.ext.empty()) label += L" (" + utf8ToWide(f.ext) + L")";
        if (f.filesize > 0)
            label += L" — " + utf8ToWide(humanSize((double)f.filesize));
        else if (f.tbr > 0) {
            wchar_t buf[32];
            swprintf(buf, 32, L" — %.0f kbps", f.tbr);
            label += buf;
        }
        if (!f.hasAudio()) label += L" + صوت";
        rows.push_back({ label, f.id, false, false });
    }

    // 3) audio-only rows, de-duplicated by extension + bitrate.
    std::vector<std::wstring> seenAudio;
    for (size_t i = v.formats.size(); i-- > 0; ) {
        const FormatInfo& f = v.formats[i];
        if (!f.hasAudio() || f.hasVideo() || f.id.empty()) continue;
        wchar_t key[64];
        swprintf(key, 64, L"%ls|%.0f", utf8ToWide(f.ext).c_str(), f.tbr);
        bool seen = false;
        for (const std::wstring& k : seenAudio) if (k == key) { seen = true; break; }
        if (seen) continue;
        seenAudio.push_back(key);

        std::wstring label = L"صوت فقط ";
        if (!f.ext.empty()) label += utf8ToWide(f.ext) + L" ";
        if (f.tbr > 0) {
            wchar_t buf[32];
            swprintf(buf, 32, L"%.0f kbps", f.tbr);
            label += buf;
        }
        if (f.filesize > 0)
            label += L" — " + utf8ToWide(humanSize((double)f.filesize));
        rows.push_back({ label, f.id, true, false });
    }

    // 4) MP3 conversion row (workflow for phones/car players).
    rows.push_back({ L"صوت فقط MP3 (تحويل)", "", true, true });
    return rows;
}

static void fillQualityCombo(const ytdlp_gui::VideoInfo& v) {
    SendMessageW(g_hQuality, CB_RESETCONTENT, 0, 0);
    g_comboIds.clear();
    g_comboAudio.clear();
    g_comboMp3.clear();
    for (const QualityRow& r : buildQualityRows(v)) {
        ComboBox_AddString(g_hQuality, r.label.c_str());
        g_comboIds.push_back(r.formatId);
        g_comboAudio.push_back(r.audio);
        g_comboMp3.push_back(r.mp3);
    }
    ComboBox_SetCurSel(g_hQuality, 0);
}

// ------------------------------------------------------------
//  Busy state
// ------------------------------------------------------------
static void setBusy(bool busy) {
    EnableWindow(g_hSetup, !busy);
    EnableWindow(g_hFetch, !busy);
    EnableWindow(g_hDownload, !busy && !g_comboIds.empty());
    EnableWindow(g_hUrl, !busy);
    EnableWindow(g_hQuality, !busy);
    EnableWindow(g_hBrowse, !busy);
    EnableWindow(g_hDir, !busy);
    EnableWindow(g_hCancel, busy);
}

// ------------------------------------------------------------
//  DPI + fonts
// ------------------------------------------------------------
static UINT systemDpi() {
    HDC dc = GetDC(nullptr);
    UINT d = dc ? (UINT)GetDeviceCaps(dc, LOGPIXELSY) : 96u;
    if (dc) ReleaseDC(nullptr, dc);
    return d < 96 ? 96u : d;
}

// GetDpiForWindow() is loaded dynamically: it only exists on Windows 10+,
// and this way the build works with older SDK headers too.
static UINT windowDpi(HWND hwnd) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        typedef UINT (WINAPI *GetDpiForWindowFn)(HWND);
        auto fn = (GetDpiForWindowFn)GetProcAddress(user32, "GetDpiForWindow");
        if (fn) {
            UINT d = fn(hwnd);
            if (d >= 96) return d;
        }
    }
    return systemDpi();
}

static BOOL CALLBACK setFontProc(HWND h, LPARAM lp) {
    SendMessageW(h, WM_SETFONT, (WPARAM)lp, TRUE);
    return TRUE;
}

static void createFonts(HWND hwnd) {
    HFONT ui = CreateFontW(-MulDiv(9, (int)g_dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT mono = CreateFontW(-MulDiv(9, (int)g_dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

    HFONT oldUi = g_font, oldMono = g_fontMono;
    g_font = ui ? ui : oldUi;
    g_fontMono = mono ? mono : oldMono;

    EnumChildWindows(hwnd, setFontProc, (LPARAM)g_font);
    if (g_hLog) SendMessageW(g_hLog, WM_SETFONT, (WPARAM)g_fontMono, TRUE);

    if (oldUi && oldUi != g_font) DeleteObject(oldUi);
    if (oldMono && oldMono != g_fontMono) DeleteObject(oldMono);
}

// ------------------------------------------------------------
//  Layout — right-to-left rows, all values in logical units
// ------------------------------------------------------------
static void layoutChildren(HWND hwnd) {
    if (!g_hUrl || !g_hLog) return;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int W = rc.right, H = rc.bottom;
    if (W <= 0 || H <= 0) return;

    const int m      = S(12);   // margin
    const int gap    = S(8);
    const int rowH   = S(28);
    const int btnW   = S(124);
    const int labelW = S(92);
    const int lineH  = S(20);
    const int right  = W - m;   // right edge (RTL rows start here)

    int y = m;

    // ---- row 1: [actions]  [URL edit]  [label]  (right-to-left) --------
    MoveWindow(g_lblUrl, right - labelW, y + S(5), labelW, lineH, TRUE);
    const int editX = m + btnW + gap;
    int editW = (right - labelW - gap) - editX;
    if (editW < S(140)) editW = S(140);
    MoveWindow(g_hUrl, editX, y, editW, rowH, TRUE);
    MoveWindow(g_hFetch, m, y, btnW, rowH, TRUE);

    // ---- row 2: fetched title -----------------------------------------
    y += rowH + S(4);
    MoveWindow(g_hTitle, m, y, W - 2 * m, lineH, TRUE);

    // ---- row 3: [download][cancel]  [combo]  [label] -------------------
    y += S(22);
    MoveWindow(g_lblQuality, right - labelW, y + S(5), labelW, lineH, TRUE);
    const int cancelW = S(88);
    const int comboX = m + btnW + gap + cancelW + gap;
    int comboW = (right - labelW - gap) - comboX;
    if (comboW < S(140)) comboW = S(140);
    MoveWindow(g_hQuality, comboX, y, comboW, S(280), TRUE);
    MoveWindow(g_hDownload, m, y, btnW, rowH, TRUE);
    MoveWindow(g_hCancel, m + btnW + gap, y, cancelW, rowH, TRUE);

    // ---- row 4: [tools][browse]  [dir edit]  [label] -------------------
    y += rowH + S(6);
    const int browseW = S(100);
    const int setupW  = S(104);
    MoveWindow(g_lblDir, right - labelW, y + S(5), labelW, lineH, TRUE);
    const int dirX = m + setupW + gap + browseW + gap;
    int dirW = (right - labelW - gap) - dirX;
    if (dirW < S(140)) dirW = S(140);
    MoveWindow(g_hDir, dirX, y, dirW, rowH, TRUE);
    MoveWindow(g_hBrowse, m + setupW + gap, y, browseW, rowH, TRUE);
    MoveWindow(g_hSetup, m, y, setupW, rowH, TRUE);

    // ---- progress / status --------------------------------------------
    y += rowH + S(10);
    MoveWindow(g_hProgress, m, y, W - 2 * m, S(20), TRUE);
    y += S(20) + S(2);
    MoveWindow(g_hStatus, m, y, W - 2 * m, lineH, TRUE);

    // ---- log fills the rest -------------------------------------------
    y += lineH + S(8);
    int logH = H - y - m;
    if (logH < S(60)) logH = S(60);
    MoveWindow(g_hLog, m, y, W - 2 * m, logH, TRUE);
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

static HWND makeLabel(HWND parent, const wchar_t* text, int id) {
    return CreateWindowW(L"STATIC", text,
        WS_CHILD | WS_VISIBLE | SS_RIGHT,
        0, 0, S(10), S(10), parent, (HMENU)(INT_PTR)id, g_hInst, nullptr);
}

// SHBrowseForFolder callback: pre-selects the current folder.
static int CALLBACK browseCallback(HWND h, UINT msg, LPARAM, LPARAM data) {
    if (msg == BFFM_INITIALIZED && data)
        SendMessageW(h, BFFM_SETSELECTION, TRUE, data);
    return 0;
}

// Enter inside the URL box starts the "fetch" action.
static WNDPROC g_urlEditProc = nullptr;
static LRESULT CALLBACK urlEditProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_CHAR && w == VK_RETURN) {
        HWND parent = GetParent(h);
        PostMessageW(parent, WM_COMMAND, MAKEWPARAM(IDC_FETCH, BN_CLICKED), 0);
        return 0;
    }
    return CallWindowProcW(g_urlEditProc, h, msg, w, l);
}

static std::wstring defaultDownloadDir() {
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &path))) {
        out = path;
        out += L"\\yt-dlp-gui";
        CoTaskMemFree(path);
    } else {
        out = L"%USERPROFILE%\\Videos\\yt-dlp-gui";
    }
    return out;
}

// ------------------------------------------------------------
//  Tools setup (yt-dlp + ffmpeg), done in-app
// ------------------------------------------------------------
static void startToolsSetup(HWND hwnd, bool needYtdlp, bool needFfmpeg) {
    if (ytdlp_gui::setupRunning()) return;
    setBusy(true);
    SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
    // Indeterminate progress: downloads do not report byte progress.
    SendMessageW(g_hProgress, PBM_SETMARQUEE, TRUE, 40);
    setStatus(L"جارٍ تنزيل الأدوات… قد يستغرق دقائق");
    logLineW(L"[setup] downloading yt-dlp/ffmpeg into " + ytdlp_gui::toolsDir());
    if (!ytdlp_gui::setupToolsAsync(hwnd, needYtdlp, needFfmpeg)) {
        SendMessageW(g_hProgress, PBM_SETMARQUEE, FALSE, 0);
        setBusy(false);
        setStatus(L"هناك عملية قيد التنفيذ بالفعل");
    }
}

// Asks the user (Arabic) and, on "yes", downloads whatever is missing.
// With everything installed the same button offers an update instead.
static void promptToolsSetup(HWND hwnd) {
    if (ytdlp_gui::setupRunning()) return;
    g_ytdlp  = ytdlp_gui::resolveTool(L"yt-dlp");
    g_ffmpeg = ytdlp_gui::resolveTool(L"ffmpeg");

    bool needYtdlp = g_ytdlp.empty();
    bool needFfmpeg = g_ffmpeg.empty();

    if (!needYtdlp && !needFfmpeg) {
        if (MessageBoxW(hwnd,
                L"الأدوات جاهزة بالفعل:\n"
                L"yt-dlp + ffmpeg\n\n"
                L"هل تريد تحديثها الآن؟\n"
                L"(يفيد إذا توقّف التنزيل بسبب تغييرات المواقع)",
                L"تحديث الأدوات",
                MB_ICONQUESTION | MB_YESNO | MB_RTLREADING) != IDYES)
            return;
        needYtdlp = needFfmpeg = true;
    } else {
        std::wstring q = L"لكي يعمل البرنامج كاملًا يحتاج تنزيل:\n\n";
        if (needYtdlp)  q += L"  • yt-dlp   (محرّك التنزيل — ضروري)\n";
        if (needFfmpeg) q += L"  • ffmpeg   (دمج الصوت مع الصورة + MP3)\n";
        q += L"\nسيُحمَّلان تلقائيًا ويُحفظان داخل مجلد البرنامج،\n"
             L"ثم يعمل كل شيء بدون أي إعداد.\n\n"
             L"هل تريد التنزيل الآن؟ (يحتاج إنترنت)";
        if (MessageBoxW(hwnd, q.c_str(), L"تجهيز الأدوات",
                        MB_ICONQUESTION | MB_YESNO | MB_RTLREADING) != IDYES) {
            logLineW(L"[info] tools setup skipped — put yt-dlp.exe and ffmpeg.exe "
                     L"next to the app if you prefer manual install");
            return;
        }
    }
    startToolsSetup(hwnd, needYtdlp, needFfmpeg);
}

// ------------------------------------------------------------
//  Window procedure
// ------------------------------------------------------------
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {

    case WM_CREATE: {
        g_dpi = windowDpi(hwnd);

        // Row 1: link + fetch button
        g_lblUrl = makeLabel(hwnd, L"رابط الفيديو:", IDC_LBL_URL);
        g_hUrl = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL,
            0, 0, S(10), S(26), hwnd, (HMENU)(INT_PTR)IDC_URL, g_hInst, nullptr);
        {
            g_urlEditProc = (WNDPROC)SetWindowLongPtrW(g_hUrl, GWLP_WNDPROC,
                                                      (LONG_PTR)urlEditProc);
        }
        g_hFetch = makeButton(hwnd, L"جلب الجودات ⟳", IDC_FETCH, 0, 0, S(10), S(30), true);

        // Row 2: fetched title (read-only)
        g_hTitle = CreateWindowW(L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_ENDELLIPSIS,
            0, 0, S(10), S(20), hwnd, (HMENU)(INT_PTR)IDC_TITLE, g_hInst, nullptr);

        // Row 3: quality combo + download / cancel
        g_lblQuality = makeLabel(hwnd, L"الجودة:", IDC_LBL_QUALITY);
        g_hQuality = CreateWindowW(L"COMBOBOX", L"",
            CBS_DROPDOWNLIST | WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL,
            0, 0, S(10), S(280), hwnd, (HMENU)(INT_PTR)IDC_QUALITY, g_hInst, nullptr);
        ComboBox_AddString(g_hQuality, L"الصق الرابط ثم اضغط «جلب الجودات»");
        ComboBox_SetCurSel(g_hQuality, 0);

        g_hDownload = makeButton(hwnd, L"⬇ تنزيل", IDC_DOWNLOAD, 0, 0, S(10), S(34), true);
        g_hCancel   = makeButton(hwnd, L"إلغاء", IDC_CANCEL, 0, 0, S(10), S(28));
        EnableWindow(g_hDownload, FALSE); // needs fetched qualities first
        EnableWindow(g_hCancel, FALSE);

        // Row 4: output folder
        g_lblDir = makeLabel(hwnd, L"مجلد الحفظ:", IDC_LBL_DIR);
        g_hDir = CreateWindowW(L"EDIT", defaultDownloadDir().c_str(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL,
            0, 0, S(10), S(26), hwnd, (HMENU)(INT_PTR)IDC_DIR, g_hInst, nullptr);
        g_hBrowse = makeButton(hwnd, L"استعراض…", IDC_BROWSE, 0, 0, S(10), S(30));
        g_hSetup  = makeButton(hwnd, L"⚙ الأدوات", IDC_SETUP, 0, 0, S(10), S(30));

        // Progress / status / log
        g_hProgress = CreateWindowW(PROGRESS_CLASSW, nullptr,
            WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
            0, 0, S(10), S(20), hwnd, (HMENU)(INT_PTR)IDC_PROGRESS, g_hInst, nullptr);
        SendMessageW(g_hProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
        SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);

        g_hStatus = CreateWindowW(L"STATIC", L"الصق الرابط ثم اضغط «جلب الجودات»",
            WS_CHILD | WS_VISIBLE | SS_RIGHT,
            0, 0, S(10), S(20), hwnd, (HMENU)(INT_PTR)IDC_STATUS, g_hInst, nullptr);

        g_hLog = CreateWindowW(L"EDIT", nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_BORDER |
            ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
            0, 0, S(10), S(60), hwnd, (HMENU)(INT_PTR)IDC_LOG, g_hInst, nullptr);

        createFonts(hwnd);
        g_hbrBkg = CreateSolidBrush(RGB(246, 247, 250));

        layoutChildren(hwnd);
        SetFocus(g_hUrl);

        // Startup environment report.
        if (!g_ytdlp.empty())
            logLineW(L"[info] yt-dlp: " + g_ytdlp);
        else
            logLineW(L"[warn] yt-dlp not found — press «⚙ الأدوات» to install it");
        if (!g_ffmpeg.empty())
            logLineW(L"[info] ffmpeg: " + g_ffmpeg);
        else
            logLineW(L"[warn] ffmpeg not found — press «⚙ الأدوات» to install it "
                     L"(needed to merge audio+video and to make MP3).");
        return 0;
    }

    case WM_SIZE:
        layoutChildren(hwnd);
        return 0;

    case WM_DPICHANGED: {
        const UINT newDpi = HIWORD(wParam);
        if (newDpi >= 96) g_dpi = newDpi;
        createFonts(hwnd);
        RECT* suggested = (RECT*)lParam;
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left,
                     suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        layoutChildren(hwnd);
        return 0;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC hdc = (HDC)wParam;
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(28, 30, 38));
        return (LRESULT)g_hbrBkg;
    }

    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        SetBkMode(hdc, OPAQUE);
        SetBkColor(hdc, RGB(255, 255, 255));
        SetTextColor(hdc, RGB(20, 20, 28));
        return (LRESULT)GetStockObject(WHITE_BRUSH);
    }

    case WM_ERASEBKGND: {
        HDC hdc = (HDC)wParam;
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, g_hbrBkg);
        return 1;
    }

    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = S(700);
        mmi->ptMinTrackSize.y = S(520);
        return 0;
    }

    // ---- worker-thread notifications ------------------------------
    case ytdlp_gui::WM_APP_PROGRESS: {
        auto* p = reinterpret_cast<ytdlp_gui::ProgressInfo*>(wParam);
        const int pct = (int)(p->percent + 0.5);
        SendMessageW(g_hProgress, PBM_SETPOS, pct, 0);

        std::wstring s = std::to_wstring(pct) + L"٪";
        if (p->totalSize > 0) {
            s += L"  •  " + utf8ToWide(ytdlp_gui::humanSize((double)p->downloaded)) +
                 L" / " + utf8ToWide(ytdlp_gui::humanSize((double)p->totalSize));
        }
        if (p->speedBps > 0) {
            s += L"  •  " + utf8ToWide(ytdlp_gui::humanSize(p->speedBps)) + L"/ث";
        }
        if (p->etaSec > 0) {
            s += L"  •  المتبقي " + utf8ToWide(ytdlp_gui::humanTime(p->etaSec));
        }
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
        const LPARAM err = lParam;
        setBusy(false);
        if (!v) {
            SendMessageW(g_hQuality, CB_RESETCONTENT, 0, 0);
            ComboBox_AddString(g_hQuality, L"تعذّر الجلب — أعد المحاولة");
            ComboBox_SetCurSel(g_hQuality, 0);
            g_comboIds.clear();
            g_comboAudio.clear();
            g_comboMp3.clear();
            EnableWindow(g_hDownload, FALSE);
            setStatus(L"تعذّر جلب الجودات");

            std::wstring why;
            if (err == 2) {
                why = L"هذا الرابط قائمة تشغيل. افتح رابط فيديو واحد.";
                logLine("[error] playlist URLs are not supported — open one video");
            } else if (err == 1) {
                why = L"لا توجد صيغ قابلة للتنزيل في هذا الرابط.";
                logLine("[error] no downloadable formats found for this URL");
            } else if (err == 3) {
                why = L"لم يتم العثور على yt-dlp أو تعذّر تشغيله.";
                logLine("[error] yt-dlp could not be started");
            } else {
                why = L"فشل yt-dlp — قد يكون الرابط غير صالح أو الشبكة متوقفة.";
                logLine("[error] yt-dlp failed — invalid URL or network error "
                        "(see the log above)");
            }
            if (g_ytdlp.empty()) {
                // The real fix is to install yt-dlp, so offer it directly.
                promptToolsSetup(hwnd);
                return 0;
            }
            MessageBoxW(hwnd,
                (L"تعذّر جلب الجودات.\n\n" + why +
                 L"\n\nراجع السجل في الأسفل لتفاصيل الخطأ.").c_str(),
                L"خطأ", MB_ICONERROR | MB_OK | MB_RTLREADING);
            return 0;
        }

        g_video = *v;
        const std::wstring title = utf8ToWide(v->title);
        SetWindowTextW(g_hTitle, title.empty()
            ? L"العنوان: (بدون عنوان)"
            : (L"العنوان: " + title).c_str());
        fillQualityCombo(*v);
        EnableWindow(g_hDownload, TRUE);
        SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
        setStatus(L"اختر الجودة ثم اضغط «تنزيل»");
        logLine("[info] fetched " + std::to_string(v->formats.size()) +
                " formats: " + v->title);
        delete v;
        return 0;
    }

    case ytdlp_gui::WM_APP_DONE: {
        auto* p = reinterpret_cast<ytdlp_gui::ProgressInfo*>(wParam);
        const DWORD exitCode = (DWORD)lParam;
        const bool failed    = (p->etaSec == ytdlp_gui::Downloader::ETA_FAILED);
        const bool cancelled = (p->etaSec == ytdlp_gui::Downloader::ETA_CANCELLED);
        delete p;

        if (failed) {
            setStatus(L"فشل التنزيل — راجع السجل");
            SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
            logLine("[error] download failed (exit " + std::to_string(exitCode) + ")");
            MessageBoxW(hwnd,
                L"فشل التنزيل.\nراجع السجل أدناه لتفاصيل الخطأ من yt-dlp.",
                L"خطأ", MB_ICONERROR | MB_OK | MB_RTLREADING);
        } else if (cancelled) {
            setStatus(L"أُلغي التنزيل");
            SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
            logLine("[info] download cancelled by user");
        } else {
            setStatus(L"اكتمل التنزيل ✔");
            SendMessageW(g_hProgress, PBM_SETPOS, 100, 0);
            logLine("[done] download finished successfully");
        }
        setBusy(false);
        return 0;
    }

    case ytdlp_gui::WM_APP_TOOLS: {
        auto* r = reinterpret_cast<ytdlp_gui::ToolsResult*>(wParam);
        SendMessageW(g_hProgress, PBM_SETMARQUEE, FALSE, 0);
        SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
        setBusy(false);
        g_ytdlp  = r->ytdlpPath;
        g_ffmpeg = r->ffmpegPath;
        if (!r->ytdlpPath.empty())  logLineW(L"[info] yt-dlp: " + r->ytdlpPath);
        if (!r->ffmpegPath.empty()) logLineW(L"[info] ffmpeg: " + r->ffmpegPath);
        logLineW(r->message);
        setStatus(r->message);
        if (!r->ytdlpOk) {
            MessageBoxW(hwnd, r->message.c_str(), L"لم تكتمل الأدوات",
                        MB_ICONERROR | MB_OK | MB_RTLREADING);
        }
        delete r;
        return 0;
    }

    // ---- commands ---------------------------------------------------
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);

        if (id == IDC_FETCH && code == BN_CLICKED) {
            if (g_downloader.running()) return 0;
            wchar_t url[2048] = L"";
            GetWindowTextW(g_hUrl, url, 2048);
            // Trim leading/trailing spaces: pasted links often carry them.
            std::wstring u(url);
            size_t b = u.find_first_not_of(L" \t\r\n");
            size_t e = u.find_last_not_of(L" \t\r\n");
            u = (b == std::wstring::npos) ? L"" : u.substr(b, e - b + 1);
            if (u.empty()) {
                MessageBoxW(hwnd, L"الصق رابط الفيديو أولًا.", L"تنبيه",
                            MB_ICONWARNING | MB_OK | MB_RTLREADING);
                SetFocus(g_hUrl);
                return 0;
            }
            SetWindowTextW(g_hUrl, u.c_str());

            // Reset previous state.
            SendMessageW(g_hQuality, CB_RESETCONTENT, 0, 0);
            ComboBox_AddString(g_hQuality, L"جارٍ الجلب…");
            ComboBox_SetCurSel(g_hQuality, 0);
            g_comboIds.clear();
            g_comboAudio.clear();
            g_comboMp3.clear();
            EnableWindow(g_hDownload, FALSE);
            SetWindowTextW(g_hTitle, L"");
            SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
            logLine("[fetch] " + wideToUtf8(u));
            if (!g_downloader.fetchFormats(u, g_ytdlp, hwnd)) {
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
            if (g_downloader.running()) return 0;
            wchar_t url[2048] = L"";
            GetWindowTextW(g_hUrl, url, 2048);
            if (!url[0]) {
                MessageBoxW(hwnd, L"الصق رابط الفيديو أولًا.", L"تنبيه",
                            MB_ICONWARNING | MB_OK | MB_RTLREADING);
                SetFocus(g_hUrl);
                return 0;
            }
            wchar_t dir[MAX_PATH] = L"";
            GetWindowTextW(g_hDir, dir, MAX_PATH);
            if (dir[0]) CreateDirectoryW(dir, nullptr); // best effort

            ytdlp_gui::DownloadOptions opts;
            opts.url = url;
            opts.outputDir = dir;
            opts.ytdlpPath = g_ytdlp;
            opts.ffmpegAvailable = !g_ffmpeg.empty();
            const int sel = ComboBox_GetCurSel(g_hQuality);
            if (sel >= 0 && sel < (int)g_comboIds.size()) {
                if (!g_comboIds[sel].empty()) {
                    std::wstring fid;
                    for (char ch : g_comboIds[sel]) fid += (wchar_t)ch;
                    opts.formatId = fid;
                }
                opts.audioOnly    = g_comboAudio[sel];
                opts.audioOnlyMp3 = g_comboMp3[sel];
            }

            if (!opts.ffmpegAvailable) {
                logLineW(L"[warn] ffmpeg is missing: downloading a single "
                         L"ready-made stream (lower quality) — press «⚙ الأدوات» "
                         L"to install it for 1080p+ and MP3");
            }
            logLine("[start] " + wideToUtf8(opts.url));
            SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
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
            if (ytdlp_gui::setupRunning()) {
                setStatus(L"لا يمكن الإلغاء أثناء تجهيز الأدوات");
                return 0;
            }
            logLine("[info] cancellation requested");
            setStatus(L"جارٍ الإلغاء…");
            g_downloader.stop();
            setBusy(false);
            return 0;
        }

        if (id == IDC_SETUP) {
            promptToolsSetup(hwnd);
            return 0;
        }

        if (id == IDC_BROWSE) {
            wchar_t dir[MAX_PATH] = L"";
            GetWindowTextW(g_hDir, dir, MAX_PATH);
            BROWSEINFOW bi{};
            bi.hwndOwner = hwnd;
            bi.lpszTitle = L"اختر مجلد الحفظ";
            bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_USENEWUI | BIF_NEWDIALOGSTYLE;
            bi.lpfn = browseCallback;
            bi.lParam = (LPARAM)dir;
            PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
            if (pidl) {
                wchar_t chosen[MAX_PATH] = L"";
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
        if (g_font) DeleteObject(g_font);
        if (g_fontMono) DeleteObject(g_fontMono);
        if (g_hbrBkg) DeleteObject(g_hbrBkg);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ------------------------------------------------------------
//  Entry point
// ------------------------------------------------------------
static void enableDpiAwareness() {
    // Per-monitor v2 when available (the embedded manifest already asks
    // for it; this covers builds where the manifest is not linked).
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        typedef BOOL (WINAPI *SetDpiAwarenessFn)(HANDLE);
        auto fn = (SetDpiAwarenessFn)GetProcAddress(user32,
                                                    "SetProcessDpiAwarenessContext");
        if (fn && fn((HANDLE)-4)) return; // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    }
    SetProcessDPIAware();
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    g_hInst = hInst;

    // Needed by SHGetKnownFolderPath (default "Videos" folder).
    const HRESULT comInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    enableDpiAwareness();
    g_dpi = systemDpi();

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_WIN95_CLASSES | ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&icc);

    g_ytdlp  = ytdlp_gui::resolveTool(L"yt-dlp");
    g_ffmpeg = ytdlp_gui::resolveTool(L"ffmpeg");

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = nullptr; // painted in WM_ERASEBKGND
    wc.lpszClassName = L"YtDlpGuiWnd";
    RegisterClassW(&wc);

    // Size the window so the *client* area is 760x620 logical pixels.
    const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    RECT rc{0, 0, S(760), S(620)};
    AdjustWindowRectEx(&rc, style, FALSE, 0);

    HWND hwnd = CreateWindowExW(
        WS_EX_APPWINDOW | WS_EX_CONTROLPARENT,
        L"YtDlpGuiWnd",
        L"محمّل الفيديوهات — yt-dlp GUI",
        style,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hInst, nullptr);

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    // First run / missing tools: offer the in-app download immediately.
    if (g_ytdlp.empty() || g_ffmpeg.empty()) promptToolsSetup(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) { // Tab / Shift+Tab navigation
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (SUCCEEDED(comInit)) CoUninitialize();
    return (int)msg.wParam;
}
