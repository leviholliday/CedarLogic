// Help > Search Commands… (Ctrl+Shift+P): a box over the window to find any
// menu command by typing part of its name ("tidy", "truth table"), as the
// Mac's Help menu has macOS's own search field for. It lists what the menu
// bar has (main.cpp's appMenubar(), read as it is, with the window's actions
// brought up to date first, as when a menu opens): the name as its menu says
// it, the menus it's in and its shortcut, greyed when its action can't run.
// Up and Down (Tab, Page Up and Page Down too) choose, Enter or a click runs
// it, Escape closes it. The matching is CommandMatch.h (the same file as the
// Windows app's). A Sheet (Sheet.h), so it sits over the window until it's
// closed, and fits a Raspberry Pi's 800 x 480 screen.
//
// The chosen command runs once the box has gone, as its menu item would
// (CircuitWindow::runAction): a window action is counted for usage stats by
// its action id there (UsageStats.h), never what was typed.

#ifndef CL_LINUX_COMMAND_SEARCH_H
#define CL_LINUX_COMMAND_SEARCH_H

#include "App.h"
#include <string>
#include <vector>

class CircuitWindow;

namespace cmdsearch {

struct Entry {
	std::string action;   // "win.save", "app.new"
	std::string target;   // its menu item's value, printed ("'3'" for Circuit > Colour's fourth colour), or ""
	std::string id;       // its action's id (actions::, else shortcuts::), or ""
	std::string title;    // as its menu says it, without the _
	std::string path;     // "File ▸ Export for Older CedarLogic"
	std::string accel;    // its keys, a GTK accelerator ("<Primary><Shift>s"), or ""
	std::vector<std::string> caps;   // the keys as key caps ("Ctrl", "Shift", "S")
	bool enabled = true, checked = false;
};

// Every command in the menu bar, in the menus' order, once each (not the
// recent circuits or the open windows, nor Search Commands itself).
std::vector<Entry> collect(CircuitWindow* w);
// The ones `query` finds, best first (indexes into `all`).
std::vector<int> search(const std::vector<Entry>& all, const std::string& query);

// The box, over `w`, with `query` typed in it; returns once it's closed.
void show(CircuitWindow* w, const std::string& query = "");
// It, while it's open (else null); its state, for the checks and pictures.
GtkWidget* window();
std::string typed();
int resultCount();
int selectedIndex();
std::string selectedAction();
bool selectedEnabled();
// A row's middle, in the box's drawing (for a click).
void rowPoint(int index, double& x, double& y);
// Where the box opens: on X11, under the window's menu row, in the middle
// (gtk_window_move). Wayland lets no window say where it goes (a move is
// ignored, and a window's own position always reads 0, 0), so there it's
// left to the desktop as the Sheet asks: centred over the window it belongs
// to (transient for it, modal).
bool placedUnderMenuRow(GdkDisplay* display);
// Where it asks to be, on X11: the top left of the box's window, for an
// owner at (ox, oy) of width ow (for the check).
void underMenuRow(int ox, int oy, int ow, int& x, int& y);

// --command-search-check: the matching, then the box in the window with its
// keys and a click, through the window's own events. Exits with the result.
void startCheck();

}  // namespace cmdsearch

#endif  // CL_LINUX_COMMAND_SEARCH_H
