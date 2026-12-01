#pragma once
// ============================================================
//  picker.h — the drop-down that shows the available qualities /
//  the videos of a Drive folder.
//
//  Plain Win32, but drawn by the app instead of the shell: a flat
//  rounded field with a wide visible ▼ arrow, so it never looks
//  like a dead text box.  Clicking it (or Space / the arrow keys)
//  opens a normal Windows pop-up menu with one row per item.
// ============================================================
#include <windows.h>

#include <string>
#include <vector>

namespace ytdlp_gui::picker {

// Registers the window class once per process.
void registerClass(HINSTANCE instance);

// Creates the control. `id` is reported back through WM_COMMAND
// (CBN_SELCHANGE) when the user picks another row.
HWND create(HWND parent, int id);

// Replaces the whole list. Keeps the first row selected when possible.
void setItems(HWND h, const std::vector<std::wstring>& items);

// Text shown when the list is empty ("الصق الرابط للبدء" ...).
void setPlaceholder(HWND h, const std::wstring& text);

int  count(HWND h);
int  getSel(HWND h);
void setSel(HWND h, int index);

} // namespace ytdlp_gui::picker
