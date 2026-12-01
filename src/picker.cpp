// ============================================================
//  picker.cpp — flat, self-drawn drop-down with a visible arrow.
//  The list itself is a normal Windows pop-up menu, so keyboard
//  handling, scrolling and dismiss-on-click-away come for free.
// ============================================================
#include "picker.h"

#include "theme.h"

#include <algorithm>

namespace ytdlp_gui::picker {
namespace {

constexpr const wchar_t* kClassName = L"YtdlpPicker";

HFONT g_font = nullptr;   // set through WM_SETFONT

struct State {
    std::vector<std::wstring> items;
    std::wstring placeholder = L"—";
    int          sel = -1;
    bool         hover = false;
};

State* stateOf(HWND h) {
    return reinterpret_cast<State*>(GetWindowLongPtrW(h, GWLP_USERDATA));
}

std::wstring escapeAmpersands(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 4);
    for (wchar_t c : s) {
        if (c == L'&') out += L"&&";
        else out += c;
    }
    return out;
}

void openMenu(HWND h) {
    State* st = stateOf(h);
    if (!st || st->items.empty()) return;

    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    for (size_t i = 0; i < st->items.size(); ++i) {
        const UINT flags = MF_STRING | (static_cast<int>(i) == st->sel ? MF_CHECKED : 0u);
        AppendMenuW(menu, flags, static_cast<UINT_PTR>(i) + 1,
                    escapeAmpersands(st->items[i]).c_str());
    }

    RECT r{};
    GetWindowRect(h, &r);
    const bool rtl =
        (GetWindowLongPtrW(GetParent(h), GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
    UINT flags = TPM_RETURNCMD | TPM_TOPALIGN | TPM_LEFTALIGN;
    if (rtl) flags |= TPM_LAYOUTRTL;
    const int x = rtl ? r.right : r.left;

    const int cmd = TrackPopupMenu(menu, flags, x, r.bottom + 2, 0, h, nullptr);
    DestroyMenu(menu);

    if (cmd >= 1 && static_cast<size_t>(cmd - 1) < st->items.size()) {
        const int picked = cmd - 1;
        if (picked != st->sel) {
            st->sel = picked;
            InvalidateRect(h, nullptr, TRUE);
            SendMessageW(GetParent(h), WM_COMMAND,
                         MAKEWPARAM(GetDlgCtrlID(h), CBN_SELCHANGE),
                         reinterpret_cast<LPARAM>(h));
        }
    }
    InvalidateRect(h, nullptr, TRUE);   // drop the pressed look
}

void paint(HWND h, State* st) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(h, &ps);
    if (!dc) return;
    if (!st) {
        EndPaint(h, &ps);
        return;
    }

    RECT rc{};
    GetClientRect(h, &rc);
    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        EndPaint(h, &ps);
        return;
    }

    // Double buffering: the field is repainted on every hover change.
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = mem ? CreateCompatibleBitmap(dc, rc.right, rc.bottom) : nullptr;
    if (mem && bmp) {
        HGDIOBJ old = SelectObject(mem, bmp);
        const bool enabled = IsWindowEnabled(h) != FALSE;
        const HBRUSH bg = CreateSolidBrush(theme::bg());
        FillRect(mem, &rc, bg);
        DeleteObject(bg);

        const COLORREF fill = enabled ? theme::field() : theme::card();
        const COLORREF line = st->hover && enabled ? theme::accent() : theme::border();
        theme::cardRect(mem, rc, 8, fill, line);

        const int h4 = (rc.bottom - rc.top) / 4;
        const int gen = std::max(8, std::min(14, h4));
        RECT arrow{};
        arrow.left = 10;
        arrow.right = 10 + gen;
        arrow.top = (rc.top + rc.bottom) / 2 - gen / 3;
        arrow.bottom = arrow.top + (gen * 2) / 3;

        POINT tri[3] = {{arrow.left, arrow.top},
                        {arrow.right, arrow.top},
                        {(arrow.left + arrow.right) / 2, arrow.bottom}};
        HBRUSH ab = CreateSolidBrush(enabled ? theme::mutedColor() : theme::border());
        HGDIOBJ oldBrush = SelectObject(mem, ab);
        HGDIOBJ oldPen = SelectObject(mem, GetStockObject(NULL_PEN));
        Polygon(mem, tri, 3);
        SelectObject(mem, oldBrush);
        SelectObject(mem, oldPen);
        DeleteObject(ab);

        const bool hasSel = st->sel >= 0 && static_cast<size_t>(st->sel) < st->items.size();
        const std::wstring text = hasSel ? st->items[st->sel] : st->placeholder;
        RECT textRect = rc;
        textRect.left = arrow.right + 8;
        textRect.right -= 12;
        theme::drawText(mem, textRect, text.c_str(), g_font,
                        enabled ? (hasSel ? theme::textColor() : theme::mutedColor())
                                : theme::mutedColor(),
                        DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS |
                            DT_RTLREADING | DT_NOPREFIX);

        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
    } else {
        FillRect(dc, &rc, (HBRUSH)(COLOR_BTNFACE + 1));
    }
    if (mem) DeleteDC(mem);
    EndPaint(h, &ps);
}

LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wParam, LPARAM lParam) {
    State* st = stateOf(h);

    switch (msg) {
        case WM_NCCREATE: {
            auto* created = new State();
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
            return TRUE;
        }
        case WM_DESTROY: {
            State* s = stateOf(h);
            if (s) {
                delete s;
                SetWindowLongPtrW(h, GWLP_USERDATA, 0);
            }
            return 0;
        }
        case WM_SETFONT:
            g_font = reinterpret_cast<HFONT>(wParam);
            InvalidateRect(h, nullptr, TRUE);
            return 0;
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DLGC_WANTCHARS;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            paint(h, st);
            return 0;
        case WM_MOUSEMOVE: {
            if (st && !st->hover) {
                st->hover = true;
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
                TrackMouseEvent(&tme);
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (st) {
                st->hover = false;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        case WM_LBUTTONUP:
            SetFocus(h);
            openMenu(h);
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_SPACE || wParam == VK_F4 ||
                (wParam == VK_DOWN && (GetKeyState(VK_MENU) & 0x8000) != 0)) {
                openMenu(h);
                return 0;
            }
            if (st && !st->items.empty()) {
                if (wParam == VK_DOWN) {
                    st->sel = std::min<int>(st->sel + 1, static_cast<int>(st->items.size()) - 1);
                    InvalidateRect(h, nullptr, FALSE);
                    SendMessageW(GetParent(h), WM_COMMAND,
                                 MAKEWPARAM(GetDlgCtrlID(h), CBN_SELCHANGE),
                                 reinterpret_cast<LPARAM>(h));
                    return 0;
                }
                if (wParam == VK_UP) {
                    st->sel = std::max(0, st->sel - 1);
                    InvalidateRect(h, nullptr, FALSE);
                    SendMessageW(GetParent(h), WM_COMMAND,
                                 MAKEWPARAM(GetDlgCtrlID(h), CBN_SELCHANGE),
                                 reinterpret_cast<LPARAM>(h));
                    return 0;
                }
            }
            break;
        case WM_ENABLE:
            InvalidateRect(h, nullptr, TRUE);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(h, msg, wParam, lParam);
}

} // namespace

void registerClass(HINSTANCE instance) {
    static bool done = false;
    if (done) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);
    done = true;
}

HWND create(HWND parent, int id) {
    return CreateWindowExW(0, kClassName, L"",
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                           0, 0, 100, 30, parent,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                           reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(parent, GWLP_HINSTANCE)),
                           nullptr);
}

void setItems(HWND h, const std::vector<std::wstring>& items) {
    State* st = stateOf(h);
    if (!st) return;
    st->items = items;
    st->sel = items.empty() ? -1 : 0;
    InvalidateRect(h, nullptr, TRUE);
}

void setPlaceholder(HWND h, const std::wstring& text) {
    State* st = stateOf(h);
    if (!st) return;
    st->placeholder = text;
    InvalidateRect(h, nullptr, TRUE);
}

int count(HWND h) {
    State* st = stateOf(h);
    return st ? static_cast<int>(st->items.size()) : 0;
}

int getSel(HWND h) {
    State* st = stateOf(h);
    if (!st || st->items.empty()) return -1;
    return st->sel;
}

void setSel(HWND h, int index) {
    State* st = stateOf(h);
    if (!st) return;
    st->sel = (index >= 0 && static_cast<size_t>(index) < st->items.size()) ? index : -1;
    InvalidateRect(h, nullptr, TRUE);
}

} // namespace ytdlp_gui::picker
