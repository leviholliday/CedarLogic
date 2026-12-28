// One consent for crash reports (CrashReports.h) and usage stats
// (UsageStats.h), asked once (the Mac's mac/App/Privacy.swift): on the
// welcome's "A small favour" page for a new install, or as a sheet over the
// circuit window for everyone else (after What's New, before Show Me
// Around, never over the intro). Settings > Privacy changes it later, shows
// what's sent and deletes it. A lab's policy keys
// (HKLM\Software\Policies\CedarLogic: DisableCrashReporting,
// DisableUsageStats, DWORD 1) switch either off for everyone and grey it
// out. docs/PRIVACY.md has the same words as "See exactly what's sent".
//
// After that, someone who doesn't send usage stats is asked once more after
// each normal (non-beta) update (the shared core's CedarStatsAsk.h has the
// rule and the words): a sheet of its own over the circuit window, with Yes,
// Not now and No thanks, that waits for the welcome, What's New, the lesson,
// Show Me Around and any other sheet to be done (and never holds Show Me
// Around back). prefs().statsAskDone and statsAskLater keep where it's got to;
// any answer to the first-run question counts as asked at this version.
//
// The welcome's page and the sheets are drawn in Welcome.cpp (the brand's
// look and its panels); the rest is here.

#ifndef CL_WINDOWS_PRIVACY_H
#define CL_WINDOWS_PRIVACY_H

#include "App.h"

#include <string>
#include <vector>

class CircuitWindow;

namespace privacy {

enum class Choice { None, Yes, No, Custom };

// The words (the Mac's PrivacyCopy, for Windows).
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

bool crashOffered();   // in this build, not turned off by policy
bool crashPolicyOff();
bool usageOffered();   // not turned off by policy
bool usagePolicyOff();
bool anythingToAsk();
// Crash reports: on (1), off (0) or never chosen (-1); usage stats' switch.
int crashAllowed();
bool usageOn();

// The answer, from the welcome, the sheet or Settings. "No thanks" leaves
// crash reports on for someone who'd said yes to them before. Any answer
// also counts as the usage stats question asked at this version
// (prefs().statsAskDone = CL_VERSION).
void record(Choice c, bool crash, bool usage);
// Yes, No thanks, or the two switches as they're set.
void answer(Choice c, bool crash = false, bool usage = false);

// The sheet is owed: someone past the welcome who hasn't been asked.
bool owed();

// Asking once more about usage stats (CedarStatsAsk.h's cl_stats_ask_due):
// asked before, usage stats off and not by policy, a normal tester, a normal
// version other than the one last asked at, and no privacy question shown
// this launch.
bool statsAskDue();
// A privacy question (either sheet) has been shown this launch.
bool askedThisLaunch();
void markAskedThisLaunch();   // either sheet, as it goes up
// For checks: as if CedarLogic had just opened again (nothing asked yet).
void newLaunchForCheck();
// The answer to it (CL_STATS_ASK_ANSWER_...): Yes turns usage stats on
// (crash reports as they are); then statsAskDone or statsAskLater is kept as
// cl_stats_ask_after says, and saved.
void answerStatsAsk(int answer);

// At launch (and as the welcome closes): watches for the moment a circuit
// window is in front and taking input, with no launch screen, intro,
// welcome, What's New, lesson or dialog over it, and asks there: the
// first-run question if it's owed (before Show Me Around), else the usage
// stats question if it's due (once Show Me Around is neither on nor waiting
// to start). At most one of them a launch. Never in test and picture runs
// (`quiet`), unless a check says so.
void askWhenReady();
bool watching();
void stopWatching();
// Show Me Around waits for this: the question comes first.
bool holdsShowMeAround();
extern bool quiet;
// A check's: the last circuit window counts as in front (CI's may not be).
extern bool assumeFront;

// The sheet (Welcome.cpp): over the circuit window, the brand's look, 640
// points wide and as tall as the taller of its two ways (Yes / No thanks,
// or the two switches). Escape is No thanks. Answered, it closes and Show
// Me Around follows (the first time).
void presentSheet(CircuitWindow* over);
// The usage stats question's sheet (Welcome.cpp): the same look and size
// rules, its own words (CL_STATS_ASK_...), three equal buttons in a row --
// Yes, Not now, No thanks -- and "See exactly what's sent". Escape and
// Alt+F4 are Not now. Tab, Shift+Tab and the arrows move between them (Not
// now has the keyboard first), Enter or Space presses the one that has it;
// a screen reader is told its name as it moves.
void presentStatsAsk(CircuitWindow* over);
// Either sheet is up; the one up is the usage stats question.
bool sheetOpen();
bool statsAskOpen();
void closeSheet();
// The welcome's "A small favour" page or the sheet, whichever is up: its
// window, and a control's rectangle on the screen (for --privacy-check's
// real clicks); false when it isn't showing.
// CtlStatsYes, CtlNotNow and CtlNoThanks are the usage stats question's
// (which has CtlSeeSent too).
enum Control { CtlYes, CtlNo, CtlChoose, CtlSeeSent, CtlCrashSwitch, CtlUsageSwitch, CtlContinue, CtlStatsYes, CtlNotNow, CtlNoThanks };
HWND askWindow();
bool controlRect(Control c, RECT& screen);
// The two switches showing ("Choose what to send"), and their state, as drawn.
// The control that has the keyboard on the usage stats question (or -1).
int focusedControl();
bool choosing();
bool switchState(bool crash);
// For pictures: the switches showing (or not) on the question that's up.
void setChoosing(bool on);

// "See exactly what's sent": the next usage report exactly as it would go
// now, pretty-printed, what crash reports carry, and in plain words what's
// never sent. Modal over `owner`.
void showWhatsSent(HWND owner);
// The window it's in, while it's up (for checks and pictures).
HWND whatsSentWindow();

// Settings > Privacy's lines.
std::string crashHint();
std::string usageHint();
std::string lastSentLine();

}  // namespace privacy

#endif  // CL_WINDOWS_PRIVACY_H
