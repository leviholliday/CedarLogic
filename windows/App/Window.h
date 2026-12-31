// A circuit window: the menu bar and toolbar, the gate palette, a tab for
// each page (each its own canvas) and the status bar, around one open
// circuit. It runs that circuit's simulation clock while it's open, and every
// command -- menus, toolbar, the canvas's keys -- comes through here (the Mac
// app's CanvasController, the Linux app's CircuitWindow).

#ifndef CL_WINDOWS_WINDOW_H
#define CL_WINDOWS_WINDOW_H

#include "App.h"
#include "Commands.h"
#include "Formula.h"
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

class ActionsRail;
class Canvas;
class GatePalette;
class MiniMap;
class ScopeWindow;
class StatusBar;
class FindBar;
class NotesPanel;
class TabSwitcher;
class TabStrip;
class Toolbar;

// Step Clock's button, off because the page has no clock set to move only on it.
inline const char* stepClockOffTip() { return "Step Clock: first turn on \u201COnly on Step Clock\u201D in a clock's settings"; }

class CircuitWindow {
public:
	CircuitWindow(CLDocument* doc, const std::string& path);
	~CircuitWindow();

	HWND window() const { return hwnd; }
	CLDocument* document() const { return doc; }
	const std::string& filePath() const { return path; }
	// An untouched new circuit (a file opened next replaces it).
	bool isPristine() const;
	// Changes not saved yet: Tidy Up's preview on show counts (the circuit on
	// screen isn't the one saved; Esc puts it back, and edited again only if
	// it was before).
	bool isDirty() const;

	// Replace the circuit shown (open over an untouched new one).
	void replaceDocument(CLDocument* newDoc, const std::string& newPath);
	// A circuit brought back from a recovery copy: unsaved, under its name.
	void markRecovered(const std::string& name);

	// ---- For the canvas ----
	Canvas* currentCanvas() const;
	int currentPage() const;                // the engine's index of the page in front
	// Bumped on every edit (undo history, page changes...); the minimap's
	// cache key, so it regenerates only when the picture could have changed.
	unsigned editStamp() const { return changes; }
	void redrawMiniMap();
	bool simView() const { return simViewOn; }
	bool locked() const { return lockedOn; }
	bool canEdit() const { return !lockedOn && !simViewOn; }
	bool running() const { return isRunning; }
	double flowPhase() const { return phase; }
	double selectionFade() const;
	double appearProgress() const;
	// The opening card (the Mac's OpeningCard): seconds since it began, while
	// it plays; and what it says under the name.
	bool openingCard(double& t) const;
	static double cardFreeze;   // --card-frame: the card held at this moment
	std::string openingDetail() const;
	// A released selection box fading out.
	bool dragFadeBox(double& l, double& b, double& r, double& t, double& alpha) const;
	void fadeOutDragBox(double l, double b, double r, double t);
	void statusNeedsUpdate() { statusDirty = true; }
	// Where the pointer last was over the canvas, in the world (the status bar).
	void pointer(double& x, double& y) const { x = pointerX; y = pointerY; }

	void redraw();
	void pointerMoved(double wx, double wy);
	void selectionChanged();
	// After any edit: redraw, the title, the toolbar's state.
	void edited();
	void note(const std::string& message);
	void lockNudge();
	void showSettings();
	void showContextMenu(int target, double wx, double wy, POINT screen);
	// A gate chosen from the palette: it appears on the pointer at the next
	// move over the canvas.
	void addGateOnNextMove(const std::string& name);
	bool placePendingGate(double wx, double wy);
	bool hasPendingGate() const { return !pendingGate.empty(); }
	void clearPendingGate() { pendingGate.clear(); }
	bool addGateFloating(const std::string& name, double wx, double wy);
	bool isFloating() const;
	void cancelFloating();

	// ---- Commands ----
	void run(int command);
	// Save into Your Circuits (Ctrl+S also keeps a version).
	bool save();
	bool saveQuietly(bool explicitSave);
	bool exportCopy();
	void shareLink();
	// Close without saving (its circuit was deleted).
	void discard();
	// Open the circuit's file again (a version was restored).
	void reloadFromDisk(const std::string& message);
	// A circuit in Your Circuits was renamed.
	void libraryChanged();
	// Sync (SyncApp.h): when the last key or click went to this window (ms
	// since 1970); the circuit changed on disk under a window with nothing
	// unsaved (reloaded in place: the same tab, the same view); and the
	// circuit went (its window closes, or becomes a new circuit if it's the only one).
	int64_t lastInputMs() const { return lastInputAt; }
	void noteInput();
	// In the middle of something (a drag, a gate on the pointer, Tidy Up's
	// preview, a wire being drawn): saving now would keep it half done.
	bool busyEditing() const;
	void reloadFromSync(const std::string& fromDevice);
	void closeForSync();
	// A new circuit from a template: called `name`, and in Your Circuits.
	void startAs(const std::string& name);
	// My Parts gained or lost one.
	void partsChanged();
	// Build from Formula's circuit: on a new page (named), or beside this
	// page's circuit. False when nothing could be built.
	bool buildPlan(const formula::Plan& plan, bool onNewPage, const std::string& pageName);
	void exportImage();
	void exportReport();
	void exportOlder(int format);
	void print();
	void undo();
	void redo();
	void cut();
	void copy();
	void paste();
	void duplicate();
	void selectAll();
	void selectNone();
	void deleteSelection();
	void rotate();
	void straighten();
	// Parts locked in place (a teacher's starter parts): they stay put --
	// moves, Rotate, Delete and Cut leave them -- but wires, settings and
	// switches work as usual. Lock (or unlock) the selected parts; unlock
	// every one; after a move, delete or rotate, say why locked ones stayed.
	void lockSelection(bool lock);
	void unlockAllParts();
	// A part's own colour (Circuit > Colour, the right-click menu's): the
	// selected parts get Default, a ready-made colour, or Custom...; Apply to
	// All gives every part of the one selected part's type on the page its
	// colour. fillColorMenu builds the Colour menu for the selection now; its
	// swatch bitmaps go in `swatches`, freed at the next fill (or with
	// freeSwatches once the menu is destroyed).
	void colorParts(int command);
	void fillColorMenu(HMENU m, std::vector<HBITMAP>& swatches);
	void noteLockedHeld();
	int selectedLockedCount(bool locked) const;
	// Edit's one item: Unlock Part(s) when every selected part is locked.
	bool lockMenuUnlocks() const { return selectedLockedCount(true) > 0 && selectedLockedCount(false) == 0; }
	std::string unlockPartsTitle() const { return selectedLockedCount(true) > 1 ? "Unlock Parts" : "Unlock Part"; }
	void tidy(int mode = -1);
	void endTidy(bool keep);
	void switchTidyMode();
	bool tidyActive() const;
	void connectNearby(bool quietly);
	void nudge(double dx, double dy);
	void quickAdd();
	void setRunning(bool run);
	void toggleRunning() { setRunning(!isRunning); }
	void stepOnce();
	// Step Clock: each clock on the page set to "Only on Step Clock" makes one
	// full cycle (up, settle, down, settle); running or paused, it stays so.
	void stepClock();
	// Whether the page has such a clock (the toolbar's button is off without).
	bool hasManualClock() const;
	// A click moved the circuit on (a switch flipped, a clock stepped): show
	// it, and the oscilloscope.
	void advancedByHand();
	void setStepMs(int ms);
	void toggleSimView();
	void toggleLock();
	// Drawing on the circuit (Ink.h): Draw mode, the window's (both sides of
	// a split); Show or Hide Drawing, saved with the circuit but not an undo
	// step; Clear Drawing on This Page, one.
	bool drawing() const { return drawOn; }
	void setDrawing(bool on);
	void toggleDrawing() { setDrawing(!drawOn); }
	void setDrawingShown(bool shown);
	bool drawingShown() const { return cl_ink_shown(doc); }
	// A drawing that's hidden: the Draw button shows a dot.
	bool hasHiddenDrawing() const { return cl_ink_any(doc) && !cl_ink_shown(doc); }
	void clearDrawing();
	bool pageHasInk() const { return cl_ink_stroke_count(doc, currentPage()) > 0; }
	bool pageInkReadOnly() const { return cl_ink_page_read_only(doc, currentPage()); }
	// Why the tools can't draw on this page, or "".
	std::string inkBlockedReason() const;
	void setInkTool(int tool);
	void setInkWidth(int index);
	void setInkColor(int index);
	// The drawing changed (a stroke, an erase): an edit, and redrawn.
	void inkEdited();
	// The notes pane (Notes.h): shown or put away; Find's match in the notes.
	bool notesShown() const { return notesOpen; }
	void toggleNotes();
	void showNotesMatch(const std::string& query);
	// Shown or hidden is saved with the circuit, but isn't an undo step.
	void markEdited();
	void makeTruthTable();
	void checkCircuit();   // the truth table at its Check tab
	void toggleScope();
	void newPage();
	// Page links (docs/PAGE-LINKS.md): TO/FROM links connect by name only
	// between pages that share links. Each change is one undo step.
	void connectAllPages();
	void disconnectAllPages();
	// Page `page` connects to `other` (on) or not; it keeps the others it reaches.
	void setPagesLinked(int page, int other, bool on);
	void closePage(int page);
	void reopenPage();
	void renamePage(int page);
	void cyclePage(int delta);
	void showPage(int index);
	void toggleDark();
	void togglePalette();
	void showPaletteCategory(int index);
	void showShortcuts();

	// Ask to save first when there are changes. False: stay open.
	bool confirmClose();
	// Take the window down (after confirmClose, or when quitting).
	void destroy();
	void themeChanged();
	void prefsChanged();

	bool hasSelection() const;
	// For --screenshot: the whole window (or a dialog in front of it), drawn
	// into a PNG.
	bool screenshot(const std::string& file, HWND other = nullptr);

	// ---- For the toolbar and the tabs ----
	bool commandEnabled(int command) const;
	int commandChecked(int command) const;   // -1 not a check item
	std::string titleText() const { return displayName(); }
	int stepMs() const;
	void titleMenu(POINT screen);
	// The menu bar's menus (File, Edit...), each a submenu, for the toolbar
	// that draws the bar; and where its popups open when the bar has slid
	// away for focus mode (the bottom of the tabs, client pixels).
	HMENU menuBarMenus() const { return menus; }
	// One of its menus brought up to date, as when it opens (its wording, keys, greying and ticks).
	void refreshMenu(HMENU menu) { updateMenu(menu); }
	int menuDropY() const { return captionBottom; }
	// The menu bar has the keys (Alt or F10): the shortcuts wait.
	bool menuKeysActive() const;
	// A tab is a page: its index in the document, as the canvases are in
	// the document's order.
	int tabCount() const { return (int)canvases.size(); }
	std::string tabName(int index) const;
	int currentTab() const { return current; }
	void closeTab(int index);
	void moveTab(int from, int to);
	// A tab one place along its side (the tab menu's Move Left and Right).
	void moveTabBy(int index, int delta);
	void tabContextMenu(int index, POINT screen);

	// ---- Split view (the Mac's SplitState) ----
	// A split puts some pages in a second side; each side has its own tab
	// strip and shows one of its pages.
	bool splitOpen() const { return !sideKeys.empty(); }
	// The side you're working in: 0 the first (left, unless swapped), 1 the second.
	int focusedPane() const { return focusPane; }
	int paneOf(const Canvas* c) const;
	std::vector<int> panePages(int pane) const;   // a side's pages, in order
	int shownPage(int pane) const;                 // the page it shows (-1 none)
	Canvas* paneCanvas(int pane) const;
	void activatePane(int pane);
	void toggleSplit();
	void splitWith(int page, bool onRight);
	void movePageToPane(int page, int pane);
	void closeSplit();
	void switchPane();
	bool stripIsRightmost(int pane) const;
	// A tab held over the canvas area (a screen point): drop it to split
	// the view, or onto the other side to move it there.
	struct DropHint {
		int kind = 0;   // 0 nothing, 1 split, 2 move
		int side = 0;   // split: -1 left half, 1 right half; move: the pane
		bool operator==(const DropHint& o) const { return kind == o.kind && side == o.side; }
	};
	DropHint dropHintAt(int fromPane, POINT screen) const;
	void showDropHint(const DropHint& h);
	void tabDropped(int page, const DropHint& h);
	// A canvas took the keyboard (a click in it): work in its side.
	void canvasFocused(Canvas* c);
	// On one of the lines that drag (the side panel's edge, the line between
	// the sides, the oscilloscope's top): the parts under it leave the
	// pointer to the window there.
	bool onDivider(POINT screen) const;
	TabStrip* tabStripWidget(int pane) const { return pane == 0 || pane == 1 ? strips[pane] : nullptr; }   // for --click-test
	FindBar* findBarWidget() const { return findBar; }   // for --session-check
	bool scopeShown() const { return scope && scopeOpen; }

	// ---- The Actions rail (Rail.h) ----
	ActionsRail* railWidget() const { return rail; }
	// The actions, their order or where they go changed (Actions.h): the
	// rail, the toolbar and the layout again.
	void actionsChanged();
	// The rail folded or opened (the layout again), or only its own width
	// changed as it slides out or peeks over the canvas (just it moves).
	void railChanged() { layout(); }
	void placeRail();
	// Escape: a rail that slid out over the canvas goes back. True if it did.
	bool railEscape();
	// Where the canvases end at the right (client pixels), for --rail-check.
	int canvasRight() const { return areaRight; }

	// ---- Focus mode ----
	// The Mac's: the toolbar and the side panel slide away, and the tab
	// strips become the window's top row.
	bool focusMode() const { return focusOn; }
	void toggleFocusMode();
	// --focus-frames: focus mode in and out slowed down, pictures of the
	// screen part way through (and how smoothly it went at full speed) in `dir`.
	bool focusFrames(const std::string& dir, std::string& report);
	// Predict, then reveal (Predict.cpp, the Mac's Predict.swift): the lights
	// covered in Simulation View, guessed, then revealed and scored.
	bool predictOn() const { return predict.on; }
	bool predictRevealed() const { return predict.revealed; }
	bool predictCovers() const;
	void togglePredict();
	void revealOrCoverAgain();
	// A switch, Step or Step Clock moved the circuit on (a new round once revealed).
	void circuitAdvancedByUser();
	bool predictTap(double wx, double wy);
	bool predictKey(UINT vk);
	std::vector<CLPredictMark> predictMarks();

	// Ctrl+Tab: the switcher (TabSwitcher.h). Its tabs, most recently used
	// first, and the page a tab shows.
	void switchTabs(bool backwards);
	bool switcherActive() const;
	void cancelSwitcher();
	TabSwitcher* tabSwitcher() const { return switcher; }   // (--dialog switcher's picture)
	std::vector<int> recentTabs() const;
	int pageOfTab(int index) const;

	// Find's result: its page in front, it selected and in the middle.
	void showFoundGate(int page, long gate, double x, double y);
	// Find Next and Find Previous (1, -1): along the results, or the bar opened
	// on what it last looked for. --find opens it looking for `query`.
	void findStep(int delta);
	void openFind(const std::string& query);
	std::string pageTitle(int page) const { return pageName(page); }

	// For Show Me Around (ShowMeAround.h): where its places are, in screen
	// pixels -- showme::Spot's palette, canvas, toolbar, Actions panel, run
	// controls, tabs and menu bar; empty when that one isn't showing.
	RECT tourSpot(int spot) const;
	// Show it (after the launch screen).
	void present();
	// It will open maximized (as the last window was), for the intro.
	bool opensMaximized() const { return openMaximized; }

	// ---- For the canvas's overlays ----
	// The bar over the top of the canvas (Tidy Up's preview, Lock): its text
	// and buttons, or false.
	struct BannerButton { std::string label; int command; };
	bool banner(std::string& text, std::vector<BannerButton>& buttons) const;

private:
	HWND hwnd = nullptr;
	CLDocument* doc;
	std::string path;
	bool forceDirty = false;          // unsaved, though the engine's copy says otherwise (a failed save, a recovery copy)
	// The recovery copy (Recovery.cpp): written now and then while there are
	// unsaved changes, removed on a clean close.
	std::string recoveryBase;
	std::string recoveredName;
	unsigned changes = 0, changesAtRecovery = 0;
	int64_t lastInputAt = 0;
	double lastRecovery = 0;
	void writeRecovery();

	// The parts around the canvas.
	Toolbar* toolbar = nullptr;
	TabStrip* strips[2] = { nullptr, nullptr };
	FindBar* findBar = nullptr;
	NotesPanel* notes = nullptr;      // made when first shown
	bool notesOpen = false;
	TabSwitcher* switcher = nullptr;
	ActionsRail* rail = nullptr;
	int railTop = 0, railBottom = 0, areaRight = 0;
	std::vector<uint64_t> recentKeys;   // pages by when they were last in front, most recent first
	HWND paletteHost = nullptr;
	StatusBar* statusBar = nullptr;   // where notes appear
	GatePalette* palette = nullptr;
	MiniMap* miniMap = nullptr;
	ScopeWindow* scope = nullptr;
	double openingAt = -1;            // when the opening card began (-1: none)
	bool openingRevealed = false;
	void beginOpening();
public:
	ScopeWindow* scopeWindow() const { return scope; }
	Toolbar* toolbarWidget() const { return toolbar; }   // for --click-test
	GatePalette* paletteWidget() const { return palette; }   // and its drag
	std::string pageName(int page) const;
private:
	std::vector<Canvas*> canvases;    // in tab order
	int current = 0;                  // the tab in front (of the side you're in)
	// Split view.
	std::set<uint64_t> sideKeys;      // the second side's pages; empty: no split
	std::set<uint64_t> closedSideKeys;   // the second side's pages that closed: back there when they're reopened
	bool sideFirst = false;           // the second side sits on the left
	int focusPane = 0;
	uint64_t frontKeys[2] = { 0, 0 }; // the page each side shows
	double splitAt = 0.5;             // the line between the sides, across the area
	DropHint hint, hintShown;
	HWND hintWindow = nullptr;        // "Drop to split here", over the canvases
	double hintFrom = 0, hintTo = 0, hintStart = -1;
	// Focus mode. The window is laid out in its shape (no toolbar or side
	// panel, the tabs the top row) while it's on, and while the bars slide
	// in after it (the slide's pictures over it: Window.cpp, Slide.h).
	bool focusOn = false;
	bool focusShape = false;
	struct FocusSlide* focusSlide = nullptr;
	// The oscilloscope, docked under the canvases.
	bool scopeOpen = false;
	int scopeHeight = 230;            // points
	// The lines that drag: 1 the side panel's edge, 2 between the sides, 3 the oscilloscope's top.
	int dividerDrag = 0;
	int dividerGrab = 0;
	// Where things are, as last laid out (client pixels).
	int sashX = -1, splitX = -1, scopeY = -1, areaLeft = 0, areaTop = 0, areaBottom = 0, contentBottom = 0, captionBottom = 0;
	// The side panel's hairline (its edge by the canvas: its right, or its
	// left with the panel on the right), -1 when there's none; and the panel's
	// outer edge (its left, or its right), for dragging the line.
	int paletteLine = -1, paletteOuter = 0;
	RECT paneRects[2] = {};
	bool maxPressed = false;          // the drawn maximize button, held down
	bool openMaximized = false;       // shown maximized (as the last window was)
	bool trackingNonClient = false;
	HWND savedFocus = nullptr;        // what had the keyboard when the window was last active
	UINT dpi = 96;

	bool isRunning = true;
	bool simViewOn = false;
	struct PredictState {
		bool on = false, revealed = false;
		std::map<long, int> guesses, answers;   // by gate: 0/1, or a display's number (-1 no clear value)
		long focus = -1;
		int page = -1;
	} predict;
	std::vector<CLSimLight> predictLights() const;
	void predictNewRound();
	bool lockedOn = false;
	bool drawOn = false;
	double phase = 0;                 // Simulation View's marching dashes, in points
	double lastTick = 0, lastStatus = 0, lastTitle = 0, lastScope = 0;   // seconds (nowSeconds)
	bool statusDirty = true;
	double pointerX = 0, pointerY = 0;
	std::string pendingGate;
	double selectionChangedAt = 0, appearStart = 0, dragFadeStart = 0;
	std::string selectionSignature;
	bool hasDragFade = false;
	double fadeL = 0, fadeB = 0, fadeR = 0, fadeT = 0;
	int lastPageCount = 1;
	uint64_t tidyKey = 0;             // the page Tidy Up's preview is on
	std::map<uint64_t, bool> seenPages;
	HMENU menus = nullptr, recentMenu = nullptr, windowMenu = nullptr, circuitMenu = nullptr, colorMenu = nullptr;
	// The swatches on Circuit > Colour's items, and on the right-click menu's.
	std::vector<HBITMAP> colorSwatches, menuSwatches;
	std::vector<std::string> recentPaths;   // Open Recent's circuits, as the menu shows them

	void build();
	void buildMenus();
	void layout();
	int dividerAt(POINT client) const;
	int toolbarHeight() const;
	int statusHeight() const;   // as much of the status bar as shows (pixels)
	void reconcileSplit();
	void showFronts();
	// After a page closed in a split (closed, or a redo closing it again):
	// the side it was in shows its neighbour there, the other side keeps
	// the page it shows. `at` was its index; `otherFront` the other side's page.
	void showAfterSplitClose(int pane, int at, bool wasCurrent, bool wasFront, uint64_t otherFront);
	void stepAnimations();
	// Focus mode's slide (Window.cpp): where things are as laid out, in and
	// out of focus mode's shape.
	struct FocusLayout {
		int width = 0, barH = 0, tabH = 0, areaLeft = 0, areaRight = 0, contentBottom = 0, scopeY = -1, splitX = -1, railTop = 0;
		bool split = false;
		int miniTop = 0;   // the side panel's map, at its foot
		RECT panes[2] = {};
		Canvas* views[2] = { nullptr, nullptr };
	};
	FocusLayout focusLayoutNow() const;
	void setFocusShape(bool on);
	void startFocusSlide(bool entering);
	void stepFocusSlide(bool finish);
	double hintAlpha() const;
	void paintHint(double alpha);
	void setMaximizeHot(bool hot, bool pressed);
	TabStrip* rightStrip() const;
	void syncTabs();
	void updateTabLabels();
	void updateTitle();
	void updateStatus();
	void updateActions();
	void updateMenu(HMENU menu);
	void updateRunUI();
	void updateBanner();
	void refreshAfterHistory();
	void tick();
	void pageSwitched();
	bool placePoint(double& wx, double& wy) const;
	void floatSelection(double wx, double wy);
	void pasteText(const std::string& text, bool floating, bool shift);
	std::string displayName() const;
	void rebuildRecentMenu();
	void rebuildWindowList();
	LRESULT frameHitTest(LPARAM lp);
	void renameFile();
	void duplicateCircuit();

	LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
	static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);

	friend class Canvas;
	friend class ScopeWindow;
	friend void registerWindowClasses();
};

// Register the window classes (once, at startup).
void registerWindowClasses();

#endif  // CL_WINDOWS_WINDOW_H
