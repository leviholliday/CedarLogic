// `CedarLogic.exe --side-panel-check <circuit>`: View > Side Panel's options
// in a real window (Palette.h's sidepanel), PASS or FAIL a line each: the
// menu bar's Side Panel submenu, worded and in order; the library's order
// by default; each sort giving the core's order (cl_library_gate_order) in
// the gates the panel shows, for every category, ticked in the menu, saved;
// a category moved up and down the category menu (greyed at the ends, for
// My Parts and while searching), still the one shown, kept in the settings
// file and read back, Shift+1 then picking it; Reset Category Order; the
// panel on the right of the canvas (and of both sides in a split view, and
// beside the notes), slid away and back in focus mode, a gate dragged from
// it onto the canvas, and back on the left. The settings are put back as
// they were at the end.

#ifndef CL_WINDOWS_SIDEPANELCHECK_H
#define CL_WINDOWS_SIDEPANELCHECK_H

#include <functional>
#include <string>

class CircuitWindow;

namespace sidepanelcheck {
// The checks, on the window given; 0 when they all pass.
int run(CircuitWindow* w, std::function<void(const std::string&)> out);
// `--nand-only-check`: View > Side Panel's parts (NAND Only, NOR Only, All
// Parts): every part by default and nothing changed; NAND only listing Basic
// Gates, Input and Output and Text (then My Parts) and its eight gates, a
// hidden category giving way to the first shown, Shift+2, the search and
// Add a Gate's list filtered, the note over the panel, Move Category greyed,
// the setting kept in native.ini and read back (an unknown value read as
// every part), Show All Parts clicked on the note, and NOR only. 0 when they
// all pass.
int runNandOnly(CircuitWindow* w, std::function<void(const std::string&)> out);
}  // namespace sidepanelcheck

#endif  // CL_WINDOWS_SIDEPANELCHECK_H
