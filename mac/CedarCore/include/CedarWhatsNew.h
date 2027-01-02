// CedarWhatsNew -- "What's New in CedarLogic 4.2": one screen, shown once after the update.
//
// Someone who's used CedarLogic before sees it at the first launch of a version that has it, Beta
// testers too; a new install gets the welcome instead and never this. Help > What's New in
// CedarLogic opens it any time. The words, and when it's due, live here so the Mac, Windows and
// Linux apps say and do the same; each app draws it in the launch screen's look.
//
// Each app keeps the last screen seen in its settings (the Mac's cl.whatsNewScreenSeen, the others'
// seenWhatsNewScreen), apart from the 0.4 tour's own "0.4" (cl.whatsNewSeen, seenWhatsNew), which
// now only says whether an update's full intro was seen. Showing the screen, or finishing the
// welcome, marks both, so someone coming from before 0.4 sees one What's New, not two.
// CL_WHATS_NEW_KEY changes only when there's a new screen to show: 4.2.1 and on don't bring it back.
//
// Plain C, so the Mac app sees it through CedarCore.h. Checked by whats_new_check (mac/Tools).

#ifndef CEDARWHATSNEW_H
#define CEDARWHATSNEW_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// This screen's key, and the 0.4 tour's (never shown).
#define CL_WHATS_NEW_KEY "4.2"
#define CL_WHATS_NEW_TOUR_KEY "0.4"

// The words. Each is one string literal on one line: Swift imports a macro only when it's a single literal.
#define CL_WHATS_NEW_TITLE "What's New in CedarLogic 4.2"
#define CL_WHATS_NEW_LINE "Five things to try, and where to find them."

#define CL_WHATS_NEW_WIRES_TITLE "Your own wire colours"
#define CL_WHATS_NEW_WIRES "Pick a colour for each signal in Settings ▸ Appearance, for light and dark mode, or use the colour-blind-friendly set."

#define CL_WHATS_NEW_PARTS_TITLE "Colours for gates and labels"
#define CL_WHATS_NEW_PARTS "Right-click a part and choose Colour. The colours are saved in the circuit."

#define CL_WHATS_NEW_NAND_TITLE "NAND Only and NOR Only"
#define CL_WHATS_NEW_NAND "Choose one in View ▸ Side Panel, then build every other gate yourself. There are new exercises in File ▸ New from Template."

// Search Commands: BEFORE, its keys as they're set now, AFTER; NO_KEYS when it has none.
#define CL_WHATS_NEW_SEARCH_TITLE "Search Commands"
#define CL_WHATS_NEW_SEARCH_BEFORE "Press "
#define CL_WHATS_NEW_SEARCH_AFTER " and type part of a name to find any menu command, then run it."
#define CL_WHATS_NEW_SEARCH_NO_KEYS "Choose Help ▸ Search Commands and type part of a name to find any menu command, then run it."

#define CL_WHATS_NEW_PANEL_TITLE "A side panel that suits you"
#define CL_WHATS_NEW_PANEL "Sort the gates, move a category up or down, or put the panel on the right, all in View ▸ Side Panel."
// Linux: its edge drags now too, as on Windows.
#define CL_WHATS_NEW_PANEL_LINUX "Sort the gates, move a category up or down, or put the panel on the right, all in View ▸ Side Panel. Drag its edge to make it wider."

#define CL_WHATS_NEW_TRY "Try It"
#define CL_WHATS_NEW_NOTES "Release Notes"
#define CL_WHATS_NEW_DONE "Start Building"

// Due at this launch: `seenWelcome`, used before; `seen`, the last screen seen (NULL or "" for none).
bool cl_whats_new_due(bool seenWelcome, const char *seen);

#ifdef __cplusplus
}
#endif

#endif
