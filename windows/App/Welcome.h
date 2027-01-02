// The parts that introduce CedarLogic, in its own look whatever the theme
// (the Mac's BrandUI): the launch screen, the first-run welcome, and the
// guided tour that points at the palette, the canvas, Run and the tabs.

#ifndef CL_WINDOWS_WELCOME_H
#define CL_WINDOWS_WELCOME_H

#include "App.h"
#include "Intro.h"
#include "ShowMeAround.h"
#include <functional>
#include <string>

class CircuitWindow;

namespace splash {
// The launch screen (Splash.cpp): made at once, unseen; it plays once the
// launch's work is done (hideSoon), then dissolves into the windows.
void show();
bool active();
// "When CedarLogic opens: None" (intro::straightIn): no launch screen this
// launch, and its windows open without their card, until it's done
// (hideSoon).
bool straightIn();
void setStatus(const char* status);
// The circuit being opened, for its "Opening ..." line.
void setOpening(const std::string& name);
// The work is done: play it, then run `then` (the windows come in) as it
// dissolves. Null `then`: close it at once (something went wrong).
void hideSoon(std::function<void()> then);
// --splash-frame: the panel at t seconds, as a PNG.
bool renderFrame(double t, bool first, const std::string& file);
// For the intro (Intro.cpp), which plays under this panel: keep the panel
// above the intro's window; a key or click skipped the intro (the panel goes
// with it, quickly, and the windows come in); and, for --render-intro, the
// panel (and its shadow) as it is `t` seconds into the intro, with its top
// left at `panelAt`.
void raise();
void skipIntro();
// Help > Play the Intro: the first launch's intro, sound and all, over
// `over` (already on screen), dissolving back into it; nothing is held and
// the once-only keys are left as they are. Not while the launch screen or
// an intro is up (canPlayIntroNow).
void playIntroNow(CircuitWindow* over, intro::Trigger trigger = intro::Trigger::First);
bool canPlayIntroNow();
void drawAfterIntro(ID2D1RenderTarget* rt, D2D1_POINT_2F panelAt, double t);
void releaseIntroPicture();
}  // namespace splash

namespace welcome {
// Shown once, the first time the app has a window open (prefs().hasSeenWelcome).
// Offers the guided tour on its last page. False when it wasn't shown.
bool offer(CircuitWindow* window);
// Help > Welcome to CedarLogic: the same pages again, seen before or not.
bool show(CircuitWindow* window);
// The guided tour, on this circuit's window.
void startTour(CircuitWindow* window);
// Help > Learn Logic: Guided Tour: the tour on a circuit of its own (this one if it's
// new and empty, else a new one).
void startTourOn(CircuitWindow* window);
// For --screenshot: the welcome on a page, and the tour's card.
bool pageForScreenshot(int page);
HWND tourWindow();
// The welcome is up (Show Me Around waits for it to close).
bool isOpen();
// The lesson put away (Show Me Around starting).
void stopTour();
// A step's words (--nand-only-check).
std::string tourStepText(int step);
// --rail-check: the welcome closed the way `exit` says (without opening
// what that way opens next, a template's sheet or the shortcut list).
void finishForTest(showme::WelcomeExit exit);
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
// If it hasn't been shown; `after` runs once it's closed, unless a Try It
// opened something. False when it wasn't shown.
bool offer(CircuitWindow* window, std::function<void()> after = nullptr);
// `ring`, for pictures: the keyboard's ring on that button (1 the first).
void show(CircuitWindow* window, int ring = 0);
bool isOpen();
HWND window();
void closeForTest();
}  // namespace whatsnew

// Help > About: a card in the brand's look with the version, "Questions?"
// with the project's address (a mailto link), and Website and What's New.
namespace about {
void show(CircuitWindow* window);
// "Questions? cedarlogic@proton.me": the link's target, and (for
// --rail-check) whether it has been drawn; About up, and put away.
std::string mailLink();
bool mailLinkDrawn();
bool isOpen();
void closeNow();
}  // namespace about

#endif  // CL_WINDOWS_WELCOME_H
