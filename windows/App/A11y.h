// Accessibility for what's drawn rather than made of Windows' own controls
// (a native EDIT, BUTTON or menu item is read by Narrator as it is): a name,
// role, value and description put on a window through Windows' annotation
// service (IAccPropServices, which Narrator and NVDA read through MSAA and
// UI Automation alike), and a line said aloud (a UI Automation notification,
// Windows 10 1709 and later; nothing before). Small on purpose: what the
// newer drawn parts need -- the command search's results, a gate's Colour
// row, Settings' Categories list, the side panel's NAND only note.

#ifndef CL_WINDOWS_A11Y_H
#define CL_WINDOWS_A11Y_H

#include "App.h"
#include <oleacc.h>   // ROLE_SYSTEM_...
#include <functional>
#include <string>

namespace a11y {

// Each replaces what Windows would say for `hwnd` itself (its client area).
void setName(HWND hwnd, const std::string& name);
void setValue(HWND hwnd, const std::string& value);
void setDescription(HWND hwnd, const std::string& text);
void setRole(HWND hwnd, DWORD role);   // ROLE_SYSTEM_LINK, ROLE_SYSTEM_LIST...
// Its whole state (STATE_SYSTEM_CHECKED | FOCUSABLE...), in place of
// Windows' own: keep it up to date (focus, enabled) where it's used.
void setState(HWND hwnd, DWORD state);
// Its name or value changed (focused, a screen reader reads it again).
void changed(HWND hwnd);

// Said aloud by a screen reader that's running: a newer line in place of
// one not yet said (arrowing through a list says only where it stops).
// `hwnd` is the window it's about (the one with the keyboard).
void announce(HWND hwnd, const std::string& text);
// The last line given to announce() (said or not), for the checks.
const std::string& lastAnnouncement();
// How many annotated windows have had theirs cleared as they were destroyed
// (each set* call above arranges it), for the checks.
int clearedOnDestroy();

// What a screen reader gets for `hwnd`, read back through MSAA as it would
// (for the checks): its name, value, description and role.
struct Read { bool ok = false; std::string name, value, description; long role = 0, state = 0; };
Read read(HWND hwnd);

// `--a11y-check`: the command search, a gate's Colour row, Circuit >
// Colour's items, Settings' Categories and the NAND only note, every
// control on every Settings page named, through what a screen reader
// reads, and the new text's contrast; calls `finish` with the exit code.
void startCheck(std::function<void(const std::string&)> out, std::function<void(int)> finish);

}  // namespace a11y

#endif  // CL_WINDOWS_A11Y_H
