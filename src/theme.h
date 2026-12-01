#pragma once
// ============================================================
//  theme.h — one place for the look of the app.
//
//  Palette, fonts and the GDI helpers used by the custom-drawn
//  UI: rounded cards, rounded buttons with hover states, the
//  gradient header and the slim progress bar.
//
//  Still plain Win32 + GDI: no frameworks, no extra runtime.
// ============================================================
#include <windows.h>

namespace ytdlp_gui::theme {

// ---- palette ------------------------------------------------------------
COLORREF bg();            // page background
COLORREF card();          // card surface
COLORREF field();         // input field surface
COLORREF border();        // hairlines
COLORREF textColor();     // primary text
COLORREF mutedColor();    // captions / secondary text
COLORREF accent();        // brand blue
COLORREF accentHot();
COLORREF accentDown();
COLORREF successColor();
COLORREF dangerColor();
COLORREF headerTop();     // gradient start
COLORREF headerBottom();  // gradient end
COLORREF headerSubText();

// ---- fonts --------------------------------------------------------------
struct Fonts {
    HFONT title = nullptr;     // app name in the header
    HFONT subtitle = nullptr;  // header hint
    HFONT body = nullptr;      // inputs, buttons, log
    HFONT label = nullptr;     // small semibold captions
    HFONT mono = nullptr;      // log text
    HFONT icon = nullptr;      // Segoe MDL2 Assets, nullptr when unavailable
};

void createFonts(UINT dpi, Fonts& f);
void destroyFonts(Fonts& f);

// ---- primitives ---------------------------------------------------------
void fillRect(HDC dc, const RECT& rc, COLORREF color);
void fillRoundRect(HDC dc, const RECT& rc, int radius, COLORREF color);
void frameRoundRect(HDC dc, const RECT& rc, int radius, COLORREF color, int width);
void cardRect(HDC dc, const RECT& rc, int radius, COLORREF fill, COLORREF borderColor);
void verticalGradient(HDC dc, const RECT& rc, COLORREF top, COLORREF bottom);

void drawText(HDC dc, const RECT& rc, const wchar_t* s, HFONT font,
              COLORREF color, UINT flags);
int  textWidth(HDC dc, HFONT font, const wchar_t* s);

// ---- widgets ------------------------------------------------------------
enum class ButtonKind { Primary, Secondary, Ghost };

void drawButton(const DRAWITEMSTRUCT& dis, ButtonKind kind, const wchar_t* glyph,
                const Fonts& fonts, bool hot, bool focused);

// percent < 0 => indeterminate (phase drives the moving segment).
void drawProgress(HDC dc, const RECT& rc, int percent, int phase);

} // namespace ytdlp_gui::theme
