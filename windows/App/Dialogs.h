// The app's dialogs and extra windows: a gate's settings, quick add, truth
// tables, the oscilloscope, the memory editor, Settings and the shortcut
// list -- and Form, the small builder they're made with: a list of fields
// laid out top to bottom in a standard Windows dialog.

#ifndef CL_WINDOWS_DIALOGS_H
#define CL_WINDOWS_DIALOGS_H

#include "App.h"
#include <functional>
#include <string>
#include <vector>

class CircuitWindow;
struct IWICBitmap;

struct FormField {
	enum Kind { Text, Check, Choice, List, Note, Picture, Button, Slider };
	Kind kind = Note;
	std::string label;                  // beside a Text or Choice; a Check's own text; a Note's text; a Button's
	std::string value;                  // Text: the text. Check: "1" or "". Choice: the index. Slider: the number.
	std::string side;                   // a Check, Picture, Button or Slider: a label in the left column
	std::vector<std::string> choices;   // Choice: the items. List: the column titles.
	std::vector<int> columnWidths;      // List: in points (0 shares what's left)
	int lines = 1;                      // List and Note: how tall, in rows of text
	bool browse = false;                // Text: a Choose... button for a file
	bool browseSave = false;            //   which saves (else opens)
	bool mono = false;                  // List: a fixed-width font
	int arrowsMove = -1;                // Text: Up and Down move this List field's selection
	bool stepper = false;               // Text: − and + beside it, for a whole number (Form::onStep)
	std::string tip;                    // shown under the field, dimmed (wrapped to its width)
	int tipLines = 0;                   //   room for this many lines at least (a tip that changes)
	int widthPt = 0;                    // Text: how wide, in points (0: the whole column)
	std::string placeholder;            // Text: shown dimmed while it's empty
	bool beside = false;                // Button: at the end of the row before it, not a row of its own
	int grid = 0;                       // Check: this many to a row, with the Checks after it that say the same
	bool wideGrid = false;              //   that row across the whole width, not the controls' column
	bool heading = false;               // Note: a section's title, in bold
	double lo = 0, hi = 1, step = 0;    // Slider: its range, and its steps (0: any value)
	std::string format = "%.2f";        // Slider: how its number is shown beside it
	// Picture: drawn with Direct2D, in points, `height` points tall and the
	// form's width; Form::refresh redraws it.
	int height = 0;
	std::function<void(ID2D1RenderTarget* rt, float width, float height)> paint;
	HWND hwnd = nullptr;
	HWND extra = nullptr;               // the label, or the Choose... button
	RECT frame{};                       // Text and List: the drawn field around it (dialog pixels)
	int page = 0;                       // which of Form::pages it's on
	bool hidden = false;                // not shown, and it takes no room (Form::setHidden)
	int top = 0, span = 0;              // where it is on its page and how tall (with its tip), in pixels, unscrolled
	std::vector<HWND> others;           // its tip, its Choose... button, its left label
	HWND tipWindow = nullptr;
};

class Form {
public:
	std::string title;
	int width = 380;                           // points
	std::string okText = "OK", cancelText = "Cancel";   // an empty one is left out
	std::vector<std::string> buttons;          // more buttons, left of OK: they return 100, 101...
	std::vector<FormField> fields;

	std::function<void(Form&)> onInit;
	std::function<void(Form&, int field)> onChange;       // a field changed (typing, a choice, a tick)
	std::function<void(Form&, int field)> onLeave;        // a Text field lost the keyboard
	std::function<std::string(Form&)> validate;           // on OK: "" to close, else what's wrong ("\n": stay open, say nothing)
	std::function<bool(Form&, int button)> onButton;      // one of `buttons`: true to close with it
	std::function<void(Form&, int field, int row)> onActivate;   // a List row double-clicked
	std::function<void(Form&)> onTimer;
	std::function<void(Form&, int field, float x, float y)> onClick;   // a Picture, in its points
	std::function<void(Form&, int field, int delta)> onWheel;          // the wheel over a Picture (120 a notch)
	std::function<bool(Form&, int field, UINT vk)> onKey;              // Up, Down, Page Up/Down in a Text field: true if used
	std::function<void(Form&, int field, int step)> onStep;            // a stepper's − (-1) or + (1)
	std::function<bool(Form&)> onCancel;                               // Escape or the close box: false keeps it open
	int timerMs = 0;

	// Pages (as the Mac's Settings has): a row of them along the top; each
	// field goes on the page `adding` is set to when it's added.
	std::vector<std::string> pages;
	int adding = 0, page = 0;
	void showPage(int page);
	// A field shown or put away; the ones after it close up (or open out) to
	// fit, and the window with them. (Not for the Checks that share a row.)
	void setHidden(int field, bool hidden);
	// After several `hidden` flags were changed at once: the page laid out again.
	void hiddenChanged(int page);
	// With pages: each an icon over its name, in a bar across the top (the
	// Mac's Settings), rather than a segmented row.
	std::vector<wchar_t> pageIcons;
	// The Mac's Settings layout: the left column's labels right-aligned
	// against their controls, drop-downs as wide as their choices, smaller
	// tips. Without buttons (and validate) there's no row of them either.
	bool settingsLayout = false;
	std::vector<float> tabStarts, tabEdges;   // for clicks on the row, in points
	int hotTab = -1;
	std::vector<int> pageBottoms;       // where each page's fields end (pixels)
	int footerGap = 0, footerButtonsAt = 0, footerBelow = 0;
	int contentTop = 0;                 // where the first field of a page is (pixels)
	void relayout(int page);            // the page's fields in their places, the hidden ones taking none
	int add(const FormField& f) { fields.push_back(f); fields.back().page = adding; return (int)fields.size() - 1; }
	// Show it and wait. Returns IDOK, IDCANCEL, or 100 + a button's index.
	int run(HWND owner);

	// While it's open.
	HWND dialog = nullptr;
	std::string text(int field) const;
	void setText(int field, const std::string& text);
	bool checked(int field) const;
	void setChecked(int field, bool on);
	int choice(int field) const;
	void setRows(int field, const std::vector<std::vector<std::string>>& rows);
	void setCell(int field, int row, int column, const std::string& text);
	int selectedRow(int field) const;
	void selectRow(int field, int row);
	void setProblem(const std::string& text);
	// Something going on (a send): a bar, `fraction` (0...1) of the way
	// along, with `note` over it, left of the buttons. Negative: put away.
	void setProgress(double fraction, const std::string& note = std::string());
	void refresh(int field);                  // a Picture: draw it again
	void enable(int field, bool on);
	double number(int field) const;           // a Slider's
	void setTip(int field, const std::string& text);
	// Its tip coloured to say something needs doing: 1 orange, 2 red (0:
	// dimmed again, as a tip).
	void markTip(int field, int tone);
	// The theme changed while it's open: its title bar, fields and paper.
	void retheme();
	std::function<void(Form&)> onRetheme;   // and what else shows the theme

	// For the dialog procedure.
	HWND problem = nullptr;
	HWND progress = nullptr;
	double progressValue = -1;
	std::string progressNote;
	std::vector<HWND> buttonWindows;
	void build();
	void capture();
	// Taller than the screen (no pages): it scrolls, in pixels.
	int scrollY = 0, scrollHeight = 0;
	void scrollTo(int y);
	void showFocus();   // the focused control scrolled into view
};

// Where a form's window goes on a screen (Form::showPage): what's in it,
// `clientW` by `contentH` pixels, in a frame `frame` (AdjustWindowRectEx of
// an empty rectangle) whose top left would be `at`, on the work area
// `work`: no taller than that (the page scrolling, a scroll bar `scrollW`
// wider, unless there'd be less than `minClientH` to see), and kept on it,
// its top left never off it. formFrame: a form's frame at a DPI.
struct FormFit { bool scrolls = false; int clientH = 0; RECT window{}; };
FormFit formFit(const RECT& work, POINT at, int clientW, int contentH, const RECT& frame, int scrollW, int minClientH);
RECT formFrame(UINT dpi);
// The form with pages that's open now (Settings), for --rail-check.
Form* openPagedForm();

// The dialogs' colours (paper, text, dimmed text, fields, their edges), for
// what's drawn in a Picture.
struct FormLook {
	D2D1_COLOR_F paper, ink, dim, field, line;
};
FormLook formLook();

// A line of text from the user; false when they cancelled.
bool askText(HWND parent, const std::string& title, const std::string& prompt, std::string& value);

void showGateSettings(CircuitWindow* w, long gate);

// A part's own colour (CedarCore.h's Part colours), shared by the gate
// settings and the Colour menus: the ready-made colours, which one a colour
// is, and Windows' colour dialog for any other.
namespace partcolor {
struct Rgb { double r = 0, g = 0, b = 0; };
int count();                                // the ready-made ones offered (at most 16)
std::string name(int index, Rgb* color);    // "Red", and its colour
int presetOf(const Rgb& c);                 // which ready-made one it is, or -1
// Windows' colour dialog, starting at `c` (the ready-made ones in its custom
// row); false if it was cancelled.
bool pick(HWND owner, Rgb& c);
}  // namespace partcolor
void showQuickAdd(CircuitWindow* w);
void showTruthTable(CircuitWindow* w, int page, bool check = false);   // check: at its Check tab
void setCheckForTesting(const std::string& formula);   // --check: what the Check tab opens with (not kept)
bool truthTableOpen();   // one is up (the guided tour watches for it)
void showRamEditor(CircuitWindow* w, long gate);
// Settings (Settings.cpp): General, Appearance, Canvas, Toolbar, Actions, Shortcuts, Sync.
void showPreferencesDialog(HWND parent);
void setPreferencesPage(int page);   // the page Settings opens on
// It opens, once, scrolled to one of Appearance's rows (What's New's Try It, CI's pictures).
enum class SettingsRow { None, WireColours, SidePanel };
void setPreferencesScroll(SettingsRow row);
void setActionsSearch(const std::string& query);   // what Settings > Actions' search (and the Customize sheet's) has as it opens (CI's pictures)
const std::string& actionsSearch();
// Every shortcut, searchable; a row runs its command (ShortcutsSheet.cpp).
void showShortcutsWindow(HWND parent);
void showBuildFormula(CircuitWindow* w);
// Ctrl+Q: true to go ahead (asked unless the user said not to).
bool confirmQuit(HWND parent);
// Export as Image (Export.cpp).
void showExportImage(CircuitWindow* w, int page);
// --export-image: the first page written as a PNG or a PDF (by the file's ending), without a window.
bool writeExportImage(CLDocument* doc, const std::string& name, const std::string& file, std::string& error);
bool writeCopiedImage(CLDocument* doc, const std::string& file, std::string& error);   // --copy-image
// Export Lab Report (LabReport.cpp): one PDF to hand in.
struct LabReportOptions {
	bool circuit = true, truthTable = true, formulas = true, timing = true, color = true;
	bool pump = false;   // repaint the windows between pages, so a long report doesn't leave them "not responding"
};
void showExportReport(CircuitWindow* w);
// The PDF itself (also --lab-report). False, with `error`, if it couldn't be written.
bool writeLabReport(CLDocument* doc, const std::string& title, const LabReportOptions& options, const std::string& file, std::string& error);
bool hasScopeRecording(CLDocument* doc);

// The oscilloscope, redesigned as the Mac app's (ScopeView.swift), docked
// under the canvases (the window lays it out; the line over it drags): every
// signal a TO label names as a clean waveform, a time cursor that reads every
// signal's value at once, zoom and scroll through time, and the keyboard:
//   Left/Right   move the cursor a step (Shift: 10 steps)
//   Alt+Left/Right  jump to the previous/next change on the chosen signal
//   Up/Down      choose a signal          + / -   zoom in and out in time
//   Home / End   first sample / follow the live end again
//   H            hide or show the chosen signal
//   Space        run or pause the simulation      C   clear the recording
//   Ctrl+C       copy the timing diagram     Escape   put it away
// Its share button makes a timing diagram for a lab report (Scope.cpp).
class ScopeWindow {
public:
	explicit ScopeWindow(CircuitWindow* owner);
	~ScopeWindow();
	HWND widget() const { return hwnd; }
	void present();
	void update();   // new samples (called a few times a second while it runs)
	void close();
	bool visible() const;
	// The timing diagram, as the share menu makes it (for --timing on CI too).
	bool saveTimingDiagram(const std::string& file);

private:
	CircuitWindow* owner;
	HWND hwnd = nullptr;
	WindowSurface surface;
	float pointsPerStep = 6;
	int cursor = -1;           // a sample index; -1 follows the live end
	int chosen = 0;            // the signal the keys act on
	std::vector<std::string> hidden;
	float scrollY = 0;
	int shownStart = 0, shownCount = 0;   // the samples last drawn
	bool dragging = false;
	int hot = -1;
	struct Button { D2D1_RECT_F r; int id; };
	std::vector<Button> buttons;

	std::vector<std::string> signals() const;
	std::vector<int> shownSignals() const;   // indexes of those not hidden
	void window(float width, int length, int& start, int& count) const;
	void setCursorAt(float x, float width);
	void press(int id);
	IWICBitmap* timingImage();
	void exportMenu(POINT at);
	void hiddenMenu(POINT at);
	bool key(UINT vk);
	void paint();
	LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
	static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
	friend void registerDialogClasses();
};

void registerDialogClasses();

// --rail-check: the wheel over a closed choice (a combo box, as every Form's
// Choice is) leaves its value as it was and goes on to the page under it.
bool wheelOverChoiceCheck(std::string& detail);
// For --rail-check: the open form's page scrolled every way (wheel, scroll
// bar, keyboard focus, a jump). Its page bar mustn't move, be erased or be
// drawn again, every control must land in its place, and what's on screen
// must be what a full redraw gives. False, with why, or when it doesn't scroll.
bool scrollKeepsBarCheck(Form& f, std::string& detail);

#endif  // CL_WINDOWS_DIALOGS_H
