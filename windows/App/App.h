// CedarLogic for Windows (native): what the pieces of the app share -- the
// settings, where the app's files are, text conversion, drawing helpers and a
// few small dialogs.
//
// Plain Win32 on purpose: windows, standard controls and menus that come with
// Windows, Direct2D for the canvas. No wxWidgets, no Skia, nothing to install
// beside the app. Text inside the app is UTF-8; it becomes UTF-16 only at the
// Windows calls.

#ifndef CL_WINDOWS_APP_H
#define CL_WINDOWS_APP_H

// The Windows headers first: once anything says `using namespace std`, their
// `byte` clashes with std::byte.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <d2d1.h>
#include <dwrite.h>

#include "CedarCore.h"
#include <exception>
#include <string>
#include <vector>

#define CL_APP_NAME "CedarLogic"
#ifndef CL_VERSION
#define CL_VERSION "4.2.0"
#endif

// ---- Settings ------------------------------------------------------------------
// Kept in %APPDATA%\CedarLogic\native.ini. The names follow the Mac and Linux
// apps'.

struct Prefs {
	int themeMode = 0;            // 0 follow Windows, 1 light, 2 dark, 3 as last time
	bool dark = false;            // dark right now
	int accent = 6;               // 0..6: Blue, Purple, Pink, Orange, Green, Graphite, CedarLogic green
	bool showGrid = true;
	int gridStyle = 0;            // 0 lines, 1 dots
	bool majorGrid = true;
	int wireThickness = 1;        // 0 thin, 1 normal, 2 thick
	bool wireDots = true;         // dots at every bend (else only where wires join)
	double wireDotSize = 0.18;
	int lowWire = 0;              // low wires on the dark canvas: silver, slate, white, classic
	// Your own colours for signals (cl_set_signal_colors' strings; "" is all
	// defaults): one set for light mode, one for dark mode and Simulation View.
	// On this computer only: never in a circuit or a report.
	std::string wireColorsLight, wireColorsDark;
	std::string& wireColors() { return dark ? wireColorsDark : wireColorsLight; }   // the theme's that's on
	int mouseWheel = 0;           // what a plain wheel does: 0 zooms, 1 moves around
	int touchpadScroll = 1;       // what a touchpad's two-finger scroll does
	bool reverseWheel = false;
	bool reverseTouchpad = false;
	bool rightClickRotate = false;
	bool duplicateUsesClipboard = false;
	bool showPalette = true;
	bool showStatus = true;       // the status bar's readout (zoom, pointer, counts), as on the Mac
	bool showGateNames = true;
	bool wireValueTag = false;    // resting on a wire shows what it carries
	bool projector = false;       // Simulation View's projector mode: thick wires, big labels and lights (View menu)
	int tidyMode = 0;             // what Shift+S does: 0 keeps the shape, 1 by signal flow
	// Drawing on the circuit: the last tool (0 pen, 1 highlighter, 2 eraser),
	// and each drawing tool's colour (a palette token) and width (world units),
	// as the Mac's InkSettings.
	int inkTool = 0;
	std::string penColor = "ink", highlighterColor = "yellow";
	double penWidth = 0.25, highlighterWidth = 1.2;
	bool newPagesShareLinks = true;  // a new page's TO/FROM links connect with the others' (docs/PAGE-LINKS.md)
	bool showCategoryKeys = true; // Shift+1...0 beside the side panel's categories
	bool classicTabs = false;     // plain segments instead of the Mac's tab cards (Settings > Appearance)
	int gateSize = 48;            // the side panel's gates (36...96; 48 is the standard size)
	// View > Side Panel (Palette.h's sidepanel): how each library category's
	// gates are sorted (CL_PALETTE_SORT_*: 0 the library's order, 1 by name,
	// 2 by number of inputs); the categories' order once one has been moved
	// (their titles, a line each, as cl_library_category_order reads them;
	// "" the library's order); and the panel on the right of the canvas.
	int paletteSort = 0;
	std::string paletteCategories;
	bool paletteRight = false;
	// Which parts the side panel offers (CL_PALETTE_PARTS_*: 0 every one, 1
	// NAND only, 2 NOR only), for building the rest from one gate. Never in a
	// circuit: one with other gates opens and runs as usual.
	int paletteParts = 0;
	// NAND only or NOR only, turned off while the Guided Tour runs (it adds
	// an AND gate): put back when it ends, or at the next launch if the app
	// quit during it. 0 when the tour hasn't turned anything off.
	int paletteTourParts = 0;
	int toolbarStyle = 3;         // 0 Classic, 2 Minimal, 3 Seamless (the Mac's styles; new installs get Seamless)
	int toolbarHidden = 0;        // tool groups hidden, a bit each (ToolGroup, Toolbar.h)
	bool showTitle = true;        // the circuit's name at the toolbar's left
	bool showThemeToggle = false; // a dark mode switch in the toolbar
	bool showStepClock = true;    // Step Clock in the toolbar and Simulation View's bar
	// The Actions panel (the "rail" in the code: Actions.h, Rail.h), as the
	// Mac's cl.actions.*: Settings > Actions > Show the Actions panel (the
	// strip down the window's right edge, or none: everything is still in
	// the menus); the panel folded to its tab, as it was left; Settings >
	// Actions > Open on hover (folded, it slides out when the pointer reaches
	// the window's right edge); every action's id in the Customize list's
	// order ("" the default), comma separated; and the ticked ones
	// (actionsShownSet: saved, else the default six). 0.4 turned it on, and
	// unfolded it, once for everyone (Prefs::loadFrom: actionsOn04,
	// actionsOpen04, as the Mac's cl.actions.on04 and cl.actions.open04);
	// after that both are theirs.
	bool actionsOn = true;
	bool actionsCollapsed = false;
	bool actionsHoverOpen = true;
	std::string actionsOrder, actionsShown;
	bool actionsShownSet = false;
	bool openReplaces = true;     // opening a circuit replaces the one in the window (the Mac's default)
	std::string newTemplate;      // what Ctrl+N starts from: a template's id, or "" for a blank page
	int templateClock = 0;        // New from Template's Clock line: 0 manual (Step Clock), 1 running, 2 a pulse button
	std::string shortcuts;        // changed shortcuts: "action=keys;..." (Shortcuts.cpp)
	bool checkUpdates = true;     // look for a new version now and then
	// The testing group (Settings > General), as the Mac's: normal testers
	// update to the newest versioned release, beta testers to the rolling
	// test build (windows-native-testing). New installs are normal testers;
	// settings from before there was a choice stay beta (Prefs::loadFrom).
	bool betaTester = false;
	bool testingGroupNotice = false;   // made a beta tester that way: the updater says so once
	std::string installedRelease;      // the versioned release the updater last installed, "<tag> <build>": never offered again
	std::string shownMessages;         // the answers to messages from CedarLogic (Updater.cpp): what cl_message_remember keeps
	bool hasSeenWelcome = false;
	// Help > Show Me Around (ShowMeAround.h) has been finished or skipped once:
	// until then it starts by itself (the Mac's cl.showMeAroundSeen).
	bool showMeAroundSeen = false;
	bool firstLaunchPlayed = false;               // the launch screen's sound, once ever
	// The intro (Intro.cpp), played once each: the first launch's, and an
	// update's (the What's New version it introduced).
	bool introFirstLaunchPlayed = false;
	std::string introUpdatePlayed;
	// Settings > General > "When CedarLogic opens" (intro::AtLaunch): 0 the
	// short intro (everyone's to begin with), 1 the full intro, 2 the classic
	// launch screen, 3 none; silent, whichever (the sound is the first
	// launch's and an update's). Settled once from 0.4's earlier checkbox,
	// "Play the intro every time CedarLogic opens" (Prefs::loadFrom).
	int introAtLaunch = 0;
	int windowWidth = 1180, windowHeight = 780;   // in 96-dpi units
	bool windowMaximized = false;
	int paletteWidth = 210;                       // in 96-dpi units
	std::vector<std::string> recent;              // most recent first
	std::string lastFolder;
	std::string lastCircuit;                      // the Your Circuits circuit last in front
	std::string studentName;                      // for the Lab Page template and exports
	std::string installId;                        // Send Feedback's sender, made once (32 hex digits); the server's daily cap counts it
	// Build from Formula's last choices.
	std::string lastFormula;
	int buildShape = 0, buildStyle = 0;
	bool buildTwoInput = false, buildNewPage = true;
	int truthTab = 0;                             // the truth table's tab, as last left (3: Check)
	// Timing diagrams (the oscilloscope's share menu).
	bool timingWhole = false, timingInColor = false;
	// Export Lab Report's last choices: what goes in, and colour or black and white.
	bool reportCircuit = true, reportTable = true, reportFormulas = true, reportTiming = true, reportColor = true;
	// Export as Image's last choices.
	bool exportGrid = false, exportColor = true, exportInfo = true, exportWorks = true;   // exportInfo: the name-and-result strip
	int exportLook = 0;           // Export as Image's look: 0 Match Window, 1 Light, 2 Black & White (the Mac's)
	bool exportInk = true;                        // the drawing on the circuit, when the page has one
	int exportScale = 4;                          // 2, 4 or 6 pixels a point
	std::string exportProblem;                    // "does not work because…"
	// Send Feedback's draft, kept until it's sent.
	std::string feedbackTitle, feedbackDetails, feedbackTags, feedbackEmail;   // tags: comma separated
	int feedbackPriority = 1;                     // low, normal, high, blocking
	bool feedbackContact = true;
	bool confirmQuit = true;                      // Ctrl+Q asks first
	std::string seenWhatsNew;                     // the 0.4 tour's key, seen (whatsnew::kTourVersion)
	std::string seenWhatsNewScreen;               // What's New's screen last shown (whatsnew::kVersion)
	int startMenu = 0;                            // a copy from the zip: 0 not asked, 1 added to Start, 2 not wanted
	// Crash reports and usage stats (Privacy.h, docs/PRIVACY.md), asked once,
	// as the Mac's cl.crashReports, cl.usageStats, cl.privacyAsked and
	// cl.privacyChoice. The usage id and what's counted are in
	// %APPDATA%\CedarLogic\Usage\usage.json (UsageReport.h), not here.
	int crashReports = -1;                        // -1 not chosen yet, 0 off, 1 on
	bool usageStats = false;                      // the switch
	bool privacyAsked = false;
	std::string privacyChoice;                    // "yes", "no" or "custom" ("" not asked)
	// Asking once more about usage stats after a normal update (CedarStatsAsk.h,
	// Privacy.h): the version last asked at (any answer to the first-run
	// question counts), and the version Not now was chosen at.
	std::string statsAskDone, statsAskLater;

	double wireScale() const;
	void load();
	void save() const;
	// load() and save(), on any file and text (for --channel-check, which
	// passes the install marker too; else it's read: installMarker()).
	void loadFrom(const std::string& path, const std::string* marker = nullptr);
	std::string text() const;
	// save(), to any file. Keys in the file this copy doesn't know (a newer
	// CedarLogic's) stay, so running an older copy after a newer one doesn't
	// lose the newer one's settings; keys this copy retired go.
	void saveTo(const std::string& path) const;
	// Tell the engine about the wire settings.
	void applyWireDots() const;
	// Tell the engine whether new pages share links.
	void applyPageLinks() const;
	void noteRecent(const std::string& path);
};
Prefs& prefs();

// What installed this copy said its testing group starts as: "beta" (the
// test build) or "normal" (a release), from a file named install-channel in
// the settings folder (%APPDATA%\CedarLogic) or beside the exe; "" when
// there's neither. Only a first run reads it (Prefs::loadFrom).
std::string installMarker();

// Whether Windows is set to dark for apps.
bool systemPrefersDark();
// Apply `prefs().dark` to every window.
void applyTheme();

// ---- Files -----------------------------------------------------------------------

// Where cl_gatedefs.xml, the help pages and the samples are ("" if not found).
const std::string& resourcesDir();
// %APPDATA%\CedarLogic (made if it isn't there).
std::string settingsDir();
bool fileExists(const std::string& path);

// ---- Text ------------------------------------------------------------------------

std::wstring W(const std::string& utf8);
std::string U(const std::wstring& wide);
std::string baseName(const std::string& path);   // without folder or .cdl
std::string dirName(const std::string& path);
std::string strf(const char* fmt, ...);
std::string lowerCase(const std::string& s);

// ---- Colours (the Mac app's CLPalette) ---------------------------------------

struct RGBA { double r, g, b, a; };
struct Palette {
	bool dark, simView;
	RGBA canvas() const;
	RGBA grid(double intensity) const;
};
RGBA accentColor(bool dark);
inline D2D1_COLOR_F d2dColor(const RGBA& c) { return D2D1::ColorF((float)c.r, (float)c.g, (float)c.b, (float)c.a); }

// ---- Drawing -----------------------------------------------------------------------

ID2D1Factory* d2dFactory();
IDWriteFactory* dwFactory();

// A Direct2D target for a window, made on first paint and remade when the
// display takes it away. Its units are points (1/96 inch): the transform
// scales by the window's DPI.
class WindowSurface {
public:
	~WindowSurface() { release(); }
	// Between BeginPaint and EndPaint: the target, ready to draw (after
	// BeginDraw), or null. Call end() after drawing.
	ID2D1HwndRenderTarget* begin(HWND hwnd);
	void end();
	void release();
	double scale() const { return dpiScale; }
	// Which target it is: a new number each time one is made (after the
	// display took one away), for the keys of anything made from it.
	unsigned long long generation() const { return made; }

private:
	ID2D1HwndRenderTarget* rt = nullptr;
	HWND window = nullptr;
	double dpiScale = 1;
	bool drawing = false;          // between begin() and end()
	int failures = 0;              // frames in a row that didn't make it
	unsigned long long made = 0;
};

// UI text drawn with DirectWrite, in the system's UI font.
enum class TextAlign { Leading, Center, Trailing };
void drawText(ID2D1RenderTarget* rt, const std::string& text, const D2D1_RECT_F& box, float size,
              const D2D1_COLOR_F& color, TextAlign align = TextAlign::Leading, bool bold = false);
float textWidth(const std::string& text, float size, bool bold = false);

// ---- Windows and controls ----------------------------------------------------------

// A steady clock, in seconds.
double nowSeconds();

HINSTANCE appInstance();
UINT dpiOf(HWND hwnd);
inline int scaled(int v, UINT dpi) { return MulDiv(v, (int)dpi, 96); }
// The system's message font at a DPI (cached; don't delete it).
HFONT uiFont(UINT dpi);
// Set a font on a window and all its children.
void setFontTree(HWND hwnd, HFONT font);
std::string windowText(HWND hwnd);
void setWindowText(HWND hwnd, const std::string& text);
// A dark or light title bar, to match the canvas.
void setDarkTitleBar(HWND hwnd, bool dark);
// A standard control in Windows' own dark style (Explorer's), when dark:
// `theme` is "Explorer" for buttons, lists and scroll bars, "CFD" for text
// boxes and drop-down lists, "ItemsView" for list views.
void darkenControl(HWND control, bool dark, const wchar_t* theme);

// ---- Messages ----------------------------------------------------------------------
// Both as the app's alert card (Alert.h).

enum class Tone { Info, Warning, Error };
void showMessage(HWND parent, Tone tone, const std::string& title, const std::string& text);
bool askYesNo(HWND parent, const std::string& title, const std::string& text);

// ---- Clipboard -----------------------------------------------------------------------

bool setClipboardText(HWND owner, const std::string& text);
bool clipboardText(HWND owner, std::string& out);

// ---- File choosers --------------------------------------------------------------------

struct FileFilter { const char* name; const char* pattern; };
// Returns the chosen files (several only if `multiple`); empty when cancelled.
std::vector<std::string> chooseOpenFiles(HWND parent, const std::string& title, const std::vector<FileFilter>& filters,
                                         bool multiple);
// "" when cancelled. `ext` (".cdl") is added when the name has none.
std::string chooseSaveFile(HWND parent, const std::string& title, const std::string& suggested,
                           const std::vector<FileFilter>& filters, const char* ext);

// ---- The app ---------------------------------------------------------------------------

class CircuitWindow;
// Close every window (asking about unsaved work in each) and quit the app.
// Returns false, leaving the app open, if any window's confirmClose refused.
bool quitApp();
// Open a circuit in a new window (or the current empty one). Returns false
// (after saying why) when it couldn't be opened.
bool openCircuit(const std::string& path, CircuitWindow* from);
CircuitWindow* newCircuitWindow();
// Every open circuit window.
std::vector<CircuitWindow*>& circuitWindows();
// Choose files and open them.
void chooseAndOpen(CircuitWindow* from);
// The practice circuit, as a new untitled copy.
void openPracticeCircuit(CircuitWindow* from);
// Open a URL or a file in its default app.
void openExternally(HWND parent, const std::string& target);
// Help > Learn Logic Online…: the website's lessons (the Mac's AppActions.learnOnlineURL).
const char* const kLearnOnlineUrl = "https://cedarlogic.netlify.app/learn/";
// Help > Release Notes: this version's notes on the website's What's New page
// (cedarlogic.netlify.app/whats-new/#v4.2; the page itself for a version that
// isn't one): the shared clnotes::versionNotesLink (mac/CedarCore/ReleaseNotes.h).
std::string releaseNotesUrl();
// Handle a key the whole app answers to (Ctrl+S, Ctrl+Tab...). True when it
// was one.
bool handleShortcut(CircuitWindow* w, const MSG& msg);
// One CedarLogic at a time (main.cpp): a second start hands its files to a
// window of the one running, with WM_COPYDATA. The window takes them (true
// when the message was that), then opens them on kOpenHandedFiles, posted
// so the second start isn't kept waiting.
const UINT kOpenHandedFiles = WM_APP + 1;
bool takeHandedFiles(HWND window, const COPYDATASTRUCT* data);
void openHandedFiles(CircuitWindow* window);

// ---- Staying up ------------------------------------------------------------------
// Every place Windows calls into the app runs through guarded(): if the engine
// throws, the app says so and carries on (with recovery copies, nothing is
// lost), where an exception left to reach Windows would end the process.
void reportException(const char* where, const char* what);
template <class F>
auto guarded(const char* where, F&& f) -> decltype(f()) {
	try {
		return f();
	} catch (const std::exception& e) {
		reportException(where, e.what());
	} catch (...) {
		reportException(where, "an unknown error");
	}
	return decltype(f())();
}

#endif  // CL_WINDOWS_APP_H
