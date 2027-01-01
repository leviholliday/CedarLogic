// CedarLogic for Windows (native): the application -- starting up, the
// message loop and its keyboard shortcuts, opening circuits, and the list of
// open windows.

#include "App.h"
#include "A11y.h"
#include "Actions.h"
#include "Alert.h"
#include "Canvas.h"
#include "Collections.h"
#include "CrashReports.h"
#include "Dialogs.h"
#include "DragLog.h"
#include "Feedback.h"
#include "FeedbackCapture.h"
#include "Help.h"
#include "Ink.h"
#include "Integration.h"
#include "Intro.h"
#include "Library.h"
#include "Palette.h"
#include "Privacy.h"
#include "PrivacyCheck.h"
#include "Rail.h"
#include "RailCheck.h"
#include "Recovery.h"
#include "SessionCheck.h"
#include "ShareLink.h"
#include "Shortcuts.h"
#include "SyncApp.h"
#include "SyncPlatform.h"
#include "TabStrip.h"
#include "TabSwitcher.h"
#include "Toolbar.h"
#include "Updater.h"
#include "UsageStats.h"
#include "ShowMeAround.h"
#include "SidePanelCheck.h"
#include "CommandSearch.h"
#include "Welcome.h"
#include "Window.h"
#include "D2DScene.h"

#include <objbase.h>
#include <shellapi.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <thread>

namespace {

// --screenshot <out.png>: once the window is up, draw it to a PNG and quit
// (a check that a build really starts, drawing and all; used by CI).
std::string gScreenshot;
int gExitCode = 0;
// For the screenshot runs: --dark or --light for this run, --sim-view on.
int gTheme = -1;
bool gSimView = false;
std::string gPredict;   // --predict [reveal]: Predict, Then Reveal on (and revealed), for the pictures
// --dialog <preferences|shortcuts|truth-table|add-gate|scope|...>: open it, and the
// screenshot is of it.
int gDialog = 0;
std::string gFormula;   // --formula: what Build from Formula opens with
int gTruthTab = -1;     // --truth-tab: which tab the truth table opens on
// --timing <out.png> (with --dialog scope): the oscilloscope's timing
// diagram too; --timing-color for it in color.
std::string gTiming;
bool gTimingColor = false;
// --lab-report <in.cdl> <out.pdf> [bw]: writes a lab report without a window.
std::string gReportIn, gReportOut;
// --export-image <in.cdl> <out.png|out.pdf>: Export as Image's file, without a window.
// --copy-image <in.cdl> <out.png>: what its Copy to Clipboard leaves on the clipboard.
std::string gExportIn, gExportOut;
bool gCopyImage = false;
bool gReportBW = false;
// --splash-frame <seconds> <out.png> [--first-launch]: the launch screen at
// that moment, drawn to a PNG, and quit.
double gSplashAt = 0;
std::string gSplashFile;
bool gFirstLaunch = false;
// --render-intro <dir> [first|update|every|short]: the intro (Intro.h), every frame at 60
// fps, over a new circuit's window (dark), as PNGs in dir, and quit.
std::string gRenderIntro;
intro::Trigger gRenderIntroTrigger = intro::Trigger::First;
std::string gPlace;     // --place: a gate by library name, put on the page and selected
std::string gSelect;    // --select: the first part Find finds, selected (for --dialog gate-settings)
// --color <find text> <RRGGBB or default> (test only, repeatable): every part
// Find finds gets that colour of its own, before --select (for the pictures).
std::vector<std::pair<std::string, std::string>> gColors;
// --context-menu (test only): the right-click menu on the selection, its
// Colour submenu open, for the picture.
bool gContextMenu = false;
std::string gHelpPage;  // --help-page: Help opens on it (--dialog help)
// --dialog sync, sync-on (Settings on its Sync page, off or on with sample devices),
// sync-code, sync-link, sync-pair, sync-pair-expired, sync-remove (Remove's question): sync's screens, for the pictures.
std::string gSyncDialog;
const int kSyncPage = 6;
int gPage = 0;          // --page: What's New opens on it (--dialog whatsnew)
std::string gNote;      // --note: a note in the status bar, as Saved or Copied are
bool gWireTag = false;  // --wire-tag: the pointer resting on a wire, its value showing
std::string gFind;      // --find: the find bar open, looking for this (then --run findNext steps along)
std::string gRun;       // --run a,b,...: those commands, by their Shortcuts id (stepClock, lockInPlace), before the picture
// --drag-selftest [log]: a gate dragged with real input, PASS or FAIL
// (DragLog.h); --drag-log <file>: every drag measured into the file.
bool gDragSelfTest = false;
// --bench-draw [frames] circuit.cdl: the canvas drawn that many times, with
// the kept gate and label geometry and without (D2DScene::cacheGeometry),
// timed, printed, and quit (windows/DRAG-DIAGNOSIS.md, hypothesis 3).
int gBenchDraw = 0;
// --split, --focus, --rename-tab: the window in split view, in focus mode,
// or renaming its tab.
bool gSplit = false, gFocus = false, gRenameTab = false;
int gToolbarStyle = -1; // --toolbar-style classic|seamless|minimal: the toolbar in that style, for this run
// The Actions panel (Rail.h), for this run's picture: --rail open, folded,
// peek (folded, the pointer at the edge), hover-open (slid out over the
// canvas), drag (an item held 52 points below its place), narrow (an 860 x
// 640 window), or off (Show the Actions panel turned off); --rail-label <id>: that item's name and
// shortcut showing; --actions-search <words>: the Customize list (Settings >
// Actions, --dialog customize-actions) searched.
std::string gRail, gRailLabel;
bool gRailCheck = false;   // --rail-check (RailCheck.h)
bool gSearchCheck = false; // --command-search-check (CommandSearch.h)
int gSearchExit = 1;
bool gA11yCheck = false;  // --a11y-check (A11y.h; runs as the search check does)
bool gSidePanelCheck = false; // --side-panel-check (SidePanelCheck.h)
std::string gFocusFrames;      // --focus-frames <folder>: focus mode's slide, a picture at a time
bool gNandOnlyCheck = false;  // --nand-only-check (the same file)
int gSidePanelExit = 1;
// --palette-parts 0|1|2 (or all|nand|nor): the side panel's parts, for CI's pictures, not kept.
int gPaletteParts = -1;
// For CI's pictures, not kept: --palette-sort default|name|inputs, --panel
// left|right, --palette-category <title> (the one the panel shows), and
// --side-menu (the panel's right-click menu open).
int gPaletteSort = -1, gPanelSide = -1;
std::string gPaletteCategory;
bool gSideMenu = false;
bool gNoteFocus = false;   // --parts-note-focus: the keyboard on NAND only's Show All Parts (its focus ring), for the picture
const char* const kSearchShots[] = { "", "tidy", "truth table", "xyzzy", "split" };   // --dialog command-search --page N
int gRailExit = 0;
bool gPrivacyCheck = false;   // --privacy-check (PrivacyCheck.h)
int gPrivacyExit = 0;
bool gPrivacyChoose = false;  // --privacy-choose: the question's two switches showing (pictures)

// --session-check [actions] [seed]: a long random session in one window
// (SessionCheck.h).
bool gSessionCheck = false;
int gSessionActions = 400;
uint64_t gSessionSeed = 1;

// --menu N: the menu bar's menu N open (by the keys) for the picture.
int gMenuShot = -1;
// --menu-test: the menu bar driven by its keys (Alt, the arrows, Escape,
// Alt+letter, a letter in a menu), each step PASS or FAIL.
bool gMenuTest = false;
bool gProjector = false;   // --projector: Simulation View's projector mode, for this run
bool gClassicTabs = false;   // --classic-tabs: Settings > Appearance > Tabs: Classic, for this run
// --feedback-capture-test <dir>: Send Feedback's screenshot and recording, through the form.
std::string gFeedbackTest;
bool gTestRun = false;   // a picture or test run: no card is left waiting for an answer

Prefs gPrefsBefore;     // the settings as loaded: put back after a test run changed them for itself

// What this run's flags changed for themselves goes back as it was.
void restoreRunPrefs();

void writeOut(const std::string& text) {
	HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
	if (out == nullptr || out == INVALID_HANDLE_VALUE) {
		if (AttachConsole(ATTACH_PARENT_PROCESS)) out = GetStdHandle(STD_OUTPUT_HANDLE);
	}
	DWORD wrote = 0;
	if (out && out != INVALID_HANDLE_VALUE) WriteFile(out, text.data(), (DWORD)text.size(), &wrote, nullptr);
}

// --render-intro: once the new circuit's window is up, a picture of it to
// put in under the intro as it dissolves, then the intro's frames.
void CALLBACK renderIntroTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	std::string why;
	IWICBitmap* behind = w ? capture::window(w->window(), &why) : nullptr;
	if (behind == nullptr) writeOut("render-intro: no picture of the window (" + why + "); drawn on black\n");
	std::string report;
	const bool ok = intro::render(gRenderIntro, gRenderIntroTrigger, behind, report);
	if (behind) behind->Release();
	writeOut("render-intro: " + report + "\n");
	prefs() = gPrefsBefore;
	prefs().save();
	ExitProcess(ok ? 0 : 1);
}

// The canvas drawn `gBenchDraw` times each way, every frame timed whole
// (drawing and presenting: Direct2D does most of its work at EndDraw).
void CALLBACK benchDrawTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	Canvas* c = w ? w->currentCanvas() : nullptr;
	if (c) {
		RECT rc;
		GetClientRect(c->widget(), &rc);
		const bool was = cl::d2d::D2DScene::cacheGeometry;
		auto run = [&](bool cache, std::vector<double>& ms) {
			cl::d2d::D2DScene::cacheGeometry = cache;
			cl::d2d::D2DScene::clearGeometryCache();
			for (int i = 0; i < gBenchDraw + 5; i++) {
				const double t0 = nowSeconds();
				RedrawWindow(c->widget(), nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
				if (i >= 5) ms.push_back((nowSeconds() - t0) * 1000);   // the first few warm up
			}
		};
		auto stats = [](std::vector<double> v) {
			std::sort(v.begin(), v.end());
			double sum = 0;
			for (double x : v) sum += x;
			const double avg = v.empty() ? 0 : sum / v.size();
			const double p50 = v.empty() ? 0 : v[v.size() / 2], p95 = v.empty() ? 0 : v[std::min(v.size() - 1, v.size() * 95 / 100)];
			return strf("avg %.2f ms, p50 %.2f, p95 %.2f, max %.2f", avg, p50, p95, v.empty() ? 0.0 : v.back());
		};
		std::vector<double> off, on;
		run(false, off);
		run(true, on);
		const size_t kept = cl::d2d::D2DScene::cachedGeometries();
		cl::d2d::D2DScene::cacheGeometry = was;
		writeOut(strf("BENCH draw  %d frames of %ldx%ld px, %d gates: built every frame %s\n", gBenchDraw, rc.right, rc.bottom,
		              cl_document_gate_count(w->document(), w->currentPage()), stats(off).c_str()));
		writeOut(strf("BENCH draw  kept geometry (%lu shapes and labels kept): %s\n", (unsigned long)kept, stats(on).c_str()));
	} else {
		writeOut("BENCH draw  no canvas to draw\n");
	}
	for (CircuitWindow* x : std::vector<CircuitWindow*>(circuitWindows())) x->destroy();
	PostQuitMessage(0);
}

// This thread's open popup menu (Windows' class for them is #32768).
HWND openPopupMenu() {
	HWND found = nullptr;
	EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM lp) -> BOOL {
		wchar_t cls[16] = L"";
		GetClassNameW(h, cls, 16);
		if (wcscmp(cls, L"#32768") == 0 && IsWindowVisible(h)) { *reinterpret_cast<HWND*>(lp) = h; return FALSE; }
		return TRUE;
	}, reinterpret_cast<LPARAM>(&found));
	return found;
}

void CALLBACK menuShotStart(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (w && w->toolbarWidget()) w->toolbarWidget()->openMenu(gMenuShot, true);   // returns when the picture's taken
}

// --context-menu: the right-click menu on the selected part, at the middle
// of the window, and (once it's open) its Colour submenu, by its letter.
void CALLBACK contextColourKey(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (w) PostMessageW(w->window(), WM_CHAR, 'o', 0);
}

void CALLBACK contextShotStart(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (!w) return;
	RECT r;
	GetWindowRect(w->window(), &r);
	SetForegroundWindow(w->window());
	SetTimer(nullptr, 0, 400, contextColourKey);
	w->showContextMenu(CL_CONTEXT_GATE, 0, 0, POINT{ (r.left + r.right) / 2 - 120, (r.top + r.bottom) / 2 - 200 });   // returns when the picture's taken
}

// --side-menu: the side panel's right-click menu (View > Side Panel's items),
// open over its category button.
void CALLBACK sideMenuShotStart(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	GatePalette* pal = w ? w->paletteWidget() : nullptr;
	if (!pal) return;
	RECT r;
	GetWindowRect(pal->widget(), &r);
	SetForegroundWindow(w->window());
	const int in = scaled(40, dpiOf(pal->widget()));
	pal->sideMenu(POINT{ r.left + in, r.top + in });   // returns when the picture's taken
}

void CALLBACK noteFocusShotStart(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	GatePalette* pal = w ? w->paletteWidget() : nullptr;
	if (!pal || !pal->noteShown()) return;
	SetForegroundWindow(w->window());
	pal->focusSearch();
	pal->focusNext(true);   // as Tab from the search box does
}

// --side-panel-check: once the window is up, its checks, then quit.
void CALLBACK sidePanelCheckTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	auto say = [](const std::string& s) { writeOut(s); };
	gSidePanelExit = gNandOnlyCheck ? sidepanelcheck::runNandOnly(w, say) : sidepanelcheck::run(w, say);
	for (CircuitWindow* c : std::vector<CircuitWindow*>(circuitWindows())) c->destroy();
	PostQuitMessage(gSidePanelExit);
}

void restoreRunPrefs() {
	if (gToolbarStyle >= 0) prefs().toolbarStyle = gPrefsBefore.toolbarStyle;
	if (gWireTag) prefs().wireValueTag = gPrefsBefore.wireValueTag;
	if (gProjector) prefs().projector = gPrefsBefore.projector;
	if (gClassicTabs) prefs().classicTabs = gPrefsBefore.classicTabs;
	if (gPaletteSort >= 0) prefs().paletteSort = gPrefsBefore.paletteSort;
	if (gPanelSide >= 0) prefs().paletteRight = gPrefsBefore.paletteRight;
	if (gPaletteParts >= 0) prefs().paletteParts = gPrefsBefore.paletteParts;
	if (!gRail.empty()) {
		prefs().actionsOn = gPrefsBefore.actionsOn;
		prefs().actionsCollapsed = gPrefsBefore.actionsCollapsed;
		prefs().windowWidth = gPrefsBefore.windowWidth;
		prefs().windowHeight = gPrefsBefore.windowHeight;
		prefs().windowMaximized = gPrefsBefore.windowMaximized;
	}
}

// --rail-check: once the app is up, its checks (RailCheck.h), then quit.
void CALLBACK railCheckTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	gRailExit = railcheck::run([](const std::string& s) { writeOut(s); });
	for (CircuitWindow* c : std::vector<CircuitWindow*>(circuitWindows())) c->destroy();
	PostQuitMessage(gRailExit);
}

// --focus-frames: focus mode in and out, pictures part way (CircuitWindow::focusFrames), then quit.
void CALLBACK focusFramesTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	std::string report;
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	const bool ok = w && w->focusFrames(gFocusFrames, report);
	writeOut(report);
	writeOut(strf("focus frames: %s\n", ok ? "written" : "NOT all written"));
	prefs() = gPrefsBefore;
	prefs().save();
	ExitProcess(ok ? 0 : 1);
}

// --privacy-check: the consent in real windows, with real input (PrivacyCheck.h).
void CALLBACK privacyCheckTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	gPrivacyExit = privacycheck::consentCheck([](const std::string& s) { writeOut(s); });
	for (CircuitWindow* c : std::vector<CircuitWindow*>(circuitWindows())) c->destroy();
	PostQuitMessage(gPrivacyExit);
}

// --dialog whats-sent: "See exactly what's sent" over the window, for the picture.
void CALLBACK whatsSentTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	if (!circuitWindows().empty()) privacy::showWhatsSent(circuitWindows().back()->window());
}

// --dialog show-me-around [--page N]: Show Me Around on the window at stop N
// (0 to 6; the first it has from there), for the picture.
void CALLBACK showMeAroundTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	if (!circuitWindows().empty()) showme::preview(circuitWindows().back(), gPage);
}

// --dialog command-search [--page N]: Search Commands over the window, with
// kSearchShots[N] typed (0 nothing, 1 "tidy", 2 "truth table", 3 nothing
// found, 4 "split": greyed ones), for the picture (it returns once it's closed).
void CALLBACK commandSearchTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	const int n = (int)(sizeof kSearchShots / sizeof kSearchShots[0]);
	if (!circuitWindows().empty()) cmdsearch::show(circuitWindows().back(), kSearchShots[std::max(0, std::min(n - 1, gPage))]);
}

// --dialog whatsnew-panel [--page N]: What's New with the Actions panel's card open.
void CALLBACK panelCardTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	whatsnew::showPanelCard();
}

void CALLBACK screenshotTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (gContextMenu || gSideMenu) {
		// The window with the right-click menu and its Colour submenu over it.
		std::vector<HWND> popups;
		EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM lp) -> BOOL {
			wchar_t cls[16] = L"";
			GetClassNameW(h, cls, 16);
			if (wcscmp(cls, L"#32768") == 0 && IsWindowVisible(h)) reinterpret_cast<std::vector<HWND>*>(lp)->push_back(h);
			return TRUE;
		}, reinterpret_cast<LPARAM>(&popups));
		IWICBitmap* b = w ? capture::windowAndPopups(w->window(), popups) : nullptr;
		const bool ok = b && !popups.empty() && capture::savePng(b, gScreenshot);
		if (b) b->Release();
		writeOut(strf("%s %s (%zu menu(s) open)\n", ok ? "wrote" : "couldn't write", gScreenshot.c_str(), popups.size()));
		prefs() = gPrefsBefore;
		prefs().save();
		ExitProcess(ok ? 0 : 1);
	}
	if (gMenuShot >= 0) {
		// The window with its menu open (the menu is a window of its own).
		const HWND popup = openPopupMenu();
		IWICBitmap* b = w ? capture::windowAndPopup(w->window(), popup) : nullptr;
		const bool ok = b && popup && capture::savePng(b, gScreenshot);
		if (b) b->Release();
		writeOut(strf("%s %s%s\n", ok ? "wrote" : "couldn't write", gScreenshot.c_str(), popup ? "" : " (no menu open)"));
		prefs() = gPrefsBefore;
		prefs().save();
		ExitProcess(ok ? 0 : 1);
	}
	gExitCode = 1;
	HWND dialog = w ? GetLastActivePopup(w->window()) : nullptr;
	if (dialog == (w ? w->window() : nullptr)) dialog = nullptr;
	if (help::window()) dialog = help::window();
	if (welcome::tourWindow()) dialog = welcome::tourWindow();
	// Show Me Around: the window with the walk over it.
	if (gDialog == -12) {
		const bool ok = showme::saveScreenshot(gScreenshot);
		writeOut(strf("%s %s (Show Me Around, stop %d, %d of %zu)\n", ok ? "wrote" : "couldn't write", gScreenshot.c_str(), showme::step() + 1,
		              showme::position(), showme::shown().size()));
		prefs() = gPrefsBefore;
		prefs().save();
		ExitProcess(ok ? 0 : 1);
	}
	// The Actions rail's label is a popup of its own: the window with it over.
	const HWND railLabel = !gDialog && w && w->railWidget() ? w->railWidget()->labelWindow() : nullptr;
	if (gDialog == -16) {
		// Search Commands: the box over the window.
		IWICBitmap* b = w && cmdsearch::window() ? capture::windowAndPopup(w->window(), cmdsearch::window()) : nullptr;
		if (b && capture::savePng(b, gScreenshot)) gExitCode = 0;
		if (b) b->Release();
		writeOut(strf("command search: \"%s\", %d found\n", cmdsearch::typed().c_str(), cmdsearch::resultCount()));
	} else if (gDialog == -10) {
		if (w && w->tabSwitcher() && w->tabSwitcher()->saveFrame(gScreenshot)) gExitCode = 0;
	} else if (railLabel) {
		IWICBitmap* b = capture::windowAndPopup(w->window(), railLabel);
		if (b && capture::savePng(b, gScreenshot)) gExitCode = 0;
		if (b) b->Release();
	} else if (w && w->screenshot(gScreenshot, gDialog ? dialog : nullptr)) gExitCode = 0;
	writeOut(strf("%s %s\n", gExitCode ? "couldn't write" : "wrote", gScreenshot.c_str()));
	if (!gTiming.empty()) {
		const bool ok = w && w->scopeWindow() && w->scopeWindow()->saveTimingDiagram(gTiming);
		writeOut(strf("%s %s\n", ok ? "wrote" : "couldn't write", gTiming.c_str()));
	}
	// A dialog is still open (its own loop is running): just stop.
	if (gDialog) {
		restoreRunPrefs();
		prefs().save();
		ExitProcess((UINT)gExitCode);
	}
	for (CircuitWindow* c : std::vector<CircuitWindow*>(circuitWindows())) c->destroy();
	PostQuitMessage(gExitCode);
}

// --menu-test (see gMenuTest): a step every half second, each sent as
// Windows sends the keys (posted, so the menus' own loop reads them).
int gMenuStep = 0, gMenuFailures = 0;
bool gMenuDarkBefore = false;

void menuCheck(bool ok, const std::string& what) {
	writeOut(strf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str()));
	if (!ok) gMenuFailures++;
}

void CALLBACK menuTestTick(HWND, UINT, UINT_PTR id, DWORD) {
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	Toolbar* t = w ? w->toolbarWidget() : nullptr;
	if (!t) { KillTimer(nullptr, id); gMenuFailures++; PostQuitMessage(1); return; }
	const HWND h = w->window(), bar = t->widget();
	switch (gMenuStep++) {
	case 0: {
		// The menus as built: seven, in Windows' order, Settings and Exit in File, About in Help.
		const HMENU m = w->menuBarMenus();
		std::string names;
		for (int i = 0; i < GetMenuItemCount(m); i++) {
			wchar_t buf[64] = L"";
			GetMenuStringW(m, (UINT)i, buf, 63, MF_BYPOSITION);
			names += (i ? " " : "") + U(buf);
		}
		menuCheck(names == "&File &Edit &Circuit &View &Simulate &Window &Help", "The menu bar: " + names);
		auto has = [&](int menu, int command) {
			const HMENU sub = GetSubMenu(m, menu);
			for (int i = 0; sub && i < GetMenuItemCount(sub); i++) if (GetMenuItemID(sub, i) == (UINT)command) return true;
			return false;
		};
		menuCheck(has(0, CMD_PREFERENCES) && has(0, CMD_QUIT), "File has Settings and Exit");
		menuCheck(has(6, CMD_ABOUT), "Help has About");
		// Alt alone, as Windows sends it when Alt is let go.
		SendMessageW(h, WM_SYSCOMMAND, SC_KEYMENU, 0);
		break;
	}
	case 1:
		menuCheck(t->keyMenuIndex() == 0 && GetFocus() == bar, "Alt: the menu bar has the keys, on File");
		PostMessageW(bar, WM_KEYDOWN, VK_RIGHT, 0);
		break;
	case 2:
		menuCheck(t->keyMenuIndex() == 1, "Right: on Edit");
		PostMessageW(bar, WM_KEYDOWN, VK_DOWN, 0);   // opens Edit (the timer goes on inside the menu's loop)
		break;
	case 3:
		menuCheck(t->openMenuIndex() == 1, "Down: Edit opens");
		PostMessageW(h, WM_KEYDOWN, VK_RIGHT, 0);
		break;
	case 4:
		menuCheck(t->openMenuIndex() == 2, "Right in an open menu: Circuit opens instead");
		PostMessageW(h, WM_KEYDOWN, VK_LEFT, 0);
		break;
	case 5:
		menuCheck(t->openMenuIndex() == 1, "Left: back to Edit");
		PostMessageW(h, WM_KEYDOWN, VK_ESCAPE, 0);
		break;
	case 6:
		menuCheck(t->openMenuIndex() == -1 && t->keyMenuIndex() == 1, "Escape: Edit closes, the bar keeps the keys on Edit");
		PostMessageW(bar, WM_KEYDOWN, VK_ESCAPE, 0);
		break;
	case 7:
		menuCheck(!t->menuKeysActive(), "Escape again: the bar lets go");
		// Alt, then Alt again (its press lets go; its release, which reaches
		// whatever has the keys by then, mustn't take the bar again).
		SendMessageW(h, WM_SYSCOMMAND, SC_KEYMENU, 0);
		SendMessageW(GetFocus(), WM_SYSKEYDOWN, VK_MENU, 0x20000000);
		SendMessageW(h, WM_SYSCOMMAND, SC_KEYMENU, 0);
		menuCheck(!t->menuKeysActive(), "Alt, then Alt again: the bar lets go and stays let go");
		gMenuDarkBefore = prefs().dark;
		PostMessageW(h, WM_SYSCOMMAND, SC_KEYMENU, 'v');   // Alt+V
		break;
	case 8:
		menuCheck(t->openMenuIndex() == 3, "Alt+V: View opens");
		PostMessageW(h, WM_CHAR, 'd', 0);   // its Dark Mode
		break;
	case 9:
		menuCheck(t->openMenuIndex() == -1 && prefs().dark != gMenuDarkBefore, "D in View: Dark Mode switches, the menu closes");
		menuCheck(!t->menuKeysActive(), "A command chosen: the bar lets go of the keys");
		w->run(CMD_DARK);
		// The keys Settings gives a command show in its menu: one changed, then the menu opened.
		{
			const shortcuts::Action* a = shortcuts::find("zoomFit");
			menuCheck(a != nullptr, "Zoom to Fit has a shortcut to change");
		}
		PostMessageW(h, WM_SYSCOMMAND, SC_KEYMENU, 'w');   // Alt+W: Window, with the open circuits listed
		break;
	case 10: {
		bool listed = false;
		const HMENU win = GetSubMenu(w->menuBarMenus(), 5);
		for (int i = 0; win && i < GetMenuItemCount(win); i++) listed = listed || GetMenuItemID(win, i) == (UINT)CMD_WINDOW_LIST;
		menuCheck(t->openMenuIndex() == 5 && listed, "Alt+W: Window opens, listing this circuit");
		PostMessageW(h, WM_KEYDOWN, VK_ESCAPE, 0);   // Window closes; the bar keeps the keys
		break;
	}
	default:
		KillTimer(nullptr, id);
		menuCheck(t->openMenuIndex() == -1 && t->keyMenuIndex() == 5, "Escape: Window closes, the bar keeps the keys on Window");
		SendMessageW(bar, WM_KEYDOWN, VK_ESCAPE, 0);
		menuCheck(!t->menuKeysActive() && t->openMenuIndex() == -1, "Everything closed again");
		writeOut(strf("menu test: %d failed\n", gMenuFailures));
		prefs() = gPrefsBefore;
		prefs().save();
		for (CircuitWindow* c : std::vector<CircuitWindow*>(circuitWindows())) c->destroy();
		PostQuitMessage(gMenuFailures ? 1 : 0);
		break;
	}
}

void CALLBACK feedbackTestStart(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	const int failed = w ? feedback::captureSelfTest(w, gFeedbackTest, [](const std::string& line) { writeOut(line); }) : 1;
	writeOut(strf("feedback capture test: %d failed\n", failed));
	prefs() = gPrefsBefore;
	prefs().save();
	for (CircuitWindow* c : std::vector<CircuitWindow*>(circuitWindows())) c->destroy();
	PostQuitMessage(failed ? 1 : 0);
}

// --click-test: clicks on the toolbar's buttons and the window's drawn
// Minimize and Close, sent as Windows sends a real one (the press, which
// takes the pointer, then the release), each checked for what it should do.
// A line per click, PASS, FAIL or SKIP; the exit code is 1 if any failed (CI
// runs it: a picture of the window can't tell whether its buttons work).
bool gClickTest = false;
HWND gClickWindow = nullptr;
size_t gClickNext = 0;
long gClickBefore = 0;
int gClickFailures = 0;
bool gClickClosing = false;   // the drawn Close was clicked: the window should go
bool gClickPending = false;   // a case was clicked: its result is read at the next step
bool gClickDragNext = false;  // the cases are done: the drag next, once things have settled
bool gSettingsSeen = false;   // the gear's click opened Settings (it's closed again at once)

// Settings opened by the gear: noted, and closed, so the click test goes on.
void CALLBACK closeSettingsTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	for (CircuitWindow* w : circuitWindows()) {
		HWND popup = GetLastActivePopup(w->window());
		wchar_t title[64] = L"";
		if (popup && popup != w->window()) GetWindowTextW(popup, title, 64);
		if (wcscmp(title, L"Settings") == 0) {
			gSettingsSeen = true;
			PostMessageW(popup, WM_CLOSE, 0, 0);
			return;
		}
	}
	SetTimer(nullptr, 0, 300, closeSettingsTimer);   // not up yet
}

void report(const char* result, const std::string& what) {
	writeOut(strf("%s  %s\n", result, what.c_str()));
	if (strcmp(result, "FAIL") == 0) gClickFailures++;
}

CircuitWindow* clickWindow() {
	for (CircuitWindow* w : circuitWindows()) if (w->window() == gClickWindow) return w;
	return nullptr;
}

void closeAll() {
	for (CircuitWindow* c : std::vector<CircuitWindow*>(circuitWindows())) c->destroy();
}

// Press and release the left button over one of the toolbar's buttons, or
// (kStrip + a TabStrip button) the tab strip's. False when the bar doesn't
// show that button.
const int kStrip = -100;
bool clickButton(CircuitWindow* w, int button, const char* name) {
	Toolbar* bar = w->toolbarWidget();
	TabStrip* strip = w->tabStripWidget(0);
	POINT p;
	if (button < kStrip / 2) {
		if (strip == nullptr || !strip->buttonPoint(button - kStrip, p)) return false;
	} else if (bar == nullptr || !bar->buttonPoint(button, p)) {
		return false;
	}
	const HWND h = button < kStrip / 2 ? strip->widget() : bar->widget();
	const LPARAM at = MAKELPARAM(p.x, p.y);
	SendMessageW(h, WM_MOUSEMOVE, 0, at);
	SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, at);
	if (GetCapture() != h) writeOut(strf("note  %s: the bar didn't take the pointer on the press\n", name));
	SendMessageW(h, WM_LBUTTONUP, 0, at);
	return true;
}

struct ClickCase {
	const char* name;
	int button;                                   // a command, or Toolbar::kMinimize
	bool mayBeHidden;                             // on the bar's left, which a narrow window leaves out
	std::function<long(CircuitWindow*)> state;    // what the click should change
	std::function<bool(long before, long after)> worked;
	std::function<void(CircuitWindow*)> tidy;     // put things back for the next click
	std::function<void(CircuitWindow*)> setup;    // made ready first (the state is read after)
};

const std::vector<ClickCase>& clickCases() {
	auto flipped = [](long before, long after) { return before != after; };
	auto oneMore = [](long before, long after) { return after == before + 1; };
	static const std::vector<ClickCase> cases = {
		{ "Zoom In", CMD_ZOOM_IN, true,
		  [](CircuitWindow* w) -> long { Canvas* c = w->currentCanvas(); return c ? c->zoomPercent() : 0; },
		  [](long before, long after) { return after > before; }, nullptr },
		{ "New Tab", CMD_NEW_TAB, false, [](CircuitWindow* w) -> long { return w->tabCount(); }, oneMore, nullptr },
		{ "Pause", CMD_RUNNING, false, [](CircuitWindow* w) -> long { return w->running(); }, flipped, nullptr },
		{ "Resume", CMD_RUNNING, false, [](CircuitWindow* w) -> long { return w->running(); }, flipped, nullptr },
		{ "Simulation View on", CMD_SIM_VIEW, false, [](CircuitWindow* w) -> long { return w->simView(); }, flipped, nullptr },
		{ "Simulation View off", CMD_SIM_VIEW, false, [](CircuitWindow* w) -> long { return w->simView(); }, flipped, nullptr },
		{ "Draw on", CMD_DRAW, false, [](CircuitWindow* w) -> long { return w->drawing(); }, flipped, nullptr },
		{ "Draw off", CMD_DRAW, false, [](CircuitWindow* w) -> long { return w->drawing(); }, flipped, nullptr },
		{ "Lock", CMD_LOCK, false, [](CircuitWindow* w) -> long { return w->locked(); }, flipped, nullptr },
		{ "Unlock", CMD_LOCK, false, [](CircuitWindow* w) -> long { return w->locked(); }, flipped, nullptr },
		{ "Settings (the gear)", CMD_PREFERENCES, false, [](CircuitWindow*) -> long { return gSettingsSeen; },
		  [](long, long after) { return after == 1; }, nullptr,
		  [](CircuitWindow*) { gSettingsSeen = false; SetTimer(nullptr, 0, 700, closeSettingsTimer); } },
		{ "Dark mode switch", CMD_DARK, false, [](CircuitWindow*) -> long { return prefs().dark; }, flipped, nullptr },
		{ "Dark mode switch back", CMD_DARK, false, [](CircuitWindow*) -> long { return prefs().dark; }, flipped, nullptr },
		{ "New circuit", CMD_NEW, true, [](CircuitWindow*) -> long { return (long)circuitWindows().size(); }, oneMore,
		  [](CircuitWindow* w) {
			  for (CircuitWindow* o : std::vector<CircuitWindow*>(circuitWindows())) if (o != w) o->destroy();
		  } },
		{ "Minimize (drawn)", Toolbar::kMinimize, false,
		  [](CircuitWindow* w) -> long { return IsIconic(w->window()) ? 1 : 0; },
		  [](long, long after) { return after == 1; }, [](CircuitWindow* w) { ShowWindow(w->window(), SW_RESTORE); } },
		{ "New Tab (the tabs' +)", kStrip + TabStrip::kPlusButton, false, [](CircuitWindow* w) -> long { return w->tabCount(); },
		  oneMore, nullptr },
		// Focus mode: the tabs are the top row, with the window's buttons.
		{ "Minimize (focus mode, on the tabs)", kStrip + TabStrip::kMinimizeButton, false,
		  [](CircuitWindow* w) -> long { return IsIconic(w->window()) ? 1 : 0; }, [](long, long after) { return after == 1; },
		  [](CircuitWindow* w) {
			  ShowWindow(w->window(), SW_RESTORE);
			  if (w->focusMode()) w->toggleFocusMode();
		  },
		  [](CircuitWindow* w) { if (!w->focusMode()) w->toggleFocusMode(); } },
	};
	return cases;
}

// A gate dragged from the side panel onto the canvas in one motion, put down
// where the button comes up. The panel reads where the pointer really is, so
// it's moved there first; SKIP when it can't be (no desktop to move it on).
void dragTest(CircuitWindow* w) {
	GatePalette* pal = w->paletteWidget();
	Canvas* c = w->currentCanvas();
	POINT tile;
	if (pal == nullptr || c == nullptr || !IsWindowVisible(pal->widget()) || !pal->firstTilePoint(tile)) {
		report("SKIP", "Drag a gate: no gate in the side panel to drag");
		return;
	}
	RECT cr;
	GetWindowRect(c->widget(), &cr);
	const int in = scaled(140, dpiOf(c->widget()));
	const POINT target = { cr.left + in, cr.top + in };
	POINT before, now;
	GetCursorPos(&before);
	SetCursorPos(target.x, target.y);
	GetCursorPos(&now);
	if (now.x != target.x || now.y != target.y || WindowFromPoint(target) != c->widget()) {
		SetCursorPos(before.x, before.y);
		report("SKIP", "Drag a gate: the pointer can't be put over the canvas here");
		return;
	}
	CLDocument* doc = w->document();
	const int page = w->currentPage();
	const int gates = cl_document_gate_count(doc, page);
	const HWND h = pal->tilesWidget();
	POINT over = target;
	ScreenToClient(h, &over);
	SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(tile.x, tile.y));
	SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(tile.x, tile.y));
	SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(over.x, over.y));
	const bool following = w->isFloating();
	SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(over.x, over.y));
	const int after = cl_document_gate_count(doc, page);
	report(after == gates + 1 && following && !w->isFloating() ? "PASS" : "FAIL",
	       strf("Drag a gate onto the canvas: %d gate%s, then %d%s", gates, gates == 1 ? "" : "s", after,
	            following ? "" : " (it didn't follow the pointer)"));
	SetCursorPos(before.x, before.y);
}

// Drawing on the circuit: in Draw mode, a stroke drawn on the canvas with
// the mouse as Windows sends it (press, moves, release); it's saved with the
// circuit and read back; the eraser dragged along it takes it away; Undo
// brings it back.
void inkTest(CircuitWindow* w) {
	Canvas* c = w->currentCanvas();
	CLDocument* doc = w->document();
	if (c == nullptr || doc == nullptr) { report("FAIL", "Draw a stroke: no canvas"); return; }
	const int page = w->currentPage();
	w->setDrawing(true);
	ink::setTool(ink::Pen);
	const HWND h = c->widget();
	RECT cr;
	GetClientRect(h, &cr);
	const int x0 = cr.right / 3, y0 = cr.bottom / 3;
	auto drag = [&] {
		SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(x0, y0));
		SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x0, y0));
		for (int i = 1; i <= 10; i++) SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x0 + i * 14, y0 + i * 6));
		SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x0 + 140, y0 + 60));
	};
	const int before = cl_ink_stroke_count(doc, page);
	drag();
	const int drawn = cl_ink_stroke_count(doc, page);
	report(drawn == before + 1 ? "PASS" : "FAIL", strf("Draw a stroke with the mouse: %d strokes, then %d", before, drawn));
	const std::string text = cl_document_save_text_ex(doc, 0);
	char err[256] = "";
	CLDocument* back = cl_document_open_text(text.c_str(), (long)text.size(), err, sizeof err);
	const int kept = back ? cl_ink_stroke_count(back, page) : -1;
	if (back) cl_document_close(back);
	report(kept == drawn ? "PASS" : "FAIL", strf("The drawing saved with the circuit: %d strokes read back", kept));
	w->setInkTool(ink::Eraser);
	drag();
	const int erased = cl_ink_stroke_count(doc, page);
	report(erased == before ? "PASS" : "FAIL", strf("Erase it: %d strokes, then %d", drawn, erased));
	w->undo();
	const int undone = cl_ink_stroke_count(doc, page);
	report(undone == drawn ? "PASS" : "FAIL", strf("Undo the erase: %d strokes", undone));
	w->setInkTool(ink::Pen);
	w->setDrawing(false);
}

// After the message loop: the drawn Close's result, and the summary.
int finishClickTest() {
	if (gClickClosing) report(IsWindow(gClickWindow) ? "FAIL" : "PASS", "Close (drawn): the window closed");
	gClickClosing = false;
	writeOut(gClickFailures ? strf("click test: %d failed\n", gClickFailures) : std::string("click test: all passed\n"));
	prefs() = gPrefsBefore;
	return gClickFailures ? 1 : 0;
}

// A step a tick: check the last click's effect, then make the next.
int clickTestStep() {
	CircuitWindow* w = clickWindow();
	if (w == nullptr) { report("FAIL", "the window went away"); return 0; }
	if (gClickClosing) {   // still here: Close did nothing
		report("FAIL", "Close (drawn): the window is still open");
		gClickClosing = false;
		closeAll();
		return 0;
	}
	const std::vector<ClickCase>& cases = clickCases();
	if (gClickPending) {
		gClickPending = false;
		const ClickCase& done = cases[gClickNext - 1];
		const long after = done.state(w);
		report(done.worked(gClickBefore, after) ? "PASS" : "FAIL", strf("%s: %ld, then %ld", done.name, gClickBefore, after));
		if (done.tidy) done.tidy(w);
	}
	while (gClickNext < cases.size()) {
		const ClickCase& c = cases[gClickNext++];
		if (c.setup) c.setup(w);
		// The canvas drawn first, so its first fit can't undo a zoom.
		if (Canvas* cv = w->currentCanvas()) UpdateWindow(cv->widget());
		gClickBefore = c.state(w);
		if (clickButton(w, c.button, c.name)) { gClickPending = true; return 500; }
		// Not clicked: what the case set up goes back for the ones after it
		// (focus mode would hide the side panel from the drag).
		if (c.tidy) c.tidy(w);
		// Minimal leaves most tools to the menus (the tab strip's buttons are always there).
		if (c.button > kStrip / 2 && w->toolbarWidget() && !w->toolbarWidget()->hasButton(c.button)) {
			report("SKIP", strf("%s: not in this style of toolbar", c.name));
			continue;
		}
		const int width = w->toolbarWidget() ? (int)w->toolbarWidget()->width() : 0;
		report(c.mayBeHidden ? "SKIP" : "FAIL", strf("%s: not on the toolbar at this width (%d points)", c.name, width));
	}
	// The drag a moment after the last case put things back (focus mode's
	// toolbar and side panel sliding in again), with the panel in place.
	if (!gClickDragNext) { gClickDragNext = true; return 500; }
	inkTest(w);
	dragTest(w);
	// Last, the drawn Close: the window goes, and with it the app (the
	// result is read once the message loop ends).
	if (!clickButton(w, Toolbar::kClose, "Close")) {
		report("FAIL", "Close (drawn): not on the toolbar");
		closeAll();
		return 0;
	}
	gClickClosing = true;
	return 1500;
}

void CALLBACK clickTestTimer(HWND, UINT, UINT_PTR id, DWORD) {
	if (id) KillTimer(nullptr, id);
	int next = 0;
	guarded("the click test", [&] { next = clickTestStep(); });
	if (next > 0) SetTimer(nullptr, 0, (UINT)next, clickTestTimer);
	else if (!circuitWindows().empty()) {
		report("FAIL", "the click test stopped early");
		closeAll();
	}
}

void CALLBACK clickTestStart(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().front();
	if (w == nullptr) { report("FAIL", "no window opened"); PostQuitMessage(1); return; }
	gClickWindow = w->window();
	SetForegroundWindow(gClickWindow);
	const int style = prefs().toolbarStyle;
	writeOut(strf("click test: the %s toolbar\n", style == TSClassic ? "Classic" : style == TSMinimal ? "Minimal" : "Seamless"));
	// As wide as the whole bar needs (a narrow bar leaves out the tools on
	// its left), past the screen's edge if it must: not asked first, Windows
	// doesn't hold the window to the screen's size (CI's is 1024 wide).
	POINT p;
	if (w->toolbarWidget() && !w->toolbarWidget()->buttonPoint(CMD_ZOOM_IN, p)) {
		RECT r;
		GetWindowRect(gClickWindow, &r);
		SetWindowPos(gClickWindow, nullptr, 0, 0, scaled(1400, dpiOf(gClickWindow)), r.bottom - r.top,
		             SWP_NOMOVE | SWP_NOZORDER | SWP_NOSENDCHANGING);
	}
	clickTestTimer(nullptr, 0, 0, 0);
}

// A click that hangs (a dialog no one answers) fails rather than waits.
void CALLBACK clickTestWatchdog(HWND, UINT, UINT_PTR, DWORD) {
	report("FAIL", "the click test took too long");
	writeOut(strf("click test: %d failed\n", gClickFailures));
	prefs() = gPrefsBefore;
	prefs().save();
	ExitProcess(1);
}

// --dialog alert: the card a delete asks with (as Your Circuits' does), for
// the screenshot.
void CALLBACK alertTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (w) askConfirm(w->window(), "Delete \u201C" + w->titleText() + "\u201D?", "It and all its versions will be deleted.", "Delete", "Cancel", true);
}

// --dialog rename: the card with a name to type (Rename Circuit's; a tab is
// renamed on its card, which --rename-tab shows), for the screenshot.
void CALLBACK renameTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	std::string name = w ? w->titleText() : std::string();
	if (w) askText(w->window(), "Rename Circuit", "The name it has in Your Circuits:", name);
}

// --dialog bad-link: the card a link that can't be opened gets, for the screenshot.
void CALLBACK badLinkTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (w) sharelink::showProblem(w->window(), "the link was cut short");
}

// --dialog switcher: Ctrl+Tab's panel, up without Ctrl held, for the
// screenshot (its own picture: it's a layered window of its own).
void CALLBACK switcherTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (w && w->tabSwitcher() && !w->tabSwitcher()->showForTest()) writeOut("the tab switcher didn't open (it needs two tabs or more)\n");
}

// --dialog feedback-sending, feedback-failed, feedback-sent: Send Feedback's
// states, for the screenshot (nothing is sent).
int gFeedbackSample = 0;
void CALLBACK feedbackSampleTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (w) feedback::showSample(w, gFeedbackSample);
}

// --dialog sync-code, sync-link: the code sheet, and what linking asks, for the screenshot.
void CALLBACK syncSheetTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (w == nullptr) return;
	if (gSyncDialog == "sync-code") syncapp::showCodeSample(w->window());
	else if (gSyncDialog == "sync-pair" || gSyncDialog == "sync-pair-expired") syncapp::showPairSample(w->window(), gSyncDialog == "sync-pair-expired");
	else if (gSyncDialog == "sync-remove") { const std::vector<syncapp::Device> d = syncapp::deviceList(); if (d.size() > 1) syncapp::removeDevice(w->window(), d[1]); }
	else syncapp::showLinkSample(w->window());
}

// --wire-tag: once the circuit is in view, the pointer resting on a wire.
void CALLBACK wireTagTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	Canvas* c = w ? w->currentCanvas() : nullptr;
	if (c == nullptr || !c->showWireTagNow()) writeOut("no wire to rest on\n");
}

// Once the first window is up, offer back work a CedarLogic that stopped
// unexpectedly left behind.
void CALLBACK recoveryTimer(HWND, UINT, UINT_PTR id, DWORD) {
	KillTimer(nullptr, id);
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().front();
	guarded("recovering work", [&] { recovery::offer(w); });
}

bool down(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }

// What a text box does itself with these: types them (any key without Ctrl
// but the F keys, and Ctrl+Alt ones, which are AltGr's characters there), or
// edits its text with them (copies the text, not the gates), so a shortcut
// can't have them there.
bool isTypingKey(const shortcuts::Key& k) {
	const UINT v = k.vk;
	const bool fKey = v >= VK_F1 && v <= VK_F24;
	if (!k.ctrl || k.alt) return !fKey;
	const bool words = v == VK_LEFT || v == VK_RIGHT || v == VK_HOME || v == VK_END || v == VK_BACK || v == VK_DELETE;
	if (k.shift) return words;
	return words || v == 'A' || v == 'C' || v == 'V' || v == 'X' || v == 'Z' || v == 'Y';
}

CircuitWindow* windowFor(HWND h) {
	HWND root = GetAncestor(h, GA_ROOT);
	for (CircuitWindow* w : circuitWindows()) if (w->window() == root) return w;
	return nullptr;
}

}  // namespace

bool handleShortcut(CircuitWindow* w, const MSG& msg) {
	if (msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) return false;
	// The menu bar has the keys (Alt or F10): letters are its menus'.
	if (w->menuKeysActive()) return false;
	const bool ctrl = down(VK_CONTROL), shift = down(VK_SHIFT), alt = down(VK_MENU);
	// Ctrl+Tab: the tab switcher (Escape, while it's up, leaves it).
	if (msg.wParam == VK_TAB && ctrl && !alt) { guarded("switching tabs", [&] { w->switchTabs(shift); }); return true; }
	if (msg.wParam == VK_ESCAPE && w->switcherActive()) { w->cancelSwitcher(); return true; }
	// The keys Settings > Shortcuts gives the menus' commands, Ctrl+Alt ones
	// (split view's) too; Alt alone is the menus'. (The canvas's single keys,
	// A, R, S..., are its own: it looks them up as they reach it.)
	const shortcuts::Key key = shortcuts::pressed((UINT)msg.wParam);
	const shortcuts::Action* a = shortcuts::match(key, false);
	if (a == nullptr) return false;
	wchar_t cls[32] = L"";
	GetClassNameW(msg.hwnd, cls, 32);
	// In a text box (Find, the side panel's search, a tab renamed in place)
	// it types or edits; Ctrl+Alt is AltGr there.
	if (lstrcmpiW(cls, L"Edit") == 0 && isTypingKey(key)) return false;
	// A drawn control with the keyboard (the side panel's Show All Parts):
	// Enter, Space, Tab and Escape are its own.
	if (lstrcmpiW(cls, L"CedarLogicDrawn") == 0 && !key.ctrl && !key.alt && !key.shift &&
	    (key.vk == VK_RETURN || key.vk == VK_SPACE || key.vk == VK_TAB || key.vk == VK_ESCAPE))
		return false;
	// The docked oscilloscope's own keys: Ctrl+C copies its timing diagram,
	// C clears it, H hides a signal, + and - stretch it, Home and End.
	if (lstrcmpiW(cls, L"CedarLogicScope") == 0) {
		const UINT v = key.vk;
		const bool scopes = key.ctrl ? !key.shift && !key.alt && v == 'C'
		                             : v == 'C' || v == 'H' || v == VK_HOME || v == VK_END || v == VK_OEM_PLUS || v == VK_OEM_MINUS ||
		                                   v == VK_ADD || v == VK_SUBTRACT;
		if (scopes) return false;
	}
	guarded("a shortcut", [&] { w->run(a->command); });
	return true;
}

// ---- Shared with the windows -----------------------------------------------------

std::vector<CircuitWindow*>& circuitWindows() {
	static std::vector<CircuitWindow*> all;
	return all;
}

CircuitWindow* newCircuitWindow() { return new CircuitWindow(cl_document_new(), ""); }

// Each window asks about its own changes; stop at the first "Cancel".
bool quitApp() {
	// Recording for Send Feedback: Exit is Stop first (the form comes back).
	if (feedback::recording()) {
		feedback::stopRecording();
		return false;
	}
	std::vector<CircuitWindow*> all = circuitWindows();
	// A window with a dialog or the truth table up is in the middle of it
	// (its code is waiting on that): not yet. The dialog comes forward.
	for (CircuitWindow* w : all) {
		if (IsWindowEnabled(w->window())) continue;
		const HWND popup = GetLastActivePopup(w->window());
		SetForegroundWindow(popup ? popup : w->window());
		MessageBeep(MB_ICONWARNING);
		return false;
	}
	for (CircuitWindow* w : all) {
		SetForegroundWindow(w->window());
		if (!w->confirmClose()) return false;
	}
	for (CircuitWindow* w : all) w->destroy();
	PostQuitMessage(0);
	return true;
}

// Every circuit lives in Your Circuits: a .cdl file from elsewhere carries
// on as a copy there (the file itself is left alone; Export gets one out),
// and opening the same file again finds that copy.
bool openCircuit(const std::string& path, CircuitWindow* from) {
	std::string target = path;
	library::Item existing;
	if (!library::contains(path) && library::imported(path, existing)) target = existing.circuit();
	// Already open: bring that window forward.
	for (CircuitWindow* w : circuitWindows()) {
		if (!w->filePath().empty() && lowerCase(w->filePath()) == lowerCase(target)) {
			if (IsIconic(w->window())) ShowWindow(w->window(), SW_RESTORE);
			SetForegroundWindow(w->window());
			return true;
		}
	}
	char err[512] = "";
	CLDocument* doc = cl_document_open(target.c_str(), err, sizeof err);
	if (doc == nullptr) {
		showMessage(from ? from->window() : nullptr, Tone::Error,
		            strf("\u201C%s\u201D couldn't be opened", baseName(path).c_str()), err);
		return false;
	}
	bool importedNow = false;
	if (!library::contains(target)) {
		library::Item it;
		if (library::create(baseName(path), cl_document_save_text(doc), path, it)) {
			target = it.circuit();
			importedNow = true;
		}
		if (!sharelink::isCacheFile(path)) prefs().lastFolder = dirName(path);
	}
	// In the window's place: an untouched new one, or any when Settings says
	// opening replaces the circuit you're in (saved first).
	CircuitWindow* w;
	if (from && (from->isPristine() || (prefs().openReplaces && from->saveQuietly(false)))) { from->replaceDocument(doc, target); w = from; }
	else w = new CircuitWindow(doc, target);
	library::noteLastCircuit(target);
	// What loading had to say (an older format converted, an unknown gate...).
	std::string notes;
	bool warning = false;
	for (int i = 0; i < cl_document_notice_count(doc); i++) {
		notes += std::string("\u2022 ") + cl_document_notice(doc, i) + "\n";
		warning = warning || cl_document_notice_is_warning(doc, i);
	}
	if (warning) showMessage(w->window(), Tone::Warning, "Opened, with notes", notes);
	else if (!notes.empty()) w->note(notes.substr(4, notes.find('\n') - 4));
	else if (importedNow && sharelink::isCacheFile(path)) w->note("From the link, in Your Circuits now as a new circuit.");
	else if (importedNow) w->note("In Your Circuits now, as a copy. The file itself is left as it was.");
	return true;
}

void chooseAndOpen(CircuitWindow* from) {
	const std::vector<std::string> files = chooseOpenFiles(
		from ? from->window() : nullptr, "Import a Circuit",
		{ { "CedarLogic circuits (*.cdl)", "*.cdl" }, { "All files", "*.*" } }, true);
	for (const std::string& file : files) {
		openCircuit(file, from);
		from = nullptr;   // the rest get windows of their own
	}
}

// A file to open, or a cedarlogic://open#c=… link (the website's Open in the
// App, a link in a chat): the link's circuit is put in a file first, which
// opens as any does, as a new circuit in Your Circuits (ShareLink.h).
bool openArgument(const std::string& arg, CircuitWindow* from) {
	// cedarlogic://sync#k=...: a sync code. It checks what the code holds and
	// asks before linking anything.
	if (syncapp::isSyncLink(arg)) {
		// (While the app is still starting, it waits: syncapp::start sends it on.)
		syncapp::openLink(from ? from->window() : nullptr, arg);
		return false;
	}
	if (!sharelink::isLink(arg)) return openCircuit(arg, from);
	std::string why;
	const std::string file = sharelink::fileForLink(arg, why);
	if (file.empty()) {
		if (gTestRun) {
			writeOut("link: couldn't open it (" + why + ")\n");
			return false;
		}
		if (splash::active()) splash::hideSoon(nullptr);   // (it would cover the card)
		sharelink::showProblem(from ? from->window() : nullptr, why);
		return false;
	}
	return openCircuit(file, from);
}

// The practice circuit opens as a new, untitled copy, so saving asks where.
void openPracticeCircuit(CircuitWindow* from) {
	const std::string file = resourcesDir() + "\\samples\\practice.cdl";
	char err[512] = "";
	CLDocument* doc = cl_document_open(file.c_str(), err, sizeof err);
	if (doc == nullptr) {
		showMessage(from ? from->window() : nullptr, Tone::Warning, "The practice circuit couldn't be opened", err);
		return;
	}
	if (from && from->isPristine()) from->replaceDocument(doc, "");
	else new CircuitWindow(doc, "");
}

// ---- One CedarLogic at a time ----------------------------------------------------
// Two would each save the same circuits (and settings) over the other's. A
// second start hands its files to the one running, which opens them (or,
// with none, comes forward), and ends.

namespace {

const wchar_t* kInstanceMutex = L"Local\\CedarLogic.Native";
const wchar_t* kWindowClass = L"CedarLogicWindow";   // a circuit window's (Window.cpp)
const ULONG_PTR kHandedFilesTag = 0x434C4F50;        // WM_COPYDATA's: files to open, a line each
std::vector<std::string> gHanded;                    // taken, waiting to be opened

// True when a CedarLogic already running took the files.
bool handToRunning(const std::vector<std::string>& files) {
	// Held for this process's life by the first; the others find it there.
	static HANDLE mutex = nullptr;
	mutex = CreateMutexW(nullptr, TRUE, kInstanceMutex);
	if (mutex == nullptr || GetLastError() != ERROR_ALREADY_EXISTS) return false;
	std::string text;   // full paths: the running one's current folder isn't this one's
	for (const std::string& f : files) {
		wchar_t full[MAX_PATH * 4];
		const DWORD n = sharelink::isLink(f) ? 0 : GetFullPathNameW(W(f).c_str(), (DWORD)(sizeof full / sizeof full[0]), full, nullptr);
		text += (n > 0 && n < sizeof full / sizeof full[0] ? U(full) : f) + "\n";
	}
	// It may still be starting (no window yet) or on its way out (an
	// update's restart): wait a few seconds for one or the other.
	for (int tries = 0; tries < 100; tries++) {
		const DWORD gone = WaitForSingleObject(mutex, 0);
		if (gone == WAIT_OBJECT_0 || gone == WAIT_ABANDONED) return false;   // it ended: this one is the one now
		if (HWND other = FindWindowW(kWindowClass, nullptr)) {
			DWORD pid = 0;
			GetWindowThreadProcessId(other, &pid);
			AllowSetForegroundWindow(pid);
			COPYDATASTRUCT cd = { kHandedFilesTag, (DWORD)text.size(), text.empty() ? nullptr : (void*)text.data() };
			DWORD_PTR answer = 0;
			// No answer (it's stuck): open them here after all.
			return SendMessageTimeoutW(other, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 10000, &answer) && answer;
		}
		Sleep(100);
	}
	return false;
}

}  // namespace

bool takeHandedFiles(HWND window, const COPYDATASTRUCT* data) {
	if (data == nullptr || data->dwData != kHandedFilesTag) return false;
	const std::string text = data->lpData && data->cbData ? std::string((const char*)data->lpData, data->cbData) : std::string();
	size_t at = 0;
	while (at < text.size()) {
		size_t end = text.find('\n', at);
		if (end == std::string::npos) end = text.size();
		if (end > at) gHanded.push_back(text.substr(at, end - at));
		at = end + 1;
	}
	PostMessageW(window, kOpenHandedFiles, 0, 0);
	return true;
}

void openHandedFiles(CircuitWindow* w) {
	const std::vector<std::string> files = gHanded;
	gHanded.clear();
	// The first goes into this window when it's an untouched new one (not
	// while a dialog of its is up), the rest into windows of their own.
	CircuitWindow* from = IsWindowEnabled(w->window()) ? w : nullptr;
	const bool intoThis = !files.empty() && from && (from->isPristine() || prefs().openReplaces);
	const size_t windowsBefore = circuitWindows().size();
	for (const std::string& f : files) {
		openArgument(f, from);
		from = nullptr;
	}
	// Forward: a new window, else this one when it took the first file or
	// there was none (a circuit already open in another window came forward
	// in openCircuit, and stays there).
	CircuitWindow* show = circuitWindows().size() > windowsBefore ? circuitWindows().back()
	                    : (files.empty() || (intoThis && !w->isPristine())) ? w : nullptr;
	if (show == nullptr) return;
	if (IsIconic(show->window())) ShowWindow(show->window(), SW_RESTORE);
	SetForegroundWindow(GetLastActivePopup(show->window()));
}

// ---- Starting up -----------------------------------------------------------------

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
	// Every window sharp at its own monitor's scale (the manifest says so
	// too; this covers a copy run without it).
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	OleInitialize(nullptr);
	INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_WIN95_CLASSES | ICC_TAB_CLASSES | ICC_BAR_CLASSES | ICC_UPDOWN_CLASS |
	                                             ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES };
	InitCommonControlsEx(&icc);

	// Our own options, and the files to open.
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	std::vector<std::string> files;
	for (int i = 1; i < argc; i++) {
		const std::string a = U(argv[i]);
		// A cedarlogic: link is the last argument that counts: Windows hands the
		// link over as typed, so whatever follows it (a quote in the link ends
		// the argument, and options could come after) is not the app's to obey.
		if (sharelink::isLink(a)) {
			if (!sharelink::isBareLink(a)) files.push_back(a);   // (a bare one, from an empty board, just asks for the app)
			break;
		}
		if (a == "--feedback-probe") {
			const int status = feedback::probe();
			writeOut(strf("feedback server: %s (%d)\n", status == 403 ? "reachable, key checked" : status ? "answered" : "unreachable", status));
			return status == 403 ? 0 : 1;
		}
		if (a == "--trash-check") return library::trashSelfTest([](const std::string& s) { writeOut(s); }) == 0 ? 0 : 1;
		if (a == "--feedback-check") {
			prefs().load();
			return feedback::serverCheck([](const std::string& s) { writeOut(s); }) == 0 ? 0 : 1;
		}
		if (a == "--version") { writeOut("CedarLogic " CL_VERSION " (native Windows)\n"); return 0; }
		// Usage stats and crash reports (docs/PRIVACY.md, PrivacyCheck.h), each
		// in a home folder of its own.
		if (a == "--usage-check" || a == "--usage-live" || a == "--crash-check") {
			privacycheck::prepare(a == "--crash-check" ? "crash" : "usage");
			prefs().load();
			usagestats::testRun = true;
			const auto out = [](const std::string& s) { writeOut(s); };
			const int code = a == "--usage-check" ? privacycheck::usageCheck(out) : a == "--usage-live" ? privacycheck::usageLive(out)
			                                                                                          : crashreports::selfTest(out);
			privacycheck::cleanUp();
			return code;
		}
		if (a == "--privacy-check") { gPrivacyCheck = true; continue; }
		if (a == "--privacy-choose") { gPrivacyChoose = true; continue; }
		if (a == "--start-menu-test") {
			std::string report;
			const bool ok = integration::selfTest(report);
			writeOut(report);
			return ok ? 0 : 1;
		}
		if (a == "--share-test") {   // [circuit.cdl [file for its link [a link another program made of it]]]
			std::vector<std::string> paths;
			while (i + 1 < argc && paths.size() < 3) paths.push_back(U(argv[++i]));
			std::string report;
			const bool ok = sharelink::runSelfTest(report, paths);
			writeOut(report);
			return ok ? 0 : 1;
		}
		if (a == "--sync-test") {   // [--server <url>]: the sync engine's checks (SyncPlatform.h)
			std::string server;
			if (i + 2 < argc && U(argv[i + 1]) == "--server") { server = U(argv[i + 2]); i += 2; }
			std::string report;
			const bool ok = syncplat::runSelfTest(report, server);
			writeOut(report);
			return ok ? 0 : 1;
		}
		if (a == "--update-self-test") {   // [--release <folder> --key <hex>]: signed updates (Updater.h)
			std::string release, key;
			for (int j = i + 1; j + 1 < argc; j++) {
				if (U(argv[j]) == "--release") release = U(argv[++j]);
				else if (U(argv[j]) == "--key") key = U(argv[++j]);
			}
			std::string report;
			const bool ok = updater::runSelfTest(report, release, key);
			writeOut(report);
			return ok ? 0 : 1;
		}
		if (a == "--channel-check") {   // --server <url> --root <folder>: the testing groups (Updater.h)
			std::string server, root;
			for (int j = i + 1; j + 1 < argc; j++) {
				if (U(argv[j]) == "--server") server = U(argv[++j]);
				else if (U(argv[j]) == "--root") root = U(argv[++j]);
			}
			std::string report;
			const bool ok = updater::runChannelCheck(report, server, root);
			writeOut(report);
			return ok ? 0 : 1;
		}
		if (a == "--click-test") { gClickTest = true; continue; }
		if (a == "--rail-check") { gRailCheck = true; continue; }
		if (a == "--command-search-check") { gSearchCheck = true; continue; }
		if (a == "--a11y-check") { gSearchCheck = gA11yCheck = true; continue; }
		if (a == "--side-panel-check") { gSidePanelCheck = true; continue; }
		if (a == "--nand-only-check") { gSidePanelCheck = gNandOnlyCheck = true; continue; }
		if (a == "--palette-parts" && i + 1 < argc) {
			const std::string v = U(argv[++i]);
			gPaletteParts = v == "1" || v == "nand" ? CL_PALETTE_PARTS_NAND : v == "2" || v == "nor" ? CL_PALETTE_PARTS_NOR : CL_PALETTE_PARTS_ALL;
			continue;
		}
		if (a == "--side-menu") { gSideMenu = true; continue; }
		if (a == "--parts-note-focus") { gNoteFocus = true; continue; }
		if (a == "--settings-side-panel") { setPreferencesSidePanel(); continue; }
		if (a == "--palette-sort" && i + 1 < argc) {
			const std::string v = U(argv[++i]);
			gPaletteSort = v == "name" ? CL_PALETTE_SORT_NAME : v == "inputs" ? CL_PALETTE_SORT_INPUTS : CL_PALETTE_SORT_DEFAULT;
			continue;
		}
		if (a == "--panel" && i + 1 < argc) { gPanelSide = U(argv[++i]) == "right" ? 1 : 0; continue; }
		if (a == "--palette-category" && i + 1 < argc) { gPaletteCategory = U(argv[++i]); continue; }
		if (a == "--rail" && i + 1 < argc) { gRail = U(argv[++i]); continue; }
		if (a == "--rail-label" && i + 1 < argc) { gRailLabel = U(argv[++i]); continue; }
		if (a == "--actions-search" && i + 1 < argc) { setActionsSearch(U(argv[++i])); continue; }
		if (a == "--session-check") {
			gSessionCheck = true;
			if (i + 1 < argc && atoi(U(argv[i + 1]).c_str()) > 0) gSessionActions = atoi(U(argv[++i]).c_str());
			if (i + 1 < argc && _wtoi64(argv[i + 1]) > 0) gSessionSeed = (uint64_t)_wtoi64(argv[++i]);
			continue;
		}
		if (a == "--drag-log" && i + 1 < argc) { draglog::open(U(argv[++i])); continue; }
		if (a == "--drag-selftest") {
			gDragSelfTest = true;
			// The log's file may follow (not another option, and not a circuit).
			if (i + 1 < argc) {
				const std::string next = U(argv[i + 1]);
				const bool circuit = next.size() > 4 && _stricmp(next.c_str() + next.size() - 4, ".cdl") == 0;
				if (!next.empty() && next[0] != '-' && !circuit) { draglog::open(next); i++; }
			}
			continue;
		}
		if (a == "--bench-draw") {
			gBenchDraw = 120;
			if (i + 1 < argc && atoi(U(argv[i + 1]).c_str()) > 0) gBenchDraw = std::min(5000, atoi(U(argv[++i]).c_str()));
			continue;
		}
		if (a == "--screenshot" && i + 1 < argc) { gScreenshot = U(argv[++i]); continue; }
		if (a == "--menu" && i + 1 < argc) { gMenuShot = atoi(U(argv[++i]).c_str()); continue; }
		if (a == "--menu-test") { gMenuTest = true; continue; }
		if (a == "--projector") { gProjector = true; continue; }
		if (a == "--classic-tabs") { gClassicTabs = true; continue; }
		if (a == "--feedback-capture-test" && i + 1 < argc) { gFeedbackTest = U(argv[++i]); continue; }
		if (a == "--dark" || a == "--light") { gTheme = a == "--dark"; continue; }
		if (a == "--sim-view") { gSimView = true; continue; }
		if (a == "--predict") {
			gPredict = "cover";
			if (i + 1 < argc && U(argv[i + 1]) == "reveal") { gPredict = "reveal"; i++; }
			continue;
		}
		if (a == "--split") { gSplit = true; continue; }
		if (a == "--focus") { gFocus = true; continue; }
		if (a == "--focus-frames" && i + 1 < argc) { gFocusFrames = U(argv[++i]); continue; }
		if (a == "--rename-tab") { gRenameTab = true; continue; }
		if (a == "--formula" && i + 1 < argc) { gFormula = U(argv[++i]); continue; }
		if (a == "--truth-tab" && i + 1 < argc) { gTruthTab = atoi(U(argv[++i]).c_str()); continue; }
		if (a == "--check" && i + 1 < argc) { setCheckForTesting(U(argv[++i])); continue; }   // what --dialog check checks against
		if (a == "--timing" && i + 1 < argc) { gTiming = U(argv[++i]); continue; }
		if (a == "--timing-color") { gTimingColor = true; continue; }
		if (a == "--lab-report" && i + 2 < argc) {
			gReportIn = U(argv[++i]);
			gReportOut = U(argv[++i]);
			if (i + 1 < argc && U(argv[i + 1]) == "bw") { gReportBW = true; i++; }
			continue;
		}
		if ((a == "--export-image" || a == "--copy-image") && i + 2 < argc) {
			gCopyImage = a == "--copy-image";
			gExportIn = U(argv[++i]);
			gExportOut = U(argv[++i]);
			continue;
		}
		if (a == "--splash-frame" && i + 2 < argc) { gSplashAt = atof(U(argv[++i]).c_str()); gSplashFile = U(argv[++i]); continue; }
		if (a == "--first-launch") { gFirstLaunch = true; continue; }
		if (a == "--render-intro" && i + 1 < argc) {
			gRenderIntro = U(argv[++i]);
			if (i + 1 < argc) {
				const std::string v = U(argv[i + 1]);
				if (v == "first" || v == "update" || v == "every" || v == "short") {
					i++;
					gRenderIntroTrigger = v == "update" ? intro::Trigger::Update : v == "every" ? intro::Trigger::Every
					                    : v == "short" ? intro::Trigger::Short : intro::Trigger::First;
				}
			}
			continue;
		}
		if (a == "--card-frame" && i + 1 < argc) { CircuitWindow::cardFreeze = atof(U(argv[++i]).c_str()); continue; }
		if (a == "--place" && i + 1 < argc) { gPlace = U(argv[++i]); continue; }
		if (a == "--select" && i + 1 < argc) { gSelect = U(argv[++i]); continue; }
		if (a == "--color" && i + 2 < argc) { const std::string what = U(argv[++i]); gColors.push_back({ what, U(argv[++i]) }); continue; }
		if (a == "--context-menu") { gContextMenu = true; continue; }
		if (a == "--help-page" && i + 1 < argc) { gHelpPage = U(argv[++i]); continue; }
		if (a == "--page" && i + 1 < argc) { gPage = atoi(U(argv[++i]).c_str()); continue; }
		if (a == "--note" && i + 1 < argc) { gNote = U(argv[++i]); continue; }
		if (a == "--wire-tag") { gWireTag = true; continue; }
		if (a == "--run" && i + 1 < argc) { gRun = U(argv[++i]); continue; }
		if (a == "--find" && i + 1 < argc) { gFind = U(argv[++i]); continue; }
		if (a == "--template" && i + 1 < argc) { templates::preselect(U(argv[++i])); continue; }   // with --dialog templates
		if (a == "--toolbar-style" && i + 1 < argc) {
			const std::string v = U(argv[++i]);
			gToolbarStyle = v == "classic" ? TSClassic : v == "minimal" ? TSMinimal : TSSeamless;
			continue;
		}
		if (a == "--dialog" && i + 1 < argc) {
			const std::string d = U(argv[++i]);
			gDialog = d == "preferences" ? CMD_PREFERENCES : d == "shortcuts" ? CMD_SHORTCUTS
			        : d == "truth-table" ? CMD_TRUTH_TABLE : d == "add-gate" ? CMD_ADD_GATE
			        : d == "check" ? CMD_CHECK_CIRCUIT
			        : d == "library" ? CMD_OPEN : d == "versions" ? CMD_VERSIONS : d == "templates" ? CMD_NEW_TEMPLATE
			        : d == "formula" ? CMD_BUILD_FORMULA : d == "scope" ? CMD_SCOPE
			        : d == "export" ? CMD_EXPORT_IMAGE : d == "lab-report" ? CMD_EXPORT_REPORT
			        : d == "feedback" ? CMD_FEEDBACK : d == "help" ? -3 : d == "quit" ? CMD_QUIT : d == "gate-settings" ? CMD_GATE_SETTINGS
			        : d == "rename" ? -6 : d == "alert" ? -5 : d == "about" ? CMD_ABOUT : d == "start-menu" ? -7 : d == "bad-link" ? -8
			        : d == "welcome" ? -1 : d == "whatsnew" ? -2 : d == "tour" ? -4 : d == "switcher" ? -10
			        : d == "customize-actions" ? CMD_CUSTOMIZE_ACTIONS : d == "show-me-around" ? -12 : d == "whatsnew-panel" ? -13
			        : d == "privacy-sheet" ? -14 : d == "whats-sent" ? -15 : d == "command-search" ? -16 : 0;
			if (d == "feedback-sending" || d == "feedback-failed" || d == "feedback-sent" || d == "feedback-capped" || d == "feedback-summary") {
				gDialog = -11;
				gFeedbackSample = d == "feedback-sending" ? 1 : d == "feedback-failed" ? 2 : d == "feedback-sent" ? 3 : d == "feedback-capped" ? 4 : 5;
			}
			if (d == "sync" || d == "sync-on") { gDialog = CMD_PREFERENCES; gSyncDialog = d; }
			if (d == "sync-code" || d == "sync-link" || d == "sync-pair" || d == "sync-pair-expired" || d == "sync-remove") { gDialog = -9; gSyncDialog = d; }
			continue;
		}
		files.push_back(a);
	}
	LocalFree(argv);
	if (!draglog::on()) {
		wchar_t env[MAX_PATH] = L"";
		if (GetEnvironmentVariableW(L"CEDARLOGIC_DRAG_LOG", env, MAX_PATH) > 0 && env[0]) draglog::open(U(env));
	}
	if (gDragSelfTest && !draglog::on()) {
		wchar_t tmp[MAX_PATH] = L"";
		GetTempPathW(MAX_PATH, tmp);
		draglog::open(U(tmp) + "cedarlogic-drag-selftest.log");
	}
	// Test runs (CI's pictures, the click test) are CedarLogics of their own.
	const bool testRun = !gScreenshot.empty() || !gSplashFile.empty() || !gReportIn.empty() || !gExportIn.empty() || gClickTest || gDialog != 0 || gDragSelfTest || gBenchDraw > 0 || gSessionCheck ||
	                     gMenuTest || !gFeedbackTest.empty() || !gRenderIntro.empty() || gRailCheck || gPrivacyCheck || gSearchCheck || gSidePanelCheck ||
	                     !gFocusFrames.empty();
	// Its own home folder (so not your settings or Your Circuits), and its crash handlers, before anything is read.
	if (gSessionCheck) sessioncheck::prepare(gSessionSeed);
	if (gRailCheck) railcheck::prepare();
	if (gPrivacyCheck) privacycheck::prepare("privacy");
	gTestRun = testRun;
	// Test and picture runs send no usage stats (only a check, to a stand-in
	// it names) and never ask the privacy question by themselves.
	usagestats::testRun = testRun;
	privacy::quiet = testRun;
	// Test and picture runs: the panel doesn't follow wherever the runner's
	// pointer is, and Show Me Around never starts by itself.
	if (testRun) {
		ActionsRail::watchPointer = false;
		showme::quiet = true;
	}
	if (!testRun && handToRunning(files)) return 0;
	// Recently Deleted: circuits deleted over 30 days ago go for good, in the
	// background (files only).
	if (!testRun) std::thread([] { library::sweepDeleted(); }).detach();

	prefs().load();
	gPrefsBefore = prefs();
	// Crash reports, if they were said yes to: before anything else can go wrong.
	crashreports::start(testRun);
	if (!gRenderIntro.empty()) {
		// The intro's pictures go into a new circuit's window, dark, the
		// size of the pictures (as the Mac's --render-intro).
		if (gTheme < 0) gTheme = 1;
		prefs().windowWidth = 1280;
		prefs().windowHeight = 800;
		prefs().windowMaximized = false;
	}
	if (gTheme >= 0) prefs().dark = gTheme == 1;
	if (gProjector) prefs().projector = true;
	if (gClassicTabs) prefs().classicTabs = true;
	if (gToolbarStyle >= 0) prefs().toolbarStyle = gToolbarStyle;
	if (gPaletteSort >= 0) prefs().paletteSort = gPaletteSort;
	if (gPanelSide >= 0) prefs().paletteRight = gPanelSide == 1;
	if (gPaletteParts >= 0) prefs().paletteParts = gPaletteParts;
	// The click test wants every tool on the bar (the dark mode switch too),
	// and New in a window of its own.
	// The session check opens new windows too (as the Mac's does for its run).
	if (gSessionCheck) prefs().openReplaces = false;
	if (gClickTest) {
		prefs().toolbarHidden = 0;
		prefs().showThemeToggle = true;
		prefs().openReplaces = false;
		prefs().newTemplate.clear();
	}
	if (!gFormula.empty()) prefs().lastFormula = gFormula;
	if (gTruthTab >= 0) prefs().truthTab = gTruthTab;
	if (!gTiming.empty()) prefs().timingInColor = gTimingColor;
	if (gWireTag) prefs().wireValueTag = true;
	if (!gRail.empty()) {
		Prefs& q = prefs();
		q.actionsOn = gRail != "off" && gRail != "hidden";
		q.actionsCollapsed = gRail == "folded" || gRail == "peek" || gRail == "hover-open";
		ActionsRail::picture.peek = gRail == "peek";
		ActionsRail::picture.slidOut = gRail == "hover-open";
		if (gRail == "drag" && actions::rail().size() > 1) {
			ActionsRail::picture.dragId = actions::rail()[1];
			ActionsRail::picture.dragDy = 52;
		}
		if (gRail == "narrow") {
			q.windowWidth = 860;
			q.windowHeight = 640;
			q.windowMaximized = false;
		}
	}
	ActionsRail::picture.label = gRailLabel;
	applyTheme();
	// Not for --screenshot: CI wants one deterministic frame.
	if (gScreenshot.empty() && gSplashFile.empty() && gReportIn.empty() && gExportIn.empty() && !gClickTest && !gDragSelfTest && gBenchDraw == 0 && !gSessionCheck && !gMenuTest && gFeedbackTest.empty() && gRenderIntro.empty() && !gRailCheck && !gPrivacyCheck && !gSearchCheck && !gSidePanelCheck && gFocusFrames.empty()) splash::show();
	splash::setStatus("Loading the gate library\u2026");
	const std::string lib = resourcesDir().empty() ? std::string() : resourcesDir() + "\\cl_gatedefs.xml";
	if (lib.empty() || !cl_library_load(lib.c_str())) {
		splash::hideSoon(nullptr);
		showMessage(nullptr, Tone::Error, "CedarLogic can't find its gate library",
		            "cl_gatedefs.xml wasn't found in the res folder next to CedarLogic.exe. Reinstall CedarLogic, or "
		            "set CEDARLOGIC_RESOURCES to the folder that has it.");
		return 1;
	}
	if (!gSplashFile.empty()) {
		const bool ok = splash::renderFrame(gSplashAt, gFirstLaunch, gSplashFile);
		writeOut(strf("%s %s\n", ok ? "wrote" : "couldn't write", gSplashFile.c_str()));
		return ok ? 0 : 1;
	}
	prefs().applyWireDots();
	if (!gReportIn.empty()) {
		// Not a window: the circuit run a while, then its lab report.
		char err[512] = "";
		CLDocument* doc = cl_document_open(gReportIn.c_str(), err, sizeof err);
		if (doc == nullptr) { writeOut(strf("couldn't open %s: %s\n", gReportIn.c_str(), err)); return 1; }
		for (int i = 0; i < 120; i++) cl_document_step(doc);
		if (prefs().studentName.empty()) prefs().studentName = "Alex Student";
		LabReportOptions o;
		o.color = !gReportBW;
		std::string error;
		const bool ok = writeLabReport(doc, baseName(gReportIn), o, gReportOut, error);
		writeOut(ok ? strf("wrote %s\n", gReportOut.c_str()) : strf("couldn't write %s: %s\n", gReportOut.c_str(), error.c_str()));
		return ok ? 0 : 1;
	}
	if (!gExportIn.empty()) {
		char err[512] = "";
		CLDocument* doc = cl_document_open(gExportIn.c_str(), err, sizeof err);
		if (doc == nullptr) { writeOut(strf("couldn't open %s: %s\n", gExportIn.c_str(), err)); return 1; }
		std::string error;
		const bool ok = gCopyImage ? writeCopiedImage(doc, gExportOut, error) : writeExportImage(doc, baseName(gExportIn), gExportOut, error);
		cl_document_close(doc);
		writeOut(ok ? strf("wrote %s\n", gExportOut.c_str()) : strf("couldn't write %s: %s\n", gExportOut.c_str(), error.c_str()));
		return ok ? 0 : 1;
	}
	registerWindowClasses();
	// Sync: the engine (not started yet), unless this run only makes pictures.
	if (!testRun) syncapp::init();
	if (gSyncDialog == "sync-on" || gSyncDialog == "sync-code" || gSyncDialog == "sync-link" || gSyncDialog == "sync-remove") syncapp::demo(true);
	splash::setStatus("Opening the workspace\u2026");

	bool any = false;
	// A sync link waits for the windows (it asks a question over one).
	std::vector<std::string> syncLinks;
	for (const std::string& f : files) {
		if (syncapp::isSyncLink(f)) syncLinks.push_back(f);
		else any = openArgument(f, nullptr) || any;
	}
	// Nothing asked for: the circuit you were last in, as the wx and Mac apps
	// do; else the most recent one; else a new circuit.
	if (!any && circuitWindows().empty() && gScreenshot.empty() && !gClickTest && !gDragSelfTest && gBenchDraw == 0 && !gSessionCheck && !gMenuTest && gFeedbackTest.empty() &&
	    gRenderIntro.empty() && !gRailCheck && !gPrivacyCheck && !gSearchCheck && !gSidePanelCheck) {
		std::string last = library::lastCircuit();
		if (last.empty() || !fileExists(last)) {
			const std::vector<library::Item> all = library::items();
			last = all.empty() ? std::string() : all.front().circuit();
		}
		if (!last.empty()) openCircuit(last, nullptr);
	}
	if (circuitWindows().empty() && !gSessionCheck) newCircuitWindow();
	// The launch screen says what it's opening.
	if (!circuitWindows().empty() && !circuitWindows().front()->filePath().empty())
		splash::setOpening(circuitWindows().front()->titleText());
	if (gSimView && !circuitWindows().empty()) circuitWindows().back()->toggleSimView();
	// --predict (with --sim-view): Predict on, a guess on the first light;
	// --predict reveal: then revealed and scored. For CI's pictures.
	if (!gPredict.empty() && !circuitWindows().empty()) {
		CircuitWindow* w = circuitWindows().back();
		w->togglePredict();
		CLSimLight lights[64];
		const int n = cl_simview_lights(w->document(), w->currentPage(), lights, 64);
		if (n > 0) w->predictTap((lights[0].left + lights[0].right) / 2, (lights[0].bottom + lights[0].top) / 2);
		if (gPredict == "reveal") w->revealOrCoverAgain();
		writeOut(strf("predict: %d light(s), covered %d, revealed %d\n", n, w->predictCovers() ? 1 : 0, w->predictRevealed() ? 1 : 0));
	}
	if (gSplit && !circuitWindows().empty()) circuitWindows().back()->toggleSplit();
	if (!gPaletteCategory.empty() && !circuitWindows().empty())
		if (GatePalette* pal = circuitWindows().back()->paletteWidget()) {
			const std::vector<std::string> titles = pal->categoryTitles();
			for (size_t k = 0; k < titles.size(); k++)
				if (titles[k] == gPaletteCategory) pal->showCategory((int)k);
		}
	if (gFocus && !circuitWindows().empty()) circuitWindows().back()->toggleFocusMode();
	if (gRenameTab && !circuitWindows().empty()) circuitWindows().back()->run(CMD_RENAME_TAB);
	if (!gPlace.empty() && !circuitWindows().empty()) {
		CircuitWindow* w = circuitWindows().back();
		if (cl_edit_add_gate(w->document(), w->currentPage(), gPlace.c_str(), 0, 0)) w->redraw();
	}
	for (const auto& color : gColors) {
		if (circuitWindows().empty()) break;
		CircuitWindow* w = circuitWindows().back();
		CLDocument* d = w->document();
		const bool own = color.second != "default";
		const long v = strtol(color.second.c_str(), nullptr, 16);
		CLFindResult found[64];
		const int n = cl_find(d, color.first.c_str(), found, 64);
		int changed = 0;
		for (int k = 0; k < std::min(n, 64); k++) {
			if (found[k].gate < 0 || !cl_edit_select_gate(d, found[k].page, found[k].gate)) continue;
			changed += cl_edit_color_selection(d, found[k].page, own, ((v >> 16) & 255) / 255.0, ((v >> 8) & 255) / 255.0, (v & 255) / 255.0);
			cl_edit_select_none(d, found[k].page);
		}
		writeOut(strf("color: %s -> %s, %d of %d found\n", color.first.c_str(), color.second.c_str(), changed, n));
		w->edited();
	}
	if (!gSelect.empty() && !circuitWindows().empty()) {
		CircuitWindow* w = circuitWindows().back();
		CLFindResult found;
		if (cl_find(w->document(), gSelect.c_str(), &found, 1) > 0) {
			w->showPage(found.page);
			cl_edit_select_gate(w->document(), found.page, found.gate);
		}
	}
	if (!gFind.empty() && !circuitWindows().empty()) circuitWindows().back()->openFind(gFind);
	if (!gRun.empty() && !circuitWindows().empty())
		for (size_t at = 0; at <= gRun.size();) {
			const size_t comma = std::min(gRun.find(',', at), gRun.size());
			const std::string id = gRun.substr(at, comma - at);
			// The drawing bar's tools aren't shortcuts of their own (P, H, E while drawing).
			const int tool = id == "inkPen" ? CMD_INK_PEN : id == "inkHighlighter" ? CMD_INK_HIGHLIGHTER : id == "inkEraser" ? CMD_INK_ERASER : 0;
			if (tool) circuitWindows().back()->run(tool);
			else if (const shortcuts::Action* act = shortcuts::find(id)) circuitWindows().back()->run(act->command);
			// One with no shortcut (tidyFlow: Tidy Up the Other Way), by its id in the Actions list.
			else if (const actions::Def* def = actions::find(id)) circuitWindows().back()->run(def->command);
			at = comma + 1;
		}
	if (!gNote.empty() && !circuitWindows().empty()) circuitWindows().back()->note(gNote);
	if (gDialog == CMD_PREFERENCES) setPreferencesPage(gSyncDialog.empty() || gPage > 0 ? gPage : kSyncPage);
	if (gDialog > 0 && !circuitWindows().empty()) PostMessageW(circuitWindows().back()->window(), WM_COMMAND, gDialog, 0);
	if (gDialog == -1 && !circuitWindows().empty()) {
		prefs().hasSeenWelcome = false;
		welcome::offer(circuitWindows().back());
		welcome::pageForScreenshot(gPage);
		if (gPrivacyChoose) privacy::setChoosing(true);
	}
	if (gDialog == -14 && !circuitWindows().empty()) {
		privacy::presentSheet(circuitWindows().back());
		if (gPrivacyChoose) privacy::setChoosing(true);
	}
	if (gDialog == -15) SetTimer(nullptr, 0, 400, whatsSentTimer);
	if (gDialog == -4 && !circuitWindows().empty()) welcome::startTour(circuitWindows().back());
	if (gDialog == -12) SetTimer(nullptr, 0, 900, showMeAroundTimer);
	if (gDialog == -13) SetTimer(nullptr, 0, 900, panelCardTimer);
	if (gDialog == -2 && !circuitWindows().empty()) whatsnew::show(circuitWindows().back(), gPage);
	if (gDialog == -13 && !circuitWindows().empty()) whatsnew::show(circuitWindows().back(), gPage);
	if (gDialog == -3 && !circuitWindows().empty()) help::show(circuitWindows().back(), gHelpPage);
	if (gDialog == -5) SetTimer(nullptr, 0, 400, alertTimer);
	if (gDialog == -6) SetTimer(nullptr, 0, 400, renameTimer);
	if (gDialog == -7) integration::start(true);
	if (gDialog == -8) SetTimer(nullptr, 0, 400, badLinkTimer);
	if (gDialog == -9) SetTimer(nullptr, 0, 400, syncSheetTimer);
	if (gDialog == -10) SetTimer(nullptr, 0, 900, switcherTimer);
	if (gDialog == -11) SetTimer(nullptr, 0, 400, feedbackSampleTimer);
	if (gDialog == -16) SetTimer(nullptr, 0, 900, commandSearchTimer);
	if (gWireTag) SetTimer(nullptr, 0, 1500, wireTagTimer);
	if (gMenuShot >= 0 && !gScreenshot.empty()) SetTimer(nullptr, 0, 1200, menuShotStart);
	if (gContextMenu && !gScreenshot.empty()) SetTimer(nullptr, 0, 1000, contextShotStart);
	if (gSideMenu && !gScreenshot.empty()) SetTimer(nullptr, 0, 1000, sideMenuShotStart);
	if (gNoteFocus && !gScreenshot.empty()) SetTimer(nullptr, 0, 1000, noteFocusShotStart);
	if (!gScreenshot.empty()) SetTimer(nullptr, 0, 2000, screenshotTimer);
	else if (!gRenderIntro.empty()) SetTimer(nullptr, 0, 2000, renderIntroTimer);
	else if (gMenuTest) SetTimer(nullptr, 0, 500, menuTestTick);
	else if (gRailCheck) SetTimer(nullptr, 0, 500, railCheckTimer);
	else if (!gFocusFrames.empty()) SetTimer(nullptr, 0, 2000, focusFramesTimer);
	else if (gSidePanelCheck) SetTimer(nullptr, 0, 800, sidePanelCheckTimer);
	else if (gSearchCheck) {
		auto out = [](const std::string& s) { writeOut(s); };
		auto finish = [](int code) {
			gSearchExit = code;
			for (CircuitWindow* c : std::vector<CircuitWindow*>(circuitWindows())) c->destroy();
			PostQuitMessage(code);
		};
		if (gA11yCheck) a11y::startCheck(out, finish);
		else cmdsearch::startCheck(out, finish);
	}
	else if (gPrivacyCheck) SetTimer(nullptr, 0, 500, privacyCheckTimer);
	else if (!gFeedbackTest.empty()) SetTimer(nullptr, 0, 1500, feedbackTestStart);
	else if (gClickTest) {
		SetTimer(nullptr, 0, 1500, clickTestStart);
		SetTimer(nullptr, 0, 60000, clickTestWatchdog);
	} else if (gDragSelfTest) {
		draglog::startSelfTest();
	} else if (gBenchDraw > 0) {
		SetTimer(nullptr, 0, 2000, benchDrawTimer);
	} else if (gSessionCheck) {
		sessioncheck::start(gSessionActions, gSessionSeed);
	} else {
		// Once the launch screen goes: the windows, then the welcome the
		// first time, or work a CedarLogic that stopped unexpectedly left.
		splash::hideSoon([syncLinks] {
			for (CircuitWindow* w : circuitWindows()) w->present();
			CircuitWindow* front = circuitWindows().empty() ? nullptr : circuitWindows().front();
			if (!welcome::offer(front) && !whatsnew::offer(front))
				SetTimer(nullptr, 0, 300, recoveryTimer);
			// Crash reports and usage stats, asked once (Privacy.h): for anyone
			// past the welcome who hasn't been, as a sheet over the circuit once
			// it has the keys (after What's New, before Show Me Around).
			privacy::askWhenReady();
			// Usage stats, if they're on: counted from here, sent in the background.
			usagestats::start();
			updater::start();
			integration::start();
			// Sync starts looking after Your Circuits; a link it was opened with asks first.
			syncapp::start();
			for (const std::string& link : syncLinks) syncapp::openLink(front ? front->window() : nullptr, link);
		});
	}

	MSG msg;
	while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
		// Show Me Around has the keys while it's on its window.
		if (msg.message == WM_KEYDOWN && showme::key(msg)) continue;
		if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
			if (CircuitWindow* w = windowFor(msg.hwnd)) {
				// Escape puts back an Actions rail that slid out over the canvas.
				if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && w->railEscape()) continue;
				if (IsWindowEnabled(w->window()) && handleShortcut(w, msg)) continue;
			}
		}
		// A key or a click: someone is working here (sync keeps looking, and
		// leaves a circuit being worked in alone).
		if (msg.message == WM_KEYDOWN || msg.message == WM_CHAR || msg.message == WM_LBUTTONDOWN || msg.message == WM_RBUTTONDOWN ||
		    msg.message == WM_MOUSEWHEEL) {
			if (CircuitWindow* w = windowFor(msg.hwnd)) w->noteInput();
			syncapp::userActive();
		}
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	const int clickResult = gClickTest ? finishClickTest() : 0;
	draglog::close();
	updater::shutdown();
	syncapp::shutdown();
	usagestats::shutdown();
	crashreports::shutdown();
	restoreRunPrefs();
	prefs().save();
	OleUninitialize();
	if (gClickTest) return clickResult;
	if (gRailCheck) return gRailExit;
	if (gSearchCheck) {
		prefs() = gPrefsBefore;
		prefs().save();
		return gSearchExit;
	}
	if (gSidePanelCheck) {
		prefs() = gPrefsBefore;
		prefs().save();
		return gSidePanelExit;
	}
	if (gPrivacyCheck) {
		privacycheck::cleanUp();
		return gPrivacyExit;
	}
	if (gSessionCheck) {
		prefs() = gPrefsBefore;
		return sessioncheck::exitCode();
	}
	return gScreenshot.empty() ? (int)msg.wParam : gExitCode;
}
