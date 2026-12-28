// A circuit window: the menus and toolbar, the gate palette, a tab for each
// page (each its own canvas) and the status bar, around one open circuit.
// It runs that circuit's simulation clock while it's open, and every command
// -- menus, toolbar, the canvas's keys -- comes through here (the Mac app's
// CanvasController).

#ifndef CL_LINUX_WINDOW_H
#define CL_LINUX_WINDOW_H

#include "Anim.h"
#include "App.h"
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

class Canvas;
class GatePalette;
class Toolbar;
class MenuRow;
class TabStrip;
class ScopeWindow;
class StatusBar;
class Sash;
class FindBar;
class TabSwitcher;
class NotesPane;
class Rail;
namespace formula { struct Plan; }

class CircuitWindow {
public:
	CircuitWindow(GtkApplication* app, CLDocument* doc, const std::string& path);
	~CircuitWindow();
	// How many circuit windows exist (--session-check: each closed one is
	// freed, its circuit and clock with it).
	static int liveCount;

	GtkWindow* window() const { return GTK_WINDOW(win); }
	GtkApplication* application() const { return app; }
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
	// The docked oscilloscope, once it has been opened (else null).
	ScopeWindow* scopeWindow() const { return scope; }
	int currentPage() const;                // the engine's index of the page in front
	// For the guided tour, to point a bubble at each: the palette, the run
	// button, the tab strip. currentCanvas()->widget() is the fourth.
	GtkWidget* paletteWidgetForTour() const { return paletteBox; }
	GtkWidget* runButtonForTour() const;
	GtkWidget* tabStripForTour() const;

	// ---- For the toolbar and the tab strip ----
	std::string titleText() const { return displayName(); }
	int stepMs() const;
	// An action by its full name ("win.save", "app.new"): run it, or ask
	// whether it's enabled now.
	void runAction(const char* name);
	bool actionEnabled(const char* name) const;
	// Every menu in one popup under `anchor` (points in `from`): the menu
	// bar's, for F10 in focus mode, when the bar is away. And the circuit's
	// own menu (its name in the toolbar).
	void moreMenu(GtkWidget* from, GdkRectangle anchor, GdkEvent* e);
	void titleMenu(GtkWidget* from, GdkRectangle anchor, GdkEvent* e);
	// F10 in focus mode: every menu from the keyboard (with the menu row
	// showing, GTK's own F10 opens it); Shift+F10 or the Menu key: the
	// canvas's menu for what's selected.
	void menusFromKeyboard();
	void contextMenuFromKeyboard();

	// ---- Tabs, and split view (the Mac's SplitState) ----
	// A tab is a page; its number is the page's index in the document.
	int tabCount() const { return (int)canvases.size(); }
	std::string tabName(int page) const { return pageName(page); }
	std::string pageName(int page) const;
	int currentTab() const { return currentPage(); }
	void showTab(int page) { showPage(page); }
	// Bring a page to the front of its side, and work in that side.
	void showPage(int page);
	// Move a page to where another is, within its side (the strip's drag).
	void movePage(int from, int to);
	void tabContextMenu(int page, GdkEvent* e);
	bool splitOpen() const { return !sideKeys.empty(); }
	// The side you're working in: 0 the first (left, unless swapped), 1 the second.
	int focusedPane() const { return focusPane; }
	int paneOf(const Canvas* c) const;
	// The pages in a side's strip, in order; the one it shows (-1 none).
	std::vector<int> panePages(int pane) const;
	int shownPage(int pane) const;
	Canvas* paneCanvas(int pane) const;
	// The canvas showing the page with this key (its camera), or null.
	Canvas* canvasWithKey(uint64_t key) const;
	// --show switcher: Ctrl+Tab's panel, held open (three tabs at least).
	void showSwitcherForScreenshot();
	// A click in a side: work there.
	void activatePane(int pane);
	void toggleSplit();
	void splitWith(int page, bool onRight);
	void movePageToPane(int page, int pane);
	void closeSplit();
	void switchPane();
	// A tab held over the canvas area: drop it to split, or onto the other
	// side to move it there.
	struct DropHint {
		int kind = 0;   // 0 nothing, 1 split, 2 move
		int side = 0;   // split: -1 left half, 1 right half; move: the pane
		bool operator==(const DropHint& o) const { return kind == o.kind && side == o.side; }
	};
	DropHint dropHintAt(int fromPane, GtkWidget* from, double x, double y) const;
	void showDropHint(const DropHint& h);
	void tabDropped(int page, const DropHint& h);
	// The strips' window buttons and drag, in focus mode (and the strip at
	// the window's left edge makes room for buttons there).
	bool focusMode() const { return focusOn; }
	Toolbar* toolbarWidget() const { return toolbar; }
	MenuRow* menuRowWidget() const { return menuRow; }
	void toggleFullScreen();
	bool fullScreen() const { return fullScreenOn; }
	void toggleFocusMode();
	bool stripIsLeftmost(int pane) const;
	bool stripIsRightmost(int pane) const;
	void redrawStrips();
	// The side panel's drag: the canvas under a point in `from` (and the
	// point in it), or the side next to the panel.
	Canvas* canvasUnder(GtkWidget* from, double x, double y, double& cx, double& cy) const;
	bool addGateFloatingOn(Canvas* c, const std::string& name, double wx, double wy);
	// Bumped on every edit (undo history, page changes...); the minimap's
	// cache key, so it regenerates only when the picture could have changed.
	unsigned editStamp() const { return changes; }
	void redrawMiniMap();
	bool simView() const { return simViewOn; }
	// How far into Simulation View the toolbar's colour is, 0 to 1 (it
	// eases there in 0.18 s, as the Mac's does).
	double simMix() const { return simTween.value(); }
	// Frames are slow here (a big circuit, a Raspberry Pi): the chrome's
	// fades and slides are left out rather than stutter.
	bool slowFrames() const;
	bool locked() const { return lockedOn; }
	bool canEdit() const { return !lockedOn && !simViewOn; }
	bool running() const { return isRunning; }
	double flowPhase() const { return phase; }
	double selectionFade() const;
	double appearProgress() const;
	// A released selection box fading out.
	bool dragFadeBox(double& l, double& b, double& r, double& t, double& alpha) const;
	void fadeOutDragBox(double l, double b, double r, double t);

	void redraw();
	// Something over the circuit changed (a fade, a note): the canvases keep
	// a drag's static layer (Canvas::redrawOver).
	void redrawOver();
	void pointerMoved(double wx, double wy);
	void selectionChanged();
	// After any edit: redraw, the title, the menus' state.
	void edited();
	void note(const std::string& message);
	// What the canvas draws over itself: a note fading in and out, and the
	// banner for Tidy Up's preview, Simulation View and Lock.
	bool toast(std::string& text, double& alpha) const;
	struct BannerButton { std::string label; const char* action; };
	bool bannerFor(std::string& text, std::vector<BannerButton>& buttons) const;
	void lockNudge();
	void showSettings();
	void showContextMenu(int target, double wx, double wy, GdkEventButton* e);
	// A gate chosen from the palette: it appears on the pointer at the next
	// move over the canvas.
	void addGateOnNextMove(const std::string& name);
	bool placePendingGate(double wx, double wy);
	bool hasPendingGate() const { return !pendingGate.empty(); }
	void clearPendingGate() { pendingGate.clear(); }
	bool addGateFloating(const std::string& name, double wx, double wy);
	bool isFloating() const;
	void cancelFloating();

	// .cdl files dropped on the window (from the file manager): opened once
	// the drop is over, the first in this window's place when that's an
	// untouched new one.
	void openDroppedFiles(GtkSelectionData* data);

	// ---- Your Circuits ----
	// Into Your Circuits, quietly (a version when one's due, or now when
	// `explicitSave`). False when it couldn't be written.
	bool saveQuietly(bool explicitSave);
	// A copy as a .cdl file anywhere (Your Circuits keeps the circuit itself).
	bool exportCopy();
	void renameFile();
	void duplicateCircuit();
	// Closed without saving: its circuit went (deleted from Your Circuits).
	void discard();
	void reloadFromDisk(const std::string& message);
	// Something in Your Circuits changed (a rename): the title follows.
	void libraryChanged();

	// ---- Sync (SyncApp.cpp) ----
	// The person did something here: when (ms since 1970), for holding back a change
	// to a circuit they're working in, and for polling while they work.
	void noteInput();
	int64_t lastInputMs() const { return lastInputMsec; }
	// In the middle of something (a drag, a gate on the pointer, Tidy Up's preview):
	// not a moment to save.
	bool busyEditing() const;
	// A dialog, file chooser or menu is open: the code behind it is waiting on the circuit as it is.
	bool dialogOver() const;
	// The circuit changed on disk (another device's edit): reloaded in place, on the same
	// page and with the same view, and a quiet note.
	void reloadForSync(const std::string& message);

	// ---- Templates, My Parts, Build from Formula ----
	// A circuit just made from a template: into Your Circuits under its name.
	void startAs(const std::string& name);
	void partsChanged();
	// ---- Find (Ctrl+F) and Ctrl+Tab ----
	void find();
	// Find Next and Find Previous (F3, Shift+F3, as GTK apps have them): the
	// next or the one before, or the find bar when it isn't open.
	void findStep(int delta);
	FindBar* findBarWidget() const { return findBar; }
	void showFoundGate(int page, long gate, double x, double y);
	std::vector<int> recentTabs() const;   // tab indexes, most recently used first
	// The opening card (the Mac's OpeningCard): seconds since it began, while
	// it plays; and what it says under the name.
	bool openingCard(double& t) const;
	std::string openingDetail() const;
	void beginOpening();
	// The Actions rail on the right edge (Rail.h), and a change to the
	// actions (the mode, the order, the choice: Actions.h's changed()).
	Rail* rail() const { return railParts; }
	void actionsChanged();
	// The overlay over the pages (the find bar's, the tour card's).
	GtkWidget* overlay() const { return pageOverlay; }
	// The plan's parts and wires, on a new page or beside this page's circuit.
	bool buildPlan(const formula::Plan& plan, bool onNewPage, const std::string& pageName);

	// ---- Commands ----
	void newCircuit();
	void open();
	bool save();
	bool saveAs();
	void exportImage();
	void exportReport();
	void exportOlder(int format);
	void print();
	void undo();
	void redo();
	void cut();
	void copy();
	void paste();
	// Pastes asked of the clipboard that haven't answered yet (GTK answers
	// later, from the main loop): the session check waits for them to land.
	bool pasteWaiting() const { return pastesAsked > 0; }
	void duplicate();
	void selectAll();
	void selectNone();
	void deleteSelection();
	void rotate();
	void straighten();
	void tidy(int mode = -1);
	void endTidy(bool keep);
	void switchTidyMode();
	bool tidyActive() const;
	void connectNearby(bool quietly);
	void nudge(double dx, double dy);
	void quickAdd();
	void setRunning(bool run);
	void toggleRunning() { setRunning(!isRunning); }
	// Parts locked in place (a teacher's starter parts): they stay put --
	// moves, Rotate, Delete and Cut leave them -- but wires, settings and
	// switches work as usual. Lock in Place locks the selection, or unlocks
	// it when every selected part is locked already (the menu says which).
	void lockSelection(bool lock);
	void toggleLockInPlace() { lockSelection(!lockMenuUnlocks()); }
	void unlockAll();
	int selectedLocked() const;
	int selectedUnlocked() const;
	bool lockMenuUnlocks() const { return selectedLocked() > 0 && selectedUnlocked() == 0; }
	const char* unlockPartsTitle() const { return selectedLocked() > 1 ? "Unlock Parts" : "Unlock Part"; }
	// Part colours (PartColors.h): the selected parts' own colour (`own`
	// false: back to Default), and Apply to All -- every part of `gate`'s
	// kind on the page gets its colour. Each one undo step.
	void colorSelection(bool own, double r, double g, double b);
	void colorAllOfType(long gate);
	// After a move, delete or rotate: say why locked parts didn't go along.
	void noteLockedHeld();

	// Page links (docs/PAGE-LINKS.md): which pages' TO/FROM links connect by
	// name. Each change is one undo step.
	bool canConnectAllPages() const;
	bool canDisconnectAllPages() const;
	void connectAllPages();
	void disconnectAllPages();
	// Connect page `p` to page `other` (or take it off): `p` keeps the pages
	// it reaches now, give or take that one.
	void setPagesLinked(int p, int other, bool on);

	// Drawing on the circuit (Ink.h) and the notes (Notes.h). Draw mode: the
	// pointer draws with a pen or a highlighter, or erases whole strokes,
	// instead of editing. Show/Hide is saved with the circuit (not an undo
	// step); each stroke, erase or Clear is one.
	bool drawing() const { return drawingOn; }
	void setDrawing(bool on);
	void toggleDrawing() { setDrawing(!drawingOn); }
	bool drawingShown() const;
	void setDrawingShown(bool shown);
	void toggleDrawingShown() { setDrawingShown(!drawingShown()); }
	void clearDrawing();
	void setInkTool(int tool);
	// Why the tools can't draw on this page (a cap, a newer drawing), or nullptr.
	const char* inkBlockedReason() const;
	bool pageHasInk() const;
	bool pageIsInkReadOnly() const;
	// A drawing that's hidden: the Draw button shows a dot.
	bool hasHiddenDrawing() const;
	// After a stroke or an erase landed: one undo step, saved as ever.
	void inkEdited();
	void showInkMenu(GdkEventButton* e);
	bool notesShown() const;
	void toggleNotes();
	NotesPane* notesPane() const { return notes; }
	// A change that isn't an undo step (the notes, Show/Hide Drawing): saved
	// as after any edit.
	void markEdited();

	void stepOnce();
	// Step Clock: every clock on the page set to "Only on Step Clock" makes
	// one full cycle (up, settle, down, settle), running or paused.
	void stepClock();
	// After a click stepped such a clock (the engine already did the step).
	void clockStepped();
	bool hasManualClock() const;
	static const char* stepClockOffTip;
	void setStepMs(int ms);
	void toggleSimView();
	// Projector Mode (Simulation menu, and the Simulation View bar): on, it
	// opens Simulation View too; Escape or Done leaves it as ever.
	void toggleProjector();
	// Predict, then reveal (Predict.cpp): the lights covered in Simulation
	// View, guessed, then revealed and scored.
	bool predictOn() const { return predict.on; }
	bool predictRevealed() const { return predict.revealed; }
	bool predictCovers() const;
	void togglePredict();
	// Simulation > Predict, Then Reveal and the rail's Predict: outside
	// Simulation View, into it with the lights covered (as the Mac's).
	void startPredict();
	bool hasPredictLights() const;
	void revealOrCoverAgain();
	// A switch, Step or Step Clock moved the circuit on (a new round once revealed).
	void circuitAdvancedByUser();
	bool predictTap(double wx, double wy);
	bool predictKey(const GdkEventKey* e);
	std::vector<CLPredictMark> predictMarks();
	void toggleLock();
	void makeTruthTable();
	void checkCircuit();   // the truth table at its Check tab
	void toggleScope();
	void newPage();
	void closePage(int page);
	void reopenPage();
	void renamePage(int page);
	void cyclePage(int delta);
	void toggleDark();
	void togglePalette();
	void showPaletteCategory(int index);
	// View > Side Panel (Palette.h): the panel's sort, order or side changed
	// (every window, at once); its items' ticks and greying brought up to date.
	void sidePanelChanged();
	void updateSidePanelActions();
	GatePalette* gatePalette() const { return palette; }
	// The side panel's box (with the minimap), for the check's comparing of places.
	GtkWidget* sidePanelWidget() const { return sideRevealer; }
	// The side panel's inner edge, dragged to make it wider or narrower
	// (double-click: back to the gate size's width); for the check.
	GtkWidget* sidePanelGrip() const { return panelGrip; }
	// The panel's width now (its box's), and the width the gate size gives it.
	int sidePanelShownWidth() const { return paletteBox ? gtk_widget_get_allocated_width(paletteBox) : 0; }
	static int gateSizePanelWidth();
	// The narrowest the edge drags it: kPanelMin, or what its contents need (its category button).
	int sidePanelNarrowest() const;
	// The dragged width's limits (the Windows app's): 160 to 800 points, and
	// at least kCanvasRoom left for the canvas area. The edge's band is
	// kGripWidth wide, centred on the line.
	static constexpr int kPanelMin = 160, kPanelMax = 800, kCanvasRoom = 300, kGripWidth = 7;
	void showRam(long gate);
	void showPreferences();
	void showShortcuts();
	// The actions' state brought up to date, as when a menu opens (Search Commands reads it).
	void refreshActions() { updateActions(); }
	void showHelp();
	void showAbout();

	// Ask to save first when there are changes. False: stay open.
	bool confirmClose();
	void themeChanged();
	void prefsChanged();
	void rebuildRecentMenu();

	bool hasSelection() const;

private:
	friend class MenuRow;
	GtkWidget* win = nullptr;
	GtkApplication* app;
	CLDocument* doc;
	std::string path;
	bool forceDirty = false;          // unsaved, though the engine's copy says otherwise (a failed save, a recovery copy)
	// The recovery copy (Recovery.cpp): written now and then while there are
	// unsaved changes, removed on a clean close.
	std::string recoveryBase;
	std::string recoveredName;
	unsigned changes = 0, changesAtRecovery = 0;
	gint64 lastRecovery = 0;
	int64_t lastInputMsec = 0;
	void writeRecovery();

	GtkWidget* notebooks[2] = { nullptr, nullptr };
	GtkWidget* paneBoxes[2] = { nullptr, nullptr };
	TabStrip* strips[2] = { nullptr, nullptr };
	GtkWidget* splitPaned = nullptr;  // the two sides
	GtkWidget* area = nullptr;        // the canvas area (both sides), with the drop hint over it
	GtkWidget* hintLayer = nullptr;
	GtkWidget* scopePaned = nullptr;  // the area over the oscilloscope
	GtkWidget* sideRevealer = nullptr;
	GtkWidget* titleRevealer = nullptr;
	GtkWidget* paletteBox = nullptr;
	GtkWidget* contentRow = nullptr;   // the panel, the canvas area, the notes and the Actions rail, side by side
	GtkWidget* sideRow = nullptr;      // the panel and its line next to the canvas
	GtkWidget* sideSash = nullptr;
	void placeSidePanel();             // left or right of the canvas (prefs().panelRight)
	StatusBar* statusBar = nullptr;
	std::set<uint64_t> sideKeys;      // the second side's pages; empty: no split
	std::set<uint64_t> closedSideKeys;   // the second side's pages that closed: back there when they're reopened
	bool sideFirst = false;           // the second side sits on the left
	int focusPane = 0;
	DropHint hint;
	anim::Tween hintFade;
	DropHint hintShown;               // the last one drawn, kept while it fades out
	bool focusOn = false;
	bool fullScreenOn = false;
	int paletteWidth() const;
	// The side panel's edge (Window.cpp, "The side panel's edge").
	GtkWidget* panelGrip = nullptr;
	guint gripIdle = 0;
	bool gripDragging = false, gripMoved = false;
	double gripStartX = 0;
	int gripStartW = 0, gripMinW = 0, gripMaxW = 0;
	void applyPaletteWidth();
	void placeGrip();
	void queuePlaceGrip();
	static gboolean gripPressCb(GtkWidget*, GdkEventButton*, gpointer);
	static gboolean gripMotionCb(GtkWidget*, GdkEventMotion*, gpointer);
	static gboolean gripReleaseCb(GtkWidget*, GdkEventButton*, gpointer);
	// A tab one place along its side (the tab menu's Move Left and Right).
	void moveTabBy(int page, int delta);
	void layoutSplit();
	void reconcileSplit();
	// After a page closed in a split (closed, or a redo closing it again):
	// the side it was in shows its neighbour there, the other side keeps
	// the page it shows. `at` was its index; `otherFront` the other side's page.
	void showAfterSplitClose(int pane, int at, bool wasCurrent, bool wasFront, uint64_t otherFront);
	static gboolean drawHintCb(GtkWidget*, cairo_t*, gpointer);
	guint autosaveId = 0;             // saving as you go, a moment after the last change
	static gboolean autosaveCb(gpointer self);
	Toolbar* toolbar = nullptr;
	MenuRow* menuRow = nullptr;   // the menu bar's row, over the toolbar
	int lastZoomShown = -1;
	GtkWidget* banner = nullptr;      // Tidy Up's keep/undo bar, Simulation View's
	GtkWidget* bannerLabel = nullptr;
	GtkWidget* bannerButtons = nullptr;
	GMenu* recentMenu = nullptr;
	GatePalette* palette = nullptr;
	class MiniMap* miniMap = nullptr;
	ScopeWindow* scope = nullptr;
	FindBar* findBar = nullptr;
	NotesPane* notes = nullptr;
	Rail* railParts = nullptr;
	bool drawingOn = false;
	GtkWidget* pageOverlay = nullptr;
	double openingAt = -1;            // when the opening card began (monotonic seconds; -1: none)
	bool openingRevealed = false;
	TabSwitcher* switcher = nullptr;
	std::vector<uint64_t> recentKeys;   // pages by key, most recently in front first
	std::vector<Canvas*> canvases;    // in tab order
	bool syncing = false;             // rebuilding the tabs; ignore the notebook's signals

	bool isRunning = true;
	bool simViewOn = false;
	anim::Tween simTween;
	bool chromeEasing = false;   // the toolbar and menu row redrawn each tick while it eases
	// The title rows or the side panel coming or going: a slide with a fade
	// (none when frames are slow or the desktop's animations are off).
	void revealChrome(GtkWidget* revealer, bool show);
	struct PredictState {
		bool on = false, revealed = false;
		std::map<long, int> guesses, answers;   // by gate: 0/1, or a display's number (-1 no clear value)
		long focus = -1;
		int page = -1;
	} predict;
	std::vector<CLSimLight> predictLights() const;
	void predictNewRound();
	bool lockedOn = false;
	double phase = 0;                 // Simulation View's marching dashes, in points
	guint timer = 0;
	gint64 lastTick = 0, lastStatus = 0, lastTitle = 0, lastScope = 0;
	bool statusDirty = true;
	double pointerX = 0, pointerY = 0;
	std::string pendingGate;
	gint64 selectionChangedAt = 0, appearStart = 0, dragFadeStart = 0, messageAt = 0;
	std::string noteText;
	std::string selectionSignature;
	bool hasDragFade = false;
	double fadeL = 0, fadeB = 0, fadeR = 0, fadeT = 0;
	int lastPageCount = 1;
	std::map<uint64_t, bool> seenPages;

	void build();
	void buildMenus();
	void addActions();
	void syncTabs();
	GtkWidget* tabLabel(Canvas* c);
	void updateTabLabels();
	void updateTitle();
	void updateStatus();
	void updateActions();
	void updateRunUI();
	void updateBanner();
	void refreshAfterHistory();
	void tick();
	bool writeTo(const std::string& file);
	bool placePoint(double& wx, double& wy) const;
	void floatSelection(double wx, double wy);
	void pasteText(const std::string& text, bool floating, bool shift);
	std::string displayName() const;
	// The name, as last read from Your Circuits, for the path and recovered
	// name it was read for (the toolbar asks on every paint).
	mutable std::string cachedName, cachedFor;
	mutable bool nameValid = false;

	static gboolean tickCb(gpointer);
	static gboolean deleteCb(GtkWidget*, GdkEvent*, gpointer);
	static void destroyCb(GtkWidget*, gpointer);
	static void switchPageCb(GtkNotebook*, GtkWidget*, guint, gpointer);
	static gboolean keyCb(GtkWidget*, GdkEventKey*, gpointer);
	static gboolean keyReleaseCb(GtkWidget*, GdkEventKey*, gpointer);
	static gboolean stateCb(GtkWidget*, GdkEventWindowState*, gpointer);
	static void sizeCb(GtkWidget*, GdkRectangle*, gpointer);
	static void clipboardCb(GtkClipboard*, const gchar*, gpointer);
	int pastesAsked = 0;

	friend class Canvas;
	friend class StatusBar;
	friend class Rail;
	friend class ScopeWindow;
	friend struct SessionDriver;
};

#endif  // CL_LINUX_WINDOW_H
