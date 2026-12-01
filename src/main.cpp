// ============================================================
//  main.cpp — Win32 GUI front-end for yt-dlp
//
//  Design goals:
//    * one obvious action: paste a link, pick a quality, press
//      the big button (it even switches from "fetch" to
//      "download" on its own);
//    * a clean, modern flat look — gradient header, rounded
//      white cards, custom buttons with hover states and a slim
//      progress bar — all hand-drawn with GDI, no frameworks;
//    * Arabic RTL throughout, DPI aware, resizable.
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
#include <shellapi.h>

#include <memory>
#include <string>
#include <vector>

#include "downloader.h"
#include "drive.h"
#include "parser.h"
#include "theme.h"
#include "tools.h"

// The theme lives in ytdlp_gui::theme; a short alias keeps the UI code tidy.
namespace theme = ytdlp_gui::theme;

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#endif

// ------------------------------------------------------------
//  Control ids
// ------------------------------------------------------------
enum {
    IDC_URL     = 1001,
    IDC_PRIMARY = 1002,   // big button: "جلب الجودات" then "تنزيل"
    IDC_CANCEL  = 1003,
    IDC_QUALITY = 1004,
    IDC_DIR     = 1005,
    IDC_BROWSE  = 1006,
    IDC_TOOLS   = 1007,
    IDC_LOG     = 1010
};

// ------------------------------------------------------------
//  Theme icons (Segoe MDL2 Assets code points)
// ------------------------------------------------------------
static const wchar_t* const kIconRefresh  = L"\uE72C";
static const wchar_t* const kIconDownload = L"\uE896";
static const wchar_t* const kIconCancel   = L"\uE711";
static const wchar_t* const kIconFolder   = L"\uE8B7";
static const wchar_t* const kIconTools    = L"\uE713";
static const wchar_t* const kIconVideo    = L"\uE714";

// ------------------------------------------------------------
//  State
// ------------------------------------------------------------
enum class Phase { NoUrl, NeedFetch, Fetching, Ready, Downloading };

static HINSTANCE g_hInst;
static HWND g_hUrl, g_hQuality, g_hPrimary, g_hCancel, g_hDir, g_hBrowse, g_hTools, g_hLog;
static ytdlp_gui::Downloader g_downloader;
static ytdlp_gui::VideoInfo g_video;
static std::vector<std::string> g_comboIds;
static std::vector<bool>        g_comboAudio;
static std::vector<bool>        g_comboMp3;
// Google Drive rows carry a direct URL instead of a yt-dlp format id.
static std::vector<std::wstring> g_comboNames;
static std::vector<std::wstring> g_comboUrls;
static std::string  g_driveKey;                 // API key (ASCII), "" = not set
static std::wstring g_qualityCaption = L"الجودة";
static std::wstring g_ytdlp;
static std::wstring g_ffmpeg;
static std::wstring g_videoTitle;
static std::wstring g_statusText;
// 0 = hint (muted), 1 = normal, 2 = success, 3 = error
static int    g_statusKind = 0;
static Phase g_phase = Phase::NoUrl;
static bool  g_setupBusy = false;
static int   g_percent = 0;
static bool  g_indeterminate = false;
static int   g_marqueePhase = 0;
static bool  g_suppressChange = false;
static HWND  g_hotButton = nullptr;
static UINT  g_dpi = 96;
static theme::Fonts g_fonts;
static HBRUSH g_hbrField = nullptr;
static HBRUSH g_hbrCard = nullptr;
static WNDPROC g_urlEditProc = nullptr;

static constexpr UINT_PTR kMarqueeTimer = 1;
static constexpr int kHeaderH = 96;

// Rectangles recomputed on every resize; painting and the controls both
// use them, so there is a single source of truth for the layout.
struct Layout {
    RECT header;
    RECT cardUrl, capUrl, urlField, urlEdit, titleLine;
    RECT capQuality, combo, primary, cancel;
    RECT cardDir, capDir, dirField, dirEdit, browse, tools;
    RECT cardState, statusText, progress;
    RECT cardLog, logTitle, logEdit;
    RECT headerTitle, headerSubtitle, badge;
};
static Layout L;

// ------------------------------------------------------------
//  Small helpers
// ------------------------------------------------------------
static int S(int v) { return MulDiv(v, (int)g_dpi, 96); }

static std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w((size_t)n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

static std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(),
                                nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string s((size_t)n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n,
                        nullptr, nullptr);
    return s;
}

static bool busyNow() {
    return g_phase == Phase::Fetching || g_phase == Phase::Downloading || g_setupBusy;
}

// ------------------------------------------------------------
//  Log
// ------------------------------------------------------------
static void appendLog(const std::wstring& line) {
    int len = GetWindowTextLengthW(g_hLog);
    if (len > 300000) {
        SendMessageW(g_hLog, EM_SETSEL, 0, 120000);
        SendMessageW(g_hLog, EM_REPLACESEL, FALSE, (LPARAM)L"");
        len = GetWindowTextLengthW(g_hLog);
    }
    SendMessageW(g_hLog, EM_SETSEL, len, len);
    SendMessageW(g_hLog, EM_REPLACESEL, FALSE, (LPARAM)line.c_str());
    SendMessageW(g_hLog, EM_SCROLLCARET, 0, 0);
}

static void logLine(const std::string& utf8) {
    if (!g_hLog) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t stamp[24];
    swprintf(stamp, 24, L"%02d:%02d:%02d  ", st.wHour, st.wMinute, st.wSecond);
    appendLog(std::wstring(stamp) + utf8ToWide(utf8) + L"\r\n");
}

static void logLineW(const std::wstring& text) { logLine(wideToUtf8(text)); }

// ------------------------------------------------------------
//  Status line + progress
// ------------------------------------------------------------
static void invalidateState(HWND hwnd) {
    InvalidateRect(hwnd, &L.cardState, FALSE);
}

static void setStatus(HWND hwnd, const std::wstring& text, int kind = 1) {
    g_statusText = text;
    g_statusKind = kind;
    invalidateState(hwnd);
}

static void setProgress(HWND hwnd, int percent, bool indeterminate) {
    g_percent = percent;
    g_indeterminate = indeterminate;
    if (indeterminate) {
        SetTimer(hwnd, kMarqueeTimer, 33, nullptr);
    } else {
        KillTimer(hwnd, kMarqueeTimer);
        g_marqueePhase = 0;
    }
    InvalidateRect(hwnd, &L.progress, FALSE);
}

// ------------------------------------------------------------
//  Buttons
// ------------------------------------------------------------
struct ButtonMeta {
    int id;
    theme::ButtonKind kind;
    const wchar_t* glyph;
};
static const ButtonMeta kButtons[] = {
    {IDC_PRIMARY, theme::ButtonKind::Primary,   kIconDownload},
    {IDC_CANCEL,  theme::ButtonKind::Ghost,     kIconCancel},
    {IDC_BROWSE,  theme::ButtonKind::Secondary, kIconFolder},
    {IDC_TOOLS,   theme::ButtonKind::Secondary, kIconTools}
};

static const ButtonMeta* buttonMeta(int id) {
    for (const ButtonMeta& b : kButtons)
        if (b.id == id) return &b;
    return nullptr;
}

// Hover / hand cursor / focus ring for the owner-drawn buttons.
static LRESULT CALLBACK buttonSubclass(HWND h, UINT msg, WPARAM w, LPARAM l,
                                       UINT_PTR, DWORD_PTR) {
    switch (msg) {
    case WM_MOUSEMOVE:
        if (g_hotButton != h) {
            g_hotButton = h;
            InvalidateRect(h, nullptr, TRUE);
        }
        {
            TRACKMOUSEEVENT tme{sizeof(TRACKMOUSEEVENT), TME_LEAVE, h, 0};
            TrackMouseEvent(&tme);
        }
        break;
    case WM_MOUSELEAVE:
        if (g_hotButton == h) {
            g_hotButton = nullptr;
            InvalidateRect(h, nullptr, TRUE);
        }
        break;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(h, nullptr, TRUE);
        break;
    }
    return DefSubclassProc(h, msg, w, l);
}

// Keeps the big button, the cancel button and the other inputs in sync with
// the current phase — this replaces a whole row of always-visible buttons.
static void refreshControls(HWND hwnd) {
    (void)hwnd;
    switch (g_phase) {
    case Phase::NoUrl:
    case Phase::NeedFetch:
        SetWindowTextW(g_hPrimary, L"جلب الجودات");
        break;
    case Phase::Fetching:
        SetWindowTextW(g_hPrimary, L"جارٍ الجلب…");
        break;
    case Phase::Ready:
        SetWindowTextW(g_hPrimary, L"تنزيل");
        break;
    case Phase::Downloading:
        SetWindowTextW(g_hPrimary, L"جارٍ التنزيل…");
        break;
    }

    const bool busy = busyNow();

    EnableWindow(g_hPrimary, busy ? FALSE : TRUE);
    EnableWindow(g_hCancel, (g_phase == Phase::Fetching || g_phase == Phase::Downloading)
                                ? TRUE : FALSE);
    EnableWindow(g_hUrl, busy ? FALSE : TRUE);
    EnableWindow(g_hDir, busy ? FALSE : TRUE);
    EnableWindow(g_hBrowse, busy ? FALSE : TRUE);
    EnableWindow(g_hTools, busy ? FALSE : TRUE);
    EnableWindow(g_hQuality, g_phase == Phase::Ready ? TRUE : FALSE);

    InvalidateRect(g_hPrimary, nullptr, TRUE);
    InvalidateRect(g_hCancel, nullptr, TRUE);
}

// ------------------------------------------------------------
//  Quality list
// ------------------------------------------------------------
struct QualityRow {
    std::wstring label;
    std::string  formatId;
    bool         audio;
    bool         mp3;
};

static std::vector<QualityRow> buildQualityRows(const ytdlp_gui::VideoInfo& v) {
    using namespace ytdlp_gui;
    std::vector<QualityRow> rows;
    rows.push_back({L"أفضل جودة متاحة (تلقائي)", "", false, false});

    std::vector<int> seenHeights;
    for (size_t i = v.formats.size(); i-- > 0; ) {
        const FormatInfo& f = v.formats[i];
        if (!f.hasVideo() || f.height <= 0 || f.id.empty()) continue;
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
        rows.push_back({label, f.id, false, false});
    }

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
        rows.push_back({label, f.id, true, false});
    }

    rows.push_back({L"صوت فقط MP3 (تحويل)", "", true, true});
    return rows;
}

static void fillQualityCombo(const ytdlp_gui::VideoInfo& v) {
    SendMessageW(g_hQuality, CB_RESETCONTENT, 0, 0);
    g_comboIds.clear();
    g_comboAudio.clear();
    g_comboMp3.clear();
    g_comboNames.clear();
    g_comboUrls.clear();
    g_qualityCaption = L"الجودة";
    for (const QualityRow& r : buildQualityRows(v)) {
        ComboBox_AddString(g_hQuality, r.label.c_str());
        g_comboIds.push_back(r.formatId);
        g_comboAudio.push_back(r.audio);
        g_comboMp3.push_back(r.mp3);
    }
    ComboBox_SetCurSel(g_hQuality, 0);
}

static void clearQualityCombo(const wchar_t* placeholder) {
    SendMessageW(g_hQuality, CB_RESETCONTENT, 0, 0);
    g_comboIds.clear();
    g_comboAudio.clear();
    g_comboMp3.clear();
    g_comboNames.clear();
    g_comboUrls.clear();
    ComboBox_AddString(g_hQuality, placeholder);
    ComboBox_SetCurSel(g_hQuality, 0);
}

// Fills the drop-down with the videos found in a Drive folder: name,
// quality, size and duration, plus the direct media URL for each row.
static void fillDriveCombo(const ytdlp_gui::DriveFetchResult& r) {
    using namespace ytdlp_gui;
    SendMessageW(g_hQuality, CB_RESETCONTENT, 0, 0);
    g_comboIds.clear(); g_comboAudio.clear(); g_comboMp3.clear();
    g_comboNames.clear(); g_comboUrls.clear();
    g_qualityCaption = L"الفيديوهات";

    size_t count = 0;
    for (const DriveFile& f : r.files) {
        if (!f.video) continue;
        std::wstring label = utf8ToWide(f.name);
        const std::string q = driveQualityLabel(f);
        if (!q.empty()) label += L"  —  " + utf8ToWide(q);
        if (f.size > 0) label += L"  •  " + utf8ToWide(humanSize((double)f.size));
        if (f.durationSec > 0) label += L"  •  " + utf8ToWide(humanTime(f.durationSec));

        ComboBox_AddString(g_hQuality, label.c_str());
        g_comboIds.push_back(f.id);
        g_comboAudio.push_back(false);
        g_comboMp3.push_back(false);
        g_comboNames.push_back(utf8ToWide(sanitizeFileName(f.name)));
        g_comboUrls.push_back(utf8ToWide(driveMediaUrl(f.id, g_driveKey)));
        ++count;
    }
    if (count > 0) ComboBox_SetCurSel(g_hQuality, 0);
    else ComboBox_AddString(g_hQuality, L"لا توجد فيديوهات في هذا المجلد");
}

// ------------------------------------------------------------
//  Layout
// ------------------------------------------------------------
static void setRect(RECT& r, int l, int t, int rr, int b) {
    r.left = l; r.top = t; r.right = rr; r.bottom = b;
}

static void layoutChildren(HWND hwnd) {
    if (!g_hUrl || !g_hLog) return;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int W = rc.right, H = rc.bottom;
    if (W <= 0 || H <= 0) return;

    const int m     = S(16);   // page margin
    const int gap   = S(12);   // gap between cards
    const int pad   = S(18);   // card padding
    const int rowH  = S(40);   // field / button height
    const int capH  = S(17);   // caption line

    setRect(L.header, 0, 0, W, S(kHeaderH));
    const int badge = S(54);
    setRect(L.badge, W - m - badge, S(21), W - m, S(21) + badge);
    setRect(L.headerTitle, m, S(20), L.badge.left - S(14), S(52));
    setRect(L.headerSubtitle, m, S(54), L.badge.left - S(14), S(76));

    int y = S(kHeaderH) + gap;

    // ---- card 1: link + quality -----------------------------------------
    const int card1H = pad + capH + S(6) + rowH + S(10) + S(18) + S(10) +
                       capH + S(6) + rowH + pad;
    setRect(L.cardUrl, m, y, W - m, y + card1H);
    const int ix = m + pad;
    const int iw = (W - m) - pad - ix;

    int cy = y + pad;
    setRect(L.capUrl, ix, cy, ix + iw, cy + capH);
    cy += capH + S(6);
    setRect(L.urlField, ix, cy, ix + iw, cy + rowH);
    setRect(L.urlEdit, ix + S(12), cy + S(8), ix + iw - S(12), cy + rowH - S(8));
    cy += rowH + S(10);

    setRect(L.titleLine, ix, cy, ix + iw, cy + S(18));
    cy += S(18) + S(10);

    setRect(L.capQuality, ix, cy, ix + iw, cy + capH);
    cy += capH + S(6);

    const int primaryW = S(164), cancelW = S(96);
    setRect(L.primary, ix, cy, ix + primaryW, cy + rowH);
    setRect(L.cancel, L.primary.right + S(8), cy, L.primary.right + S(8) + cancelW, cy + rowH);
    const int comboX = L.cancel.right + gap;
    const int comboW = (ix + iw) - comboX;
    setRect(L.combo, comboX, cy + (rowH - S(30)) / 2, comboX + comboW,
            cy + (rowH - S(30)) / 2 + S(30));

    y += card1H + gap;

    // ---- card 2: output folder ------------------------------------------
    const int card2H = pad + capH + S(6) + rowH + pad;
    setRect(L.cardDir, m, y, W - m, y + card2H);
    const int jx = m + pad;
    const int jw = (W - m) - pad - jx;
    cy = y + pad;
    setRect(L.capDir, jx, cy, jx + jw, cy + capH);
    cy += capH + S(6);

    const int toolsW = S(120), browseW = S(104);
    setRect(L.tools, jx, cy, jx + toolsW, cy + rowH);
    setRect(L.browse, L.tools.right + S(8), cy, L.tools.right + S(8) + browseW, cy + rowH);
    const int fieldX = L.browse.right + gap;
    const int fieldW = (jx + jw) - fieldX;
    setRect(L.dirField, fieldX, cy, fieldX + fieldW, cy + rowH);
    setRect(L.dirEdit, fieldX + S(12), cy + S(8), fieldX + fieldW - S(12), cy + rowH - S(8));

    y += card2H + gap;

    // ---- card 3: status + progress --------------------------------------
    const int card3H = S(14) + S(22) + S(10) + S(10) + S(16);
    setRect(L.cardState, m, y, W - m, y + card3H);
    setRect(L.statusText, m + pad, y + S(10), (W - m) - pad, y + card3H - S(10));
    setRect(L.progress, m + pad, y + card3H - S(22), (W - m) - pad, y + card3H - S(12));

    y += card3H + gap;

    // ---- card 4: log ------------------------------------------------------
    const int logH = H - y - m;
    setRect(L.cardLog, m, y, W - m, y + (logH > S(90) ? logH : S(90)));
    setRect(L.logTitle, m + pad, y + S(10), (W - m) - pad, y + S(32));
    setRect(L.logEdit, m + S(12), y + S(34), (W - m) - S(12),
            L.cardLog.bottom - S(12));

    // ---- move the controls ----------------------------------------------
    MoveWindow(g_hUrl, L.urlEdit.left, L.urlEdit.top,
               L.urlEdit.right - L.urlEdit.left, L.urlEdit.bottom - L.urlEdit.top, TRUE);
    MoveWindow(g_hQuality, L.combo.left, L.combo.top,
               L.combo.right - L.combo.left, S(260), TRUE);
    MoveWindow(g_hPrimary, L.primary.left, L.primary.top,
               L.primary.right - L.primary.left, rowH, TRUE);
    MoveWindow(g_hCancel, L.cancel.left, L.cancel.top,
               L.cancel.right - L.cancel.left, rowH, TRUE);
    MoveWindow(g_hTools, L.tools.left, L.tools.top,
               L.tools.right - L.tools.left, rowH, TRUE);
    MoveWindow(g_hBrowse, L.browse.left, L.browse.top,
               L.browse.right - L.browse.left, rowH, TRUE);
    MoveWindow(g_hDir, L.dirEdit.left, L.dirEdit.top,
               L.dirEdit.right - L.dirEdit.left, L.dirEdit.bottom - L.dirEdit.top, TRUE);
    MoveWindow(g_hLog, L.logEdit.left, L.logEdit.top,
               L.logEdit.right - L.logEdit.left, L.logEdit.bottom - L.logEdit.top, TRUE);
}

// ------------------------------------------------------------
//  Painting
// ------------------------------------------------------------
// Card with a hairline border plus a 2px contact shadow: enough depth to
// lift the panels off the background without any blur cost.
static void paintCard(HDC dc, const RECT& rc, int radius) {
    RECT shadow = rc;
    OffsetRect(&shadow, 0, S(2));
    theme::fillRoundRect(dc, shadow, radius, RGB(232, 237, 246));
    theme::cardRect(dc, rc, radius, theme::card(), theme::border());
}
static void paintAll(HDC dc, const RECT& client) {
    using namespace theme;

    fillRect(dc, client, bg());
    verticalGradient(dc, L.header, headerTop(), headerBottom());

    // badge
    fillRoundRect(dc, L.badge, S(16), RGB(255, 255, 255));
    // (draw a translucent-looking inner disc by drawing a lighter blue first)
    if (g_fonts.icon) {
        drawText(dc, L.badge, kIconVideo, g_fonts.icon, headerBottom(),
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }

    drawText(dc, L.headerTitle, L"محمّل الفيديوهات", g_fonts.title, RGB(255, 255, 255),
             DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    drawText(dc, L.headerSubtitle,
             L"الصق الرابط، اختر الجودة، واضغط زر التنزيل — بخطوة واحدة",
             g_fonts.subtitle, headerSubText(),
             DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    // cards
    paintCard(dc, L.cardUrl, S(14));
    paintCard(dc, L.cardDir, S(14));
    paintCard(dc, L.cardState, S(14));
    paintCard(dc, L.cardLog, S(14));

    // fields
    cardRect(dc, L.urlField, S(10), field(), border());
    cardRect(dc, L.dirField, S(10), field(), border());

    // captions
    drawText(dc, L.capUrl, L"رابط الفيديو", g_fonts.label, mutedColor(),
             DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    drawText(dc, L.capDir, L"مجلد الحفظ", g_fonts.label, mutedColor(),
             DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    drawText(dc, L.capQuality, g_qualityCaption.c_str(), g_fonts.label, mutedColor(),
             DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

    // video title line
    if (!g_videoTitle.empty()) {
        drawText(dc, L.titleLine, g_videoTitle.c_str(), g_fonts.body, textColor(),
                 DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    } else {
        drawText(dc, L.titleLine, L"سيظهر عنوان الفيديو هنا بعد الجلب", g_fonts.body, mutedColor(),
                 DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    }

    // status + progress
    COLORREF statusColor = mutedColor();
    if (g_statusKind == 1) statusColor = textColor();
    else if (g_statusKind == 2) statusColor = successColor();
    else if (g_statusKind == 3) statusColor = dangerColor();
    // The bar only appears while something is actually happening, so an idle
    // window shows a clean one-line status instead of an empty grey track.
    const bool showBar = g_indeterminate || g_percent > 0;
    RECT statusRect = L.statusText;
    if (showBar) statusRect.bottom = L.progress.top - S(6);
    drawText(dc, statusRect, g_statusText.c_str(), g_fonts.body, statusColor,
             DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    if (showBar)
        drawProgress(dc, L.progress, g_indeterminate ? -1 : g_percent, g_marqueePhase);

    // log caption
    drawText(dc, L.logTitle, L"السجل", g_fonts.label, mutedColor(),
             DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
}

static void paintWindow(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    if (rc.right > 0 && rc.bottom > 0) {
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        paintAll(mem, rc);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
    }
    EndPaint(hwnd, &ps);
}

// ------------------------------------------------------------
//  Fonts / DPI
// ------------------------------------------------------------
static UINT systemDpi() {
    HDC dc = GetDC(nullptr);
    UINT d = dc ? (UINT)GetDeviceCaps(dc, LOGPIXELSY) : 96u;
    if (dc) ReleaseDC(nullptr, dc);
    return d < 96 ? 96u : d;
}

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

static void applyFonts(HWND hwnd) {
    SendMessageW(g_hUrl, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    SendMessageW(g_hQuality, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    SendMessageW(g_hDir, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    SendMessageW(g_hLog, WM_SETFONT, (WPARAM)g_fonts.mono, TRUE);
    for (HWND h : {g_hPrimary, g_hCancel, g_hBrowse, g_hTools})
        SendMessageW(h, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    // The combo's closed height follows the item height, not the font.
    SendMessageW(g_hQuality, CB_SETITEMHEIGHT, (WPARAM)-1, (LPARAM)S(26));
    SendMessageW(g_hQuality, CB_SETITEMHEIGHT, 0, (LPARAM)S(26));
    (void)hwnd;
}

// ------------------------------------------------------------
//  Tools setup
// ------------------------------------------------------------
static void startToolsSetup(HWND hwnd, bool needYtdlp, bool needFfmpeg) {
    if (ytdlp_gui::setupRunning()) return;
    g_setupBusy = true;
    refreshControls(hwnd);
    setProgress(hwnd, 0, true);
    setStatus(hwnd, L"جارٍ تنزيل الأدوات… قد يستغرق دقائق");
    logLineW(L"[setup] downloading yt-dlp/ffmpeg into " + ytdlp_gui::toolsDir());
    if (!ytdlp_gui::setupToolsAsync(hwnd, needYtdlp, needFfmpeg)) {
        g_setupBusy = false;
        setProgress(hwnd, 0, false);
        refreshControls(hwnd);
        setStatus(hwnd, L"هناك عملية قيد التنفيذ بالفعل");
    }
}

static void promptToolsSetup(HWND hwnd) {
    if (ytdlp_gui::setupRunning()) return;
    g_ytdlp = ytdlp_gui::resolveTool(L"yt-dlp");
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
                     L"next to the app if you prefer a manual install");
            return;
        }
    }
    startToolsSetup(hwnd, needYtdlp, needFfmpeg);
}

// ------------------------------------------------------------
//  Actions
// ------------------------------------------------------------
static std::wstring trimmedUrl() {
    wchar_t buf[2048] = L"";
    GetWindowTextW(g_hUrl, buf, 2048);
    std::wstring u(buf);
    const size_t b = u.find_first_not_of(L" \t\r\n");
    if (b == std::wstring::npos) return L"";
    const size_t e = u.find_last_not_of(L" \t\r\n");
    return u.substr(b, e - b + 1);
}

// One-time Google API key setup. The key is the only way Google lets a
// desktop app list a folder; it is stored locally and never logged.
static void promptDriveKey(HWND hwnd) {
    const std::wstring msg =
        L"Google Drive لا يسمح لأي برنامج سطح مكتب بقراءة محتويات مجلد بدون "
        L"«مفتاح API». المطلوب مرة واحدة فقط (دقيقتان):\n\n"
        L"1) اضغط «نعم» لفتح صفحة Google Cloud.\n"
        L"2) فعّل «Google Drive API» (زر Enable).\n"
        L"3) ثم Credentials ← Create credentials ← API key ← انسخ المفتاح.\n"
        L"4) ارجع هنا، والصق المفتاح في حقل الرابط، واضغط «جلب الجودات».\n\n"
        L"يُحفظ المفتاح في جهازك فقط، ولا يُرسل إلى أي مكان غير Google.";
    if (MessageBoxW(hwnd, msg.c_str(), L"مفتاح Google Drive",
                    MB_ICONINFORMATION | MB_YESNO | MB_RTLREADING) == IDYES) {
        ShellExecuteW(nullptr, L"open",
                      L"https://console.cloud.google.com/apis/library/drive.googleapis.com",
                      nullptr, nullptr, SW_SHOWNORMAL);
    }
    setStatus(hwnd, L"الصق مفتاح Google Drive في حقل الرابط واضغط «جلب الجودات»", 0);
    SetFocus(g_hUrl);
}

static void startDriveFetch(HWND hwnd, const ytdlp_gui::DriveRef& ref,
                            const std::wstring& url) {
    using namespace ytdlp_gui;
    g_suppressChange = true;
    SetWindowTextW(g_hUrl, url.c_str());
    g_suppressChange = false;

    const bool folder = ref.kind == DriveRef::Kind::Folder;
    g_videoTitle.clear();
    clearQualityCombo(folder ? L"جارٍ قراءة المجلد…" : L"جارٍ قراءة الملف…");
    InvalidateRect(hwnd, &L.cardUrl, FALSE);
    logLine("[drive] " + wideToUtf8(url));

    g_phase = Phase::Fetching;
    refreshControls(hwnd);
    setProgress(hwnd, 0, true);
    setStatus(hwnd, L"جارٍ قراءة Google Drive…", 1);

    if (!g_downloader.fetchDrive(ref, utf8ToWide(g_driveKey), hwnd)) {
        g_phase = Phase::NeedFetch;
        refreshControls(hwnd);
        setProgress(hwnd, 0, false);
        setStatus(hwnd, L"هناك عملية قيد التنفيذ بالفعل", 0);
    }
}

static void startFetch(HWND hwnd) {
    if (busyNow()) return;
    std::wstring u = trimmedUrl();
    if (u.empty()) {
        setStatus(hwnd, L"الصق رابط الفيديو أولًا ثم اضغط «جلب الجودات»", 0);
        SetFocus(g_hUrl);
        return;
    }
    const std::string u8 = wideToUtf8(u);

    // A pasted Google API key is the one-time Drive setup: store and clear it.
    if (ytdlp_gui::isGoogleApiKey(u8)) {
        g_driveKey = u8;
        const bool saved = ytdlp_gui::saveDriveKey(u);
        g_suppressChange = true;
        SetWindowTextW(g_hUrl, L"");
        g_suppressChange = false;
        g_phase = Phase::NoUrl;
        refreshControls(hwnd);
        setStatus(hwnd, saved ? L"تم حفظ مفتاح Drive — الصق رابط المجلد الآن"
                              : L"تعذّر حفظ المفتاح على القرص", saved ? 2 : 3);
        logLineW(saved ? L"[drive] API key saved"
                       : L"[drive] could not save the API key");
        return;
    }

    // Google Drive folder / file link: handled by the Drive path, not yt-dlp.
    const ytdlp_gui::DriveRef drive = ytdlp_gui::parseDriveUrl(u8);
    if (drive.valid()) {
        if (g_driveKey.empty()) {
            g_suppressChange = true;
            SetWindowTextW(g_hUrl, u.c_str());
            g_suppressChange = false;
            promptDriveKey(hwnd);
            return;
        }
        startDriveFetch(hwnd, drive, u);
        return;
    }

    g_suppressChange = true;
    SetWindowTextW(g_hUrl, u.c_str());
    g_suppressChange = false;

    g_videoTitle.clear();
    clearQualityCombo(L"جارٍ الجلب…");
    InvalidateRect(hwnd, &L.cardUrl, FALSE);   // drop the old title now
    logLine("[fetch] " + wideToUtf8(u));

    g_phase = Phase::Fetching;
    refreshControls(hwnd);
    setProgress(hwnd, 0, true);
    setStatus(hwnd, L"جارٍ جلب الجودات…", 1);

    if (!g_downloader.fetchFormats(u, g_ytdlp, hwnd)) {
        g_phase = Phase::NeedFetch;
        refreshControls(hwnd);
        setProgress(hwnd, 0, false);
        setStatus(hwnd, L"هناك عملية قيد التنفيذ بالفعل");
    }
}

static void startDownload(HWND hwnd) {
    if (busyNow()) return;
    const std::wstring u = trimmedUrl();
    if (u.empty()) {
        setStatus(hwnd, L"الصق رابط الفيديو أولًا", 0);
        SetFocus(g_hUrl);
        return;
    }

    wchar_t dir[MAX_PATH] = L"";
    GetWindowTextW(g_hDir, dir, MAX_PATH);
    if (dir[0]) CreateDirectoryW(dir, nullptr);

    const int selDrive = ComboBox_GetCurSel(g_hQuality);
    if (selDrive >= 0 && selDrive < (int)g_comboUrls.size() &&
        !g_comboUrls[selDrive].empty()) {
        std::wstring dest = dir[0] ? std::wstring(dir) : std::wstring(L".");
        dest += L"\\" + g_comboNames[selDrive];
        logLineW(L"[drive] downloading " + g_comboNames[selDrive]);
        g_phase = Phase::Downloading;
        refreshControls(hwnd);
        setProgress(hwnd, 0, true);
        setStatus(hwnd, L"جارٍ التنزيل…", 1);
        if (!g_downloader.startUrlDownload(g_comboUrls[selDrive], dest, hwnd)) {
            g_phase = Phase::Ready;
            refreshControls(hwnd);
            setProgress(hwnd, 0, false);
            setStatus(hwnd, L"هناك عملية قيد التنفيذ بالفعل", 0);
        }
        return;
    }

    ytdlp_gui::DownloadOptions opts;
    opts.url = u;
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
        logLineW(L"[warn] ffmpeg is missing: downloading a single ready-made "
                 L"stream (lower quality). Press «الأدوات» to install it.");
    }
    logLine("[start] " + wideToUtf8(opts.url));

    g_phase = Phase::Downloading;
    refreshControls(hwnd);
    setProgress(hwnd, 0, false);
    setStatus(hwnd, L"جارٍ التنزيل…", 1);

    if (!g_downloader.start(opts, hwnd)) {
        g_phase = Phase::Ready;
        refreshControls(hwnd);
        setStatus(hwnd, L"هناك عملية قيد التنفيذ بالفعل");
    }
}

static void onPrimary(HWND hwnd) {
    if (g_phase == Phase::Ready) startDownload(hwnd);
    else startFetch(hwnd);
}

// ------------------------------------------------------------
//  Folder picker
// ------------------------------------------------------------
static int CALLBACK browseCallback(HWND h, UINT msg, LPARAM, LPARAM data) {
    if (msg == BFFM_INITIALIZED && data)
        SendMessageW(h, BFFM_SETSELECTION, TRUE, data);
    return 0;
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
//  URL edit: Enter = primary action, paste = fetch automatically
// ------------------------------------------------------------
static LRESULT CALLBACK urlEditProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_CHAR && w == VK_RETURN) {
        PostMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(IDC_PRIMARY, BN_CLICKED), 0);
        return 0;
    }
    if (msg == WM_PASTE) {
        const LRESULT r = CallWindowProcW(g_urlEditProc, h, msg, w, l);
        wchar_t buf[8] = L"";
        GetWindowTextW(h, buf, 8);
        if (_wcsnicmp(buf, L"http", 4) == 0)
            PostMessageW(GetParent(h), WM_COMMAND,
                         MAKEWPARAM(IDC_PRIMARY, BN_CLICKED), 0);
        return r;
    }
    return CallWindowProcW(g_urlEditProc, h, msg, w, l);
}

// ------------------------------------------------------------
//  Window procedure
// ------------------------------------------------------------
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {

    case WM_CREATE: {
        g_dpi = windowDpi(hwnd);
        theme::createFonts(g_dpi, g_fonts);
        g_hbrField = CreateSolidBrush(theme::field());
        g_hbrCard  = CreateSolidBrush(theme::card());

        g_hUrl = CreateWindowExW(0, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
            0, 0, S(100), S(24), hwnd, (HMENU)(INT_PTR)IDC_URL, g_hInst, nullptr);
        g_urlEditProc = (WNDPROC)SetWindowLongPtrW(g_hUrl, GWLP_WNDPROC,
                                                   (LONG_PTR)urlEditProc);
        // Grey hint inside the empty field (comctl32 v6 -> themed).
        SendMessageW(g_hUrl, EM_SETCUEBANNER, TRUE,
                     (LPARAM)L"الصق رابط فيديو، أو رابط مجلد Google Drive");

        // WS_EX_LAYOUTRTL mirrors the control's own content: the Arabic
        // labels hug the right edge and the drop arrow moves to the left.
        g_hQuality = CreateWindowExW(WS_EX_LAYOUTRTL, L"COMBOBOX", L"",
            CBS_DROPDOWNLIST | WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL,
            0, 0, S(100), S(260), hwnd, (HMENU)(INT_PTR)IDC_QUALITY, g_hInst, nullptr);
        ComboBox_AddString(g_hQuality, L"الصق الرابط للبدء");
        ComboBox_SetCurSel(g_hQuality, 0);

        auto makeOwnerButton = [&](int id, const wchar_t* text) {
            HWND h = CreateWindowExW(0, L"BUTTON", text,
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                0, 0, S(100), S(40), hwnd, (HMENU)(INT_PTR)id, g_hInst, nullptr);
            SetWindowSubclass(h, buttonSubclass, (UINT_PTR)id, 0);
            return h;
        };
        g_hPrimary = makeOwnerButton(IDC_PRIMARY, L"جلب الجودات");
        g_hCancel  = makeOwnerButton(IDC_CANCEL, L"إلغاء");
        g_hBrowse  = makeOwnerButton(IDC_BROWSE, L"استعراض");
        g_hTools   = makeOwnerButton(IDC_TOOLS, L"الأدوات");

        g_hDir = CreateWindowExW(0, L"EDIT", defaultDownloadDir().c_str(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
            0, 0, S(100), S(24), hwnd, (HMENU)(INT_PTR)IDC_DIR, g_hInst, nullptr);

        g_hLog = CreateWindowExW(0, L"EDIT", nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
            ES_AUTOVSCROLL | ES_NOHIDESEL,
            0, 0, S(100), S(60), hwnd, (HMENU)(INT_PTR)IDC_LOG, g_hInst, nullptr);

        applyFonts(hwnd);

        g_statusText = L"الصق رابط الفيديو للبدء";
        g_statusKind = 0;
        layoutChildren(hwnd);
        refreshControls(hwnd);

        g_driveKey = wideToUtf8(ytdlp_gui::loadDriveKey());
        if (!g_driveKey.empty())
            logLineW(L"[drive] API key loaded from " + ytdlp_gui::driveKeyPath());

        if (!g_ytdlp.empty())  logLineW(L"[info] yt-dlp: " + g_ytdlp);
        else                   logLineW(L"[warn] yt-dlp not found — press «الأدوات» to install it");
        if (!g_ffmpeg.empty()) logLineW(L"[info] ffmpeg: " + g_ffmpeg);
        else                   logLineW(L"[warn] ffmpeg not found — press «الأدوات» to install it");
        return 0;
    }

    case WM_SIZE:
        layoutChildren(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;

    case WM_PAINT:
        paintWindow(hwnd);
        return 0;

    case WM_ERASEBKGND:
        return 1; // painted in WM_PAINT

    case WM_DPICHANGED: {
        const UINT dpi = HIWORD(wParam);
        if (dpi >= 96) g_dpi = dpi;
        theme::Fonts old = g_fonts;
        theme::createFonts(g_dpi, g_fonts);
        applyFonts(hwnd);
        theme::destroyFonts(old);
        RECT* r = (RECT*)lParam;
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left,
                     r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        layoutChildren(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_TIMER:
        if (wParam == kMarqueeTimer) {
            g_marqueePhase = (g_marqueePhase + 5) % 120;
            InvalidateRect(hwnd, &L.progress, FALSE);
        }
        return 0;

    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = S(760);
        mmi->ptMinTrackSize.y = S(620);
        return 0;
    }

    case WM_DRAWITEM: {
        auto* dis = (DRAWITEMSTRUCT*)lParam;
        if (dis->CtlType != ODT_BUTTON) return FALSE;
        const ButtonMeta* meta = buttonMeta((int)dis->CtlID);
        if (!meta) return FALSE;
        // The big button shows the action it will perform.
        const wchar_t* glyph = meta->glyph;
        if (dis->CtlID == IDC_PRIMARY)
            glyph = (g_phase == Phase::Ready) ? kIconDownload
                  : (g_phase == Phase::Fetching || g_phase == Phase::Downloading)
                        ? nullptr : kIconRefresh;
        theme::drawButton(*dis, meta->kind, glyph, g_fonts,
                          g_hotButton == dis->hwndItem,
                          GetFocus() == dis->hwndItem);
        return TRUE;
    }

    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wParam;
        SetBkColor(dc, theme::field());
        SetTextColor(dc, theme::textColor());
        return (LRESULT)g_hbrField;
    }

    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wParam;
        SetBkColor(dc, theme::card());
        SetTextColor(dc, theme::textColor());
        return (LRESULT)g_hbrCard; // also used by the read-only log
    }

    // ---- worker notifications --------------------------------------
    case ytdlp_gui::WM_APP_LOG: {
        auto* m = reinterpret_cast<std::string*>(wParam);
        logLine(*m);
        delete m;
        return 0;
    }

    case ytdlp_gui::WM_APP_PROGRESS: {
        auto* p = reinterpret_cast<ytdlp_gui::ProgressInfo*>(wParam);
        const bool unknown = p->percent < 0;
        const int pct = unknown ? -1 : (int)(p->percent + 0.5);
        std::wstring s = unknown ? L"جارٍ التنزيل…" : std::to_wstring(pct) + L"٪";
        if (p->totalSize > 0)
            s += L"  •  " + utf8ToWide(ytdlp_gui::humanSize((double)p->downloaded)) +
                 L" / " + utf8ToWide(ytdlp_gui::humanSize((double)p->totalSize));
        else if (p->downloaded > 0)
            s += L"  •  " + utf8ToWide(ytdlp_gui::humanSize((double)p->downloaded));
        if (p->speedBps > 0)
            s += L"  •  " + utf8ToWide(ytdlp_gui::humanSize(p->speedBps)) + L"/ث";
        if (p->etaSec > 0)
            s += L"  •  المتبقي " + utf8ToWide(ytdlp_gui::humanTime(p->etaSec));
        setStatus(hwnd, s, 1);
        setProgress(hwnd, pct, unknown);
        delete p;
        return 0;
    }

    case ytdlp_gui::WM_APP_DRIVE: {
        std::unique_ptr<ytdlp_gui::DriveFetchResult> r(
            reinterpret_cast<ytdlp_gui::DriveFetchResult*>(wParam));
        setProgress(hwnd, 0, false);
        if (!r->error.empty() || r->httpStatus != 0) {
            g_phase = Phase::NeedFetch;
            refreshControls(hwnd);
            std::wstring why;
            switch (r->httpStatus) {
                case 400: why = L"المفتاح مرفوض — تأكد أنه من نوع «API key» وليس OAuth."; break;
                case 403: why = L"المفتاح لا يملك صلاحية، أو أن Google Drive API غير مفعّل، "
                                L"أو المجلد غير مشترك بخيار «أي شخص لديه الرابط»."; break;
                case 404: why = L"المجلد/الملف غير موجود — تأكد من الرابط."; break;
                default:  why = r->error.empty() ? L"خطأ غير معروف في الشبكة." : r->error; break;
            }
            logLineW(L"[drive] error: " + r->error + L" (http " +
                     std::to_wstring(r->httpStatus) + L")");
            setStatus(hwnd, L"تعذّر قراءة Drive — راجع السجل", 3);
            MessageBoxW(hwnd, (L"تعذّر قراءة Google Drive.\n\n" + why).c_str(),
                        L"Google Drive", MB_ICONERROR | MB_OK | MB_RTLREADING);
            return 0;
        }

        fillDriveCombo(*r);
        if (g_comboUrls.empty()) {
            g_phase = Phase::NeedFetch;
            refreshControls(hwnd);
            setStatus(hwnd, L"لا توجد فيديوهات في هذا المجلد", 0);
            logLineW(L"[drive] no videos found");
            return 0;
        }
        g_phase = Phase::Ready;
        g_videoTitle = L"Google Drive — " +
                       std::to_wstring(g_comboUrls.size()) + L" فيديو";
        refreshControls(hwnd);
        setStatus(hwnd, L"اختر الفيديو ثم اضغط «تنزيل»", 1);
        logLineW(L"[drive] found " + std::to_wstring(g_comboUrls.size()) + L" video(s)");
        InvalidateRect(hwnd, &L.cardUrl, FALSE);
        return 0;
    }

    case ytdlp_gui::WM_APP_FORMATS: {
        auto* v = reinterpret_cast<ytdlp_gui::VideoInfo*>(wParam);
        const LPARAM err = lParam;
        setProgress(hwnd, 0, false);
        if (!v) {
            if (err == 4) {                 // user pressed إلغاء
                clearQualityCombo(L"أُلغي الجلب — اضغط «جلب الجودات» للمحاولة مجددًا");
                g_phase = Phase::NeedFetch;
                refreshControls(hwnd);
                setStatus(hwnd, L"أُلغي جلب الجودات", 0);
                logLine("[info] format lookup cancelled by user");
                return 0;
            }
            clearQualityCombo(L"تعذّر الجلب — أعد المحاولة");
            g_phase = Phase::NeedFetch;
            refreshControls(hwnd);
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
                logLine("[error] yt-dlp failed — invalid URL or network error");
            }
            if (g_ytdlp.empty()) {
                promptToolsSetup(hwnd);
                return 0;
            }
            setStatus(hwnd, L"تعذّر جلب الجودات — راجع السجل", 3);
            MessageBoxW(hwnd, (L"تعذّر جلب الجودات.\n\n" + why).c_str(),
                        L"خطأ", MB_ICONERROR | MB_OK | MB_RTLREADING);
            return 0;
        }

        g_video = *v;
        g_videoTitle = utf8ToWide(v->title);
        if (g_videoTitle.empty()) g_videoTitle = L"(بدون عنوان)";
        fillQualityCombo(*v);
        g_phase = Phase::Ready;
        refreshControls(hwnd);
        setStatus(hwnd, L"اختر الجودة ثم اضغط «تنزيل»", 1);
        logLine("[info] fetched " + std::to_string(v->formats.size()) +
                " formats: " + v->title);
        InvalidateRect(hwnd, &L.cardUrl, FALSE);
        delete v;
        return 0;
    }

    case ytdlp_gui::WM_APP_DONE: {
        auto* p = reinterpret_cast<ytdlp_gui::ProgressInfo*>(wParam);
        const DWORD exitCode = (DWORD)lParam;
        const bool failed    = (p->etaSec == ytdlp_gui::Downloader::ETA_FAILED);
        const bool cancelled = (p->etaSec == ytdlp_gui::Downloader::ETA_CANCELLED);
        delete p;

        g_phase = Phase::Ready;
        refreshControls(hwnd);
        if (failed) {
            setProgress(hwnd, 0, false);
            setStatus(hwnd, L"فشل التنزيل — راجع السجل", 3);
            logLine("[error] download failed (exit " + std::to_string(exitCode) + ")");
            MessageBoxW(hwnd, L"فشل التنزيل.\nراجع السجل أدناه لتفاصيل الخطأ.",
                        L"خطأ", MB_ICONERROR | MB_OK | MB_RTLREADING);
        } else if (cancelled) {
            setProgress(hwnd, 0, false);
            setStatus(hwnd, L"أُلغي التنزيل", 0);
            logLine("[info] download cancelled by user");
        } else {
            setProgress(hwnd, 100, false);
            setStatus(hwnd, L"اكتمل التنزيل ✔", 2);
            wchar_t dir[MAX_PATH] = L"";
            GetWindowTextW(g_hDir, dir, MAX_PATH);
            logLineW(L"[done] download finished — saved in " +
                     std::wstring(dir[0] ? dir : L"."));
        }
        return 0;
    }

    case ytdlp_gui::WM_APP_TOOLS: {
        auto* r = reinterpret_cast<ytdlp_gui::ToolsResult*>(wParam);
        g_setupBusy = false;
        g_ytdlp  = r->ytdlpPath;
        g_ffmpeg = r->ffmpegPath;
        setProgress(hwnd, 0, false);
        refreshControls(hwnd);
        if (!r->ytdlpPath.empty())  logLineW(L"[info] yt-dlp: " + r->ytdlpPath);
        if (!r->ffmpegPath.empty()) logLineW(L"[info] ffmpeg: " + r->ffmpegPath);
        logLineW(r->message);
        setStatus(hwnd, r->message, r->ytdlpOk ? 2 : 3);
        if (!r->ytdlpOk)
            MessageBoxW(hwnd, r->message.c_str(), L"لم تكتمل الأدوات",
                        MB_ICONERROR | MB_OK | MB_RTLREADING);
        delete r;
        return 0;
    }

    // ---- commands ---------------------------------------------------
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);

        if (id == IDC_URL && code == EN_CHANGE && !g_suppressChange &&
            !busyNow()) {
            const std::wstring u = trimmedUrl();
            if (g_phase == Phase::Ready) {
                // The fetched list belongs to the old link.
                clearQualityCombo(L"اضغط «جلب الجودات» لتحديث القائمة");
                g_videoTitle.clear();
                InvalidateRect(hwnd, &L.cardUrl, FALSE);
            }
            g_phase = u.empty() ? Phase::NoUrl : Phase::NeedFetch;
            if (g_statusText.empty() || g_phase == Phase::NoUrl)
                setStatus(hwnd, u.empty() ? L"الصق رابط الفيديو للبدء"
                                          : L"اضغط «جلب الجودات» أو Enter", 0);
            refreshControls(hwnd);
            return 0;
        }

        if (id == IDC_PRIMARY && code == BN_CLICKED) {
            onPrimary(hwnd);
            return 0;
        }

        if (id == IDC_CANCEL && code == BN_CLICKED) {
            if (g_setupBusy) {
                setStatus(hwnd, L"لا يمكن الإلغاء أثناء تجهيز الأدوات", 0);
                return 0;
            }
            logLine("[info] cancellation requested");
            setStatus(hwnd, L"جارٍ الإلغاء…", 0);
            g_downloader.stop();
            g_phase = g_comboIds.empty() ? Phase::NeedFetch : Phase::Ready;
            setProgress(hwnd, 0, false);
            refreshControls(hwnd);
            return 0;
        }

        if (id == IDC_TOOLS && code == BN_CLICKED) {
            promptToolsSetup(hwnd);
            return 0;
        }

        if (id == IDC_BROWSE && code == BN_CLICKED) {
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
        KillTimer(hwnd, kMarqueeTimer);
        PostQuitMessage(0);
        return 0;

    case WM_NCDESTROY: {
        // Children are gone at this point, so the fonts/brushes can go too.
        const LRESULT r = DefWindowProcW(hwnd, msg, wParam, lParam);
        theme::destroyFonts(g_fonts);
        if (g_hbrField) { DeleteObject(g_hbrField); g_hbrField = nullptr; }
        if (g_hbrCard)  { DeleteObject(g_hbrCard);  g_hbrCard = nullptr; }
        return r;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ------------------------------------------------------------
//  Entry point
// ------------------------------------------------------------
// Icon resource 1 (resources/app.ico) in the size the system asks for.
static HICON loadAppIcon(int cx, int cy) {
    HICON h = (HICON)LoadImageW(g_hInst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                cx, cy, LR_DEFAULTCOLOR);
    return h;
}

static void enableDpiAwareness() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        typedef BOOL (WINAPI *SetDpiAwarenessFn)(HANDLE);
        auto fn = (SetDpiAwarenessFn)GetProcAddress(user32,
                                                    "SetProcessDpiAwarenessContext");
        if (fn && fn((HANDLE)-4)) return; // PER_MONITOR_AWARE_V2
    }
    SetProcessDPIAware();
}

// Dark title bar matching the header (Windows 11; silently ignored elsewhere).
static void styleCaptionBar(HWND hwnd) {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    typedef HRESULT (WINAPI *DwmSetAttrFn)(HWND, DWORD, LPCVOID, DWORD);
    auto setAttr = (DwmSetAttrFn)GetProcAddress(dwm, "DwmSetWindowAttribute");
    if (setAttr) {
        BOOL dark = TRUE;                     // DWMWA_USE_IMMERSIVE_DARK_MODE
        setAttr(hwnd, 20, &dark, sizeof dark);
        COLORREF caption = theme::headerTop(); // DWMWA_CAPTION_COLOR
        setAttr(hwnd, 35, &caption, sizeof caption);
        COLORREF captionText = RGB(255, 255, 255); // DWMWA_TEXT_COLOR
        setAttr(hwnd, 36, &captionText, sizeof captionText);
    }
    FreeLibrary(dwm);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    g_hInst = hInst;

    const HRESULT comInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    enableDpiAwareness();
    g_dpi = systemDpi();

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_WIN95_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&icc);

    g_ytdlp  = ytdlp_gui::resolveTool(L"yt-dlp");
    g_ffmpeg = ytdlp_gui::resolveTool(L"ffmpeg");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = loadAppIcon(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = loadAppIcon(GetSystemMetrics(SM_CXSMICON),
                             GetSystemMetrics(SM_CYSMICON));
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"YtDlpGuiWnd";
    RegisterClassExW(&wc);

    const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;

    // Fit the desktop: on 1366x768 laptops the default height would otherwise
    // end up behind the taskbar.
    RECT work{0, 0, S(1280), S(800)};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int clientW = S(820), clientH = S(720);
    const int availW = (work.right - work.left) - S(40);
    const int availH = (work.bottom - work.top) - S(40);
    if (clientW > availW) clientW = availW;
    if (clientH > availH) clientH = availH;
    if (clientW < S(620)) clientW = S(620);
    if (clientH < S(560)) clientH = S(560);

    RECT rc{0, 0, clientW, clientH};
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    const int winW = rc.right - rc.left, winH = rc.bottom - rc.top;
    const int x = work.left + ((work.right - work.left) - winW) / 2;
    const int y = work.top + ((work.bottom - work.top) - winH) / 2;

    HWND hwnd = CreateWindowExW(
        WS_EX_APPWINDOW | WS_EX_CONTROLPARENT,
        L"YtDlpGuiWnd",
        L"محمّل الفيديوهات — yt-dlp GUI",
        style,
        x, y, winW, winH,
        nullptr, nullptr, hInst, nullptr);

    styleCaptionBar(hwnd);
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);
    SetFocus(g_hUrl);

    if (g_ytdlp.empty() || g_ffmpeg.empty()) promptToolsSetup(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        // Enter starts the current action from any of the main inputs.
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN &&
            (msg.hwnd == g_hQuality || msg.hwnd == g_hDir)) {
            PostMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_PRIMARY, BN_CLICKED), 0);
            continue;
        }
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (SUCCEEDED(comInit)) CoUninitialize();
    return (int)msg.wParam;
}
