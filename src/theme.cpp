// ============================================================
//  theme.cpp — palette + custom drawing for the flat UI.
// ============================================================
#include "theme.h"

#include <algorithm>
#include <string>

namespace ytdlp_gui::theme {
namespace {

inline COLORREF rgb(int r, int g, int b) {
    return RGB(r, g, b);
}

COLORREF lerp(COLORREF a, COLORREF b, int t /*0..255*/) {
    const int ar = GetRValue(a), ag = GetGValue(a), ab = GetBValue(a);
    const int br = GetRValue(b), bg = GetGValue(b), bb = GetBValue(b);
    return rgb(ar + (br - ar) * t / 255,
               ag + (bg - ag) * t / 255,
               ab + (bb - ab) * t / 255);
}

HFONT makeFont(int px, int weight, const wchar_t* face) {
    return CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

int CALLBACK enumFontProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lp) {
    *reinterpret_cast<bool*>(lp) = true;
    return 0; // stop after the first match
}

bool fontExists(const wchar_t* face) {
    HDC dc = GetDC(nullptr);
    if (!dc) return false;
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(lf.lfFaceName, face, LF_FACESIZE);
    bool found = false;
    EnumFontFamiliesExW(dc, &lf, enumFontProc,
                        reinterpret_cast<LPARAM>(&found), 0);
    ReleaseDC(nullptr, dc);
    return found;
}

} // namespace

// ---- palette ------------------------------------------------------------
COLORREF bg()           { return rgb(242, 245, 250); }
COLORREF card()         { return rgb(255, 255, 255); }
COLORREF field()        { return rgb(247, 249, 253); }
COLORREF border()       { return rgb(226, 232, 241); }
COLORREF textColor()    { return rgb(23, 32, 48); }
COLORREF mutedColor()   { return rgb(110, 124, 145); }
COLORREF accent()       { return rgb(59, 91, 219); }
COLORREF accentHot()    { return rgb(76, 110, 245); }
COLORREF accentDown()   { return rgb(47, 74, 199); }
COLORREF successColor() { return rgb(18, 148, 105); }
COLORREF dangerColor()  { return rgb(214, 51, 51); }
COLORREF headerTop()    { return rgb(28, 39, 66); }
COLORREF headerBottom() { return rgb(46, 72, 128); }
COLORREF headerSubText(){ return rgb(186, 202, 235); }

// ---- fonts --------------------------------------------------------------
void createFonts(UINT dpi, Fonts& f) {
    const int s = (int)dpi;
    auto px = [s](int v) { return MulDiv(v, s, 96); };
    f.title    = makeFont(px(23), FW_SEMIBOLD, L"Segoe UI");
    f.subtitle = makeFont(px(14), FW_NORMAL,   L"Segoe UI");
    f.body     = makeFont(px(16), FW_NORMAL,   L"Segoe UI");
    f.label    = makeFont(px(13), FW_SEMIBOLD, L"Segoe UI");
    f.mono     = makeFont(px(14), FW_NORMAL,   L"Consolas");
    f.icon     = fontExists(L"Segoe MDL2 Assets")
                 ? makeFont(px(17), FW_NORMAL, L"Segoe MDL2 Assets")
                 : nullptr;
}

void destroyFonts(Fonts& f) {
    HFONT* all[] = {&f.title, &f.subtitle, &f.body, &f.label, &f.mono, &f.icon};
    for (HFONT* p : all) {
        if (*p) { DeleteObject(*p); *p = nullptr; }
    }
}

// ---- primitives ---------------------------------------------------------
void fillRect(HDC dc, const RECT& rc, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
}

void fillRoundRect(HDC dc, const RECT& rc, int radius, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}

void frameRoundRect(HDC dc, const RECT& rc, int radius, COLORREF color, int width) {
    HPEN pen = CreatePen(PS_SOLID, width, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    // A pen is centred on the path: shrink by half a pixel so the line lands
    // inside the requested rectangle.
    const int inset = (width > 1) ? width / 2 : 0;
    RoundRect(dc, rc.left + inset, rc.top + inset,
              rc.right - inset, rc.bottom - inset,
              radius * 2, radius * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void cardRect(HDC dc, const RECT& rc, int radius, COLORREF fill, COLORREF borderColor) {
    fillRoundRect(dc, rc, radius, fill);
    RECT inner = rc;
    frameRoundRect(dc, inner, radius, borderColor, 1);
}

void verticalGradient(HDC dc, const RECT& rc, COLORREF top, COLORREF bottom) {
    const int height = rc.bottom - rc.top;
    if (height <= 0) return;
    for (int i = 0; i < height; ++i) {
        const int t = height > 1 ? i * 255 / (height - 1) : 0;
        RECT line{rc.left, rc.top + i, rc.right, rc.top + i + 1};
        fillRect(dc, line, lerp(top, bottom, t));
    }
}

void drawText(HDC dc, const RECT& rc, const wchar_t* s, HFONT font,
              COLORREF color, UINT flags) {
    if (!s) return;
    RECT r = rc;
    HGDIOBJ oldFont = font ? SelectObject(dc, font) : nullptr;
    const int oldMode = SetBkMode(dc, TRANSPARENT);
    const COLORREF oldColor = SetTextColor(dc, color);
    DrawTextW(dc, s, -1, &r, flags | DT_NOPREFIX);
    SetTextColor(dc, oldColor);
    SetBkMode(dc, oldMode);
    if (oldFont) SelectObject(dc, oldFont);
}

int textWidth(HDC dc, HFONT font, const wchar_t* s) {
    if (!s || !*s) return 0;
    HGDIOBJ oldFont = font ? SelectObject(dc, font) : nullptr;
    SIZE sz{};
    GetTextExtentPoint32W(dc, s, lstrlenW(s), &sz);
    if (oldFont) SelectObject(dc, oldFont);
    return sz.cx;
}

// ---- widgets ------------------------------------------------------------
void drawButton(const DRAWITEMSTRUCT& dis, ButtonKind kind, const wchar_t* glyph,
                const Fonts& fonts, bool hot, bool focused) {
    HDC dc = dis.hDC;
    const RECT rc = dis.rcItem;
    const bool disabled = (dis.itemState & ODS_DISABLED) != 0;
    const bool pressed  = (dis.itemState & ODS_SELECTED) != 0;
    const int radius = std::min(10, (int)(rc.bottom - rc.top) / 2);

    COLORREF fill = card();
    COLORREF fg = textColor();
    switch (kind) {
        case ButtonKind::Primary:
            // Disabled only while a job is running: keep it readable so the
            // "working…" label stays legible, just calmer.
            fill = disabled ? rgb(223, 229, 243)
                            : pressed ? accentDown() : hot ? accentHot() : accent();
            fg = disabled ? rgb(88, 106, 148) : RGB(255, 255, 255);
            break;
        case ButtonKind::Secondary:
            fill = disabled ? rgb(243, 246, 251)
                            : pressed ? rgb(219, 227, 240) : hot ? rgb(236, 241, 250)
                                                                : rgb(243, 246, 251);
            fg = disabled ? rgb(168, 178, 194) : textColor();
            break;
        case ButtonKind::Ghost:
            fill = hot && !disabled ? rgb(238, 242, 249) : card();
            fg = disabled ? rgb(176, 186, 200) : mutedColor();
            break;
    }

    if (kind != ButtonKind::Ghost || hot)
        fillRoundRect(dc, rc, radius, fill);
    if (kind == ButtonKind::Secondary)
        frameRoundRect(dc, rc, radius, border(), 1);

    // icon + label, centred as one group (icon on the right: RTL order)
    wchar_t buf[128] = L"";
    GetWindowTextW(dis.hwndItem, buf, 128);
    const std::wstring text = buf;
    int textW = theme::textWidth(dc, fonts.body, text.c_str());
    int iconW = (fonts.icon && glyph) ? theme::textWidth(dc, fonts.icon, glyph) : 0;
    int gap = iconW ? 8 : 0;
    const int avail = (rc.right - rc.left) - 16;
    if (textW + iconW + gap > avail) {   // no room for both: drop the icon
        iconW = 0;
        gap = 0;
    }
    int x = rc.left + ((rc.right - rc.left) - (textW + iconW + gap)) / 2;
    if (x < rc.left + 8) x = rc.left + 8;

    // The label never spills outside the button.
    int room = rc.right - 8 - x - iconW - gap;
    if (room < 0) room = 0;
    if (textW > room) textW = room;
    RECT textRect{x, rc.top, x + textW, rc.bottom};
    drawText(dc, textRect, text.c_str(), fonts.body, fg,
             DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    if (iconW) {
        RECT iconRect{x + textW + gap, rc.top, x + textW + gap + iconW, rc.bottom};
        drawText(dc, iconRect, glyph, fonts.icon, fg,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    }

    if (focused && !disabled) {
        RECT ring = rc;
        InflateRect(&ring, -3, -3);
        frameRoundRect(dc, ring, std::max(4, radius - 3), accent(), 1);
    }
}

void drawProgress(HDC dc, const RECT& rc, int percent, int phase) {
    const int h = rc.bottom - rc.top;
    const int radius = h / 2;
    fillRoundRect(dc, rc, radius, rgb(231, 236, 245));

    auto segment = [&](const RECT& seg, COLORREF color) {
        const int w = seg.right - seg.left;
        if (w <= 1) return;
        fillRoundRect(dc, seg, std::min(radius, w / 2), color);
    };

    if (percent < 0) {
        // indeterminate: a soft segment sliding from right to left
        const int w = rc.right - rc.left;
        const int segW = std::max(h * 3, w / 3);
        const int span = w + segW;
        const int offset = (phase % 120) * span / 120;
        RECT seg{rc.right - offset, rc.top, rc.right - offset + segW, rc.bottom};
        if (seg.right > rc.right) seg.right = rc.right;
        if (seg.left < rc.left) seg.left = rc.left;
        segment(seg, accent());
    } else {
        const int pct = std::max(0, std::min(100, percent));
        const int w = (rc.right - rc.left) * pct / 100;
        if (w > 0) {
            // Right-to-left: the bar grows from the right edge.
            RECT seg{rc.right - w, rc.top, rc.right, rc.bottom};
            segment(seg, pct >= 100 ? successColor() : accent());
        }
    }
}

} // namespace ytdlp_gui::theme
