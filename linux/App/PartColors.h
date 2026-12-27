// Part colours: a gate's or label's own colour, saved in the circuit
// (CedarCore.h's "Part colours"). The same choices everywhere: Default, the
// engine's ten ready-made colours, and Custom… (the desktop's colour
// chooser); and Apply to All, which gives every part of that kind on the page
// the part's colour. Each change is one undo step; the engine draws them.
//
// In the menus it's two window actions: win.part-color (a string: "default",
// "0".."9" for the ready-made ones, "custom"; its state is the selection's,
// so the menus mark it, or "mixed"/"none") and win.part-color-all (hidden
// when the part is the only one of its kind).

#ifndef CL_LINUX_PARTCOLORS_H
#define CL_LINUX_PARTCOLORS_H

#include "App.h"
#include <string>

class CircuitWindow;

namespace partcolors {

// Which choice a colour is: "default", "0".."9", or "custom".
std::string choiceOf(bool own, double r, double g, double b);
// The selection's: as choiceOf, or "mixed", or "none" (nothing selected).
std::string selectionChoice(CLDocument* doc, int page);
// "Apply to All AND 2-input Parts"; "" when the gate is the only one of its
// kind on the page (or isn't a gate).
std::string applyAllTitle(CLDocument* doc, int page, long gate);

// The window's two actions, and their state and wording for its selection now.
void addActions(CircuitWindow* w);
void update(CircuitWindow* w);
// The Colour submenu's items: Default, the ten, Custom…, then (when
// `applyAll` isn't empty) Apply to All with that wording.
void fillMenu(GMenu* menu, const std::string& applyAll);

// The desktop's colour chooser, starting at r, g, b; false if cancelled.
bool chooseCustom(GtkWindow* parent, double& r, double& g, double& b);

}  // namespace partcolors

#endif
