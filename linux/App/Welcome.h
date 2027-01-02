// The parts that introduce CedarLogic, in its own look whatever the theme
// (the Mac's BrandUI, as the Windows app has it): the first-run welcome,
// "Learn Logic: Guided Tour" (the lesson that builds an AND circuit with
// you), and What's New. (The launch screen is Splash.cpp; Help > Show Me
// Around, the walk round the window, is ShowMeAround.h.)

#ifndef CL_LINUX_WELCOME_H
#define CL_LINUX_WELCOME_H

#include "App.h"

class CircuitWindow;

namespace welcome {
// Shown once, the first time the app has a window open (prefs().hasSeenWelcome).
// Six pages: what CedarLogic is, making it yours, the Actions panel (its two
// switches), your name, six keys, and what to do first. However it closes,
// Show Me Around follows (until it's been seen), then the lesson if that
// was the choice. False when it wasn't shown.
bool offer(CircuitWindow* window);
// The lesson, on this circuit's window.
void startTour(CircuitWindow* window);
// Help > Learn Logic: Guided Tour: the lesson on a circuit of its own (this
// one if it's new and empty, else a new one).
void startTourOn(CircuitWindow* window);
bool tourActive();
void endTourNow();
// A step's words (--nand-only-check).
std::string tourStepText(int step);
// For --screenshot: the welcome on a page.
bool pageForScreenshot(int page);
GtkWidget* window();
// For --session-check: the welcome closed as by its last page's choices
// (0 the lesson, 1 a template, 2 a blank canvas, 3 the shortcuts), or by
// Skip (-1).
void closeForCheck(int choice);
}  // namespace welcome

// What's New in CedarLogic 4.2: one screen after the update, five points and
// a Try It for each that has something to open (the Mac's WhatsNew.swift;
// the words and when it's due are CedarWhatsNew.h's). Shown once to someone
// who's seen the welcome; Help > What's New brings it back.
namespace whatsnew {
// This screen's key, prefs().seenWhatsNewScreen (never shown).
extern const char* const kVersion;
// The 0.4 tour's, prefs().seenWhatsNew: the tour is gone, and its key stays
// so that only someone from before 0.4 is owed an update's full intro.
extern const char* const kTourVersion;
// The version as people see it, CL_VERSION without a last ".0" ("4.1.0" -> "4.1"): the
// intro's lit digits and the launch screen's title.
std::string shownVersion();
// Both keys (not saved).
void markSeen();
bool offer(CircuitWindow* window);
// `ring`, for pictures: the keyboard's ring on that button (1 the first).
void show(CircuitWindow* window, int ring = 0);
GtkWidget* window();
// What a screen reader is told has the keyboard (for --privacy-check).
std::string accessibleName();
}  // namespace whatsnew

// Older names, for main.cpp.
inline void offerWelcome(GtkApplication*, CircuitWindow* window) { welcome::offer(window); }
inline void startTour(CircuitWindow* window) { welcome::startTourOn(window); }

// Whether a truth table is open (the tour waits for one): TruthTableWindow.cpp.
bool truthTableOpen();

#endif  // CL_LINUX_WELCOME_H
