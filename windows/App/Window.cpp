// A circuit window (see Window.h).

#include "Window.h"
#include "UsageStats.h"
#include "CommandSearch.h"
#include "Actions.h"
#include "Alert.h"
#include "Canvas.h"
#include "Dialogs.h"
#include "Palette.h"
#include "Recovery.h"
#include "Shortcuts.h"
#include "StatusBar.h"
#include "TabStrip.h"
#include "FindBar.h"
#include "TabSwitcher.h"
#include "Toolbar.h"
#include "Updater.h"
#include "Welcome.h"
#include "Feedback.h"
#include "Help.h"
#include "Library.h"
#include "Collections.h"
#include "LibraryWindow.h"
#include "Chrome.h"
#include "Integration.h"
#include "ShareLink.h"
#include "SyncApp.h"
#include "Ink.h"
#include "Notes.h"
#include "Rail.h"
#include "ShowMeAround.h"
#include "SessionCheck.h"
#include "Fade.h"
#include "Slide.h"

#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace {

const wchar_t* kClass = L"CedarLogicWindow";
const UINT_PTR kClockTimer = 1, kAutosaveTimer = 2, kSwitchTimer = 3;
// The next frame of focus mode's slide, one each time the screen refreshes
// (the clock's timer skips some).
const UINT kSlideFrame = WM_APP + 30;
const double kSelectionFadeTime = 0.13, kAppearTime = 0.32, kDragFadeTime = 0.18;
// Why a move, delete, rotate or cut left some parts where they were.
const char* kLockedNote = "Locked parts stay where they are. To move one, right-click it and choose Unlock Part.";

double since(double t) { return nowSeconds() - t; }

// Focus mode's slide and the drop hint's fade (as the Linux app's).
const double kSlideTime = 0.24, kHintFadeTime = 0.15;
double easeInOut(double t) {
	t = std::min(1.0, std::max(0.0, t));
	return t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
}

// Windows' "Show animations in Windows", off: things change at once.
bool reduceMotion() {
	BOOL animations = TRUE;
	SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
	return !animations;
}

// The drop hint's window: see-through, never active, the pointer passing
// through it.
const wchar_t* hintClass() {
	static const wchar_t* name = [] {
		WNDCLASSEXW wc = {};
		wc.cbSize = sizeof wc;
		wc.lpfnWndProc = DefWindowProcW;
		wc.hInstance = appInstance();
		wc.lpszClassName = L"CedarLogicDropHint";
		RegisterClassExW(&wc);
		return L"CedarLogicDropHint";
	}();
	return name;
}

const std::vector<FileFilter> kCdlFilters = { { "CedarLogic circuits (*.cdl)", "*.cdl" }, { "All files", "*.*" } };

bool isCircuitWindow(CircuitWindow* w) {
	const std::vector<CircuitWindow*>& all = circuitWindows();
	return std::find(all.begin(), all.end(), w) != all.end();
}

// A menu item: the command, and the label with its shortcut after a tab.
void item(HMENU m, int command, const char* label) { AppendMenuW(m, MF_STRING, command, W(label).c_str()); }
void separator(HMENU m) { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); }
HMENU submenu(HMENU parent, const char* label) {
	HMENU m = CreatePopupMenu();
	AppendMenuW(parent, MF_POPUP, (UINT_PTR)m, W(label).c_str());
	return m;
}

}  // namespace

// Focus mode's slide (toggleFocusMode): pictures of the toolbar, the side
// panel, the tabs and what's right of the sides, cut from a copy of the
// window laid out with them, moving over the window laid out (once) in focus
// mode's shape. The circuit moves with them: each side's view is nudged by
// what's left of the distance its middle moves, so it ends where laying the
// window out puts it (a canvas keeps its middle as it resizes).
struct FocusSlide {
	bool entering = true;
	double start = -1, seconds = kSlideTime;
	std::unique_ptr<slide::Pictures> pics;
	struct Move {
		int piece = -1;
		POINT away{};               // where it is with the bars away, from its place
		bool tabs = false;          // the tab row: fades into the real one at the top
		bool clipped = false;
		RECT clipIn{}, clipAway{};  // the part of the window it shows in (bars in, away)
	};
	std::vector<Move> moves;
	Canvas* views[2] = { nullptr, nullptr };
	double shiftX[2] = { 0, 0 }, shiftY[2] = { 0, 0 };   // the circuit's move with the bars in (pixels)
	double doneX[2] = { 0, 0 }, doneY[2] = { 0, 0 };     // as much as is applied
	// How it went (--focus-frames).
	int frames = 0;
	double lastFrame = -1, longestGap = 0;
	double viewTime = 0, pictureTime = 0, waitTime = 0;   // drawing the circuit, moving the pictures, waiting for the screen

	bool live(Canvas* c, const std::vector<Canvas*>& all) const { return c && std::find(all.begin(), all.end(), c) != all.end(); }

	// The bars `in` of the way in (1: in their places, 0: away).
	void apply(double in, const std::vector<Canvas*>& all) {
		const double began = nowSeconds();
		for (int i = 0; i < 2; i++) {
			if (!live(views[i], all)) continue;
			const double x = shiftX[i] * in, y = shiftY[i] * in;
			views[i]->slideBy(x - doneX[i], y - doneY[i]);
			doneX[i] = x;
			doneY[i] = y;
			UpdateWindow(views[i]->widget());
		}
		const double drawn = nowSeconds();
		const double out = 1 - in;
		// Focus mode's own tab row (more tabs, the window's buttons) shows
		// through at the last of the way up.
		const BYTE tabsAlpha = (BYTE)std::lround(255 * std::min(1.0, in / 0.15));
		auto mix = [&](LONG a, LONG b) { return (LONG)std::lround(a + (b - a) * out); };
		for (const Move& m : moves) {
			const int dx = (int)std::lround(m.away.x * out), dy = (int)std::lround(m.away.y * out);
			if (!m.clipped) {
				pics->place(m.piece, dx, dy, nullptr, m.tabs ? tabsAlpha : 255);
				continue;
			}
			const RECT clip = { mix(m.clipIn.left, m.clipAway.left), mix(m.clipIn.top, m.clipAway.top), mix(m.clipIn.right, m.clipAway.right),
			                    mix(m.clipIn.bottom, m.clipAway.bottom) };
			pics->place(m.piece, dx, dy, &clip);
		}
		const double now = nowSeconds();
		viewTime += drawn - began;
		pictureTime += now - drawn;
		if (lastFrame >= 0) longestGap = std::max(longestGap, now - lastFrame);
		lastFrame = now;
		frames++;
	}

	// The circuit back where the window's layout has it.
	void unshift(const std::vector<Canvas*>& all) {
		for (int i = 0; i < 2; i++) {
			if (live(views[i], all)) views[i]->slideBy(-doneX[i], -doneY[i]);
			doneX[i] = doneY[i] = 0;
		}
	}
};

namespace {
// --focus-frames: slower, for pictures part way.
double gFocusSlideScale = 1;
bool gFocusSlideAlways = false;   // even with Windows' animations off
// How the last slide went (--focus-frames): its frames, the longest gap
// between two (seconds), and how long it took to start.
int gLastSlideFrames = 0;
double gLastSlideGap = 0, gLastSlideSetup = 0;
std::string gLastSlideTimes, gLastSlideStages;
}  // namespace

void registerWindowClasses() {
	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof wc;
	wc.lpfnWndProc = CircuitWindow::proc;
	wc.hInstance = appInstance();
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.hIcon = LoadIconW(appInstance(), MAKEINTRESOURCEW(1));
	wc.hIconSm = (HICON)LoadImageW(appInstance(), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
	                               GetSystemMetrics(SM_CYSMICON), 0);
	wc.lpszClassName = kClass;
	RegisterClassExW(&wc);
	registerCanvasClass();
	registerPaletteClasses();
	registerDialogClasses();
}

// ---- Building the window -----------------------------------------------------------

CircuitWindow::CircuitWindow(CLDocument* d, const std::string& p) : doc(d), path(p) {
	health::liveWindows++;
	isRunning = cl_document_is_running(doc);
	circuitWindows().push_back(this);
	openMaximized = prefs().windowMaximized;   // before build() sizes the hidden window
	build();
	syncTabs();
	appearStart = nowSeconds();
	lastTick = nowSeconds();
	lastRecovery = lastTick;
	SetTimer(hwnd, kClockTimer, 15, nullptr);
	updateTitle();
	updateActions();
	updateRunUI();
	updateBanner();
	layout();
	// While the launch screen is up, windows wait for it (it does the
	// introducing); otherwise the circuit comes in under its opening card
	// (not at a launch with "When CedarLogic opens: None": straight in).
	if (!splash::active()) {
		if (!splash::straightIn()) beginOpening();
		present();
	}
}

// The card plays once the window is in place and drawn.
void CircuitWindow::beginOpening() {
	openingAt = nowSeconds() + 0.08;
	openingRevealed = false;
}

double CircuitWindow::cardFreeze = -1;

bool CircuitWindow::openingCard(double& t) const {
	if (cardFreeze >= 0) { t = cardFreeze; return true; }
	if (openingAt < 0) return false;
	t = nowSeconds() - openingAt;
	return true;
}

std::string CircuitWindow::openingDetail() const {
	const int tabs = cl_document_page_count(doc);
	long gates = 0;
	for (int p = 0; p < tabs; p++) gates += cl_document_gate_count(doc, p);
	if (gates == 0) return tabs > 1 ? strf("%d empty tabs", tabs) : std::string("A blank page, ready to build");
	return strf("%d tab%s  \u00B7  %ld gate%s", tabs, tabs == 1 ? "" : "s", gates, gates == 1 ? "" : "s");
}

void CircuitWindow::present() {
	if (IsWindowVisible(hwnd)) return;
	ShowWindow(hwnd, openMaximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
	UpdateWindow(hwnd);
	appearStart = nowSeconds();
	if (Canvas* c = currentCanvas()) c->focus();
	// Not seen yet: Show Me Around starts once a window is up with the keys.
	showme::startWhenReady();
}

RECT CircuitWindow::tourSpot(int spot) const {
	RECT r = { 0, 0, 0, 0 };
	auto of = [&](HWND h) {
		RECT x = { 0, 0, 0, 0 };
		if (h && IsWindowVisible(h)) GetWindowRect(h, &x);
		return x;
	};
	switch (spot) {
	case showme::Palette: r = of(paletteHost); break;
	case showme::Canvas: if (Canvas* c = currentCanvas()) r = of(c->widget()); break;
	case showme::ToolbarSpot: if (toolbar) r = toolbar->spotRect(Toolbar::SpotTools); break;
	case showme::Actions: if (rail && rail->onScreen()) r = of(rail->widget()); break;
	case showme::Run: if (toolbar) r = toolbar->spotRect(Toolbar::SpotRun); break;
	case showme::Tabs:
		for (TabStrip* t : strips) {
			if (!t) continue;
			const RECT x = of(t->widget());
			if (IsRectEmpty(&x)) continue;
			if (IsRectEmpty(&r)) r = x;
			else UnionRect(&r, &r, &x);
		}
		break;
	case showme::MenuBar: if (toolbar) r = toolbar->spotRect(Toolbar::SpotMenus); break;
	default: break;
	}
	return r;
}

void freeSwatches(std::vector<HBITMAP>& swatches);   // the Colour menus' (below)

CircuitWindow::~CircuitWindow() {
	freeSwatches(colorSwatches);
	freeSwatches(menuSwatches);
	// Its walk round ends with it (not seen yet: it starts again on the next window).
	showme::windowClosed(this);
	delete scope;
	scope = nullptr;
	for (Canvas* c : canvases) delete c;
	canvases.clear();
	delete palette;
	palette = nullptr;
	miniMap = nullptr;
	delete toolbar;
	toolbar = nullptr;
	delete rail;
	rail = nullptr;
	delete focusSlide;
	focusSlide = nullptr;
	for (TabStrip*& t : strips) { delete t; t = nullptr; }
	if (hintWindow) DestroyWindow(hintWindow);
	delete findBar;
	findBar = nullptr;
	delete notes;
	notes = nullptr;
	delete switcher;
	switcher = nullptr;
	delete statusBar;
	statusBar = nullptr;
	if (menus) DestroyMenu(menus);
	std::vector<CircuitWindow*>& all = circuitWindows();
	all.erase(std::remove(all.begin(), all.end(), this), all.end());
	// Closed on purpose (saved, or the changes let go): no copy to offer back.
	recovery::remove(recoveryBase);
	if (doc) cl_document_close(doc);
	health::liveWindows--;
}

void CircuitWindow::build() {
	// Placed a little down and right of the window in front, or where
	// Windows likes.
	const UINT sysDpi = GetDpiForSystem();
	int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
	if (circuitWindows().size() > 1) {
		CircuitWindow* before = circuitWindows()[circuitWindows().size() - 2];
		RECT r;
		if (before->hwnd && GetWindowRect(before->hwnd, &r)) { x = r.left + scaled(28, sysDpi); y = r.top + scaled(28, sysDpi); }
	}
	hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, kClass, L"CedarLogic", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y,
	                       scaled(prefs().windowWidth, sysDpi), scaled(prefs().windowHeight, sysDpi), nullptr, nullptr,
	                       appInstance(), this);
	dpi = dpiOf(hwnd);
	// Now it's on its monitor: the size in that monitor's pixels.
	if (dpi != sysDpi) {
		RECT r;
		GetWindowRect(hwnd, &r);
		SetWindowPos(hwnd, nullptr, 0, 0, scaled(prefs().windowWidth, dpi), scaled(prefs().windowHeight, dpi),
		             SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	}
	// On its screen, and no bigger (a size kept from a bigger one): the
	// window's own buttons are at the top right.
	RECT r;
	MONITORINFO mi = { sizeof mi };
	if (GetWindowRect(hwnd, &r) && GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
		const RECT& a = mi.rcWork;
		const int w = std::min<int>(r.right - r.left, a.right - a.left), h = std::min<int>(r.bottom - r.top, a.bottom - a.top);
		x = std::max<int>(a.left, std::min<int>(r.left, a.right - w));
		y = std::max<int>(a.top, std::min<int>(r.top, a.bottom - h));
		if (x != r.left || y != r.top || w != r.right - r.left || h != r.bottom - r.top)
			SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
	}
	setDarkTitleBar(hwnd, prefs().dark);
	buildMenus();
	toolbar = new Toolbar(this, hwnd);
	palette = new GatePalette(this, hwnd);
	paletteHost = palette->widget();
	miniMap = palette->miniMap();
	for (int pane = 0; pane < 2; pane++) {
		strips[pane] = new TabStrip(this, hwnd, pane);
		// The Actions rail slides out over the tabs' right end: they keep out from under it.
		HWND s = strips[pane]->widget();
		SetWindowLongPtrW(s, GWL_STYLE, GetWindowLongPtrW(s, GWL_STYLE) | WS_CLIPSIBLINGS);
	}
	ShowWindow(strips[1]->widget(), SW_HIDE);   // until there's a split
	rail = new ActionsRail(this, hwnd);
	findBar = new FindBar(this, hwnd);
	switcher = new TabSwitcher(this);
	statusBar = new StatusBar(this, hwnd);
	setFontTree(hwnd, uiFont(dpi));
	palette->dpiChanged();
	ShowWindow(paletteHost, prefs().showPalette ? SW_SHOW : SW_HIDE);
	// The title bar is the toolbar's: tell Windows the frame changed.
	SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// The menu bar's menus, as Windows apps have them: File, Edit, Circuit,
// View, Simulate, Window and Help, with the Mac app's commands (its File,
// Edit, View, Simulation, Window and Help menus) sorted the Windows way --
// Settings and Exit in File, About in Help, the tabs in Window. The toolbar
// draws the bar from this menu's items (Toolbar::openMenu); each menu is a
// real popup, so its keys, its letters and the Alt and F10 keys work as in
// any Windows app. Each letter after & is used once in its menu.
void CircuitWindow::buildMenus() {
	menus = CreatePopupMenu();
	HMENU menuBar = menus;
	HMENU file = submenu(menuBar, "&File");
	item(file, CMD_NEW, "&New\tCtrl+N");
	item(file, CMD_NEW_TEMPLATE, "New from &Template\u2026");
	item(file, CMD_OPEN, "Your &Circuits\u2026\tCtrl+O");
	recentMenu = submenu(file, "Open &Recent");
	item(file, CMD_IMPORT, "&Import a File\u2026\tCtrl+I");
	item(file, CMD_OPEN_SAMPLE, "Open the Practice Circ&uit");
	separator(file);
	item(file, CMD_SAVE, "&Save a Version\tCtrl+S");
	item(file, CMD_VERSIONS, "&Version History\u2026");
	// What the circuit's name in the toolbar offers, for when it's hidden.
	item(file, CMD_RENAME_CIRCUIT, "Ren&ame\u2026");
	item(file, CMD_DUPLICATE_CIRCUIT, "&Duplicate");
	item(file, CMD_SAVE_TEMPLATE, "Save as Te&mplate\u2026");
	separator(file);
	item(file, CMD_EXPORT_IMAGE, "Export as Ima&ge\u2026\tCtrl+E");
	item(file, CMD_EXPORT_REPORT, "Export &Lab Report\u2026");
	item(file, CMD_SAVE_AS, "Export as CedarLogic &File\u2026\tCtrl+Shift+S");
	HMENU older = submenu(file, "Export for &Older CedarLogic");
	item(older, CMD_EXPORT_V2, "For CedarLogic &2\u2026");
	item(older, CMD_EXPORT_V1, "For CedarLogic &1.x\u2026");
	item(file, CMD_SHARE_LINK, "S&hare Link\u2026");
	separator(file);
	item(file, CMD_PRINT, "&Print\u2026\tCtrl+P");
	separator(file);
	// Settings, where a Windows app keeps it (the toolbar's gear opens it too).
	item(file, CMD_PREFERENCES, "S&ettings\u2026\tCtrl+,");
	separator(file);
	item(file, CMD_CLOSE_WINDOW, "Close &Window\tCtrl+Shift+W");
	item(file, CMD_QUIT, "E&xit\tCtrl+Q");

	HMENU edit = submenu(menuBar, "&Edit");
	item(edit, CMD_UNDO, "&Undo\tCtrl+Z");
	item(edit, CMD_REDO, "&Redo\tCtrl+Y");
	separator(edit);
	item(edit, CMD_CUT, "Cu&t\tCtrl+X");
	item(edit, CMD_COPY, "&Copy\tCtrl+C");
	item(edit, CMD_PASTE, "&Paste\tCtrl+V");
	item(edit, CMD_DUPLICATE, "Dup&licate\tCtrl+D");
	item(edit, CMD_DELETE, "&Delete\tDel");
	item(edit, CMD_SELECT_ALL, "Select &All\tCtrl+A");
	separator(edit);
	item(edit, CMD_FIND, "&Find\u2026\tCtrl+F");
	item(edit, CMD_FIND_NEXT, "Find &Next\tF3");
	item(edit, CMD_FIND_PREVIOUS, "Find Pre&vious\tShift+F3");

	// What changes the circuit itself (the Mac keeps these in Edit). Bare-key
	// shortcuts (A, R, S...) are the canvas's own; the labels only mention them.
	HMENU circuit = submenu(menuBar, "&Circuit");
	item(circuit, CMD_ADD_GATE, "Add a &Gate\u2026\tA");
	item(circuit, CMD_GATE_SETTINGS, "Gate &Settings\u2026");
	item(circuit, CMD_ROTATE, "R&otate\tR");
	separator(circuit);
	// Parts locked in place stay put: a teacher's starter parts.
	item(circuit, CMD_LOCK_IN_PLACE, "&Lock in Place");
	item(circuit, CMD_UNLOCK_ALL_PARTS, "Unloc&k All Parts");
	// A part's own colour, saved in the circuit (filled as it opens).
	colorMenu = submenu(circuit, "Colou&r");
	circuitMenu = circuit;
	separator(circuit);
	item(circuit, CMD_STRAIGHTEN, "Straighten &Wires\tS");
	// (Shift+S is written on the one Settings picks: updateMenu.)
	item(circuit, CMD_TIDY_LAYOUT, "T&idy Up: Keep My Layout");
	item(circuit, CMD_TIDY_FLOW, "Tidy Up: &Full Rearrange");
	item(circuit, CMD_CONNECT_NEARBY, "Connect &Nearby Pins");
	separator(circuit);
	item(circuit, CMD_BUILD_FORMULA, "&Build from Formula\u2026");
	item(circuit, CMD_SAVE_PART, "Save as &Part\u2026");
	// Which pages' TO/FROM links connect; a tab's right-click menu connects
	// pages one by one.
	separator(circuit);
	item(circuit, CMD_CONNECT_ALL_PAGES, "Connect &All Pages");
	item(circuit, CMD_DISCONNECT_ALL_PAGES, "&Disconnect All Pages");

	HMENU view = submenu(menuBar, "&View");
	item(view, CMD_ZOOM_IN, "Zoom &In\tCtrl+=");
	item(view, CMD_ZOOM_OUT, "Zoom &Out\tCtrl+-");
	item(view, CMD_ZOOM_FIT, "Zoom to &Fit\tCtrl+0");
	item(view, CMD_ZOOM_ACTUAL, "&Actual Size\tCtrl+1");
	separator(view);
	item(view, CMD_DARK, "&Dark Mode\tCtrl+Shift+D");
	item(view, CMD_FOCUS_MODE, "Focus &Mode\tCtrl+.");
	// The Actions rail (Rail.h): named as it is now (Hide while it's open).
	item(view, CMD_TOGGLE_ACTIONS, "Show A&ctions\tCtrl+B");
	item(view, CMD_PALETTE, "Gate &Palette");
	// How the side panel sorts and lists its gates, which parts it offers
	// (NAND only...), and which side it's on (the panel's right-click menus
	// have the same).
	sidepanel::addItems(submenu(view, "Side Pa&nel"));
	item(view, CMD_STATUS_BAR, "&Status Bar");
	item(view, CMD_SHOW_GRID, "Show &Grid");
	item(view, CMD_WIRE_DOTS, "Dots at Wire &Bends");
	item(view, CMD_PROJECTOR, "Pro&jector Mode");
	// Drawing on the circuit (Ink.h), as the Mac's View menu has it.
	separator(view);
	item(view, CMD_DRAW, "Dra&w on the Circuit\tCtrl+Alt+P");
	HMENU drawingMenu = submenu(view, "Drawing &Tools");
	item(drawingMenu, CMD_INK_PEN, "&Pen\tP");
	item(drawingMenu, CMD_INK_HIGHLIGHTER, "&Highlighter\tH");
	item(drawingMenu, CMD_INK_ERASER, "&Eraser\tE");
	separator(drawingMenu);
	item(drawingMenu, CMD_INK_WIDTH, "&Thin Line\t1");
	item(drawingMenu, CMD_INK_WIDTH + 1, "&Medium Line\t2");
	item(drawingMenu, CMD_INK_WIDTH + 2, "Thic&k Line\t3");
	separator(drawingMenu);
	item(drawingMenu, CMD_CLEAR_DRAWING, "&Clear Drawing on This Page");
	item(view, CMD_SHOW_DRAWING, "&Hide Drawing\tCtrl+Shift+H");
	item(view, CMD_NOTES, "Show &Notes\tCtrl+Alt+N");

	HMENU sim = submenu(menuBar, "&Simulate");
	item(sim, CMD_RUNNING, "&Running");
	item(sim, CMD_STEP, "&Step Once\tCtrl+Shift+R");
	item(sim, CMD_STEP_CLOCK, "Step &Clock\tK");
	item(sim, CMD_SIM_VIEW, "Simulation &View\tCtrl+R");
	item(sim, CMD_LOCK, "&Lock the Circuit");
	separator(sim);
	item(sim, CMD_PREDICT, "&Predict, Then Reveal");
	item(sim, CMD_REVEAL, "Rev&eal\tEnter");
	separator(sim);
	item(sim, CMD_TRUTH_TABLE, "&Truth Table\tT");
	item(sim, CMD_CHECK_CIRCUIT, "Check &My Circuit\u2026\tShift+T");
	item(sim, CMD_SCOPE, "&Oscilloscope\tCtrl+G");

	// The tabs, the split, and the open circuits (as the Mac's Window menu
	// lists its windows); the list is made as the menu opens.
	windowMenu = submenu(menuBar, "&Window");
	item(windowMenu, CMD_NEW_TAB, "&New Tab\tCtrl+T");
	item(windowMenu, CMD_CLOSE_TAB, "&Close Tab\tCtrl+W");
	item(windowMenu, CMD_REOPEN_TAB, "&Reopen Closed Tab\tCtrl+Shift+T");
	item(windowMenu, CMD_RENAME_TAB, "Rena&me Tab");
	item(windowMenu, CMD_NEXT_TAB, "Ne&xt Tab\tCtrl+Tab");
	item(windowMenu, CMD_PREVIOUS_TAB, "&Previous Tab\tCtrl+Shift+Tab");
	separator(windowMenu);
	item(windowMenu, CMD_SPLIT_VIEW, "&Split View\tCtrl+Alt+S");
	item(windowMenu, CMD_SWITCH_PANE, "S&witch Side\tF6");
	item(windowMenu, CMD_CLOSE_SPLIT, "Close Spli&t View\tCtrl+Alt+W");
	separator(windowMenu);
	item(windowMenu, CMD_MINIMIZE, "Minimi&ze");

	HMENU help = submenu(menuBar, "&Help");
	// Any menu command, found by typing (CommandSearch.h), as on the other
	// two.
	item(help, CMD_SEARCH_COMMANDS, "Search &Commands\u2026\tCtrl+K");
	separator(help);
	item(help, CMD_HELP, "CedarLogic &Help\tF1");
	item(help, CMD_SHORTCUTS, "&Keyboard Shortcuts\t?");
	// Where everything is in the window (ShowMeAround.h), then the logic lesson.
	item(help, CMD_SHOW_ME_AROUND, "Show Me &Around");
	item(help, CMD_TOUR, "Learn Logic: Guided &Tour");
	item(help, CMD_LEARN_ONLINE, "Learn Logic &Online\u2026");
	item(help, CMD_WELCOME, "&Welcome to CedarLogic\u2026");
	item(help, CMD_WHATS_NEW, "What's &New in CedarLogic");
	item(help, CMD_RELEASE_NOTES, "&Release Notes");
	item(help, CMD_PLAY_INTRO, "&Play the Intro");
	separator(help);
	item(help, CMD_FEEDBACK, "Send &Feedback\u2026");
	item(help, CMD_CHECK_UPDATES, "Check for &Updates\u2026");
	if (integration::offered()) item(help, CMD_START_MENU, integration::menuLabel().c_str());
	separator(help);
	item(help, CMD_ABOUT, "&About CedarLogic");
}

// Window's list of the open circuits, after its last separator: one item
// each, with a tick on this one (&1 to &9, then the rest unnumbered).
void CircuitWindow::rebuildWindowList() {
	if (!windowMenu) return;
	for (int i = GetMenuItemCount(windowMenu) - 1; i >= 0; i--) {
		const UINT id = GetMenuItemID(windowMenu, i);
		if ((id >= CMD_WINDOW_LIST && id <= CMD_WINDOW_LIST_LAST) || (id == 0 && i == GetMenuItemCount(windowMenu) - 1))
			DeleteMenu(windowMenu, (UINT)i, MF_BYPOSITION);
		else if (id != 0) break;
	}
	const std::vector<CircuitWindow*>& all = circuitWindows();
	if (all.empty()) return;
	separator(windowMenu);
	for (size_t i = 0; i < all.size() && (int)i <= CMD_WINDOW_LIST_LAST - CMD_WINDOW_LIST; i++) {
		std::string name = all[i]->displayName();
		// An & in a name is shown, not taken as the item's letter.
		std::string shown;
		for (char ch : name) { if (ch == '&') shown += '&'; shown += ch; }
		const std::string label = i < 9 ? strf("&%d  %s", (int)i + 1, shown.c_str()) : shown;
		AppendMenuW(windowMenu, MF_STRING | (all[i] == this ? MF_CHECKED : 0), CMD_WINDOW_LIST + (UINT)i, W(label).c_str());
	}
}

bool CircuitWindow::menuKeysActive() const { return toolbar && toolbar->menuKeysActive(); }

int CircuitWindow::toolbarHeight() const { return (int)std::lround(Toolbar::barHeight() * dpi / 96.0); }

int CircuitWindow::statusHeight() const {
	return statusBar ? (int)std::lround(StatusBar::barHeight() * statusBar->shown() * dpi / 96.0) : 0;
}

// Which line a point (client pixels) is on, with a few pixels either side:
// 1 the side panel's edge, 2 between the sides, 3 the oscilloscope's top;
// 0 none.
int CircuitWindow::dividerAt(POINT p) const {
	const int grab = scaled(3, dpi);
	if (scopeY >= 0 && p.x >= areaLeft && p.y >= scopeY - grab && p.y <= scopeY + grab) return 3;
	if (splitX >= 0 && p.y >= areaTop && p.y < areaBottom && p.x >= splitX - grab && p.x <= splitX + grab) return 2;
	if (sashX >= 0 && p.y >= areaTop && p.y < contentBottom && p.x >= sashX - grab && p.x <= sashX + grab) return 1;
	return 0;
}

bool CircuitWindow::onDivider(POINT screen) const {
	ScreenToClient(hwnd, &screen);
	return dividerAt(screen) != 0;
}

void CircuitWindow::layout() {
	if (hwnd == nullptr || toolbar == nullptr || strips[0] == nullptr || strips[1] == nullptr) return;
	RECT rc;
	GetClientRect(hwnd, &rc);
	auto sc = [&](int v) { return scaled(v, dpi); };
	HDWP defer = BeginDeferWindowPos(24);
	auto place = [&](HWND h, int x, int y, int w, int hh) {
		if (h) defer = DeferWindowPos(defer, h, nullptr, x, y, std::max(0, w), std::max(0, hh), SWP_NOZORDER | SWP_NOACTIVATE);
	};
	// Focus mode's shape: the toolbar and the side panel away (their pictures
	// slide, over this: startFocusSlide).
	const double away = focusShape ? 1 : 0;
	const int barH = toolbarHeight();
	const int top = (int)std::lround(barH * (1 - away));
	place(toolbar->widget(), 0, top - barH, rc.right, barH);

	// The status bar along the bottom, under everything, in focus mode too
	// (sliding up for a note when it's off).
	const int bottom = rc.bottom - statusHeight();
	if (statusBar) place(statusBar->widget(), 0, bottom, rc.right, rc.bottom - bottom);
	contentBottom = bottom;

	// The side panel, a hairline, then the sides and the oscilloscope. (Or,
	// with the panel on the right, the sides, a hairline, the panel; then the
	// notes and the Actions rail, below.)
	int left = 0;
	sashX = -1;
	paletteLine = -1;
	const bool panelRight = prefs().paletteRight;
	const int pw = std::min<int>(sc(prefs().paletteWidth), std::max<int>(sc(140), rc.right - sc(240)));
	const int panelShift = (int)std::lround((pw + 1) * away);
	if (prefs().showPalette && !panelRight) {
		place(paletteHost, -panelShift, top, pw, bottom - top);
		left = pw + 1 - panelShift;
		if (panelShift == 0) sashX = pw;
		if (left > 0) paletteLine = left - 1;
		paletteOuter = 0;
	}
	areaLeft = left;
	areaTop = top;
	// The Actions rail at the right edge, the side panel's mirror (Rail.h):
	// open, the room it takes; folded, a tab's; slid out over the canvas or
	// peeking, its window is wider than that, over the canvas.
	int right = rc.right;
	const int tabH = (int)std::lround(TabStrip::stripHeight() * dpi / 96.0);
	if (rail) {
		rail->setNarrow(MulDiv(rc.right, 96, (int)dpi) < rail::kNarrowWidth);
		right -= (int)std::lround(rail->reserve() * dpi / 96.0);
		// Under the toolbar; in focus mode, under the tabs (they're the title row).
		railTop = top + (focusShape ? tabH : 0);
		railBottom = bottom;
		rail->setBand(railTop, railBottom);
	}
	// The notes, a pane at the right (its own hairline at its left edge).
	// Focus mode slides it away to the right, as the side panel goes left
	// (the Mac's notes aren't shown in focus mode).
	if (notes) {
		const bool shown = notesOpen && away < 1;
		if (shown) {
			const int nw = std::min(sc((int)NotesPanel::panelWidth()), std::max(0, (int)(rc.right - left) / 2));
			const int shift = (int)std::lround(nw * away);
			place(notes->widget(), right - nw + shift, top, nw, bottom - top);
			right = right - nw + shift;
		}
		ShowWindow(notes->widget(), shown ? SW_SHOWNA : SW_HIDE);
	}
	// The side panel on the right: beside the canvas, its hairline at its
	// left; focus mode slides it away to the right.
	if (prefs().showPalette && panelRight) {
		const int x = right - pw - 1 + panelShift;   // the hairline
		place(paletteHost, x + 1, top, pw, bottom - top);
		paletteOuter = right;
		if (x < right) paletteLine = x;
		if (panelShift == 0) sashX = x;
		right = std::min(right, x);
	}
	// The oscilloscope, docked along the bottom, with a line over it.
	int below = bottom;
	scopeY = -1;
	if (scope && scopeOpen) {
		const int room = bottom - top;
		const int sh = std::max(std::min(sc(scopeHeight), room - sc(160)), std::min(sc(110), room / 2));
		place(scope->widget(), left, bottom - sh, right - left, sh);
		below = bottom - sh - 1;
		scopeY = below;
	}
	areaBottom = below;

	areaRight = right;
	// One side, or two with a line between them.
	RECT sides[2] = { { left, top, right, below }, { left, top, right, below } };
	splitX = -1;
	if (splitOpen()) {
		const int areaW = right - left;
		const int minW = std::min(sc(200), areaW / 3);
		const int x = std::max<int>(left + minW, std::min<int>(left + (int)std::lround(areaW * splitAt), right - minW - 1));
		splitX = x;
		sides[sideFirst ? 1 : 0] = { left, top, x, below };
		sides[sideFirst ? 0 : 1] = { x + 1, top, right, below };
	}
	for (int pane = 0; pane < 2; pane++) {
		paneRects[pane] = sides[pane];
		if (pane == 1 && !splitOpen()) continue;
		// In focus mode the tabs are the title row, to the window's edge
		// (its buttons are at their right end), over the rail's tab.
		const int stripRight = focusShape && sides[pane].right == right ? rc.right : sides[pane].right;
		place(strips[pane]->widget(), sides[pane].left, top, stripRight - sides[pane].left, tabH);
	}
	for (Canvas* c : canvases) {
		const RECT& r = sides[paneOf(c)];
		place(c->widget(), r.left, top + tabH, r.right - r.left, below - top - tabH);
	}
	// In focus mode the tabs are the title bar.
	captionBottom = focusShape ? top + tabH : barH;
	if (findBar) {
		// Over the top of the side you're in, in the middle.
		const RECT& r = sides[focusPane];
		const int fw = std::min<int>((int)std::lround(FindBar::barWidth() * dpi / 96.0), r.right - r.left - sc(24));
		const int fh = (int)std::lround(FindBar::barHeight() * dpi / 96.0);
		place(findBar->widget(), r.left + (r.right - r.left - fw) / 2, top + tabH + sc(12), fw, fh);
	}
	EndDeferWindowPos(defer);
	ShowWindow(strips[1]->widget(), splitOpen() ? SW_SHOWNA : SW_HIDE);
	if (findBar) SetWindowPos(findBar->widget(), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	placeRail();
	toolbar->layoutNow();
	updateTabLabels();
	InvalidateRect(hwnd, nullptr, TRUE);
}

// ---- Tabs and split view -----------------------------------------------------------

std::string CircuitWindow::pageName(int page) const {
	const char* n = cl_document_page_name(doc, page);
	if (n && *n) return n;
	return strf("Page %d", page + 1);
}

std::string CircuitWindow::tabName(int index) const {
	if (index < 0 || index >= (int)canvases.size()) return std::string();
	const int p = canvases[index]->page();
	return p >= 0 ? pageName(p) : std::string();
}

void CircuitWindow::updateTabLabels() {
	for (TabStrip* t : strips) if (t) t->redraw();
}

int CircuitWindow::paneOf(const Canvas* c) const { return c && sideKeys.count(c->pageKey()) ? 1 : 0; }

std::vector<int> CircuitWindow::panePages(int pane) const {
	std::vector<int> out;
	for (int i = 0; i < (int)canvases.size(); i++)
		if (paneOf(canvases[i]) == pane) out.push_back(i);
	return out;
}

Canvas* CircuitWindow::paneCanvas(int pane) const {
	if (pane < 0 || pane > 1 || (pane == 1 && !splitOpen())) return nullptr;
	for (Canvas* c : canvases)
		if (c->pageKey() == frontKeys[pane] && paneOf(c) == pane) return c;
	return nullptr;
}

int CircuitWindow::shownPage(int pane) const {
	Canvas* c = paneCanvas(pane);
	return c ? c->page() : -1;
}

bool CircuitWindow::stripIsRightmost(int pane) const { return !splitOpen() || (pane == 1) != sideFirst; }

TabStrip* CircuitWindow::rightStrip() const { return strips[!splitOpen() || sideFirst ? 0 : 1]; }

// Everything in line after pages were added, closed, reopened or moved: a
// side left with every page gives them back (one strip again), and the
// split's pages that are gone are forgotten.
void CircuitWindow::reconcileSplit() {
	std::set<uint64_t> keep;
	for (Canvas* c : canvases) if (sideKeys.count(c->pageKey())) keep.insert(c->pageKey());
	if (!keep.empty() && keep.size() == canvases.size()) keep.clear();   // the first side ran out
	sideKeys = keep;
	if (sideKeys.empty()) { focusPane = 0; closedSideKeys.clear(); }
}

// Each side's page in front; the rest hidden.
void CircuitWindow::showFronts() {
	Canvas* front[2] = { paneCanvas(0), paneCanvas(1) };
	for (Canvas* c : canvases) c->show(c == front[0] || c == front[1]);
}

// Make the tabs match the document's pages: after opening, a new page, a
// close, an undo that brings one back, a move, a split.
void CircuitWindow::syncTabs() {
	Canvas* front = currentCanvas();
	const uint64_t frontKey = front ? front->pageKey() : 0;
	const int n = cl_document_page_count(doc);
	std::vector<Canvas*> want;
	for (int i = 0; i < n; i++) {
		const uint64_t key = cl_document_page_id(doc, i);
		Canvas* found = nullptr;
		for (Canvas* c : canvases) if (c->pageKey() == key) found = c;
		if (found == nullptr) {
			found = new Canvas(this, hwnd, key);
			closedSideKeys.erase(key);   // back (refreshAfterHistory put it on its side), or a new page
		}
		want.push_back(found);
	}
	for (Canvas* c : canvases)
		if (std::find(want.begin(), want.end(), c) == want.end()) {
			// A second side's page that closes goes back there if it's reopened.
			if (sideKeys.count(c->pageKey())) closedSideKeys.insert(c->pageKey());
			delete c;
		}
	canvases = want;
	reconcileSplit();
	// Each side shows a page it has: the one it showed, else its first.
	for (int pane = 0; pane < 2; pane++) {
		const std::vector<int> row = panePages(pane);
		bool has = false;
		for (int i : row) has = has || canvases[i]->pageKey() == frontKeys[pane];
		if (!has) frontKeys[pane] = row.empty() ? 0 : canvases[row.front()]->pageKey();
	}
	// The tab in front stays in front; gone, the one its side shows.
	current = -1;
	for (int i = 0; i < n; i++) if (canvases[i]->pageKey() == frontKey) current = i;
	if (current < 0) for (int i = 0; i < n; i++) if (canvases[i]->pageKey() == frontKeys[focusPane]) current = i;
	if (current < 0 || current >= n) current = 0;
	if (current < n) {
		const int pane = paneOf(canvases[current]);
		frontKeys[pane] = canvases[current]->pageKey();
		focusPane = splitOpen() ? pane : 0;
	}
	showFronts();
	lastPageCount = n;
	updateTabLabels();
	layout();
	redrawMiniMap();
}

Canvas* CircuitWindow::currentCanvas() const {
	return current >= 0 && current < (int)canvases.size() ? canvases[current] : nullptr;
}

int CircuitWindow::currentPage() const {
	Canvas* c = currentCanvas();
	const int p = c ? c->page() : -1;
	return p >= 0 ? p : 0;
}

// Bring a page to the front of its side, and work in that side.
void CircuitWindow::showPage(int index) {
	if (index < 0 || index >= (int)canvases.size() || index == current) return;
	Canvas* target = canvases[index];
	// Leaving a page lets go of its selection, as the wx app does (the page
	// its side showed: the other side keeps its own).
	if (Canvas* old = paneCanvas(paneOf(target))) {
		if (old != target && old->page() >= 0) {
			old->cancelDrag();
			cl_edit_select_none(doc, old->page());
		}
	}
	if (Canvas* was = currentCanvas()) {
		if (was != target) was->cancelDrag();
		// Gates still on the pointer belong to their side's page: going to
		// the other side takes them back, as Escape does.
		if (was != target && paneOf(was) != paneOf(target)) cancelFloating();
	}
	current = index;
	pageSwitched();
}

void CircuitWindow::pageSwitched() {
	Canvas* front = currentCanvas();
	const int paneBefore = focusPane;
	// Tidy Up's preview is its page's: going to another page (the other
	// side, the next tab) keeps it, as any other key does, so its banner's
	// buttons don't follow you to a page it isn't on.
	if (front && cl_edit_tidy_active(doc) && front->pageKey() != tidyKey) {
		cl_edit_tidy_end(doc, true);
		edited();
	}
	if (front) {
		const int pane = paneOf(front);
		frontKeys[pane] = front->pageKey();
		focusPane = splitOpen() ? pane : 0;
		recentKeys.erase(std::remove(recentKeys.begin(), recentKeys.end(), front->pageKey()), recentKeys.end());
		recentKeys.insert(recentKeys.begin(), front->pageKey());
	}
	showFronts();
	statusDirty = true;
	selectionSignature.clear();
	if (front) {
		front->focus();
		if (!seenPages[front->pageKey()]) { seenPages[front->pageKey()] = true; appearStart = nowSeconds(); }
		front->redraw();
	}
	updateActions();
	updateTitle();
	updateTabLabels();
	redrawMiniMap();
	// The find bar and the banner go with the side you're in.
	if (focusPane != paneBefore) { layout(); redraw(); }
}

// A click in a side (or its strip): work there.
void CircuitWindow::activatePane(int pane) {
	if (!splitOpen()) pane = 0;
	Canvas* c = paneCanvas(pane);
	if (c == nullptr) return;
	if (c == currentCanvas()) { c->focus(); return; }
	for (int i = 0; i < (int)canvases.size(); i++)
		if (canvases[i] == c) showPage(i);
}

void CircuitWindow::canvasFocused(Canvas* c) {
	if (c == nullptr || c == currentCanvas() || !splitOpen() || c != paneCanvas(paneOf(c))) return;
	activatePane(paneOf(c));
}

void CircuitWindow::showAfterSplitClose(int pane, int at, bool wasCurrent, bool wasFront, uint64_t otherFront) {
	if (!splitOpen()) {
		// The split closed with it: the page left on screen stays in front.
		const int keep = cl_document_page_index(doc, otherFront);
		if (keep >= 0 && keep < (int)canvases.size()) current = keep;
	} else if (wasFront) {
		// Its side shows the next tab along there, else the one before (as
		// one strip does), not whatever is next in the document.
		const std::vector<int> row = panePages(pane);
		if (!row.empty()) {
			int next = row.back();
			for (int i : row) if (i >= at) { next = i; break; }
			frontKeys[pane] = canvases[next]->pageKey();
			if (wasCurrent) current = next;
		}
	}
	pageSwitched();
}

void CircuitWindow::closeTab(int index) {
	if (index < 0 || index >= (int)canvases.size()) return;
	const int p = canvases[index]->page();
	if (p >= 0) closePage(p);
}

void CircuitWindow::moveTab(int from, int to) {
	const int n = cl_document_page_count(doc);
	if (from < 0 || to < 0 || from >= n || to >= n || from == to) return;
	// A tab without a name of its own is called by its place ("Page 2"): pin
	// those names first, so moving a tab doesn't rename the others.
	for (int i = 0; i < n; i++) {
		const char* name = cl_document_page_name(doc, i);
		if (name == nullptr || *name == 0) cl_document_rename_page(doc, i, pageName(i).c_str());
	}
	cl_document_move_page(doc, from, to);
	changes++;
	SetTimer(hwnd, kAutosaveTimer, 2000, nullptr);   // saved a moment later, as any change is
	syncTabs();
	updateTitle();
}

void CircuitWindow::moveTabBy(int index, int delta) {
	if (index < 0 || index >= (int)canvases.size()) return;
	const std::vector<int> row = panePages(paneOf(canvases[index]));
	const int k = (int)(std::find(row.begin(), row.end(), index) - row.begin());
	if (k + delta < 0 || k + delta >= (int)row.size()) return;
	const uint64_t key = canvases[index]->pageKey();
	moveTab(index, row[k + delta]);
	const int now = cl_document_page_index(doc, key);
	if (now >= 0) showPage(now);
}

// A tab's own menu (the Mac's): Rename, the split's moves, moving it along
// (for a touchpad or a touch screen, where dragging it is awkward), Close.
void CircuitWindow::tabContextMenu(int index, POINT screen) {
	enum { RENAME = 1, OTHER_SIDE, OPEN_SPLIT, CLOSE_SPLIT, LEFT, RIGHT, CLOSE, NEW, REOPEN, CONNECT_ALL, DISCONNECT_ALL,
	       CONNECT_TO = 100 };   // + the other page's index
	const bool onTab = index >= 0 && index < (int)canvases.size();
	HMENU m = CreatePopupMenu();
	if (onTab) {
		showPage(index);
		const std::vector<int> row = panePages(paneOf(canvases[index]));
		const int k = (int)(std::find(row.begin(), row.end(), index) - row.begin());
		AppendMenuW(m, MF_STRING, RENAME, W("Re&name" + shortcuts::menuKeys(CMD_RENAME_TAB)).c_str());
		if (splitOpen()) {
			AppendMenuW(m, MF_STRING, OTHER_SIDE, L"Move to the &Other Side");
			AppendMenuW(m, MF_STRING, CLOSE_SPLIT, W("Close &Split View" + shortcuts::menuKeys(CMD_CLOSE_SPLIT)).c_str());
		} else {
			AppendMenuW(m, MF_STRING, OPEN_SPLIT, L"Open in &Split View");
		}
		AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
		AppendMenuW(m, MF_STRING | (k > 0 ? 0 : MF_GRAYED), LEFT, L"Move &Left");
		AppendMenuW(m, MF_STRING | (k + 1 < (int)row.size() ? 0 : MF_GRAYED), RIGHT, L"Move Ri&ght");
		const int pageCount = cl_document_page_count(doc);
		if (pageCount > 1) {
			// A checklist: the pages this one's TO/FROM links reach.
			AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
			HMENU to = CreatePopupMenu();
			for (int j = 0; j < pageCount; j++)
				if (j != index)
					AppendMenuW(to, MF_STRING | (cl_pages_linked(doc, index, j) ? MF_CHECKED : 0), CONNECT_TO + j, W(pageName(j)).c_str());
			AppendMenuW(to, MF_SEPARATOR, 0, nullptr);
			AppendMenuW(to, MF_STRING | (commandEnabled(CMD_CONNECT_ALL_PAGES) ? 0 : MF_GRAYED), CONNECT_ALL, L"Connect &All Pages");
			AppendMenuW(to, MF_STRING | (commandEnabled(CMD_DISCONNECT_ALL_PAGES) ? 0 : MF_GRAYED), DISCONNECT_ALL, L"&Disconnect All Pages");
			AppendMenuW(m, MF_POPUP, (UINT_PTR)to, L"Connect &to");
		}
		AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
		AppendMenuW(m, MF_STRING | (pageCount > 1 ? 0 : MF_GRAYED), CLOSE, W("&Close Tab" + shortcuts::menuKeys(CMD_CLOSE_TAB)).c_str());
	} else {
		AppendMenuW(m, MF_STRING, NEW, W("&New Tab" + shortcuts::menuKeys(CMD_NEW_TAB)).c_str());
		AppendMenuW(m, MF_STRING | (cl_edit_undo_is_close_page(doc) ? 0 : MF_GRAYED), REOPEN,
		            W("&Reopen Closed Tab" + shortcuts::menuKeys(CMD_REOPEN_TAB)).c_str());
		if (splitOpen()) AppendMenuW(m, MF_STRING, CLOSE_SPLIT, W("Close &Split View" + shortcuts::menuKeys(CMD_CLOSE_SPLIT)).c_str());
	}
	const int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, hwnd, nullptr);
	DestroyMenu(m);
	if (onTab && index >= (int)canvases.size()) return;
	switch (cmd) {
	case RENAME: renamePage(index); break;
	case OTHER_SIDE: movePageToPane(index, 1 - paneOf(canvases[index])); break;
	case OPEN_SPLIT: splitWith(index, true); break;
	case CLOSE_SPLIT: closeSplit(); break;
	case LEFT: moveTabBy(index, -1); break;
	case RIGHT: moveTabBy(index, 1); break;
	case CLOSE: closePage(index); break;
	case NEW: newPage(); break;
	case REOPEN: reopenPage(); break;
	case CONNECT_ALL: connectAllPages(); break;
	case DISCONNECT_ALL: disconnectAllPages(); break;
	default:
		if (onTab && cmd >= CONNECT_TO && cmd - CONNECT_TO < cl_document_page_count(doc))
			setPagesLinked(index, cmd - CONNECT_TO, !cl_pages_linked(doc, index, cmd - CONNECT_TO));
		break;
	}
}

// ---- Page links (docs/PAGE-LINKS.md) ----------------------------------------------

void CircuitWindow::connectAllPages() {
	if (!cl_pages_connect_all(doc)) return;
	edited();
	note("Every page's links connect now.");
}

void CircuitWindow::disconnectAllPages() {
	if (!cl_pages_disconnect_all(doc)) return;
	edited();
	note("Each page's links stay on that page now.");
}

void CircuitWindow::setPagesLinked(int page, int other, bool on) {
	const int n = cl_document_page_count(doc);
	if (page == other || page < 0 || page >= n || other < 0 || other >= n) return;
	std::unique_ptr<bool[]> with(new bool[n]);
	for (int j = 0; j < n; j++) with[j] = j != page && cl_pages_linked(doc, page, j);
	with[other] = on;
	if (cl_page_connect_to(doc, page, with.get(), n)) edited();
}

// Split View from the menu or keys: the tab used most recently beside the
// one in front, or a new tab if it's the only one. Again: closes it.
void CircuitWindow::toggleSplit() {
	if (splitOpen()) { closeSplit(); return; }
	const int front = currentPage();
	int partner = -1;
	for (uint64_t key : recentKeys) {
		const int i = cl_document_page_index(doc, key);
		if (i >= 0 && i != front) { partner = i; break; }
	}
	if (partner < 0) for (int i = 0; i < (int)canvases.size(); i++) if (i != front) { partner = i; break; }
	if (partner < 0) {
		newPage();
		partner = cl_document_page_count(doc) - 1;
		showPage(front);
	}
	splitWith(partner, true);
}

// Split the view with `page` on one side (the wx app's SplitWith). The first
// side can't be left empty: taking its last tab gives it a new one.
void CircuitWindow::splitWith(int page, bool onRight) {
	if (splitOpen() || page < 0 || page >= (int)canvases.size()) return;
	if (cl_document_page_count(doc) < 2) {
		newPage();
		page = 0;
	}
	const uint64_t key = canvases[page]->pageKey();
	sideFirst = !onRight;
	sideKeys = { key };
	splitAt = 0.5;
	syncTabs();
	showPage(cl_document_page_index(doc, key));
	note("Split view. Drag tabs between the two sides; the split closes when a side runs out.");
	// Each side fits its page in its half.
	for (int pane = 0; pane < 2; pane++) if (Canvas* c = paneCanvas(pane)) c->zoomToFit(true);
}

void CircuitWindow::movePageToPane(int page, int pane) {
	if (!splitOpen() || page < 0 || page >= (int)canvases.size()) return;
	const uint64_t key = canvases[page]->pageKey();
	if (pane == 1) sideKeys.insert(key);
	else sideKeys.erase(key);
	syncTabs();
	const int now = cl_document_page_index(doc, key);
	if (now >= 0) showPage(now);
	if (Canvas* c = currentCanvas()) c->focus();
}

// One strip again, with every tab; the side you were in stays in front.
void CircuitWindow::closeSplit() {
	if (!splitOpen()) return;
	const int keepFront = shownPage(focusPane);
	sideKeys.clear();
	focusPane = 0;
	syncTabs();
	if (keepFront >= 0) showPage(keepFront);
	showDropHint(DropHint());
}

void CircuitWindow::switchPane() {
	if (splitOpen()) activatePane(1 - focusPane);
}

// Where a tab held at a point would go: half the area to split it (no split
// yet), or the other side to move it there.
CircuitWindow::DropHint CircuitWindow::dropHintAt(int fromPane, POINT screen) const {
	DropHint h;
	POINT p = screen;
	ScreenToClient(hwnd, &p);
	RECT rc;
	GetClientRect(hwnd, &rc);
	if (p.x < areaLeft || p.x >= areaRight || p.y < areaTop || p.y >= areaBottom) return h;
	if (splitOpen()) {
		const int other = 1 - fromPane;
		if (PtInRect(&paneRects[other], p)) { h.kind = 2; h.side = other; }
		return h;
	}
	if (fromPane != 0 || canvases.empty()) return h;
	const int tabH = (int)std::lround(TabStrip::stripHeight() * dpi / 96.0);
	if (p.y < areaTop + tabH + scaled(12, dpi)) return h;
	h.kind = 1;
	h.side = p.x < (areaLeft + areaRight) / 2 ? -1 : 1;
	return h;
}

double CircuitWindow::hintAlpha() const {
	if (hintStart < 0) return hintTo;
	return hintFrom + (hintTo - hintFrom) * std::min(1.0, (nowSeconds() - hintStart) / kHintFadeTime);
}

void CircuitWindow::showDropHint(const DropHint& h) {
	if (h == hint) return;
	const double from = hintAlpha();
	hint = h;
	if (h.kind != 0) hintShown = h;
	hintFrom = from;
	hintTo = h.kind != 0 ? 1 : 0;
	hintStart = reduceMotion() ? -1 : nowSeconds();
	paintHint(hintAlpha());
}

// "Drop to split here" (or move), over the canvases: a window of its own
// that the pointer passes through, drawn see-through at the given strength.
void CircuitWindow::paintHint(double alpha) {
	if (alpha <= 0.004 || hintShown.kind == 0) {
		if (hintWindow) ShowWindow(hintWindow, SW_HIDE);
		return;
	}
	RECT rc;
	GetClientRect(hwnd, &rc);
	const int tabH = (int)std::lround(TabStrip::stripHeight() * dpi / 96.0);
	RECT r = paneRects[hintShown.side == 1 ? 1 : 0];
	if (hintShown.kind == 1) {
		const int mid = (areaLeft + areaRight) / 2;
		r = hintShown.side < 0 ? RECT{ areaLeft, areaTop + tabH, mid, areaBottom } : RECT{ mid, areaTop + tabH, areaRight, areaBottom };
	}
	const int w = r.right - r.left, h = r.bottom - r.top;
	if (w <= 0 || h <= 0) return;
	if (hintWindow == nullptr)
		hintWindow = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, hintClass(), L"", WS_POPUP,
		                             0, 0, 1, 1, hwnd, nullptr, appInstance(), nullptr);
	if (hintWindow == nullptr) return;
	POINT at = { r.left, r.top };
	ClientToScreen(hwnd, &at);
	HDC screen = GetDC(nullptr);
	HDC mem = CreateCompatibleDC(screen);
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof bi.bmiHeader;
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void* bits = nullptr;
	if (HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0)) {
		HGDIOBJ old = SelectObject(mem, dib);
		const float s = dpi / 96.0f;
		const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
			D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * s, 96 * s);
		ID2D1DCRenderTarget* rt = nullptr;
		RECT all = { 0, 0, w, h };
		if (SUCCEEDED(d2dFactory()->CreateDCRenderTarget(&props, &rt)) && SUCCEEDED(rt->BindDC(mem, &all))) {
			rt->BeginDraw();
			rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
			rt->Clear(D2D1::ColorF(0, 0, 0, 0));
			const D2D1_COLOR_F accent = chrome().accent();
			const D2D1_RECT_F box = D2D1::RectF(6, 6, w / s - 6, h / s - 6);
			fillRound(rt, box, 14, withAlpha(accent, 0.18f));
			strokeRound(rt, box, 14, accent, 2);
			drawText(rt, hintShown.kind == 2 ? "Drop to move here" : "Drop to split here", box, 13, accent, TextAlign::Center, true);
			rt->EndDraw();
		}
		if (rt) rt->Release();
		POINT src = { 0, 0 };
		SIZE size = { w, h };
		BLENDFUNCTION blend = { AC_SRC_OVER, 0, (BYTE)std::lround(255 * std::min(1.0, alpha)), AC_SRC_ALPHA };
		UpdateLayeredWindow(hintWindow, screen, &at, &size, mem, &src, 0, &blend, ULW_ALPHA);
		SelectObject(mem, old);
		DeleteObject(dib);
	}
	DeleteDC(mem);
	ReleaseDC(nullptr, screen);
	if (!IsWindowVisible(hintWindow)) ShowWindow(hintWindow, SW_SHOWNOACTIVATE);
}

void CircuitWindow::tabDropped(int page, const DropHint& h) {
	showDropHint(DropHint());
	if (h.kind == 2) movePageToPane(page, h.side);
	else if (h.kind == 1) splitWith(page, h.side > 0);
}

// ---- Focus mode --------------------------------------------------------------------
// The Mac's: the toolbar and the side panel slide away, and the tab strips
// become the window's top row (it drags by them, with its buttons there).

void CircuitWindow::toggleFocusMode() {
	// One still sliding ends first, where it was going.
	if (focusSlide) stepFocusSlide(true);
	focusOn = !focusOn;
	toolbar->setMaximizeHot(false, false);
	for (TabStrip* t : strips) t->setMaximizeHot(false, false);
	// The bars slide (away, or in); with Windows' animations off (or no
	// window on the screen yet) it's all at once.
	if ((gFocusSlideAlways || !reduceMotion()) && IsWindowVisible(hwnd) && !IsIconic(hwnd)) startFocusSlide(focusOn);
	else setFocusShape(focusOn);
	updateActions();
	if (focusOn)
		note("Focus mode. " + shortcuts::keysFor(CMD_FOCUS_MODE, "View \u25B8 Focus Mode (Alt opens the menus)") +
		     " brings the toolbar and the side panel back.");
	if (Canvas* c = currentCanvas()) c->focus();
}

// The window laid out in focus mode's shape, or not: the Actions rail folded
// to its tab (and as it was, after), the tabs the title row, the toolbar and
// the side panel away.
void CircuitWindow::setFocusShape(bool on) {
	focusShape = on;
	if (rail) rail->setFocus(on);
	for (TabStrip* t : strips) t->setTitleRow(on);
	ShowWindow(toolbar->widget(), on ? SW_HIDE : SW_SHOWNA);
	ShowWindow(paletteHost, !on && prefs().showPalette ? SW_SHOWNA : SW_HIDE);
	layout();
}

// Where things are, as laid out now (client pixels), for the slide.
CircuitWindow::FocusLayout CircuitWindow::focusLayoutNow() const {
	FocusLayout l;
	RECT rc;
	GetClientRect(hwnd, &rc);
	l.width = rc.right;
	l.barH = focusShape ? 0 : toolbarHeight();
	l.tabH = (int)std::lround(TabStrip::stripHeight() * dpi / 96.0);
	l.areaLeft = areaLeft;
	l.areaRight = areaRight;
	l.contentBottom = contentBottom;
	l.scopeY = scopeY;
	l.splitX = splitX;
	l.railTop = rail ? railTop : l.barH;
	l.split = splitOpen();
	l.miniTop = contentBottom;
	if (HWND map = miniMap ? miniMap->widget() : nullptr; map && IsWindowVisible(map)) {
		RECT r;
		GetWindowRect(map, &r);
		MapWindowPoints(nullptr, hwnd, (POINT*)&r, 2);
		if (r.top > areaTop && r.top < contentBottom) l.miniTop = r.top;
	}
	for (int pane = 0; pane < 2; pane++) {
		l.panes[pane] = paneRects[pane];
		l.views[pane] = paneCanvas(pane);
	}
	return l;
}

// Focus mode's slide begins (focusOn is already its new value): the window
// is laid out once in focus mode's shape, and pictures of the bars move over
// it, away (`entering`) or in.
void CircuitWindow::startFocusSlide(bool entering) {
	const double began = nowSeconds();
	double stageAt = began;
	std::string stages;   // how long each part of starting took (--focus-frames)
	auto stage = [&](const char* name) {
		const double now = nowSeconds();
		stages += strf("%s%s %.1f", stages.empty() ? "" : ", ", name, (now - stageAt) * 1000);
		stageAt = now;
	};
	auto paintNow = [&] { RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW); };
	RECT client;
	GetClientRect(hwnd, &client);
	std::unique_ptr<FocusSlide> s(new FocusSlide());
	s->entering = entering;
	s->seconds = kSlideTime * gFocusSlideScale;
	// What's on the screen, held over the window while it changes under it.
	std::unique_ptr<slide::Pictures> still;
	int stillPiece = -1;
	FocusLayout bars;   // with the toolbar and the side panel
	if (entering) {
		// The window as it is: the bars' pictures, and the still.
		s->pics.reset(new slide::Pictures(hwnd));
		if (!s->pics->ok()) {
			setFocusShape(true);
			return;
		}
		bars = focusLayoutNow();
		stillPiece = s->pics->add(client);
		s->pics->place(stillPiece, 0, 0);
		stage("picture");
		DwmFlush();
		stage("still shown");
	} else {
		// Laid out with the bars for their pictures, under a still of focus
		// mode, then back in focus mode's shape for them to slide in over.
		still.reset(new slide::Pictures(hwnd, true));
		if (still->ok()) {
			still->place(still->add(client), 0, 0);
			DwmFlush();
		}
		stage("still shown");
		setFocusShape(false);
		paintNow();
		stage("laid out with the bars");
		s->pics.reset(new slide::Pictures(hwnd));
		stage("picture");
		if (!s->pics->ok()) return;   // no slide: it's back as it is
		bars = focusLayoutNow();
	}
	setFocusShape(true);
	const FocusLayout away = focusLayoutNow();
	stage("laid out");

	auto add = [&](const RECT& src, POINT to) {
		FocusSlide::Move m;
		m.piece = s->pics->add(src);
		m.away = to;
		s->moves.push_back(m);
	};
	const int W = bars.width;
	// The tab row's own colour the whole way across, under everything.
	{
		const Chrome c = chrome();
		FocusSlide::Move m;
		m.piece = s->pics->addSolid({ 0, bars.barH, W, bars.barH + bars.tabH }, c.gdi(c.tabBar()));
		m.away = { 0, -bars.barH };
		m.tabs = true;
		s->moves.push_back(m);
	}
	// What's beside the sides grows taller as the toolbar goes, its foot
	// where it is (the panel's map): a copy moving only sideways, and over
	// it all but the foot going up with the toolbar too.
	auto addSide = [&](LONG left, LONG right, LONG dx) {
		add({ left, bars.barH, right, bars.contentBottom }, { dx, 0 });
		add({ left, bars.barH, right, bars.miniTop }, { dx, -bars.barH });
	};
	// The toolbar, up and out.
	add({ 0, 0, W, bars.barH }, { 0, -bars.barH });
	// The side panel on the left (and its line): out to the left, and up with the toolbar.
	if (bars.areaLeft > 0) addSide(0, bars.areaLeft, -bars.areaLeft);
	// Right of the sides (the side panel there, the notes, the Actions
	// rail): out to the right; or when it's just the rail's tab, up to its
	// place under the tabs.
	if (bars.areaRight < W) {
		if (bars.areaRight == away.areaRight)
			add({ bars.areaRight, bars.barH, W, bars.contentBottom }, { 0, away.railTop - bars.railTop });
		else addSide(bars.areaRight, W, W - bars.areaRight);
	}
	// The oscilloscope, along with the sides.
	if (bars.scopeY >= 0 && away.scopeY >= 0)
		add({ bars.areaLeft, bars.scopeY, bars.areaRight, bars.contentBottom }, { away.areaLeft - bars.areaLeft, away.scopeY - bars.scopeY });
	// Each side's tabs, up to the top row; in a split, each side's circuit
	// too, its middle to its new middle, shown only inside its side as that
	// grows (one side's circuit mustn't spill over the other's).
	for (int pane = 0; pane < (bars.split ? 2 : 1); pane++) {
		const RECT& a = bars.panes[pane];
		const RECT& b = away.panes[pane];
		const int lineA = bars.split && a.right == bars.splitX ? 1 : 0, lineB = away.split && b.right == away.splitX ? 1 : 0;
		add({ a.left, a.top, a.right + lineA, a.top + bars.tabH }, { b.left - a.left, b.top - a.top });
		s->moves.back().tabs = true;
		const double ax = (a.left + a.right) / 2.0, ay = (a.top + bars.tabH + a.bottom) / 2.0;
		const double bx = (b.left + b.right) / 2.0, by = (b.top + away.tabH + b.bottom) / 2.0;
		if (bars.split) {
			FocusSlide::Move m;
			m.clipIn = { a.left, a.top + bars.tabH, a.right + lineA, a.bottom };
			m.clipAway = { b.left, b.top + away.tabH, b.right + lineB, b.bottom };
			m.piece = s->pics->add(m.clipIn);
			m.away = { (LONG)std::lround(bx - ax), (LONG)std::lround(by - ay) };
			m.clipped = true;
			s->moves.push_back(m);
		}
		if (bars.views[pane] && bars.views[pane] == away.views[pane]) {
			s->views[pane] = away.views[pane];
			s->shiftX[pane] = ax - bx;
			s->shiftY[pane] = ay - by;
		}
	}
	// The first frame, drawn, then the still out of the way.
	s->apply(entering ? 1 : 0, canvases);
	RedrawWindow(hwnd, nullptr, nullptr, RDW_ALLCHILDREN | RDW_UPDATENOW);   // what the layout left to draw
	stage("first frame");
	DwmFlush();
	stage("shown");
	if (stillPiece >= 0) s->pics->hide(stillPiece);
	still.reset();
	s->start = nowSeconds();
	s->frames = 0;
	s->lastFrame = -1;
	s->longestGap = 0;
	s->viewTime = s->pictureTime = s->waitTime = 0;
	gLastSlideStages = stages;
	gLastSlideSetup = s->start - began;
	focusSlide = s.release();
	PostMessageW(hwnd, kSlideFrame, 0, 0);
}

// A frame of focus mode's slide (the clock calls it); `finish`: its end, now.
void CircuitWindow::stepFocusSlide(bool finish) {
	FocusSlide* s = focusSlide;
	if (s == nullptr) return;
	const double t = finish ? 1 : (nowSeconds() - s->start) / s->seconds;
	if (t < 1) {
		const double e = easeInOut(t);
		s->apply(s->entering ? 1 - e : e, canvases);
		return;
	}
	// The end: the window as it's laid out, drawn under the pictures, then
	// they go.
	focusSlide = nullptr;
	gLastSlideFrames = s->frames;
	gLastSlideGap = s->longestGap;
	const double each = 1000.0 / std::max(1, s->frames);
	gLastSlideTimes = strf("circuit %.1f, pictures %.1f, waiting %.1f", s->viewTime * each, s->pictureTime * each, s->waitTime * each);
	s->unshift(canvases);
	if (!s->entering) setFocusShape(false);
	RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
	DwmFlush();
	delete s;
}

// Focus mode's slide and the drop hint's fade, a frame at a time (the clock
// calls it).
void CircuitWindow::stepAnimations() {
	if (focusSlide) stepFocusSlide(false);
	if (hintStart >= 0) {
		// Done: drawn at its end (gone, or fully there), not a frame short.
		if (nowSeconds() - hintStart >= kHintFadeTime) hintStart = -1;
		paintHint(hintAlpha());
	}
}

void CircuitWindow::setMaximizeHot(bool isHot, bool isPressed) {
	if (focusOn) { if (TabStrip* t = rightStrip()) t->setMaximizeHot(isHot, isPressed); }
	else if (toolbar) toolbar->setMaximizeHot(isHot, isPressed);
}

// ---- The clock -------------------------------------------------------------------

void CircuitWindow::tick() {
	const double t = nowSeconds();
	const double elapsed = (t - lastTick) * 1000.0;   // ms
	lastTick = t;
	// Each side's camera eases on its own.
	for (int pane = 0; pane < 2; pane++) if (Canvas* c = paneCanvas(pane)) c->stepAnimation();
	stepAnimations();
	if (rail) rail->tick(t);
	// The opening card: the circuit fades up as it lifts away.
	if (openingAt >= 0) {
		const double ot = t - openingAt;
		if (ot >= 0.58 && !openingRevealed) { openingRevealed = true; appearStart = t; }
		if (ot >= 0.88) openingAt = -1;
		redraw();
	}
	// Fades in progress (a new selection's halo, a page appearing, the drag box).
	if (since(selectionChangedAt) < kSelectionFadeTime || since(appearStart) < kAppearTime ||
	    (hasDragFade && since(dragFadeStart) < kDragFadeTime))
		redraw();
	if (hasDragFade && since(dragFadeStart) >= kDragFadeTime) { hasDragFade = false; redraw(); }

	// Simulation View's dashes march at the simulation's speed: 40 points a
	// second at 25 ms a step, faster as steps get shorter.
	if (simViewOn && isRunning) {
		const int ms = std::max(1, cl_document_step_ms(doc));
		const double pps = std::min(240.0, std::max(8.0, 40 * std::sqrt(25.0 / ms)));
		phase += std::min(0.05, elapsed / 1000) * pps;
		redraw();
	}
	if (isRunning) {
		const int r = cl_document_tick(doc, elapsed);
		// Redraw only when a step changed something that shows: a running
		// circuit with nothing moving costs next to nothing.
		if (r & CL_TICK_SHOWN) redraw();
		// The oscilloscope's traces grow with every step, changes or not.
		if ((r & CL_TICK_CHANGED) && scope && scope->visible() && (t - lastScope) > 1.0 / 15) {
			lastScope = t;
			scope->update();
		}
		if (r & CL_TICK_PAUSED) { isRunning = false; updateRunUI(); note("A part paused the simulation."); }
	}
	if (statusDirty && (t - lastStatus) > 0.1) { statusDirty = false; lastStatus = t; updateStatus(); }
	if (statusBar && statusBar->tick()) layout();
	if ((t - lastTitle) > 0.5) { lastTitle = t; updateTitle(); }
	// A recovery copy of unsaved work, at most every 20 seconds.
	if (changes != changesAtRecovery && (t - lastRecovery) > 20) writeRecovery();
}

double CircuitWindow::selectionFade() const {
	return std::min(1.0, std::max(0.0, since(selectionChangedAt) / kSelectionFadeTime));
}

double CircuitWindow::appearProgress() const {
	const double t = std::min(1.0, std::max(0.0, since(appearStart) / kAppearTime));
	return 1 - std::pow(1 - t, 3);
}

bool CircuitWindow::dragFadeBox(double& l, double& b, double& r, double& t, double& alpha) const {
	if (!hasDragFade) return false;
	l = fadeL; b = fadeB; r = fadeR; t = fadeT;
	alpha = std::max(0.0, 1 - since(dragFadeStart) / kDragFadeTime);
	return true;
}

void CircuitWindow::fadeOutDragBox(double l, double b, double r, double t) {
	fadeL = l; fadeB = b; fadeR = r; fadeT = t;
	hasDragFade = true;
	dragFadeStart = nowSeconds();
}

// ---- State shown around the canvas -------------------------------------------------

void CircuitWindow::redraw() {
	// Both sides of a split show the same circuit running.
	for (int pane = 0; pane < 2; pane++) if (Canvas* c = paneCanvas(pane)) c->redraw();
	if (Canvas* c = currentCanvas()) if (c != paneCanvas(focusPane)) c->redraw();
}

void CircuitWindow::redrawMiniMap() {
	if (miniMap) miniMap->queueDraw();
}

void CircuitWindow::pointerMoved(double wx, double wy) {
	pointerX = wx;
	pointerY = wy;
	statusDirty = true;
}

void CircuitWindow::selectionChanged() {
	// A new selection's halo fades in; clicking what's already selected
	// doesn't restart it.
	const int p = currentPage();
	const std::string sig = strf("%d/%d/%ld", cl_edit_selected_gate_count(doc, p), cl_edit_selected_wire_count(doc, p),
	                             cl_edit_single_gate(doc, p));
	if (sig != selectionSignature) {
		selectionSignature = sig;
		if (sig != "0/0/-1") selectionChangedAt = nowSeconds();
		updateActions();
	}
	statusDirty = true;
}

void CircuitWindow::noteInput() {
	FILETIME ft;
	GetSystemTimeAsFileTime(&ft);
	ULARGE_INTEGER u;
	u.LowPart = ft.dwLowDateTime;
	u.HighPart = ft.dwHighDateTime;
	lastInputAt = (int64_t)((u.QuadPart - 116444736000000000ULL) / 10000);
}

bool CircuitWindow::busyEditing() const {
	Canvas* c = currentCanvas();
	return (c && c->isDragging()) || isFloating() || tidyActive() || cl_edit_is_connecting(doc);
}

void CircuitWindow::edited() {
	noteInput();
	changes++;
	// Saving as you go: a couple of seconds after the last change.
	SetTimer(hwnd, kAutosaveTimer, 2000, nullptr);
	if (cl_document_page_count(doc) != lastPageCount) syncTabs();
	redraw();
	selectionChanged();
	updateActions();
	updateTitle();
	updateBanner();
	updateTabLabels();
	statusDirty = true;
	if (findBar && findBar->isOpen()) findBar->run(false);
}

// In the status bar, as the Mac's notes are.
void CircuitWindow::note(const std::string& text) {
	if (statusBar) statusBar->note(text);
}

void CircuitWindow::lockNudge() {
	if (simViewOn) note("Leave Simulation View (Escape) to edit.");
	else note("The circuit is locked. Unlock it (Simulate > Lock) to edit.");
	MessageBeep(MB_OK);
}

std::string CircuitWindow::displayName() const {
	library::Item it;
	if (library::itemFor(path, it)) return it.name;
	if (!recoveredName.empty()) return recoveredName;
	if (!path.empty()) return baseName(path);
	return "Untitled";
}

void CircuitWindow::markRecovered(const std::string& name) {
	recoveredName = name;
	forceDirty = true;
	changes++;
	updateTitle();
	note("Brought back from the copy kept when CedarLogic closed. Save it to keep it.");
}

void CircuitWindow::writeRecovery() {
	lastRecovery = nowSeconds();
	changesAtRecovery = changes;
	if (!isDirty()) { recovery::remove(recoveryBase); return; }
	// Writing the text marks the engine's copy saved; it isn't, so say so.
	const std::string text = cl_document_save_text(doc);
	forceDirty = true;
	if (recoveryBase.empty()) recoveryBase = recovery::newBase();
	recovery::write(recoveryBase, text, path, displayName());
}

bool CircuitWindow::isDirty() const { return forceDirty || cl_document_is_edited(doc) || cl_edit_tidy_active(doc); }

bool CircuitWindow::isPristine() const {
	if (!path.empty() || isDirty() || cl_document_page_count(doc) != 1) return false;
	return cl_document_gate_count(doc, 0) == 0 && !cl_edit_can_undo(doc);
}

void CircuitWindow::updateTitle() {
	std::string t = displayName();
	if (isDirty()) t = "*" + t;
	if (cl_document_page_count(doc) > 1) t += " - " + pageName(currentPage());
	t += " — " CL_APP_NAME;
	setWindowText(hwnd, t);
}

void CircuitWindow::updateStatus() {
	if (statusBar) statusBar->update();
	if (toolbar) toolbar->redraw();   // the zoom readout
}

bool CircuitWindow::hasSelection() const {
	const int p = currentPage();
	return cl_edit_selected_gate_count(doc, p) + cl_edit_selected_wire_count(doc, p) > 0;
}

bool CircuitWindow::commandEnabled(int command) const {
	const bool edit = canEdit();
	const bool sel = hasSelection();
	switch (command) {
	case CMD_UNDO: return cl_edit_can_undo(doc) && !simViewOn;
	case CMD_REDO: return cl_edit_can_redo(doc) && !simViewOn;
	// From the rail or the menu, outside Simulation View: into it with the lights covered.
	case CMD_PREDICT: return simViewOn || predict.on || !predictLights().empty();
	case CMD_REVEAL: return simViewOn && predict.on;
	case CMD_PLAY_INTRO: return splash::canPlayIntroNow();
	case CMD_CUT: return edit && sel;
	case CMD_COPY: return sel;
	case CMD_DUPLICATE: return edit && sel;
	case CMD_DELETE: return edit && sel;
	case CMD_ROTATE: return edit && cl_edit_selected_gate_count(doc, currentPage()) > 0;
	case CMD_LOCK_IN_PLACE: case CMD_LOCK_PARTS: case CMD_UNLOCK_PARTS: return cl_edit_selected_gate_count(doc, currentPage()) > 0;
	case CMD_UNLOCK_ALL_PARTS: return cl_document_locked_count(doc) > 0;
	case CMD_CONNECT_ALL_PAGES: return cl_document_page_count(doc) > 1 && !cl_pages_all_linked(doc);
	case CMD_DISCONNECT_ALL_PAGES: return cl_document_page_count(doc) > 1 && !cl_pages_none_linked(doc);
	case CMD_GATE_SETTINGS: return cl_edit_single_gate(doc, currentPage()) >= 0;
	case CMD_PART_COLOR_DEFAULT: case CMD_PART_COLOR_CUSTOM: return edit && cl_edit_selected_gate_count(doc, currentPage()) > 0;
	case CMD_PART_COLOR_SAME_TYPE: {
		const long g = cl_edit_single_gate(doc, currentPage());
		return edit && g >= 0 && cl_document_count_same_type(doc, currentPage(), g) > 1;
	}
	case CMD_REOPEN_TAB: return cl_edit_undo_is_close_page(doc);
	case CMD_CLEAR_DRAWING: return pageHasInk() && !pageInkReadOnly();
	case CMD_INK_WIDTH: case CMD_INK_WIDTH + 1: case CMD_INK_WIDTH_LAST: return ink::tool() != ink::Eraser;
	case CMD_SWITCH_PANE: case CMD_CLOSE_SPLIT: return splitOpen();
	case CMD_CATEGORY_UP: case CMD_CATEGORY_DOWN:
		return palette && sidepanel::canMove(palette->shownLibraryCategory(), command == CMD_CATEGORY_UP ? -1 : 1);
	case CMD_CATEGORY_RESET: return !sidepanel::isDefaultOrder();
	case CMD_PASTE: case CMD_ADD_GATE: case CMD_STRAIGHTEN: case CMD_CONNECT_NEARBY:
	case CMD_TIDY: case CMD_TIDY_LAYOUT: case CMD_TIDY_FLOW: case CMD_TIDY_OTHER:
		return edit;
	default:
		if (command >= CMD_PART_COLOR && command <= CMD_PART_COLOR_LAST) return edit && cl_edit_selected_gate_count(doc, currentPage()) > 0;
		return true;
	}
}

int CircuitWindow::commandChecked(int command) const {
	switch (command) {
	case CMD_RUNNING: return isRunning;
	case CMD_SIM_VIEW: return simViewOn;
	case CMD_LOCK: return lockedOn;
	case CMD_DARK: return prefs().dark;
	case CMD_PALETTE: return prefs().showPalette;
	case CMD_SORT_DEFAULT: case CMD_SORT_NAME: case CMD_SORT_INPUTS: return prefs().paletteSort == command - CMD_SORT_DEFAULT;
	case CMD_PANEL_LEFT: return !prefs().paletteRight;
	case CMD_PANEL_RIGHT: return prefs().paletteRight;
	case CMD_PARTS_ALL: case CMD_PARTS_NAND: case CMD_PARTS_NOR: return prefs().paletteParts == command - CMD_PARTS_ALL;
	case CMD_FOCUS_MODE: return focusOn;
	case CMD_SPLIT_VIEW: return splitOpen();
	case CMD_STATUS_BAR: return prefs().showStatus;
	case CMD_SHOW_GRID: return prefs().showGrid;
	case CMD_WIRE_DOTS: return prefs().wireDots;
	case CMD_PROJECTOR: return prefs().projector;
	case CMD_PREDICT: return predict.on;
	case CMD_INK_PEN: case CMD_INK_HIGHLIGHTER: case CMD_INK_ERASER: return drawOn && ink::tool() == command - CMD_INK_PEN;
	case CMD_INK_WIDTH: case CMD_INK_WIDTH + 1: case CMD_INK_WIDTH_LAST: return ink::tool() != ink::Eraser && ink::widthIndex() == command - CMD_INK_WIDTH;
	default: break;
	}
	// The selection's colour: Default, the ready-made one it is, or Custom...
	// (none when the parts differ).
	if (command == CMD_PART_COLOR_DEFAULT || command == CMD_PART_COLOR_CUSTOM || (command >= CMD_PART_COLOR && command <= CMD_PART_COLOR_LAST)) {
		partcolor::Rgb c;
		const int state = cl_edit_selection_color(doc, currentPage(), &c.r, &c.g, &c.b);
		const int preset = state == CL_COLOR_OWN ? partcolor::presetOf(c) : -2;
		if (command == CMD_PART_COLOR_DEFAULT) return state == CL_COLOR_DEFAULT;
		if (command == CMD_PART_COLOR_CUSTOM) return state == CL_COLOR_OWN && preset < 0;
		return state == CL_COLOR_OWN && preset == command - CMD_PART_COLOR;
	}
	return -1;
}

void CircuitWindow::updateMenu(HMENU menu) {
	if (menu == windowMenu) rebuildWindowList();
	if (menu == colorMenu) fillColorMenu(menu, colorSwatches);
	// Circuit > Colour: only with parts selected that can change.
	if (menu == circuitMenu)
		for (int i = 0; i < GetMenuItemCount(menu); i++)
			if (GetSubMenu(menu, i) == colorMenu)
				EnableMenuItem(menu, i, MF_BYPOSITION | (commandEnabled(CMD_PART_COLOR_DEFAULT) ? MF_ENABLED : MF_GRAYED));
	shortcuts::relabel(menu);   // the keys each command has now (Settings > Shortcuts)
	const int n = GetMenuItemCount(menu);
	for (int i = 0; i < n; i++) {
		const UINT id = GetMenuItemID(menu, i);
		// A popup of its own (a tab's menu, the oscilloscope's) numbers its
		// items from 1 and greys them itself: only commands are looked at
		// (not the recent circuits or the open windows either).
		if (id == (UINT)-1 || id < CMD_NEW || id >= CMD_RECENT) continue;
		if (id == CMD_START_MENU)
			ModifyMenuW(menu, i, MF_BYPOSITION | MF_STRING, id, W(integration::menuLabel() + shortcuts::menuKeys(CMD_START_MENU)).c_str());
		if (id == CMD_LOCK_IN_PLACE)
			ModifyMenuW(menu, i, MF_BYPOSITION | MF_STRING, id,
			            W((lockMenuUnlocks() ? unlockPartsTitle() : std::string("&Lock in Place")) + shortcuts::menuKeys(CMD_LOCK_IN_PLACE)).c_str());
		if (id == CMD_DRAW)
			ModifyMenuW(menu, i, MF_BYPOSITION | MF_STRING, id,
			            W(std::string(drawOn ? "Done Dra&wing" : "Dra&w on the Circuit") + shortcuts::menuKeys(CMD_DRAW)).c_str());
		// Tidy Up's key is on the way it goes (Settings > Canvas).
		if (id == CMD_TIDY_LAYOUT || id == CMD_TIDY_FLOW)
			ModifyMenuW(menu, i, MF_BYPOSITION | MF_STRING, id,
			            W(std::string(id == CMD_TIDY_FLOW ? "Tidy Up: &Full Rearrange" : "T&idy Up: Keep My Layout") +
			              ((prefs().tidyMode == 1) == (id == CMD_TIDY_FLOW) ? shortcuts::menuKeys(CMD_TIDY) : std::string())).c_str());
		if (id == CMD_REVEAL)
			ModifyMenuW(menu, i, MF_BYPOSITION | MF_STRING, id,
			            W(std::string(predict.revealed ? "Cover the Lights Ag&ain" : "Rev&eal") + "\tEnter").c_str());
		if (id == CMD_TOGGLE_ACTIONS)
			ModifyMenuW(menu, i, MF_BYPOSITION | MF_STRING, id,
			            W(std::string(rail && rail->showing() ? "Hide A&ctions" : "Show A&ctions") + shortcuts::menuKeys(CMD_TOGGLE_ACTIONS)).c_str());
		if (id == CMD_NOTES)
			ModifyMenuW(menu, i, MF_BYPOSITION | MF_STRING, id,
			            W(std::string(notesOpen ? "Hide &Notes" : "Show &Notes") + shortcuts::menuKeys(CMD_NOTES)).c_str());
		if (id == CMD_SHOW_DRAWING)
			ModifyMenuW(menu, i, MF_BYPOSITION | MF_STRING, id,
			            W(std::string(drawingShown() ? "&Hide Drawing" : "S&how Drawing") + shortcuts::menuKeys(CMD_SHOW_DRAWING)).c_str());
		EnableMenuItem(menu, i, MF_BYPOSITION | (commandEnabled((int)id) ? MF_ENABLED : MF_GRAYED));
		const int check = commandChecked((int)id);
		if (check >= 0) CheckMenuItem(menu, i, MF_BYPOSITION | (check ? MF_CHECKED : MF_UNCHECKED));
		// A part's colour: its swatch takes the check's place, so the one it has is in bold too.
		if (check > 0 && (id == CMD_PART_COLOR_DEFAULT || id == CMD_PART_COLOR_CUSTOM || (id >= CMD_PART_COLOR && id <= CMD_PART_COLOR_LAST)))
			SetMenuDefaultItem(menu, (UINT)i, TRUE);
	}
	if (menu == recentMenu) rebuildRecentMenu();
}

void CircuitWindow::updateActions() {
	if (toolbar) toolbar->redraw();
	if (rail) rail->refresh();
}

void CircuitWindow::actionsChanged() {
	if (toolbar) toolbar->layoutNow();
	layout();
	if (rail) rail->refresh();
}

// The rail's own window, at the right edge: its width is what it takes
// (open, or its tab), or more over the canvas while it slides out or peeks.
// On top of the canvases and tabs it covers then.
void CircuitWindow::placeRail() {
	if (!rail) return;
	if (!rail->onScreen()) {
		rail->hideLabel();
		ShowWindow(rail->widget(), SW_HIDE);
		return;
	}
	RECT rc;
	GetClientRect(hwnd, &rc);
	const int w = std::min<int>(rc.right, (int)std::lround(rail->widgetWidth() * dpi / 96.0));
	// Out over the canvas (or the tabs, the notes, the oscilloscope): they
	// keep out from under it as they draw.
	if (w > (int)std::lround(rail->reserve() * dpi / 96.0))
		for (HWND c = GetWindow(hwnd, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
			const LONG_PTR style = GetWindowLongPtrW(c, GWL_STYLE);
			if (c != rail->widget() && !(style & WS_CLIPSIBLINGS)) SetWindowLongPtrW(c, GWL_STYLE, style | WS_CLIPSIBLINGS);
		}
	SetWindowPos(rail->widget(), HWND_TOP, rc.right - w, railTop, w, std::max(0, railBottom - railTop), SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

bool CircuitWindow::railEscape() { return rail && rail->escape(); }

void CircuitWindow::updateRunUI() {
	updateActions();
	updateTabLabels();
	statusDirty = true;
}

int CircuitWindow::stepMs() const { return cl_document_step_ms(doc); }

bool CircuitWindow::banner(std::string& text, std::vector<BannerButton>& buttons) const {
	buttons.clear();
	if (cl_edit_tidy_active(doc)) {
		text = "Tidy Up preview";
		buttons = { { "Keep", CMD_TIDY_KEEP }, { "Put Back", CMD_TIDY_REVERT },
		            { cl_edit_tidy_mode(doc) == 1 ? "Keep My Layout Instead" : "Full Rearrange Instead", CMD_TIDY_SWITCH } };
		return true;
	}
	if (lockedOn && !simViewOn) {
		text = "Locked: switches still work; nothing else changes.";
		buttons = { { "Unlock", CMD_LOCK } };
		return true;
	}
	return false;
}

// The banner and Simulation View's bar are drawn on the canvas.
void CircuitWindow::updateBanner() { redraw(); }

void CircuitWindow::themeChanged() {
	setDarkTitleBar(hwnd, prefs().dark);
	updateActions();
	updateTabLabels();
	if (palette) palette->themeChanged();
	if (notes) notes->themeChanged();
	if (statusBar) statusBar->redraw();
	if (rail) rail->refresh();
	for (Canvas* c : canvases) c->redraw();
	redrawMiniMap();
	if (scope) scope->update();
	InvalidateRect(hwnd, nullptr, TRUE);
}

void CircuitWindow::prefsChanged() {
	ShowWindow(paletteHost, prefs().showPalette && !focusOn ? SW_SHOW : SW_HIDE);
	layout();
	if (toolbar) toolbar->layoutNow();   // its style, its groups, its tips' keys
	themeChanged();
}

void CircuitWindow::showPaletteCategory(int index) {
	// The library categories listed now (NAND only lists three): past them, nothing.
	if (palette == nullptr || !palette->hasLibraryCategory(index)) return;
	if (!prefs().showPalette || focusOn) togglePalette();
	palette->showCategory(index);
}

// ---- Window messages -------------------------------------------------------------

LRESULT CALLBACK CircuitWindow::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
	if (msg == WM_NCCREATE) {
		CircuitWindow* w = static_cast<CircuitWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
		w->hwnd = h;
		SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)w);
	}
	CircuitWindow* w = reinterpret_cast<CircuitWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
	if (w == nullptr) return DefWindowProcW(h, msg, wp, lp);
	LRESULT r = 0;
	bool ok = false;
	guarded("the window", [&] { r = w->handle(msg, wp, lp); ok = true; });
	return ok ? r : DefWindowProcW(h, msg, wp, lp);
}

// Where a point on the window is, now that the toolbar is its title bar:
// the resize edges, the drag area, the maximize button (as Windows' own, for
// snap layouts) or the inside.
LRESULT CircuitWindow::frameHitTest(LPARAM lp) {
	const LRESULT def = DefWindowProcW(hwnd, WM_NCHITTEST, 0, lp);
	if (def != HTCLIENT) return def;   // the left, right and bottom edges
	POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
	ScreenToClient(hwnd, &p);
	RECT rc;
	GetClientRect(hwnd, &rc);
	const int edge = GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
	if (!IsZoomed(hwnd) && p.y < edge) {
		if (p.x < edge * 2) return HTTOPLEFT;
		if (p.x >= rc.right - edge * 2) return HTTOPRIGHT;
		return HTTOP;
	}
	// The toolbar's empty parts, or in focus mode the tabs' (but not the
	// line between the sides, which drags there too).
	if (p.y < captionBottom && dividerAt(p) == 0) {
		const RECT mx = focusOn ? rightStrip()->maximizeRect() : toolbar ? toolbar->maximizeRect() : RECT{ 0, 0, 0, 0 };
		if (PtInRect(&mx, p)) return HTMAXBUTTON;
		return HTCAPTION;
	}
	return HTCLIENT;
}

LRESULT CircuitWindow::handle(UINT msg, WPARAM wp, LPARAM lp) {
	switch (msg) {
	case WM_NCCALCSIZE:
		if (wp) {
			// No title bar: the toolbar is drawn where it was. The other
			// edges stay Windows' (resizing, the shadow, the rounded corners).
			RECT& r = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp)->rgrc[0];
			const int fx = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
			const int fy = GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
			r.left += fx;
			r.right -= fx;
			r.bottom -= fy;
			// Maximized, the window hangs past the screen by its frame.
			if (IsZoomed(hwnd)) r.top += fy;
			return 0;
		}
		break;
	case WM_NCHITTEST:
		return frameHitTest(lp);
	case WM_NCACTIVATE:
		// Don't let Windows paint the old title bar over ours.
		if (toolbar) toolbar->redraw();
		updateTabLabels();
		return DefWindowProcW(hwnd, msg, wp, -1);
	case WM_NCMOUSEMOVE:
		if (!trackingNonClient) {
			trackingNonClient = true;
			TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE | TME_NONCLIENT, hwnd, 0 };
			TrackMouseEvent(&t);
		}
		setMaximizeHot(wp == HTMAXBUTTON, maxPressed && wp == HTMAXBUTTON);
		if (wp == HTMAXBUTTON) return 0;
		break;
	case WM_NCMOUSELEAVE:
		trackingNonClient = false;
		maxPressed = false;
		setMaximizeHot(false, false);
		break;
	case WM_NCLBUTTONDOWN:
		if (wp == HTMAXBUTTON) {
			maxPressed = true;
			setMaximizeHot(true, true);
			return 0;
		}
		// Focus mode: a press on the empty tabs works in that side (and
		// drags the window).
		if (wp == HTCAPTION && focusOn) {
			POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
			ScreenToClient(hwnd, &p);
			for (int pane = splitOpen() ? 1 : 0; pane >= 0; pane--)
				if (PtInRect(&paneRects[pane], p)) { activatePane(pane); break; }
		}
		break;
	case WM_NCLBUTTONDBLCLK:
		// Focus mode: twice on the empty tabs is a new tab there, as it is
		// with the toolbar showing.
		if (wp == HTCAPTION && focusOn) {
			POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
			ScreenToClient(hwnd, &p);
			for (int pane = splitOpen() ? 1 : 0; pane >= 0; pane--) {
				if (!PtInRect(&paneRects[pane], p)) continue;
				activatePane(pane);
				newPage();
				return 0;
			}
		}
		break;
	case WM_NCLBUTTONUP:
		if (wp == HTMAXBUTTON) {
			const bool was = maxPressed;
			maxPressed = false;
			setMaximizeHot(true, false);
			if (was) ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
			return 0;
		}
		maxPressed = false;
		break;
	case WM_SYSCOMMAND:
		// The menu bar's keys: Alt or F10 alone puts the bar under the keys
		// (again lets go), Alt+letter opens that menu. (Alt+Space is the
		// window menu, Windows' own.)
		if ((wp & 0xFFF0) == SC_KEYMENU && lp != VK_SPACE && toolbar) {
			if (lp == 0) {
				if (toolbar->takeSwallowedKey()) return 0;   // the release of the Alt that just closed them
				if (toolbar->menuKeysActive()) toolbar->endMenuKeys();
				else toolbar->startMenuKeys();
			} else if (!toolbar->openMnemonic((wchar_t)lp)) {
				MessageBeep(MB_OK);
			}
			return 0;
		}
		break;
	case WM_MENUSELECT:
		if (toolbar) toolbar->menuSelect((HMENU)lp, HIWORD(wp));
		break;
	case kSlideFrame:
		// Timers wait while there are messages, so the clock goes on from here.
		if (focusSlide == nullptr) return 0;
		tick();
		if (focusSlide) {
			const double before = nowSeconds();
			DwmFlush();   // until the next refresh
			focusSlide->waitTime += nowSeconds() - before;
			PostMessageW(hwnd, kSlideFrame, 0, 0);
		}
		return 0;
	case WM_TIMER:
		if (wp == kClockTimer) tick();
		if (wp == kSwitchTimer) {
			if (switcher) switcher->tick();
			if (!switcher || !switcher->active()) KillTimer(hwnd, kSwitchTimer);
		}
		if (wp == kAutosaveTimer) {
			KillTimer(hwnd, kAutosaveTimer);
			// Not in the middle of something (a drag, a gate on the pointer,
			// Tidy Up's preview): then a moment later.
			if (busyEditing()) SetTimer(hwnd, kAutosaveTimer, 1000, nullptr);
			else if (isDirty()) saveQuietly(false);
		}
		return 0;
	case WM_SIZE:
		// Focus mode's slide's pictures are of the size it was: it ends now.
		if (focusSlide) stepFocusSlide(true);
		if (wp == SIZE_MINIMIZED) return 0;
		// Kept for the next window, once this one is up (the sizes a new
		// window goes through while it's built aren't the user's).
		if (IsWindowVisible(hwnd)) {
			prefs().windowMaximized = wp == SIZE_MAXIMIZED;
			if (wp == SIZE_RESTORED) {
				RECT r;
				GetWindowRect(hwnd, &r);
				prefs().windowWidth = MulDiv(r.right - r.left, 96, (int)dpi);
				prefs().windowHeight = MulDiv(r.bottom - r.top, 96, (int)dpi);
			}
		}
		layout();
		return 0;
	case WM_GETMINMAXINFO: {
		MINMAXINFO* m = reinterpret_cast<MINMAXINFO*>(lp);
		m->ptMinTrackSize = { scaled(640, dpi), scaled(420, dpi) };
		return 0;
	}
	case WM_DPICHANGED: {
		if (focusSlide) stepFocusSlide(true);
		dpi = HIWORD(wp);
		const RECT* r = reinterpret_cast<const RECT*>(lp);
		SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
		setFontTree(hwnd, uiFont(dpi));
		if (palette) palette->dpiChanged();
		if (findBar) findBar->dpiChanged();
		if (notes) notes->dpiChanged();
		layout();
		for (Canvas* c : canvases) c->redraw();
		return 0;
	}
	case WM_ACTIVATEAPP:
		syncapp::appActivated(wp != FALSE);   // (the app came forward or went away: sync looks again, or sends)
		break;
	case WM_ACTIVATE:
		if (toolbar) toolbar->redraw();
		updateTabLabels();
		if (LOWORD(wp) == WA_INACTIVE) {
			if (rail) rail->hideLabel();
			// What had the keyboard, to give it back (by the time the window
			// is active again, Windows has forgotten it).
			const HWND f = GetFocus();
			savedFocus = f && IsChild(hwnd, f) ? f : nullptr;
			break;
		}
		library::noteLastCircuit(path);
		// Back to what had the keyboard (Find's box, the side panel's
		// search), else the canvas -- unless something in the window has it
		// already (a tab being renamed as the window first comes up).
		if (savedFocus && IsWindow(savedFocus) && IsChild(hwnd, savedFocus) && IsWindowVisible(savedFocus) &&
		    IsWindowEnabled(savedFocus))
			SetFocus(savedFocus);
		else if (const HWND f = GetFocus(); !(f && IsChild(hwnd, f) && IsWindowVisible(f))) {
			if (Canvas* c = currentCanvas()) c->focus();
		}
		return 0;
	case WM_SETTINGCHANGE:
		// Windows switched apps between light and dark (by hand, or on a
		// schedule): follow it when that's the setting. Every window hears
		// it; the first one changes them all.
		if (lp && lstrcmpiW(reinterpret_cast<LPCWSTR>(lp), L"ImmersiveColorSet") == 0 && prefs().themeMode == 0 &&
		    systemPrefersDark() != prefs().dark) {
			prefs().dark = !prefs().dark;
			applyTheme();
			if (Form* open = openPagedForm()) open->retheme();   // Settings, if it's up
		}
		break;
	case WM_INITMENUPOPUP:
		updateMenu((HMENU)wp);
		return 0;
	case WM_COMMAND: {
		const int id = LOWORD(wp);
		if (id >= CMD_RECENT && id <= CMD_RECENT_LAST) {
			// The circuit the menu showed (a save since moves the list).
			const size_t i = (size_t)(id - CMD_RECENT);
			if (i < recentPaths.size()) openCircuit(recentPaths[i], this);
			return 0;
		}
		if (id >= CMD_WINDOW_LIST && id <= CMD_WINDOW_LIST_LAST) {
			// Window's list: that circuit's window in front (restored if minimized).
			const std::vector<CircuitWindow*>& all = circuitWindows();
			const size_t i = (size_t)(id - CMD_WINDOW_LIST);
			if (i < all.size()) {
				const HWND other = all[i]->window();
				if (IsIconic(other)) ShowWindow(other, SW_RESTORE);
				SetForegroundWindow(other);
			}
			return 0;
		}
		if (id >= CMD_NEW && id < CMD_RECENT) {
			run(id);
			return 0;
		}
		break;
	}
	// The lines between the side panel, the sides and the oscilloscope drag.
	case WM_SETCURSOR: {
		POINT p;
		GetCursorPos(&p);
		ScreenToClient(hwnd, &p);
		const int d = LOWORD(lp) == HTCLIENT ? (dividerDrag ? dividerDrag : dividerAt(p)) : 0;
		if (d) {
			SetCursor(LoadCursor(nullptr, d == 3 ? IDC_SIZENS : IDC_SIZEWE));
			return TRUE;
		}
		break;
	}
	case WM_LBUTTONDOWN: {
		POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
		const int d = dividerAt(p);
		if (d) {
			dividerDrag = d;
			dividerGrab = d == 3 ? p.y - scopeY : d == 2 ? p.x - splitX : p.x - sashX;
			SetCapture(hwnd);
			return 0;
		}
		break;
	}
	case WM_MOUSEMOVE:
		if (dividerDrag) {
			RECT rc;
			GetClientRect(hwnd, &rc);
			const int x = GET_X_LPARAM(lp) - dividerGrab, y = GET_Y_LPARAM(lp) - dividerGrab;
			if (dividerDrag == 1) {
				// From the panel's outer edge to the line (the window's left, or the panel's right on the right).
				const int w = MulDiv(std::max(0, prefs().paletteRight ? paletteOuter - x - 1 : x), 96, (int)dpi);
				prefs().paletteWidth = std::min(std::max(w, 160), std::min(800, MulDiv(rc.right, 96, (int)dpi) - 300));
			} else if (dividerDrag == 2) {
				const int areaW = areaRight - areaLeft;
				if (areaW > 0) splitAt = std::min(0.85, std::max(0.15, (double)(x - areaLeft) / areaW));
			} else {
				scopeHeight = std::min(2000, std::max(110, MulDiv(contentBottom - y - 1, 96, (int)dpi)));
			}
			layout();
			return 0;
		}
		break;
	case WM_LBUTTONUP:
		if (dividerDrag) {
			const int was = dividerDrag;
			dividerDrag = 0;
			ReleaseCapture();
			if (was == 1) prefs().save();
			return 0;
		}
		break;
	case WM_CAPTURECHANGED:
		dividerDrag = 0;
		break;
	case WM_COPYDATA:
		if (takeHandedFiles(hwnd, reinterpret_cast<const COPYDATASTRUCT*>(lp))) return TRUE;
		break;
	case kOpenHandedFiles:
		openHandedFiles(this);
		return 0;
	case WM_DROPFILES: {
		HDROP drop = (HDROP)wp;
		const UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
		std::vector<std::string> files;
		for (UINT i = 0; i < n; i++) {
			wchar_t buf[MAX_PATH * 4];
			if (DragQueryFileW(drop, i, buf, (UINT)(sizeof buf / sizeof buf[0]))) files.push_back(U(buf));
		}
		DragFinish(drop);
		CircuitWindow* from = this;
		for (const std::string& f : files) { openCircuit(f, from); from = nullptr; }
		return 0;
	}
	case WM_CLOSE:
		// Recording for Send Feedback: Close is Stop (the form, which is
		// this window's dialog, comes back with the recording).
		if (feedback::recording()) {
			feedback::stopRecording();
			return 0;
		}
		// Not while one of its dialogs is up (the taskbar can still ask):
		// the dialog comes forward instead.
		if (!IsWindowEnabled(hwnd)) {
			const HWND popup = GetLastActivePopup(hwnd);
			if (popup && popup != hwnd) SetForegroundWindow(popup);
			MessageBeep(MB_ICONWARNING);
			return 0;
		}
		if (confirmClose()) destroy();
		return 0;
	case WM_ENDSESSION:
		// Signing out, or a restart (Windows Update): Windows ends the app
		// once this returns, so save now -- busy or not, and without a
		// question there's no time for. A save that fails leaves a
		// recovery copy, offered back at the next start.
		if (wp) {
			if (isDirty() && !saveQuietly(false)) writeRecovery();
			prefs().save();
		}
		return 0;
	case WM_DESTROY:
		KillTimer(hwnd, kClockTimer);
		return 0;
	case WM_ERASEBKGND: {
		// Behind everything: the side panel's colour, and the lines between
		// it, the sides and the oscilloscope.
		RECT rc;
		GetClientRect(hwnd, &rc);
		const Chrome c = chrome();
		HBRUSH bg = CreateSolidBrush(c.gdi(c.panel()));
		FillRect((HDC)wp, &rc, bg);
		DeleteObject(bg);
		HBRUSH sash = CreateSolidBrush(c.gdi(c.sash()));
		auto line = [&](int l, int t, int r, int b) {
			RECT box = { l, t, r, b };
			FillRect((HDC)wp, &box, sash);
		};
		if (paletteLine >= 0) line(paletteLine, areaTop, paletteLine + 1, contentBottom);
		if (splitX >= 0) line(splitX, areaTop, splitX + 1, areaBottom);
		if (scopeY >= 0) line(areaLeft, scopeY, prefs().paletteRight && prefs().showPalette ? areaRight : rc.right, scopeY + 1);
		DeleteObject(sash);
		return 1;
	}
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

// Circuits save themselves, so closing doesn't ask: it saves. Only when that
// fails is there a question, and a reflexive Enter keeps the work.
bool CircuitWindow::confirmClose() {
	// A tab being renamed keeps its new name (a click on Close doesn't take
	// the keyboard from its box).
	for (TabStrip* t : strips) if (t) t->commitRename(true, false);
	if (!isDirty()) return true;
	if (saveQuietly(false)) return true;
	Alert a;
	a.heading = "This circuit couldn't be saved";
	a.text = "Close it anyway? The changes since it last saved will be lost.";
	a.badge = 2;
	a.buttons = { { "Close Anyway", 1, 2 }, { "Cancel", 0, 1 } };
	a.escape = 0;
	a.enter = 0;
	return runAlert(hwnd, a) == 1;
}

// Without saving: its circuit is going (deleted from Your Circuits).
void CircuitWindow::discard() {
	forceDirty = false;
	destroy();
}

void CircuitWindow::reloadFromDisk(const std::string& message) {
	char err[512] = "";
	CLDocument* fresh = cl_document_open(path.c_str(), err, sizeof err);
	if (fresh == nullptr) { showMessage(hwnd, Tone::Error, "The circuit couldn't be opened again", err); return; }
	replaceDocument(fresh, path);
	if (!message.empty()) note(message);
}

// Another device changed this circuit and it has nothing unsaved here: its
// file is already the new one. Shown again in place -- the same tab in front,
// each tab's view as it was -- not as a circuit being opened.
void CircuitWindow::reloadFromSync(const std::string& fromDevice) {
	struct View { double x, y, upp; };
	std::map<int, View> views;
	const int front = currentPage();
	for (Canvas* c : canvases) {
		const int p = c->page();
		View v;
		c->camera(v.x, v.y, v.upp);
		if (p >= 0) views[p] = v;
	}
	char err[512] = "";
	CLDocument* fresh = cl_document_open(path.c_str(), err, sizeof err);
	if (fresh == nullptr) return;   // (the next sync brings it again)
	replaceDocument(fresh, path);
	openingAt = -1;   // not the opening card: it was already open
	for (Canvas* c : canvases) {
		auto it = views.find(c->page());
		if (it != views.end()) c->setCamera(it->second.x, it->second.y, it->second.upp);
	}
	for (int i = 0; i < (int)canvases.size(); i++)
		if (canvases[i]->page() == front) showPage(i);
	note(fromDevice.empty() ? std::string("Updated from another device.") : "Updated from " + fromDevice + ".");
}

void CircuitWindow::closeForSync() {
	// The only window: the app stays up, with a new circuit in it.
	if (circuitWindows().size() <= 1) replaceDocument(cl_document_new(), "");
	else discard();
}

void CircuitWindow::startAs(const std::string& name) {
	recoveredName = name;
	forceDirty = true;
	saveQuietly(false);
	updateTitle();
	note("A new circuit from \u201C" + name + "\u201D, in Your Circuits.");
}

bool CircuitWindow::buildPlan(const formula::Plan& plan, bool onNewPage, const std::string& pageName) {
	if (plan.parts.empty()) return false;
	int target = currentPage();
	double dx = 0, dy = 0;
	if (onNewPage) {
		const int i = cl_document_add_page(doc);
		if (i < 0) return false;
		target = i;
		if (!pageName.empty()) cl_document_rename_page(doc, i, pageName.c_str());
		// In the side you're working in, as a new tab is.
		if (focusPane == 1 && splitOpen()) sideKeys.insert(cl_document_page_id(doc, i));
	} else {
		double l, b, r, t;
		if (cl_document_page_bounds(doc, target, &l, &b, &r, &t)) {
			double minX = 1e9, maxY = -1e9;
			for (const formula::Plan::Part& p : plan.parts) { minX = std::min(minX, p.x); maxY = std::max(maxY, p.y); }
			dx = r + 16 - minX;
			dy = t - maxY;
		}
	}
	std::vector<CLBuildGate> gates;
	for (const formula::Plan::Part& p : plan.parts)
		gates.push_back({ p.gate.c_str(), p.x + dx, p.y + dy, p.label.empty() ? nullptr : p.label.c_str() });
	std::vector<CLBuildWire> wires;
	for (const formula::Plan::Wire& w : plan.wires) wires.push_back({ w.from, w.fromPin.c_str(), w.to, w.toPin.c_str() });
	if (cl_edit_build(doc, target, gates.data(), (int)gates.size(), wires.empty() ? nullptr : wires.data(), (int)wires.size(),
	                  "Build from Formula") <= 0)
		return false;
	if (onNewPage) {
		syncTabs();
		for (int i = 0; i < (int)canvases.size(); i++) if (canvases[i]->page() == target) current = i;
		pageSwitched();
		appearStart = nowSeconds();
	}
	edited();
	if (Canvas* c = currentCanvas()) c->zoomToFit(true);
	note(plan.summary());
	return true;
}

void CircuitWindow::switchTabs(bool backwards) {
	if (switcher && switcher->key(backwards)) SetTimer(hwnd, kSwitchTimer, 15, nullptr);
}

bool CircuitWindow::switcherActive() const { return switcher && switcher->active(); }

void CircuitWindow::cancelSwitcher() {
	if (switcher) switcher->cancel();
	KillTimer(hwnd, kSwitchTimer);
}

std::vector<int> CircuitWindow::recentTabs() const {
	std::vector<int> out;
	if (current >= 0 && current < (int)canvases.size()) out.push_back(current);
	for (uint64_t key : recentKeys)
		for (int i = 0; i < (int)canvases.size(); i++)
			if (canvases[i]->pageKey() == key && std::find(out.begin(), out.end(), i) == out.end()) out.push_back(i);
	for (int i = 0; i < (int)canvases.size(); i++)
		if (std::find(out.begin(), out.end(), i) == out.end()) out.push_back(i);
	return out;
}

int CircuitWindow::pageOfTab(int index) const {
	return index >= 0 && index < (int)canvases.size() ? canvases[index]->page() : -1;
}

void CircuitWindow::showFoundGate(int page, long gate, double x, double y) {
	for (int i = 0; i < (int)canvases.size(); i++)
		if (canvases[i]->page() == page) showPage(i);
	cl_edit_select_gate(doc, page, gate);
	if (Canvas* c = currentCanvas()) c->centerOn(x, y);
	selectionChanged();
	redraw();
}

void CircuitWindow::findStep(int delta) {
	if (findBar == nullptr) return;
	if (findBar->isOpen()) findBar->step(delta);
	else findBar->open("");
}

void CircuitWindow::openFind(const std::string& query) {
	if (findBar) findBar->open(query);
}

void CircuitWindow::partsChanged() {
	if (palette) palette->partsChanged();
}

void CircuitWindow::libraryChanged() {
	updateTitle();
	updateActions();
}

void CircuitWindow::destroy() {
	prefs().save();
	HWND h = hwnd;
	SetWindowLongPtrW(h, GWLP_USERDATA, 0);
	KillTimer(h, kClockTimer);
	delete this;
	DestroyWindow(h);
	if (circuitWindows().empty()) {
		// The last one: what sync still has to send goes first (every circuit
		// is saved by now), for a few seconds at most.
		syncapp::quitting();
		PostQuitMessage(0);
	}
}

// ---- Commands -------------------------------------------------------------------

void CircuitWindow::run(int command) {
	// Every command, whichever way it came: counted for usage stats (once,
	// when they're on: UsageStats.h).
	usagestats::Counting counted(command);
	auto editing = [&](void (CircuitWindow::*f)()) { if (canEdit()) (this->*f)(); else lockNudge(); };
	Canvas* c = currentCanvas();
	switch (command) {
	case CMD_NEW:
		// A blank page, or the template Settings > General names; in this
		// window's place when Settings says new circuits replace the one
		// you're in (it's saved first, as everything is).
		if (!prefs().newTemplate.empty() && templates::startFrom(prefs().newTemplate, this, prefs().openReplaces)) break;
		if (prefs().openReplaces && saveQuietly(false)) replaceDocument(cl_document_new(), "");
		else newCircuitWindow();
		break;
	case CMD_OPEN: showYourCircuits(this); break;
	case CMD_IMPORT: chooseAndOpen(this); break;
	case CMD_NEW_TEMPLATE: templates::showPicker(this); break;
	case CMD_SAVE_TEMPLATE: templates::saveCurrent(this); break;
	case CMD_SAVE_PART: parts::saveSelection(this); break;
	case CMD_BUILD_FORMULA: if (canEdit()) showBuildFormula(this); else lockNudge(); break;
	case CMD_FIND: {
		// A label or TO/FROM selected: look for its name.
		const long g = cl_edit_single_gate(doc, currentPage());
		const char* name = g >= 0 ? cl_gate_find_name(doc, g) : nullptr;
		findBar->open(name ? name : "");
		break;
	}
	case CMD_FIND_NEXT: findStep(1); break;
	case CMD_FIND_PREVIOUS: findStep(-1); break;
	case CMD_VERSIONS: showVersionHistory(this); break;
	case CMD_OPEN_SAMPLE: openPracticeCircuit(this); break;
	case CMD_SAVE: save(); break;
	case CMD_SAVE_AS: exportCopy(); break;
	case CMD_EXPORT_IMAGE: exportImage(); break;
	case CMD_EXPORT_REPORT: exportReport(); break;
	case CMD_EXPORT_V2: exportOlder(2); break;
	case CMD_EXPORT_V1: exportOlder(1); break;
	case CMD_SHARE_LINK: shareLink(); break;
	case CMD_PRINT: print(); break;
	case CMD_CLOSE_WINDOW: PostMessageW(hwnd, WM_CLOSE, 0, 0); break;
	case CMD_QUIT: if (confirmQuit(hwnd)) quitApp(); break;
	case CMD_UNDO: undo(); break;
	case CMD_REDO: redo(); break;
	case CMD_CUT: editing(&CircuitWindow::cut); break;
	case CMD_COPY: copy(); break;
	case CMD_PASTE: editing(&CircuitWindow::paste); break;
	case CMD_DUPLICATE: editing(&CircuitWindow::duplicate); break;
	case CMD_DELETE: editing(&CircuitWindow::deleteSelection); break;
	case CMD_SELECT_ALL: selectAll(); break;
	case CMD_ADD_GATE: editing(&CircuitWindow::quickAdd); break;
	case CMD_GATE_SETTINGS: showSettings(); break;
	case CMD_ROTATE: editing(&CircuitWindow::rotate); break;
	case CMD_LOCK_IN_PLACE: lockSelection(!lockMenuUnlocks()); break;
	case CMD_LOCK_PARTS: lockSelection(true); break;
	case CMD_UNLOCK_PARTS: lockSelection(false); break;
	case CMD_UNLOCK_ALL_PARTS: unlockAllParts(); break;
	case CMD_PART_COLOR_DEFAULT: case CMD_PART_COLOR_CUSTOM: case CMD_PART_COLOR_SAME_TYPE: colorParts(command); break;
	case CMD_CONNECT_ALL_PAGES: connectAllPages(); break;
	case CMD_DISCONNECT_ALL_PAGES: disconnectAllPages(); break;
	case CMD_STRAIGHTEN: editing(&CircuitWindow::straighten); break;
	case CMD_TIDY: if (canEdit()) tidy(); else lockNudge(); break;   // the way Settings says
	case CMD_TIDY_OTHER: if (canEdit()) tidy(1 - prefs().tidyMode); else lockNudge(); break;
	case CMD_TIDY_LAYOUT: if (canEdit()) tidy(0); else lockNudge(); break;
	case CMD_TIDY_FLOW: if (canEdit()) tidy(1); else lockNudge(); break;
	case CMD_TIDY_KEEP: endTidy(true); break;
	case CMD_TIDY_REVERT: endTidy(false); break;
	case CMD_TIDY_SWITCH: switchTidyMode(); break;
	case CMD_CONNECT_NEARBY: if (canEdit()) connectNearby(false); else lockNudge(); break;
	case CMD_PREFERENCES: showPreferencesDialog(hwnd); break;
	case CMD_ZOOM_IN: if (c) c->animateZoom(1 / 0.75); break;
	case CMD_ZOOM_OUT: if (c) c->animateZoom(0.75); break;
	case CMD_ZOOM_FIT: if (c) c->zoomToFit(true); break;
	case CMD_ZOOM_ACTUAL: if (c) c->zoomActual(); break;
	case CMD_DARK: toggleDark(); break;
	case CMD_PALETTE: togglePalette(); break;
	case CMD_SORT_DEFAULT: case CMD_SORT_NAME: case CMD_SORT_INPUTS: sidepanel::setSort(command - CMD_SORT_DEFAULT); break;
	case CMD_CATEGORY_UP: case CMD_CATEGORY_DOWN:
		if (palette) sidepanel::move(palette->shownLibraryCategory(), command == CMD_CATEGORY_UP ? -1 : 1);
		break;
	case CMD_CATEGORY_RESET: sidepanel::resetOrder(); break;
	case CMD_PANEL_LEFT: case CMD_PANEL_RIGHT: sidepanel::setRight(command == CMD_PANEL_RIGHT); break;
	case CMD_PARTS_ALL: case CMD_PARTS_NAND: case CMD_PARTS_NOR: sidepanel::setParts(command - CMD_PARTS_ALL); break;
	case CMD_STATUS_BAR:
		prefs().showStatus = !prefs().showStatus;
		prefs().save();
		for (CircuitWindow* o : circuitWindows()) o->prefsChanged();
		break;
	case CMD_RUNNING: toggleRunning(); break;
	case CMD_STEP: stepOnce(); break;
	case CMD_PREDICT: togglePredict(); break;
	case CMD_REVEAL: revealOrCoverAgain(); break;
	case CMD_STEP_CLOCK: stepClock(); break;
	case CMD_SIM_VIEW: toggleSimView(); break;
	case CMD_LOCK: toggleLock(); break;
	case CMD_DRAW: toggleDrawing(); break;
	case CMD_SHOW_DRAWING: setDrawingShown(!drawingShown()); break;
	case CMD_CLEAR_DRAWING: clearDrawing(); break;
	case CMD_NOTES: toggleNotes(); break;
	case CMD_INK_PEN: setInkTool(ink::Pen); break;
	case CMD_INK_HIGHLIGHTER: setInkTool(ink::Highlighter); break;
	case CMD_INK_ERASER: setInkTool(ink::Eraser); break;
	case CMD_TRUTH_TABLE: makeTruthTable(); break;
	case CMD_CHECK_CIRCUIT: checkCircuit(); break;
	case CMD_SCOPE: toggleScope(); break;
	case CMD_NEW_TAB: newPage(); break;
	case CMD_CLOSE_TAB:
		if (cl_document_page_count(doc) > 1) closePage(currentPage());
		else PostMessageW(hwnd, WM_CLOSE, 0, 0);
		break;
	case CMD_REOPEN_TAB: reopenPage(); break;
	case CMD_RENAME_TAB: renamePage(currentPage()); break;
	case CMD_NEXT_TAB: cyclePage(1); break;
	case CMD_PREVIOUS_TAB: cyclePage(-1); break;
	case CMD_SPLIT_VIEW: toggleSplit(); break;
	case CMD_SWITCH_PANE: switchPane(); break;
	case CMD_CLOSE_SPLIT: closeSplit(); break;
	case CMD_FOCUS_MODE: toggleFocusMode(); break;
	case CMD_TOGGLE_ACTIONS:
		// With the panel off: on, and open. Otherwise the panel's own: slid
		// out, back; folded, open; open, folded.
		if (!prefs().actionsOn) {
			prefs().actionsCollapsed = false;
			prefs().actionsOn = true;
			fade::crossfade(hwnd, nullptr, 190);
			actions::changed();
		} else if (rail) {
			rail->toggle();
		}
		break;
	case CMD_CUSTOMIZE_ACTIONS: showCustomizeActions(this); break;
	case CMD_SHORTCUTS: showShortcuts(); break;
	case CMD_SEARCH_COMMANDS: cmdsearch::show(this); break;
	case CMD_HELP: help::show(this); break;
	case CMD_CHECK_UPDATES: updater::checkNow(hwnd); break;
	case CMD_TOUR: welcome::startTourOn(this); break;
	case CMD_SHOW_ME_AROUND: showme::start(this); break;
	case CMD_LEARN_ONLINE: openExternally(hwnd, kLearnOnlineUrl); break;
	case CMD_RELEASE_NOTES: openExternally(hwnd, releaseNotesUrl()); break;
	case CMD_WHATS_NEW: whatsnew::show(this); break;
	case CMD_PLAY_INTRO: splash::playIntroNow(this); break;
	case CMD_FEEDBACK: feedback::show(this); break;
	case CMD_START_MENU: if (integration::offered()) integration::menuCommand(this); break;
	case CMD_ABOUT: about::show(this); break;
	case CMD_WELCOME: welcome::show(this); break;
	case CMD_RENAME_CIRCUIT: renameFile(); break;
	case CMD_DUPLICATE_CIRCUIT: duplicateCircuit(); break;
	case CMD_MINIMIZE: ShowWindow(hwnd, SW_MINIMIZE); break;
	case CMD_PROJECTOR:
		// For a class: Simulation View with thick wires and big lights. On
		// from the editor, it turns Simulation View on too.
		prefs().projector = !prefs().projector;
		prefs().save();
		if (prefs().projector && !simViewOn) toggleSimView();
		for (CircuitWindow* o : circuitWindows()) o->redraw();
		note(prefs().projector ? "Projector mode: thick wires and big lights in Simulation View." : "Projector mode is off.");
		break;
	case CMD_SHOW_GRID: case CMD_WIRE_DOTS:
		// As Settings > Canvas's switches: every window, at once.
		if (command == CMD_SHOW_GRID) prefs().showGrid = !prefs().showGrid;
		else prefs().wireDots = !prefs().wireDots;
		prefs().applyWireDots();
		prefs().save();
		for (CircuitWindow* o : circuitWindows()) o->prefsChanged();
		break;
	default:
		if (command >= CMD_INK_WIDTH && command <= CMD_INK_WIDTH_LAST) setInkWidth(command - CMD_INK_WIDTH);
		else if (command >= CMD_INK_COLOR && command <= CMD_INK_COLOR_LAST) setInkColor(command - CMD_INK_COLOR);
		else if (command >= CMD_PART_COLOR && command <= CMD_PART_COLOR_LAST) colorParts(command);
		break;
	}
}

// The circuit's name in the toolbar: what a Mac window's title offers.
void CircuitWindow::titleMenu(POINT screen) {
	enum { RENAME = 1, DUPLICATE, VERSIONS, EXPORT, LIBRARY };
	HMENU m = CreatePopupMenu();
	AppendMenuW(m, MF_STRING, RENAME, L"&Rename\u2026");
	AppendMenuW(m, MF_STRING, DUPLICATE, L"&Duplicate");
	AppendMenuW(m, MF_STRING, VERSIONS, L"&Version History\u2026");
	AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
	AppendMenuW(m, MF_STRING, EXPORT, W("&Export\u2026" + shortcuts::menuKeys(CMD_SAVE_AS)).c_str());
	AppendMenuW(m, MF_STRING, LIBRARY, W("Your &Circuits\u2026" + shortcuts::menuKeys(CMD_OPEN)).c_str());
	SetForegroundWindow(hwnd);
	const int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, screen.x, screen.y, 0, hwnd, nullptr);
	DestroyMenu(m);
	switch (cmd) {
	case RENAME: renameFile(); break;
	case DUPLICATE: duplicateCircuit(); break;
	case VERSIONS: showVersionHistory(this); break;
	case EXPORT: exportCopy(); break;
	case LIBRARY: showYourCircuits(this); break;
	default: break;
	}
}

// The name it has in Your Circuits (one not in it yet joins under it).
void CircuitWindow::renameFile() {
	std::string name = displayName();
	if (!askText(hwnd, "Rename Circuit", "The name it has in Your Circuits:", name) || name.empty() || name == displayName()) return;
	library::Item it;
	if (library::itemFor(path, it)) {
		library::rename(it, name);
		for (CircuitWindow* w : circuitWindows()) w->libraryChanged();
	} else {
		recoveredName = name;
		forceDirty = true;
		saveQuietly(false);
	}
	updateTitle();
	updateActions();
	note("Renamed.");
}

// A copy, as a new circuit in Your Circuits, in a window of its own.
void CircuitWindow::duplicateCircuit() {
	saveQuietly(false);
	const std::string text = cl_document_save_text(doc);
	library::Item copy;
	if (!library::create(displayName() + " copy", text, "", copy)) {
		showMessage(hwnd, Tone::Error, "The circuit couldn't be duplicated", "");
		return;
	}
	char err[512] = "";
	CLDocument* d = cl_document_open(copy.circuit().c_str(), err, sizeof err);
	if (d == nullptr) { showMessage(hwnd, Tone::Error, "The circuit couldn't be duplicated", err); return; }
	CircuitWindow* w = new CircuitWindow(d, copy.circuit());
	w->note("A copy, in Your Circuits as \u201C" + copy.name + "\u201D.");
}

// ---- Files ---------------------------------------------------------------------

void CircuitWindow::replaceDocument(CLDocument* newDoc, const std::string& newPath) {
	for (Canvas* c : canvases) c->cancelDrag();
	for (Canvas* c : canvases) delete c;
	canvases.clear();
	current = 0;
	sideKeys.clear();
	closedSideKeys.clear();
	focusPane = 0;
	frontKeys[0] = frontKeys[1] = 0;
	recentKeys.clear();
	if (scope) { delete scope; scope = nullptr; }
	scopeOpen = false;
	cl_document_close(doc);
	doc = newDoc;
	path = newPath;
	forceDirty = false;
	recovery::remove(recoveryBase);
	recoveredName.clear();
	changesAtRecovery = changes;
	pendingGate.clear();
	selectionSignature.clear();
	seenPages.clear();
	isRunning = cl_document_is_running(doc);
	simViewOn = false;
	lockedOn = false;
	if (notes) notes->load();   // the new circuit's notes
	syncTabs();
	appearStart = nowSeconds();
	beginOpening();
	updateTitle();
	updateActions();
	updateRunUI();
	updateBanner();
	if (Canvas* c = currentCanvas()) c->focus();
}

// Written to a temporary beside it, then moved over it, so a failed write
// leaves the old file as it was. "" when written, else why not.
static std::string writeText(const std::string& file, const std::string& text) {
	const std::wstring target = W(file), tmp = target + L".saving";
	HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return "The file couldn't be written there. Check that the folder exists and you can save to it.";
	DWORD wrote = 0;
	const bool ok = WriteFile(h, text.data(), (DWORD)text.size(), &wrote, nullptr) && wrote == text.size() && FlushFileBuffers(h);
	CloseHandle(h);
	std::string err;
	if (!ok) err = "The disk may be full.";
	else if (!MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		err = "The old file couldn't be replaced. Is it open in another program, or read-only?";
	if (!err.empty()) DeleteFileW(tmp.c_str());
	return err;
}

// Into Your Circuits: a circuit that isn't there yet joins it once there's
// something on it (so an empty new window leaves nothing behind). A version
// is kept when one's due, or now when `explicitSave` (Ctrl+S).
bool CircuitWindow::saveQuietly(bool explicitSave) {
	// Tidy Up's preview on show is kept first, as any other key keeps it: an
	// undo step, so what's saved is a circuit Undo knows how it got. (Saved
	// as a preview, a clean circuit's preview was lost on Close, and Esc after
	// a save put it back with the window saying saved.)
	if (cl_edit_tidy_active(doc)) {
		cl_edit_tidy_end(doc, true);
		edited();
	}
	library::Item it;
	const bool inLibrary = library::itemFor(path, it);
	if (!inLibrary && !cl_document_has_content(doc) && !explicitSave) return true;   // nothing to keep
	const std::string text = cl_document_save_text(doc);   // marks the engine's copy saved
	std::string err;
	if (inLibrary) {
		err = writeText(path, text);
	} else {
		std::string name = displayName();
		if (name == "Untitled") name = "Untitled Circuit";
		if (library::create(name, text, "", it)) path = it.circuit();
		else err = "Your Circuits' folder couldn't be written to.";
	}
	if (!err.empty()) {
		forceDirty = true;
		if (explicitSave) showMessage(hwnd, Tone::Error, "The circuit couldn't be saved", err);
		else note("Couldn't save just now. Your work is still here; try " + shortcuts::keysFor(CMD_SAVE, "Save a Version") + ".");
		updateTitle();
		return false;
	}
	forceDirty = false;
	recoveredName.clear();
	// Saved: the recovery copy isn't needed until the next change.
	recovery::remove(recoveryBase);
	changesAtRecovery = changes;
	const bool kept = library::noteSaved(path, explicitSave);
	library::noteLastCircuit(path);
	if (explicitSave) note(kept ? "Saved, and a version was kept." : "Saved.");
	updateTitle();
	return true;
}

bool CircuitWindow::save() { return saveQuietly(true); }

// A copy of the circuit as a .cdl file, anywhere (Your Circuits keeps the
// circuit itself).
bool CircuitWindow::exportCopy() {
	const std::string file = chooseSaveFile(hwnd, "Export", displayName() + ".cdl", kCdlFilters, ".cdl");
	if (file.empty()) return false;
	const bool wasDirty = isDirty();
	const std::string err = writeText(file, cl_document_save_text(doc));
	forceDirty = forceDirty || wasDirty;   // asking for the text marked it saved
	if (!err.empty()) { showMessage(hwnd, Tone::Error, "The circuit couldn't be exported", err); return false; }
	note("Exported " + baseName(file) + ".cdl.");
	return true;
}

// File > Share Link…: the link for the circuit on the clipboard (ShareLink.h).
void CircuitWindow::shareLink() {
	bool any = false;
	for (int p = 0; p < cl_document_page_count(doc) && !any; p++) any = cl_document_gate_count(doc, p) > 0;
	if (!any) { note("There's nothing on the circuit to share yet."); return; }
	// The notes never go in a link (they're the student's own, and links get
	// pasted into chats); the drawing goes when it's shown and the link still
	// fits -- as the Mac's and Linux's (the website's DRAWING-NOTES.md 4.11).
	// (These don't mark the circuit saved, as cl_document_save_text does.)
	bool ink = false;
	for (int p = 0; p < cl_document_page_count(doc) && !ink; p++) ink = cl_ink_stroke_count(doc, p) > 0;
	const bool withInk = ink && cl_ink_shown(doc);
	const std::string plain = cl_document_save_text_ex(doc, CL_SAVE_NO_NOTES | CL_SAVE_NO_INK);
	const std::string drawn = withInk ? std::string(cl_document_save_text_ex(doc, CL_SAVE_NO_NOTES)) : std::string();
	sharelink::copyLink(this, withInk ? drawn : plain, withInk ? plain : std::string(), displayName());
}

void CircuitWindow::exportOlder(int format) {
	const std::string suggested = displayName() + (format == 1 ? " (v1.x).cdl" : " (v2).cdl");
	const std::string file = chooseSaveFile(hwnd, format == 1 ? "Export for CedarLogic 1.x" : "Export for CedarLogic 2",
	                                        suggested, kCdlFilters, ".cdl");
	if (file.empty()) return;
	char why[512] = "";
	const int rc = cl_document_export_legacy(doc, file.c_str(), format, why, sizeof why);
	if (rc == 0) { note("Exported."); return; }
	showMessage(hwnd, rc > 0 ? Tone::Info : Tone::Warning,
	            rc > 0 ? "Exported, with one thing left out" : "The circuit couldn't be exported", why);
}

namespace {

// Write a WIC bitmap to a PNG file.
bool savePng(IWICImagingFactory* wic, IWICBitmapSource* bmp, const std::string& file) {
	IWICStream* stream = nullptr;
	IWICBitmapEncoder* enc = nullptr;
	IWICBitmapFrameEncode* frame = nullptr;
	const bool ok = SUCCEEDED(wic->CreateStream(&stream)) &&
	                SUCCEEDED(stream->InitializeFromFilename(W(file).c_str(), GENERIC_WRITE)) &&
	                SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
	                SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) &&
	                SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
	                SUCCEEDED(frame->WriteSource(bmp, nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
	if (frame) frame->Release();
	if (enc) enc->Release();
	if (stream) stream->Release();
	return ok;
}

IWICImagingFactory* wicFactory() {
	static IWICImagingFactory* f = [] {
		IWICImagingFactory* made = nullptr;
		CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&made));
		return made;
	}();
	return f;
}

}  // namespace

// Export the page in front as a picture (Export.cpp).
void CircuitWindow::exportImage() { showExportImage(this, currentPage()); }
// Export Lab Report: LabReport.cpp.
void CircuitWindow::exportReport() { showExportReport(this); }

void CircuitWindow::print() {
	const int page = currentPage();
	double l, b, r, t;
	if (!cl_document_page_bounds(doc, page, &l, &b, &r, &t)) { note("This page is empty: nothing to print."); return; }
	PRINTDLGW pd = {};
	pd.lStructSize = sizeof pd;
	pd.hwndOwner = hwnd;
	pd.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION | PD_USEDEVMODECOPIESANDCOLLATE;
	// Wide circuits print across the page.
	if ((r - l) > (t - b)) {
		HGLOBAL mode = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DEVMODEW));
		if (DEVMODEW* dm = (DEVMODEW*)GlobalLock(mode)) {
			dm->dmSize = sizeof(DEVMODEW);
			dm->dmFields = DM_ORIENTATION;
			dm->dmOrientation = DMORIENT_LANDSCAPE;
			GlobalUnlock(mode);
			pd.hDevMode = mode;
		}
	}
	if (!PrintDlgW(&pd)) {
		if (pd.hDevMode) GlobalFree(pd.hDevMode);
		if (pd.hDevNames) GlobalFree(pd.hDevNames);
		return;
	}
	HDC dc = pd.hDC;
	const std::wstring name = W(displayName());
	DOCINFOW di = { sizeof di, name.c_str(), nullptr, nullptr, 0 };
	bool ok = false;
	const bool docStarted = StartDocW(dc, &di) > 0;
	const bool cancelled = !docStarted && GetLastError() == ERROR_CANCELLED;   // Print to PDF's Cancel
	const bool pageStarted = docStarted && StartPage(dc) > 0;
	if (pageStarted) {
		const int pw = GetDeviceCaps(dc, HORZRES), ph = GetDeviceCaps(dc, VERTRES);
		const double dpiX = GetDeviceCaps(dc, LOGPIXELSX);
		// Points of 1/72 inch, as the Mac prints: lines a point wide.
		const double pointsPerPixel = 72.0 / std::max(1.0, dpiX);
		ID2D1DCRenderTarget* rt = nullptr;
		const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
			D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
		RECT area = { 0, 0, pw, ph };
		if (SUCCEEDED(d2dFactory()->CreateDCRenderTarget(&props, &rt)) && SUCCEEDED(rt->BindDC(dc, &area))) {
			rt->BeginDraw();
			rt->Clear(D2D1::ColorF(1, 1, 1, 1));
			rt->SetTransform(D2D1::Matrix3x2F::Scale((float)(1 / pointsPerPixel), (float)(1 / pointsPerPixel)));
			cl_document_draw_fitted(doc, page, rt, pw * pointsPerPixel, ph * pointsPerPixel, 12, 1, CL_STYLE_PRINT);
			ok = SUCCEEDED(rt->EndDraw());
		}
		if (rt) rt->Release();
	}
	// A page that didn't draw isn't sent (it would print blank): the job is
	// called off, as is one whose page couldn't start or finish.
	if (!(pageStarted && ok && EndPage(dc) > 0 && EndDoc(dc) > 0)) {
		if (docStarted) AbortDoc(dc);
		ok = false;
	}
	DeleteDC(dc);
	if (pd.hDevMode) GlobalFree(pd.hDevMode);
	if (pd.hDevNames) GlobalFree(pd.hDevNames);
	if (!ok && !cancelled) showMessage(hwnd, Tone::Error, "The page couldn't be printed", "");
}

bool CircuitWindow::screenshot(const std::string& file, HWND other) {
	HWND target = other ? other : hwnd;
	RECT rc;
	GetWindowRect(target, &rc);
	const int w = rc.right - rc.left, h = rc.bottom - rc.top;
	HDC screen = GetDC(nullptr);
	HDC mem = CreateCompatibleDC(screen);
	HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
	HGDIOBJ old = SelectObject(mem, bmp);
	const bool drawn = PrintWindow(target, mem, PW_RENDERFULLCONTENT) != FALSE;
	SelectObject(mem, old);
	bool ok = false;
	IWICImagingFactory* wic = wicFactory();
	IWICBitmap* wb = nullptr;
	if (drawn && wic && SUCCEEDED(wic->CreateBitmapFromHBITMAP(bmp, nullptr, WICBitmapIgnoreAlpha, &wb))) {
		ok = savePng(wic, wb, file);
		wb->Release();
	}
	DeleteObject(bmp);
	DeleteDC(mem);
	ReleaseDC(nullptr, screen);
	return ok;
}

namespace {

// The window's client area as it is on the screen, whatever is over it
// (focus mode's sliding pictures), as a PNG.
bool screenPng(HWND w, const std::string& file) {
	RECT r;
	GetClientRect(w, &r);
	POINT o = { 0, 0 };
	ClientToScreen(w, &o);
	HDC screen = GetDC(nullptr);
	HDC mem = CreateCompatibleDC(screen);
	HBITMAP bmp = CreateCompatibleBitmap(screen, std::max(1L, r.right), std::max(1L, r.bottom));
	HGDIOBJ old = SelectObject(mem, bmp);
	const bool copied = BitBlt(mem, 0, 0, r.right, r.bottom, screen, o.x, o.y, SRCCOPY | CAPTUREBLT) != FALSE;
	SelectObject(mem, old);
	bool ok = false;
	IWICImagingFactory* wic = wicFactory();
	IWICBitmap* wb = nullptr;
	if (copied && wic && SUCCEEDED(wic->CreateBitmapFromHBITMAP(bmp, nullptr, WICBitmapIgnoreAlpha, &wb))) {
		ok = savePng(wic, wb, file);
		wb->Release();
	}
	DeleteObject(bmp);
	DeleteDC(mem);
	ReleaseDC(nullptr, screen);
	return ok;
}

void pumpUntil(double until) {
	while (nowSeconds() < until) {
		MSG m;
		// (A slide always has a message waiting: the time is checked at each.)
		while (nowSeconds() < until && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&m);
			DispatchMessageW(&m);
		}
		Sleep(1);
	}
}

}  // namespace

bool CircuitWindow::focusFrames(const std::string& dir, std::string& report) {
	CreateDirectoryW(W(dir).c_str(), nullptr);
	bool ok = true;
	auto shot = [&](const std::string& name) {
		const bool wrote = screenPng(hwnd, dir + "\\" + name + ".png");
		if (!wrote) report += "couldn't write " + name + ".png\n";
		ok = ok && wrote;
	};
	report += strf("focus frames: Windows' animations %s (the test slides either way)\n", reduceMotion() ? "OFF" : "on");
	gFocusSlideAlways = true;
	SetForegroundWindow(hwnd);
	BringWindowToTop(hwnd);
	pumpUntil(nowSeconds() + 0.5);
	if (focusOn) {
		toggleFocusMode();
		pumpUntil(nowSeconds() + 0.6);
	}
	shot("0-start");
	// At full speed: how evenly the frames came.
	for (int round = 0; round < 4; round++) {
		const bool in = !focusOn;
		toggleFocusMode();
		pumpUntil(nowSeconds() + kSlideTime + 0.3);
		report += strf("%s focus mode at full speed: %d frames over %.0f ms, the longest gap %.1f ms; %.1f ms to set up\n", in ? "into" : "out of",
		               gLastSlideFrames, kSlideTime * 1000, gLastSlideGap * 1000, gLastSlideSetup * 1000);
		report += "  a frame (ms): " + gLastSlideTimes + "; setting up (ms): " + gLastSlideStages + "\n";
	}
	// Every picture and its window given back (the session check runs with
	// Windows' animations off on CI, so it never slides).
	const long gdi = (long)GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), user = (long)GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
	for (int k = 0; k < 20; k++) {
		toggleFocusMode();
		pumpUntil(nowSeconds() + kSlideTime + 0.15);
	}
	const long moreGdi = (long)GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) - gdi, moreUser = (long)GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS) - user;
	const bool kept = moreGdi > 2 || moreUser > 2;
	report += strf("%s 20 slides kept %+ld GDI and %+ld USER objects\n", kept ? "FAIL" : "PASS", moreGdi, moreUser);
	ok = ok && !kept;
	shot("1-after-full-speed");
	// Ten times slower, pictures a fifth of the way at a time.
	gFocusSlideScale = 10;
	for (int round = 0; round < 2; round++) {
		const std::string name = strf("%d-%s", round + 2, focusOn ? "leave" : "enter");
		toggleFocusMode();
		const double start = nowSeconds(), length = kSlideTime * gFocusSlideScale;
		for (int k = 1; k <= 4; k++) {
			pumpUntil(start + length * k / 5);
			shot(strf("%s-%d", name.c_str(), k * 20));
		}
		pumpUntil(start + length + 0.5);
		shot(name + "-end");
		ok = screenshot(dir + "\\" + name + "-end-window.png") && ok;
	}
	gFocusSlideScale = 1;
	// Again before it's done, three times: in, out, in; then out.
	for (int k = 0; k < 3; k++) {
		toggleFocusMode();
		pumpUntil(nowSeconds() + 0.08);
	}
	pumpUntil(nowSeconds() + 0.6);
	ok = screenshot(dir + "\\4-quick-in.png") && ok;
	toggleFocusMode();
	pumpUntil(nowSeconds() + 0.6);
	ok = screenshot(dir + "\\4-quick-out.png") && ok;
	// Maximised, and the window made smaller part way (the slide ends there).
	ShowWindow(hwnd, SW_MAXIMIZE);
	pumpUntil(nowSeconds() + 0.6);
	shot("5-max-start");
	gFocusSlideScale = 10;
	toggleFocusMode();
	pumpUntil(nowSeconds() + kSlideTime * 5);
	shot("5-max-enter-50");
	ShowWindow(hwnd, SW_RESTORE);
	pumpUntil(nowSeconds() + 0.6);
	shot("5-restored-in-focus");
	gFocusSlideScale = 1;
	toggleFocusMode();
	pumpUntil(nowSeconds() + 0.6);
	shot("5-end");
	gFocusSlideAlways = false;
	return ok;
}

// ---- Editing ---------------------------------------------------------------------

void CircuitWindow::refreshAfterHistory() {
	// An undo or redo that closed or reopened a page shows that page.
	if (cl_document_page_count(doc) != lastPageCount) {
		const int show = cl_document_page_to_show(doc);
		// In a split, a page reopened goes back to the side it closed from;
		// one closed again is closed as Close Tab does it.
		int gone = -1, gonePane = 0;
		bool goneCurrent = false, goneFront = false;
		uint64_t otherFront = 0;
		if (splitOpen()) {
			for (uint64_t key : closedSideKeys)
				if (cl_document_page_index(doc, key) >= 0) sideKeys.insert(key);
			for (int i = 0; i < (int)canvases.size() && gone < 0; i++) {
				const uint64_t key = canvases[i]->pageKey();
				if (cl_document_page_index(doc, key) >= 0) continue;
				gone = i;
				gonePane = paneOf(canvases[i]);
				goneCurrent = i == current;
				goneFront = frontKeys[gonePane] == key;
				otherFront = frontKeys[1 - gonePane];
			}
		}
		syncTabs();
		if (gone >= 0) {
			showAfterSplitClose(gonePane, gone, goneCurrent, goneFront, otherFront);
		} else if (show >= 0 && show < (int)canvases.size()) {
			current = show;
			pageSwitched();
			appearStart = nowSeconds();
		}
	}
	// A drawing step: its page in front.
	const int inkPage = cl_ink_history_page(doc);
	if (inkPage >= 0 && inkPage < (int)canvases.size() && inkPage != currentPage()) showPage(inkPage);
	edited();
}

// Undo or Redo with a Tidy Up on show: the engine keeps it first, as any
// edit does (cl_edit_undo/redo settle it), so it's kept here first, through
// endTidy, which tells the window. Left to the engine, a Redo kept it (and
// dropped the redo step) with the window never told: the preview's bar
// stayed up, and nothing was saved. Undo then takes the kept tidy back.
void CircuitWindow::undo() {
	if (simViewOn) return;
	if (Canvas* c = currentCanvas()) if (c->isDragging()) c->cancelDrag();
	if (tidyActive()) endTidy(true);
	if (cl_edit_undo(doc)) refreshAfterHistory();
	else MessageBeep(MB_OK);
}

void CircuitWindow::redo() {
	if (simViewOn) return;
	if (Canvas* c = currentCanvas()) if (c->isDragging()) c->cancelDrag();
	if (tidyActive()) endTidy(true);
	if (cl_edit_redo(doc)) refreshAfterHistory();
	else MessageBeep(MB_OK);
}

void CircuitWindow::copy() {
	const std::string text = cl_edit_copy(doc, currentPage());
	if (text.empty()) { note("Nothing is selected to copy."); return; }
	setClipboardText(hwnd, text);
	note("Copied.");
}

void CircuitWindow::cut() {
	// Locked parts stay: copied and taken away are the others.
	const int held = cl_edit_deselect_locked(doc, currentPage());
	const std::string text = cl_edit_copy(doc, currentPage());
	if (!text.empty()) {
		setClipboardText(hwnd, text);
		cl_edit_delete(doc, currentPage());
	}
	edited();
	if (held > 0) note(kLockedNote);
}

bool CircuitWindow::placePoint(double& wx, double& wy) const {
	Canvas* c = currentCanvas();
	if (c == nullptr) return false;
	if (!c->pointerWorld(wx, wy)) c->center(wx, wy);
	return true;
}

void CircuitWindow::floatSelection(double wx, double wy) {
	if (cl_edit_float_begin(doc, currentPage(), wx, wy)) {
		if (Canvas* c = currentCanvas()) c->focus();
	}
	edited();
}

bool CircuitWindow::isFloating() const { return cl_edit_is_floating(doc); }

void CircuitWindow::cancelFloating() {
	if (!isFloating()) return;
	// It was never placed, so take it back.
	cl_edit_cancel(doc);
	cl_edit_undo(doc);
	edited();
}

void CircuitWindow::paste() {
	if (!canEdit()) { lockNudge(); return; }
	const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
	std::string text;
	if (!clipboardText(hwnd, text) || text.empty()) { note("Nothing to paste."); return; }
	pasteText(text, true, shift);
}

void CircuitWindow::pasteText(const std::string& text, bool floating, bool shift) {
	double wx, wy;
	if (!canEdit() || !placePoint(wx, wy)) return;
	const char* back = nullptr;
	if (!cl_edit_paste(doc, currentPage(), text.c_str(), wx, wy, shift, &back)) { note("Nothing to paste."); return; }
	if (back && *back) setClipboardText(hwnd, back);
	if (floating) floatSelection(wx, wy);
	else edited();
}

void CircuitWindow::duplicate() {
	double wx, wy;
	if (!canEdit() || !placePoint(wx, wy)) return;
	const std::string text = cl_edit_copy(doc, currentPage());
	if (text.empty()) return;
	if (prefs().duplicateUsesClipboard) setClipboardText(hwnd, text);
	const char* back = nullptr;
	cl_edit_paste(doc, currentPage(), text.c_str(), wx, wy, false, &back);
	floatSelection(wx, wy);
}

void CircuitWindow::selectAll() { cl_edit_select_all(doc, currentPage()); redraw(); selectionChanged(); }
void CircuitWindow::selectNone() { cl_edit_select_none(doc, currentPage()); redraw(); selectionChanged(); }
void CircuitWindow::deleteSelection() { cl_edit_delete(doc, currentPage()); edited(); noteLockedHeld(); }
void CircuitWindow::rotate() { cl_edit_rotate(doc, currentPage()); edited(); noteLockedHeld(); }
void CircuitWindow::straighten() { cl_edit_straighten(doc, currentPage()); edited(); }
void CircuitWindow::nudge(double dx, double dy) { cl_edit_nudge(doc, currentPage(), dx, dy); edited(); noteLockedHeld(); }

// ---- Parts locked in place ------------------------------------------------------

void CircuitWindow::noteLockedHeld() {
	if (cl_edit_locked_held(doc)) note(kLockedNote);
}

int CircuitWindow::selectedLockedCount(bool locked) const { return cl_edit_selected_locked_count(doc, currentPage(), locked); }

void CircuitWindow::lockSelection(bool lock) {
	if (!canEdit()) { lockNudge(); return; }
	const int n = cl_edit_lock_selection(doc, currentPage(), lock);
	if (n <= 0) return;
	edited();
	const std::string parts = n == 1 ? "1 part" : strf("%d parts", n);
	note(lock ? "Locked " + parts + " in place." : "Unlocked " + parts + ".");
}

// ---- A part's own colour -------------------------------------------------------------

namespace {

// A round swatch for a Colour menu item, `size` pixels (premultiplied, so
// its edge is smooth on any menu). A hollow ring for Default. A menu doesn't
// own its items' bitmaps (DestroyMenu leaves them), so whoever fills the menu
// keeps them and frees them once the menu is gone (freeSwatches). They used
// to be kept for good in a cache keyed by colour and size, which grew with
// every custom colour and every DPI the window met.
HBITMAP colorSwatch(const partcolor::Rgb* c, int size) {
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof bi.bmiHeader;
	bi.bmiHeader.biWidth = size;
	bi.bmiHeader.biHeight = -size;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void* bits = nullptr;
	HBITMAP b = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (b == nullptr || bits == nullptr) return nullptr;
	uint32_t* px = static_cast<uint32_t*>(bits);
	const double mid = (size - 1) / 2.0, radius = size / 2.0 - 1.5;
	for (int y = 0; y < size; y++)
		for (int x = 0; x < size; x++) {
			const double d = std::hypot(x - mid, y - mid);
			double a = std::max(0.0, std::min(1.0, radius + 0.5 - d));   // inside the disc
			double r = 0, g = 0, bl = 0;
			if (c) {
				// The colour, with a faint grey edge so a pale one still has a shape.
				const double edge = std::max(0.0, std::min(1.0, 1.0 - std::fabs(d - radius + 0.5)));
				r = c->r * (1 - edge * 0.3) + 0.5 * edge * 0.3;
				g = c->g * (1 - edge * 0.3) + 0.5 * edge * 0.3;
				bl = c->b * (1 - edge * 0.3) + 0.5 * edge * 0.3;
			} else {
				// A ring in mid grey.
				a = std::max(0.0, std::min(1.0, 1.2 - std::fabs(d - radius + 0.6)));
				r = g = bl = 0.55;
			}
			const auto ch = [&](double v) { return (uint32_t)std::lround(std::max(0.0, std::min(1.0, v)) * a * 255); };
			px[y * size + x] = ((uint32_t)std::lround(a * 255) << 24) | (ch(r) << 16) | (ch(g) << 8) | ch(bl);
		}
	return b;
}

void setItemBitmap(HMENU m, UINT command, HBITMAP b, std::vector<HBITMAP>& kept) {
	if (b == nullptr) return;
	kept.push_back(b);
	MENUITEMINFOW mi = { sizeof mi };
	mi.fMask = MIIM_BITMAP;
	mi.hbmpItem = b;
	SetMenuItemInfoW(m, command, FALSE, &mi);
}

}  // namespace

void freeSwatches(std::vector<HBITMAP>& swatches) {
	for (HBITMAP b : swatches) DeleteObject(b);
	swatches.clear();
}

void CircuitWindow::fillColorMenu(HMENU m, std::vector<HBITMAP>& swatches) {
	while (GetMenuItemCount(m) > 0) DeleteMenu(m, 0, MF_BYPOSITION);
	// The items that showed the last ones are gone: free them.
	freeSwatches(swatches);
	const int size = std::max(12, MulDiv(14, (int)GetDpiForWindow(hwnd), 96));
	// Each name with a letter of its own to pick it by (Default's D, Custom's C, Apply's A).
	std::string used = "dca";
	auto withKey = [&used](const std::string& name) {
		for (size_t i = 0; i < name.size(); i++) {
			const char k = (char)tolower((unsigned char)name[i]);
			if (!isalpha((unsigned char)k) || used.find(k) != std::string::npos) continue;
			used += k;
			return name.substr(0, i) + "&" + name.substr(i);
		}
		return name;
	};
	item(m, CMD_PART_COLOR_DEFAULT, "&Default");
	setItemBitmap(m, CMD_PART_COLOR_DEFAULT, colorSwatch(nullptr, size), swatches);
	for (int i = 0; i < partcolor::count(); i++) {
		partcolor::Rgb c;
		const std::string name = partcolor::name(i, &c);
		item(m, CMD_PART_COLOR + i, withKey(name).c_str());
		setItemBitmap(m, CMD_PART_COLOR + i, colorSwatch(&c, size), swatches);
	}
	item(m, CMD_PART_COLOR_CUSTOM, "&Custom\u2026");
	partcolor::Rgb now;
	if (cl_edit_selection_color(doc, currentPage(), &now.r, &now.g, &now.b) == CL_COLOR_OWN && partcolor::presetOf(now) < 0)
		setItemBitmap(m, CMD_PART_COLOR_CUSTOM, colorSwatch(&now, size), swatches);
	// Apply to All: for one part, when there are others like it on the page.
	const long g = cl_edit_single_gate(doc, currentPage());
	if (g >= 0 && cl_document_count_same_type(doc, currentPage(), g) > 1) {
		separator(m);
		const char* caption = cl_gate_caption(doc, g);
		item(m, CMD_PART_COLOR_SAME_TYPE, strf("&Apply to All %s Parts", caption && *caption ? caption : "These").c_str());
	}
}

void CircuitWindow::colorParts(int command) {
	if (!canEdit()) { lockNudge(); return; }
	const int page = currentPage();
	partcolor::Rgb c;
	if (command == CMD_PART_COLOR_SAME_TYPE) {
		const long g = cl_edit_single_gate(doc, page);
		if (g < 0) return;
		const bool own = cl_gate_color(doc, g, &c.r, &c.g, &c.b);
		const int all = cl_document_count_same_type(doc, page, g);
		const std::string caption = cl_gate_caption(doc, g) ? cl_gate_caption(doc, g) : "";
		if (cl_edit_color_same_type(doc, page, g, own, c.r, c.g, c.b) <= 0) {
			note(strf("All %d %s parts here are this colour already.", all, caption.c_str()));
			return;
		}
		edited();
		note(strf("All %d %s parts here are %s now.", all, caption.c_str(), own ? "this colour" : "the default colour"));
		return;
	}
	bool own = true;
	if (command == CMD_PART_COLOR_DEFAULT) {
		own = false;
	} else if (command == CMD_PART_COLOR_CUSTOM) {
		if (cl_edit_selection_color(doc, page, &c.r, &c.g, &c.b) != CL_COLOR_OWN) partcolor::name(0, &c);
		if (!partcolor::pick(hwnd, c)) return;
	} else if (command >= CMD_PART_COLOR && command < CMD_PART_COLOR + partcolor::count()) {
		partcolor::name(command - CMD_PART_COLOR, &c);
	} else {
		return;
	}
	if (cl_edit_color_selection(doc, page, own, c.r, c.g, c.b) > 0) edited();
}

void CircuitWindow::unlockAllParts() {
	if (!canEdit()) { lockNudge(); return; }
	const int n = cl_edit_unlock_all(doc, currentPage());
	if (n <= 0) return;
	edited();
	note(n == 1 ? "Unlocked 1 part." : strf("Unlocked all %d parts.", n));
}

void CircuitWindow::tidy(int mode) {
	tidyKey = cl_document_page_id(doc, currentPage());
	if (!cl_edit_tidy_begin(doc, currentPage(), mode < 0 ? prefs().tidyMode : mode)) note("Nothing to tidy on this page.");
	edited();
}

void CircuitWindow::endTidy(bool keep) {
	cl_edit_tidy_end(doc, keep);
	edited();
	if (Canvas* c = currentCanvas()) c->focus();
}

void CircuitWindow::switchTidyMode() {
	// Only a preview on show turns the other way (a click on a banner button
	// drawn just before it settled would start one on the page it was on).
	if (!cl_edit_tidy_active(doc)) return;
	const int other = 1 - cl_edit_tidy_mode(doc);
	const int at = cl_document_page_index(doc, tidyKey);   // the page being tidied
	const int page = at >= 0 ? at : currentPage();
	cl_edit_tidy_end(doc, false);
	tidyKey = cl_document_page_id(doc, page);
	cl_edit_tidy_begin(doc, page, other);
	edited();
	if (Canvas* c = currentCanvas()) c->focus();
}

bool CircuitWindow::tidyActive() const { return cl_edit_tidy_active(doc); }

void CircuitWindow::connectNearby(bool quietly) {
	Canvas* c = currentCanvas();
	if (!canEdit() || c == nullptr) return;
	const int n = cl_edit_connect_nearby(doc, currentPage(), c->unitsPerPoint());
	if (n > 0) note(strf("Connected %d pin%s.", n, n == 1 ? "" : "s"));
	else if (!quietly) note("Nothing close enough to connect.");
	edited();
}

void CircuitWindow::quickAdd() { showQuickAdd(this); }

void CircuitWindow::addGateOnNextMove(const std::string& name) {
	if (!canEdit()) { lockNudge(); return; }
	pendingGate = name;
	note("Move onto the canvas: the gate follows the pointer until you click to drop it.");
	if (Canvas* c = currentCanvas()) {
		c->focus();
		// Already over the canvas (the keyboard chose it): there at once.
		double wx, wy;
		if (c->pointerWorld(wx, wy)) placePendingGate(wx, wy);
	}
}

bool CircuitWindow::placePendingGate(double wx, double wy) {
	if (pendingGate.empty()) return false;
	// Over the other side of a split: that side's page takes it.
	POINT p;
	GetCursorPos(&p);
	const HWND under = WindowFromPoint(p);
	for (int pane = 0; pane < 2; pane++)
		if (Canvas* c = paneCanvas(pane)) if (c->widget() == under && c != currentCanvas()) activatePane(pane);
	const std::string name = pendingGate;
	pendingGate.clear();
	return addGateFloating(name, wx, wy);
}

bool CircuitWindow::addGateFloating(const std::string& name, double wx, double wy) {
	// A gate still on the pointer (chosen earlier, never dropped) is taken
	// back, as Escape would, rather than left wherever the pointer left it.
	cancelFloating();
	if (!canEdit()) { lockNudge(); return false; }
	// One of My Parts: its gates and wires, pasted, on the pointer.
	if (parts::isPart(name)) {
		parts::Part p;
		if (!parts::find(name, p)) return false;
		const std::string text = p.text();
		const char* back = nullptr;
		if (!cl_edit_paste(doc, currentPage(), text.c_str(), wx, wy, true, &back)) return false;
		floatSelection(wx, wy);
		redraw();
		return true;
	}
	if (!cl_edit_add_gate(doc, currentPage(), name.c_str(), wx, wy)) return false;
	floatSelection(wx, wy);
	redraw();
	return true;
}

void CircuitWindow::showSettings() {
	const long g = cl_edit_single_gate(doc, currentPage());
	if (g < 0) return;
	int addressBits = 0, dataBits = 0;
	if (cl_ram_info(doc, g, &addressBits, &dataBits)) showRamEditor(this, g);
	else showGateSettings(this, g);
}

// ---- The right-click menu ------------------------------------------------------

void CircuitWindow::showContextMenu(int target, double wx, double wy, POINT screen) {
	HMENU m = CreatePopupMenu();
	switch (target) {
	case CL_CONTEXT_PIN:
		item(m, CMD_DISCONNECT, "&Disconnect");
		break;
	case CL_CONTEXT_WIRE:
		item(m, CMD_STRAIGHTEN, "&Straighten Route\tS");
		separator(m);
		item(m, CMD_DELETE, "&Delete\tDel");
		break;
	case CL_CONTEXT_GATE: {
		// Locked parts (all of the selection): Unlock Part in place of the
		// things they refuse. "Part", so it isn't taken for the circuit's own
		// lock (Simulate > Lock the Circuit).
		const int lockedN = selectedLockedCount(true);
		const bool locked = lockedN > 0 && selectedLockedCount(false) == 0;
		item(m, CMD_GATE_SETTINGS, "&Settings…");
		if (!locked) item(m, CMD_ROTATE, "&Rotate\tR");
		item(m, CMD_STRAIGHTEN, "Straighten Its &Wires\tS");
		separator(m);
		if (!locked) item(m, CMD_CUT, "Cu&t\tCtrl+X");
		item(m, CMD_COPY, "&Copy\tCtrl+C");
		item(m, CMD_DUPLICATE, "D&uplicate\tCtrl+D");
		separator(m);
		if (locked) {
			item(m, CMD_UNLOCK_PARTS, lockedN > 1 ? "&Unlock Parts" : "&Unlock Part");
		} else {
			item(m, CMD_LOCK_PARTS, "&Lock in Place");
			if (lockedN > 0) item(m, CMD_UNLOCK_PARTS, lockedN > 1 ? "&Unlock Parts" : "&Unlock Part");
		}
		// Its own colour (or every selected part's).
		{
			HMENU colors = CreatePopupMenu();
			fillColorMenu(colors, menuSwatches);
			updateMenu(colors);
			AppendMenuW(m, MF_POPUP | (canEdit() ? 0 : MF_GRAYED), (UINT_PTR)colors, L"C&olour");
		}
		if (!locked) {
			separator(m);
			item(m, CMD_DELETE, "&Delete\tDel");
		}
		break;
	}
	default:
		item(m, CMD_PASTE, "&Paste\tCtrl+V");
		item(m, CMD_SELECT_ALL, "Select &All\tCtrl+A");
		item(m, CMD_ADD_GATE, "&Add a Gate…\tA");
		separator(m);
		item(m, CMD_ZOOM_FIT, "Zoom to &Fit\tCtrl+0");
		break;
	}
	updateMenu(m);
	const int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, hwnd, nullptr);
	DestroyMenu(m);
	freeSwatches(menuSwatches);   // its Colour items' swatches (the menu didn't own them)
	if (cmd == CMD_DISCONNECT) {
		if (Canvas* c = currentCanvas()) {
			cl_edit_disconnect_pin(doc, currentPage(), wx, wy, c->unitsPerPoint());
			edited();
		}
	} else if (cmd) {
		run(cmd);
	}
}

// ---- Simulation --------------------------------------------------------------------

void CircuitWindow::setRunning(bool run) {
	isRunning = run;
	cl_document_set_running(doc, run);
	lastTick = nowSeconds();
	updateRunUI();
}

void CircuitWindow::stepOnce() {
	// Stepping a running circuit means little: pause first.
	if (isRunning) setRunning(false);
	cl_document_step(doc);
	circuitAdvancedByUser();
	redraw();
	if (scope) scope->update();
}

bool CircuitWindow::hasManualClock() const { return cl_document_manual_clock_count(doc, currentPage()) > 0; }

void CircuitWindow::stepClock() {
	if (!cl_document_clock_step(doc, currentPage())) {
		note("No clock here moves on Step Clock. Double-click a clock and turn on \u201COnly on Step Clock\u201D.");
		return;
	}
	advancedByHand();
}

void CircuitWindow::advancedByHand() {
	circuitAdvancedByUser();   // Predict: once revealed, a new round
	redraw();
	if (scope) scope->update();
}

void CircuitWindow::setStepMs(int ms) {
	if (ms < 1 || ms > 500 || ms == cl_document_step_ms(doc)) return;
	cl_document_set_step_ms(doc, ms);
	note(strf("Each step is now %d ms of circuit time.", cl_document_step_ms(doc)));
}

void CircuitWindow::toggleSimView() {
	// The look changes with a short fade (the Mac eases its bar over 0.18 s).
	fade::crossfade(hwnd, nullptr, 180);
	simViewOn = !simViewOn;
	cl_edit_hover_clear(doc);   // what was lit belongs to the other mode
	if (simViewOn) {
		if (Canvas* c = currentCanvas()) c->cancelDrag();
		// Parts on the pointer (a paste, a duplicate, a new gate) were never put down:
		// taken back, as Escape does (and as Linux does).
		if (isFloating()) cancelFloating();
		cl_edit_cancel(doc);
		// Tidy Up's preview is kept, as any other key keeps it: an edit, so the title's *,
		// Undo and autosave hear of it (they didn't: the title said saved until the next edit).
		if (cl_edit_tidy_active(doc)) {
			cl_edit_tidy_end(doc, true);
			edited();
		}
		cl_edit_select_none(doc, currentPage());
		pendingGate.clear();
		if (!isRunning) setRunning(true);   // "Run" means run
	}
	if (notes) notes->themeChanged();   // dark in Simulation View, as the canvas is
	updateActions();
	updateBanner();
	for (Canvas* c : canvases) c->redraw();
	if (Canvas* c = currentCanvas()) c->focus();
}

void CircuitWindow::toggleLock() {
	lockedOn = !lockedOn;
	if (lockedOn) {
		if (Canvas* c = currentCanvas()) c->cancelDrag();
		pendingGate.clear();
	}
	note(lockedOn ? "Locked: switches still work; nothing else changes." : "Unlocked.");
	updateActions();
	updateBanner();
	if (Canvas* c = currentCanvas()) c->focus();
}

// ---- Drawing on the circuit (Ink.h) ------------------------------------------

std::string CircuitWindow::inkBlockedReason() const {
	switch (cl_ink_can_draw(doc, currentPage())) {
	case CL_INK_READ_ONLY: return ink::readOnlyNote();
	case CL_INK_FULL: return ink::fullNote();
	default: return std::string();
	}
}

void CircuitWindow::markEdited() {
	forceDirty = true;
	edited();
}

void CircuitWindow::inkEdited() {
	edited();
}

void CircuitWindow::setDrawing(bool on) {
	if (on == drawOn) return;
	drawOn = on;
	for (Canvas* c : canvases) c->drawingChanged();
	if (on) {
		if (isFloating()) cancelFloating();
		pendingGate.clear();
		cl_edit_cancel(doc);
		if (cl_edit_tidy_active(doc)) { cl_edit_tidy_end(doc, true); edited(); }
		if (!cl_ink_shown(doc)) {
			cl_ink_set_shown(doc, true);
			markEdited();
			note("Drawing shown.");
		} else {
			note("Draw: P pen, H highlighter, E eraser, 1 2 3 width. Escape when you're done.");
		}
		const std::string why = inkBlockedReason();
		if (!why.empty()) note(why);
	} else {
		cl_ink_cancel(doc);
		cl_ink_hover_clear(doc);
		note("");
	}
	updateActions();
	for (Canvas* c : canvases) c->redraw();
	if (Canvas* c = currentCanvas()) c->focus();
}

void CircuitWindow::toggleNotes() {
	notesOpen = !notesOpen;
	if (notesOpen && notes == nullptr) {
		notes = new NotesPanel(this, hwnd);
		setFontTree(notes->widget(), uiFont(dpi));
		notes->dpiChanged();
	}
	layout();
	if (notesOpen && notes) notes->focus();
	else if (Canvas* c = currentCanvas()) c->focus();
	updateActions();
}

void CircuitWindow::showNotesMatch(const std::string& query) {
	if (!notesOpen) toggleNotes();
	if (notes) notes->select(query);
}

void CircuitWindow::setDrawingShown(bool shown) {
	if (cl_ink_shown(doc) == shown) return;
	if (!shown && drawOn) setDrawing(false);
	cl_ink_set_shown(doc, shown);
	markEdited();
	for (Canvas* c : canvases) c->redraw();
	note(shown ? "Drawing shown." : "Drawing hidden.");
}

void CircuitWindow::clearDrawing() {
	if (pageInkReadOnly()) { note(ink::readOnlyNote()); return; }
	if (!pageHasInk()) { note("Nothing drawn on this page."); return; }
	// Asked first, as the website does (it's one Undo away, and says so).
	if (!askConfirm(hwnd, "Clear all drawing on this page?", "Every pen and highlighter stroke on this page goes. You can undo this.",
	                "Clear Drawing", "Cancel", true))
		return;
	const int n = cl_ink_clear(doc, currentPage());
	if (n <= 0) { note("Nothing drawn on this page."); return; }
	inkEdited();
	note("Cleared the drawing on this page. Undo brings it back.");
}

void CircuitWindow::setInkTool(int tool) {
	ink::setTool(tool);
	note(ink::toolName(tool));
	if (!drawOn) setDrawing(true);
	for (Canvas* c : canvases) c->inkToolChanged();
}

void CircuitWindow::setInkWidth(int index) {
	if (ink::tool() == ink::Eraser) return;
	ink::setWidthIndex(index);
	note(std::string(ink::widthName(index)) + " line");
	for (Canvas* c : canvases) c->inkToolChanged();
}

void CircuitWindow::setInkColor(int index) {
	if (ink::tool() == ink::Eraser || index < 0 || index >= (int)ink::colors().size()) return;
	ink::setColor(ink::colors()[index]);
	note(ink::colorName(ink::colors()[index], ink::drawsWithHighlighter()));
	for (Canvas* c : canvases) c->inkToolChanged();
}

void CircuitWindow::makeTruthTable() { showTruthTable(this, currentPage()); redraw(); }
void CircuitWindow::checkCircuit() { showTruthTable(this, currentPage(), true); redraw(); }

// The oscilloscope docks under the canvases, as on the Mac (Ctrl+G again,
// its close button or Escape in it puts it away).
void CircuitWindow::toggleScope() {
	if (scope && scopeOpen) {
		scopeOpen = false;
		scope->close();
		layout();
		if (Canvas* c = currentCanvas()) c->focus();
		return;
	}
	if (scope == nullptr) scope = new ScopeWindow(this);
	scopeOpen = true;
	layout();
	scope->present();
}

// ---- Pages ---------------------------------------------------------------------

void CircuitWindow::newPage() {
	int taken = cl_document_page_count(doc) + 1;
	std::vector<std::string> names;
	for (int i = 0; i < cl_document_page_count(doc); i++) names.push_back(pageName(i));
	while (std::find(names.begin(), names.end(), strf("Page %d", taken)) != names.end()) taken++;
	const int i = cl_document_add_page(doc);
	if (i < 0) return;
	cl_document_rename_page(doc, i, strf("Page %d", taken).c_str());
	syncTabs();
	// A new tab opens in the side you're working in.
	if (focusPane == 1 && splitOpen()) { sideKeys.insert(cl_document_page_id(doc, i)); syncTabs(); }
	current = i;
	pageSwitched();
	appearStart = nowSeconds();
	edited();
}

void CircuitWindow::closePage(int page) {
	if (cl_document_page_count(doc) < 2) return;
	// A tab with work on it asks first (wx CloseTabCanvas).
	if (cl_document_gate_count(doc, page) > 0 &&
	    !askConfirm(hwnd, "Close this tab?", "All work on this tab will be lost. " + shortcuts::keysFor(CMD_REOPEN_TAB, "Reopen Closed Tab") + " brings it back.", "Close Tab", "Cancel", true))
		return;
	for (Canvas* c : canvases) c->cancelDrag();
	cl_edit_select_none(doc, page);
	// In a split: where it was, so its side shows its neighbour and the other
	// side (and the side you're working in, if it wasn't this one) stay put.
	const bool split = splitOpen() && page >= 0 && page < (int)canvases.size();
	const int pane = split ? paneOf(canvases[page]) : 0;
	const bool wasCurrent = page == current, wasFront = split && frontKeys[pane] == canvases[page]->pageKey();
	const uint64_t otherFront = frontKeys[1 - pane];
	if (cl_document_close_page(doc, page)) {
		const int show = std::min(cl_document_page_to_show(doc), cl_document_page_count(doc) - 1);
		syncTabs();
		if (split) showAfterSplitClose(pane, page, wasCurrent, wasFront, otherFront);
		else if (show >= 0) { current = show; pageSwitched(); }
		edited();
	}
}

void CircuitWindow::reopenPage() {
	if (!cl_edit_undo_is_close_page(doc)) { note("No closed tab to reopen."); MessageBeep(MB_OK); return; }
	undo();
	appearStart = nowSeconds();
	note("Reopened the closed tab.");
}

// Renamed in place, on its tab (the Mac's).
void CircuitWindow::renamePage(int page) {
	if (page < 0 || page >= (int)canvases.size()) return;
	strips[paneOf(canvases[page])]->beginRename(page);
}

void CircuitWindow::cyclePage(int delta) {
	// Through the tabs of the side you're working in.
	const std::vector<int> order = panePages(focusPane);
	const int n = (int)order.size();
	if (n < 2) return;
	const int at = (int)(std::find(order.begin(), order.end(), current) - order.begin());
	showPage(order[((at + delta) % n + n) % n]);
}

// ---- App-wide ------------------------------------------------------------------

void CircuitWindow::toggleDark() {
	prefs().dark = !prefs().dark;
	if (prefs().themeMode == 0) prefs().themeMode = 3;   // the choice sticks
	prefs().save();
	applyTheme();
}

void CircuitWindow::togglePalette() {
	// In focus mode: the panel comes back with the toolbar.
	if (focusOn) { toggleFocusMode(); if (prefs().showPalette) return; }
	// The panel comes and goes with a short fade, as the Mac's.
	fade::crossfade(hwnd, nullptr, 170);
	prefs().showPalette = !prefs().showPalette;
	prefs().save();
	for (CircuitWindow* w : circuitWindows()) w->prefsChanged();
}

void CircuitWindow::showShortcuts() { showShortcutsWindow(hwnd); }

void CircuitWindow::rebuildRecentMenu() {
	while (GetMenuItemCount(recentMenu) > 0) DeleteMenu(recentMenu, 0, MF_BYPOSITION);
	const std::vector<library::Item> all = library::items();
	recentPaths.clear();
	int shown = 0;
	for (const library::Item& it : all) {
		// Ampersands in a name aren't mnemonics.
		std::string label;
		for (char c : it.name) { if (c == '&') label += '&'; label += c; }
		if (shown < 9) label = strf("&%d  ", shown + 1) + label;
		AppendMenuW(recentMenu, MF_STRING, CMD_RECENT + shown, W(label).c_str());
		recentPaths.push_back(it.circuit());
		if (++shown >= 10) break;
	}
	if (shown == 0) AppendMenuW(recentMenu, MF_STRING | MF_GRAYED, 0, L"No circuits yet");
}
