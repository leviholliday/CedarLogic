// One consent for crash reports and usage stats (UsageStats.h), asked once
// (the Mac's mac/App/Privacy.swift, as the Windows app has it): on the
// welcome's "A small favour" page for a new install, or as a sheet over the
// circuit window for everyone else (after What's New, before Show Me
// Around, never over the launch screen or the intro). Settings > Privacy
// changes it later, shows what's sent and deletes it. A lab's policy file,
// /etc/cedarlogic/policy.ini (DisableCrashReporting=true,
// DisableUsageStats=true), switches either off for everyone and greys it
// out. docs/PRIVACY.md has the same words as "See exactly what's sent".
//
// Crash reports are sentry-native's in-process backend (CrashReports.h);
// the answer is kept in native.ini (crashReports), as the usage stats' is.
//
// Asked once more (CedarStatsAsk.h, the shared core's rules and words):
// after each normal (non-beta) update, someone who doesn't send usage stats
// is asked again, once, with Yes, Not now and No thanks, as a sheet over the
// circuit window that waits behind everything else -- the welcome, What's
// New, the lesson, Show Me Around (running or still to start) and any other
// sheet -- and never holds any of them back. Any answer to the first-run
// question counts as asked at that version (prefs().statsAskDone), so a
// first launch never asks twice; Not now asks at the next launch, a second
// Not now at the same version is No thanks (prefs().statsAskLater).
//
// The welcome's page and the sheets are drawn in Welcome.cpp (the brand's
// look and its panels); the rest is here.

#ifndef CL_LINUX_PRIVACY_H
#define CL_LINUX_PRIVACY_H

#include "App.h"

#include <string>
#include <vector>

class CircuitWindow;

namespace privacy {

enum class Choice { None, Yes, No, Custom };

// The words (the Mac's PrivacyCopy).
extern const char* const kEyebrow;     // "Help improve CedarLogic" (shown in capitals)
extern const char* const kTitle;       // "A small favour"
extern const char* const kNote;
extern const char* const kSignature;   // "Levi"
extern const char* const kYes;
extern const char* const kNo;
extern const char* const kLater;
extern const char* const kCrashLine;
extern const char* const kUsageLine;
extern const char* const kIdLine;
const std::vector<std::string>& neverSent();

// Asked (prefs().privacyAsked), and what was chosen (prefs().privacyChoice).
bool asked();
Choice choice();
const char* choiceKey(Choice c);   // "yes", "no", "custom", ""

bool crashInBuild();   // a crash reporter in this build (sentry-native: CrashReports.h)
bool crashOffered();   // in this build, not turned off by policy
bool crashPolicyOff();
bool usageOffered();   // not turned off by policy
bool usagePolicyOff();
bool anythingToAsk();
// Crash reports: on (1), off (0) or never chosen (-1); usage stats' switch.
int crashAllowed();
bool usageOn();

// The answer, from the welcome, the sheet or Settings. "No thanks" leaves
// crash reports on for someone who'd said yes to them before. It also keeps
// this version as asked at for the re-ask (prefs().statsAskDone).
void record(Choice c, bool crash, bool usage);
// Yes, No thanks, or the two switches as they're set.
void answer(Choice c, bool crash = false, bool usage = false);

// The sheet is owed: someone past the welcome who hasn't been asked.
bool owed();

// The re-ask is due now (cl_stats_ask_due): asked before, usage stats off and
// not turned off by policy, not a Beta tester, a normal version other than
// the one last asked at, and no privacy question shown this launch.
bool statsAskDue();
// Its answer (CL_STATS_ASK_ANSWER_*): Yes turns usage stats on (crash reports
// as they are); then the version is kept as done or as later (cl_stats_ask_after).
void answerStatsAsk(int answer);
// A privacy question was shown this launch (either sheet): no other this launch.
void noteAskedThisLaunch();
bool askedThisLaunch();
// For the checks: as if this were a new launch.
void forgetAskedThisLaunch();

// At launch (and as the welcome closes): watches for the moment a circuit
// window is in front and taking input, with no launch screen, intro,
// welcome, What's New, lesson or dialog over it (showme::readyWindow), and
// asks there: the first-run question when it's owed, or else the re-ask when
// it's due -- that one also waits for Show Me Around to be neither on nor
// waiting to start. Once a launch. Never in test and picture runs (`quiet`),
// unless a check says so.
void askWhenReady();
bool watching();
void stopWatching();
// Show Me Around waits for this: the first-run question comes first (the
// re-ask never holds it back: it comes after).
bool holdsShowMeAround();
extern bool quiet;

// The sheet (Welcome.cpp): over the circuit window, the brand's look, 640
// points wide (less on a small screen, where it scrolls) and as tall as the
// taller of its two ways (Yes / No thanks, or the two switches). Escape is
// No thanks. Answered, it closes and Show Me Around follows (the first time).
// With `reask`, the re-ask instead (same look and mechanics, its own words,
// usage stats only): the eyebrow and title, the signed note, three equal
// buttons in a row (No thanks, Not now, Yes), See exactly what's sent and
// the faint line. Escape and closing it are Not now. Tab (and the arrows)
// move a ring between its controls, Enter or Space presses the one ringed;
// the drawing's accessible name follows the ringed control.
void presentSheet(CircuitWindow* over, bool reask = false);
bool sheetOpen();
bool reaskOpen();   // the sheet up is the re-ask
void closeSheet();
// The welcome's "A small favour" page or the sheet, whichever is up: its
// window, and a control's middle on the screen (for --privacy-check's real
// clicks; it's scrolled into view first); false when it isn't showing.
// (On the re-ask: CtlYes, CtlNotNow, CtlNo for No thanks, CtlSeeSent.)
enum Control { CtlYes, CtlNo, CtlChoose, CtlSeeSent, CtlCrashSwitch, CtlUsageSwitch, CtlContinue, CtlNotNow };
GtkWidget* askWindow();
bool controlPoint(Control c, int& screenX, int& screenY);
// The two switches showing ("Choose what to send"), and their state, as drawn.
bool choosing();
bool switchState(bool crash);
// For pictures: the switches showing (or not) on the question that's up.
void setChoosing(bool on);
// The re-ask's keyboard ring: the Control it's on (-1 none), and the
// drawing's accessible name as a screen reader gets it.
int reaskFocus();
std::string sheetAccessibleName();

// "See exactly what's sent": the next usage report exactly as it would go
// now, pretty-printed, what crash reports would carry, and in plain words
// what's never sent. Over `owner`; Done (or Escape) closes it.
void showWhatsSent(GtkWindow* owner);
// Its window, while it's up (for checks and pictures).
GtkWidget* whatsSentWindow();

// Settings > Privacy's lines.
std::string crashHint();
std::string usageHint();
std::string lastSentLine();

}  // namespace privacy

#endif  // CL_LINUX_PRIVACY_H
