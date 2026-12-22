// Help > Search Commands… (Ctrl+Shift+P): a box over the window to find any
// menu command by typing part of its name ("tidy", "truth table"), as the
// Mac's Help menu has macOS's own search field for. It lists what the menu
// bar has now (CircuitWindow::menuBarMenus(), each menu brought up to date
// first, as it is when it opens): the name as its menu says it, the menus
// it's in and its shortcut, greyed when its menu item is. Up and Down (Tab,
// Page Up and Page Down too) choose, Enter or a click runs it, Escape -- or
// going to another window -- closes it. The matching is CommandMatch.h.
//
// The chosen command runs once the box has gone, posted to the window as
// its menu item's WM_COMMAND: through CircuitWindow::run, where every
// command is counted for usage stats by its action id (UsageStats.h), so a
// search counts the command it ran, never what was typed.

#ifndef CL_WINDOWS_COMMAND_SEARCH_H
#define CL_WINDOWS_COMMAND_SEARCH_H

#include "App.h"
#include <functional>
#include <string>
#include <vector>

class CircuitWindow;

namespace cmdsearch {

struct Entry {
	int command = 0;
	std::string id;       // its action's id (actions::, else shortcuts::), or ""
	std::string title;    // as its menu says it now, without its & or keys
	std::string path;     // "File \u25B8 Export for Older CedarLogic"
	std::string keys;     // "Ctrl+Shift+S", or ""
	bool enabled = true, checked = false;
};

// Every command in `w`'s menu bar, in the menus' order, once each (not the
// recent circuits or the open windows, nor Search Commands itself).
std::vector<Entry> collect(CircuitWindow* w);
// The ones `query` finds, best first (indexes into `all`).
std::vector<int> search(const std::vector<Entry>& all, const std::string& query);

// The box, over `w`, with `query` typed in it; returns once it's closed.
void show(CircuitWindow* w, const std::string& query = "");
// It, while it's open (else null); the box's state, for the checks.
HWND window();
std::string typed();
int resultCount();
int selectedIndex();
int selectedCommand();
bool selectedEnabled();
// A row's middle, in the box's client pixels (for a click).
POINT rowPoint(int index);

// --command-search-check: the matching, then the box in the window with its
// keys and a click; calls `finish` with the exit code.
void startCheck(std::function<void(const std::string&)> out, std::function<void(int)> finish);

}  // namespace cmdsearch

#endif  // CL_WINDOWS_COMMAND_SEARCH_H
