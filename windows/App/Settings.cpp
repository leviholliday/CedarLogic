// Settings (Ctrl+,), laid out as the Mac app's (SettingsView.swift) and the
// Linux app's: the pages as icons in a bar across the top -- General,
// Appearance, Canvas, Toolbar, Actions, Shortcuts, Sync, Privacy -- the window fitting each page as
// you switch, and each setting a label on the left with its control and a
// line of explanation under it. Every change applies at once; Escape or the
// close box closes it, and Ctrl+Tab steps through the pages.

#include "Dialogs.h"
#include "A11y.h"
#include "Actions.h"
#include "ActionsList.h"
#include "Chrome.h"
#include "Alert.h"
#include "Collections.h"
#include "Integration.h"
#include "Palette.h"
#include "Privacy.h"
#include "UsageStats.h"
#include "Intro.h"
#include "Shortcuts.h"
#include "SyncApp.h"
#include "Toolbar.h"
#include "Updater.h"
#include "Window.h"

#include <imm.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

namespace {

enum Page { General, Appearance, CanvasPage, ToolbarPage, ActionsPage, ShortcutsPage, SyncPage, PrivacyPage };

// Every window takes the change.
void apply() {
	prefs().applyWireDots();
	prefs().save();
	for (CircuitWindow* w : circuitWindows()) w->prefsChanged();
}

// The keys an action has now ("Ctrl+N"), or `otherwise` when it has none.
std::string keyOf(const char* id, const std::string& otherwise) {
	const shortcuts::Action* a = shortcuts::find(id);
	const shortcuts::Key k = a ? shortcuts::first(*a) : shortcuts::Key();
	return k.valid() ? shortcuts::label(k) : otherwise;
}

FormField choice(const char* side, std::vector<std::string> items, int active, const std::string& tip = "") {
	FormField x;
	x.kind = FormField::Choice;
	x.label = side;
	x.choices = std::move(items);
	x.value = std::to_string(active);
	x.tip = tip;
	return x;
}

FormField check(const char* side, const char* text, bool on, const std::string& tip = "") {
	FormField x;
	x.kind = FormField::Check;
	x.side = side;
	x.label = text;
	x.value = on ? "1" : "";
	x.tip = tip;
	return x;
}

FormField slider(const char* side, double lo, double hi, double step, double value, const char* format, const std::string& tip) {
	FormField x;
	x.kind = FormField::Slider;
	x.side = side;
	x.lo = lo;
	x.hi = hi;
	x.step = step;
	x.value = strf("%.6g", value);
	x.format = format;
	x.tip = tip;
	return x;
}

FormField picture(const char* side, int height, std::function<void(ID2D1RenderTarget*, float, float)> paint, const std::string& tip = "") {
	FormField x;
	x.kind = FormField::Picture;
	x.side = side;
	x.height = height;
	x.paint = std::move(paint);
	x.tip = tip;
	return x;
}

// What opens a double-clicked .cdl file now: its name, and `us` when it's
// this copy of CedarLogic.
std::string cdlHandler(bool& us) {
	us = false;
	wchar_t exe[MAX_PATH] = L"";
	DWORD n = MAX_PATH;
	if (SUCCEEDED(AssocQueryStringW(ASSOCF_INIT_IGNOREUNKNOWN, ASSOCSTR_EXECUTABLE, L".cdl", L"open", exe, &n))) {
		wchar_t self[MAX_PATH] = L"";
		GetModuleFileNameW(nullptr, self, MAX_PATH);
		us = lstrcmpiW(exe, self) == 0;
	}
	wchar_t name[256] = L"";
	n = 256;
	if (SUCCEEDED(AssocQueryStringW(ASSOCF_INIT_IGNOREUNKNOWN, ASSOCSTR_FRIENDLYAPPNAME, L".cdl", L"open", name, &n))) return U(name);
	return std::string();
}

FormField button(const char* label, bool beside) {
	FormField x;
	x.kind = FormField::Button;
	x.label = label;
	x.beside = beside;
	return x;
}

// ---- The app's colour: a row of swatches ----------------------------------------------

const int kAccentOrder[] = { 6, 0, 1, 2, 3, 4, 5 };   // the icon's green first, as the Mac offers them
const float kSwatchW = 60;

// `focused`: tabbed to, the chosen one's ring in the accent.
const char* const kAccentNames[] = { "Blue", "Purple", "Pink", "Orange", "Green", "Graphite", "CedarLogic" };   // by accent

void paintSwatches(ID2D1RenderTarget* rt, float, float h, bool focused) {
	const char* const* names = kAccentNames;
	const FormLook look = formLook();
	const D2D1_COLOR_F ring = focused ? chrome().accent() : withAlpha(look.ink, 0.8f);
	for (int i = 0; i < 7; i++) {
		const int a = kAccentOrder[i];
		double r = 0, g = 0, b = 0;
		cl_accent_color(a, prefs().dark, &r, &g, &b);
		const D2D1_POINT_2F mid = D2D1::Point2F(kSwatchW / 2 + i * kSwatchW, 17);
		const bool on = prefs().accent == a;
		if (on) strokeRound(rt, D2D1::RectF(mid.x - 15, mid.y - 15, mid.x + 15, mid.y + 15), 15, ring, 2);
		fillCircle(rt, mid, 11, D2D1::ColorF((float)r, (float)g, (float)b));
		if (on) fillCircle(rt, mid, 4, D2D1::ColorF(1, 1, 1, 0.95f));
		drawText(rt, names[a], D2D1::RectF(mid.x - kSwatchW / 2, h - 17, mid.x + kSwatchW / 2, h), 10.5f, withAlpha(look.ink, on ? 0.95f : 0.7f),
		         TextAlign::Center, on);
	}
}

// ---- Wire colours: a swatch for each signal, Windows' colour dialog to change one -----

const char* const kSignalNames[] = { "High (1)", "Low (0)", "Floating (Z)", "Unknown (X)", "Conflict (!)" };
const float kSignalW = 74;
const char* const kLowWiresHint =
	"The colour of wires carrying a 0 on the dark background, so they stand apart from the grid. Light mode keeps black.";

// As the canvas draws them now. `at`: the one the arrows are on, or -1.
void paintSignals(ID2D1RenderTarget* rt, float, float h, int at) {
	const FormLook look = formLook();
	for (int i = 0; i < CL_SIGNAL_COUNT; i++) {
		double r = 0, g = 0, b = 0;
		const bool own = cl_signal_color(i, prefs().dark, &r, &g, &b);
		const float mid = kSignalW / 2 + i * kSignalW;
		const D2D1_RECT_F box = D2D1::RectF(mid - 20, 5, mid + 20, 29);
		if (i == at) strokeRound(rt, D2D1::RectF(box.left - 3, box.top - 3, box.right + 3, box.bottom + 3), 8, chrome().accent(), 2);
		fillRound(rt, box, 5, D2D1::ColorF((float)r, (float)g, (float)b));
		strokeRound(rt, box, 5, withAlpha(look.ink, 0.35f), 1);
		drawText(rt, kSignalNames[i], D2D1::RectF(mid - kSignalW / 2, h - 17, mid + kSignalW / 2, h), 10.5f, withAlpha(look.ink, own ? 0.95f : 0.75f),
		         TextAlign::Center, own);
	}
}

// Settings > Appearance's Categories: the side panel's categories in their
// order, the one chosen (to move) marked; Shift+1... beside the first ten
// when the panel shows them. `focused`: tabbed to (the arrows choose), the
// chosen one ringed.
const float kCategoryRowH = 21;

void paintCategories(ID2D1RenderTarget* rt, float w, float h, int at, bool focused) {
	const FormLook look = formLook();
	const D2D1_RECT_F box = D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f);
	fillRound(rt, box, 6, look.field);
	strokeRound(rt, box, 6, look.line, 1);
	const std::vector<std::string> t = sidepanel::titles();
	for (int i = 0; i < (int)t.size(); i++) {
		const float y = 3 + i * kCategoryRowH;
		const D2D1_RECT_F row = D2D1::RectF(3, y, w - 3, y + kCategoryRowH);
		if (i == at) fillRound(rt, row, 4, withAlpha(chrome().accent(), 0.22f));
		if (i == at && focused) strokeRound(rt, row, 4, chrome().accent(), 1.5f);
		drawText(rt, t[(size_t)i], D2D1::RectF(row.left + 8, row.top, row.right - 70, row.bottom), 12, look.ink, TextAlign::Leading, i == at);
		if (i < 10 && prefs().showCategoryKeys)
			drawText(rt, strf("Shift+%d", (i + 1) % 10), D2D1::RectF(row.right - 70, row.top, row.right - 8, row.bottom), 11,
			         // 4.5:1 or more on the field and on the chosen row (look.dim isn't, on the accent's tint).
			         withAlpha(look.ink, i == at ? 0.85f : 0.7f),
			         TextAlign::Trailing);
	}
}

// Which set the swatches change: the theme's that's on.
const char* wireColorsHint() {
	return prefs().dark ? "For dark mode, and Simulation View: what each signal looks like on wires, switches, lights and displays. Light mode keeps its own. They're yours alone: circuits you save or share don't carry them."
	                    : "For light mode: what each signal looks like on wires, switches, lights and displays. Dark mode and Simulation View keep their own. They're yours alone: circuits you save or share don't carry them.";
}

// Asks for a signal's colour; false if it was cancelled.
bool pickSignalColor(HWND owner, int state) {
	double r = 0, g = 0, b = 0;
	static COLORREF custom[16];
	auto toRef = [&] { return RGB(std::lround(r * 255), std::lround(g * 255), std::lround(b * 255)); };
	for (int i = 0; i < 16; i++) {
		if (i < CL_SIGNAL_COUNT) { cl_signal_color(i, prefs().dark, &r, &g, &b); custom[i] = toRef(); }   // the five as they are
		else if (custom[i] == 0) custom[i] = RGB(255, 255, 255);
	}
	cl_signal_color(state, prefs().dark, &r, &g, &b);
	CHOOSECOLORW c = {};
	c.lStructSize = sizeof c;
	c.hwndOwner = owner;
	c.rgbResult = toRef();
	c.lpCustColors = custom;
	c.Flags = CC_RGBINIT | CC_FULLOPEN | CC_ANYCOLOR;
	if (!ChooseColorW(&c)) return false;
	char spec[64];
	cl_signal_colors_with(prefs().wireColors().c_str(), prefs().dark, state, GetRValue(c.rgbResult) / 255.0, GetGValue(c.rgbResult) / 255.0,
	                      GetBValue(c.rgbResult) / 255.0, spec, sizeof spec);
	prefs().wireColors() = spec;
	return true;
}

// ---- A toolbar style, as a picture of it --------------------------------------------

struct Style { int id; const char* name; const char* blurb; };
const Style kStyles[] = {
	{ 3, "Seamless", "Blends into the canvas like one surface. Tools stay quiet until you point at them." },
	{ 0, "Classic", "Tools in tidy rounded groups, everything in reach." },
	{ 2, "Minimal", "Just the essentials and your circuit's name; the rest is in the menus." },
};
const float kStyleH = 88;

// `focused`: tabbed to, the chosen one's button ringed.
void paintStyles(HWND owner, ID2D1RenderTarget* rt, float w, float, bool focused) {
	const FormLook look = formLook();
	const D2D1_COLOR_F accent = chrome().accent();
	Toolbar* bar = nullptr;
	for (CircuitWindow* cw : circuitWindows())
		if (cw->window() == owner || bar == nullptr) bar = cw->toolbarWidget();
	for (int i = 0; i < 3; i++) {
		const Style& st = kStyles[i];
		const float top = i * kStyleH;
		const bool on = prefs().toolbarStyle == st.id;
		const D2D1_POINT_2F dot = D2D1::Point2F(9, top + 11);
		strokeRound(rt, D2D1::RectF(dot.x - 7, dot.y - 7, dot.x + 7, dot.y + 7), 7, on ? accent : withAlpha(look.ink, 0.45f), on ? 2.0f : 1.2f);
		if (on) fillCircle(rt, dot, 3.5f, accent);
		if (on && focused) strokeRound(rt, D2D1::RectF(dot.x - 9.5f, dot.y - 9.5f, dot.x + 9.5f, dot.y + 9.5f), 9.5f, withAlpha(accent, 0.45f), 1.5f);
		drawText(rt, st.name, D2D1::RectF(24, top + 1, w, top + 21), 13, look.ink, TextAlign::Leading, true);
		drawText(rt, st.blurb, D2D1::RectF(24, top + 21, w, top + 39), 11.5f, look.dim);
		// The bar itself, drawn in that style a size smaller.
		const D2D1_RECT_F pr = D2D1::RectF(24, top + 42, w - 2, top + 80);
		const float k = (pr.bottom - pr.top) / Toolbar::toolsHeight();
		ID2D1Factory* factory = nullptr;
		rt->GetFactory(&factory);
		ID2D1RoundedRectangleGeometry* clip = nullptr;
		ID2D1Layer* layer = nullptr;
		if (factory && bar && SUCCEEDED(factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(pr, 8, 8), &clip)) &&
		    SUCCEEDED(rt->CreateLayer(&layer))) {
			D2D1_MATRIX_3X2_F base;
			rt->GetTransform(&base);
			rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), clip), layer);
			rt->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(pr.left, pr.top) * base);
			bar->paintPicture(rt, (pr.right - pr.left) / k, Toolbar::toolsHeight(), st.id);
			rt->SetTransform(base);
			rt->PopLayer();
		} else {
			fillRound(rt, pr, 8, withAlpha(look.ink, 0.08f));
		}
		if (layer) layer->Release();
		if (clip) clip->Release();
		if (factory) factory->Release();
		strokeRound(rt, D2D1::RectF(pr.left + 0.5f, pr.top + 0.5f, pr.right - 0.5f, pr.bottom - 0.5f), 8,
		            on ? withAlpha(accent, 0.7f) : withAlpha(look.ink, 0.15f), on ? 1.5f : 1.0f);
	}
}

// The colours and the styles by keyboard too: Tab to them, the arrows pick
// (and Space, a step of 0, opens a wire colour).
LRESULT CALLBACK arrowPickProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
	const std::function<void(int)>* step = reinterpret_cast<const std::function<void(int)>*>(data);
	switch (msg) {
	case WM_GETDLGCODE: return DLGC_WANTARROWS;
	case WM_KEYDOWN: {
		const int by = wp == VK_LEFT || wp == VK_UP ? -1 : wp == VK_RIGHT || wp == VK_DOWN ? 1 : 0;
		if (by != 0) {
			guarded("a setting", [&] { (*step)(by); });
			return 0;
		}
		if (wp == VK_SPACE) {
			guarded("a setting", [&] { (*step)(0); });
			return 0;
		}
		break;
	}
	case WM_SETFOCUS:
	case WM_KILLFOCUS:
		InvalidateRect(h, nullptr, FALSE);
		break;
	}
	return DefSubclassProc(h, msg, wp, lp);
}

// ---- Shortcuts: every command, its keys, click to change ------------------------------

const char* const kShortcutsNote =
	"Click a shortcut, then press the new keys. Keys without Ctrl, and Ctrl+Alt ones, work while you're not typing in a box.";

struct ShortcutList {
	Form* form = nullptr;
	int search = -1, note = -1, list = -1;
	std::string query;
	float scroll = 0, contentH = 0, viewH = 0;
	int hot = -1;
	const shortcuts::Action* recording = nullptr;
	struct Row { const shortcuts::Action* action; D2D1_RECT_F rect, revert; };
	std::vector<Row> rows;   // as last drawn, for clicks

	HWND hwnd() const { return form->fields[list].hwnd; }
	void refresh() { form->refresh(list); }
	void say(const std::string& text) { form->setText(note, text); }
	void scrollBy(float dy) {
		scroll = std::max(0.0f, std::min(scroll + dy, std::max(0.0f, contentH - viewH)));
		refresh();
	}
	int rowAt(float x, float y) const {
		for (size_t i = 0; i < rows.size(); i++)
			if (inRect(rows[i].rect, x, y)) return (int)i;
		return -1;
	}
	// The arrow keys: the row chosen, scrolled into view.
	void choose(int row) {
		if (rows.empty()) return;
		hot = std::max(0, std::min((int)rows.size() - 1, row));
		const D2D1_RECT_F r = rows[hot].rect;
		if (r.top < 4) scrollBy(r.top - 4 - (hot == 0 ? 28 : 0));   // the first row: its heading too
		else if (r.bottom > viewH - 4) scrollBy(r.bottom - viewH + 4);
		else refresh();
	}
};

void paintShortcuts(ShortcutList& L, ID2D1RenderTarget* rt, float w, float h) {
	const FormLook look = formLook();
	const D2D1_COLOR_F accent = chrome().accent();
	L.rows.clear();
	L.viewH = h;
	const D2D1_RECT_F box = D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f);
	fillRound(rt, box, 8, look.field);
	rt->PushAxisAlignedClip(D2D1::RectF(1, 1, w - 1, h - 1), D2D1_ANTIALIAS_MODE_ALIASED);
	std::string q = lowerCase(L.query);
	while (!q.empty() && q.back() == ' ') q.pop_back();
	while (!q.empty() && q.front() == ' ') q.erase(q.begin());
	const float rowH = 28, right = w - 16;
	float y = 4 - L.scroll;
	std::string section;
	auto heading = [&](const std::string& title) {
		std::string up = title;
		for (char& c : up) c = (char)toupper((unsigned char)c);
		drawText(rt, up, D2D1::RectF(14, y + 8, w - 14, y + 24), 10.5f, chrome().accentText(look.field), TextAlign::Leading, true);
		y += 28;
	};
	for (const shortcuts::Action& a : shortcuts::all()) {
		if (!shortcuts::available(a)) continue;
		const shortcuts::Key k = shortcuts::first(a);
		const std::string all = lowerCase(std::string(a.name) + " " + a.section + " " + shortcuts::label(k));
		if (!q.empty() && all.find(q) == std::string::npos) continue;
		if (section != a.section) { section = a.section; heading(section); }
		const D2D1_RECT_F r = D2D1::RectF(6, y, w - 6, y + rowH);
		const bool rec = L.recording == &a, hot = (int)L.rows.size() == L.hot;
		if (rec) fillRound(rt, r, 7, withAlpha(accent, prefs().dark ? 0.24f : 0.14f));
		else if (hot && GetFocus() == L.hwnd()) fillRound(rt, r, 7, withAlpha(accent, prefs().dark ? 0.16f : 0.09f));   // the keyboard's row
		else if (hot) fillRound(rt, r, 7, withAlpha(look.ink, 0.06f));
		float capsLeft = right;
		if (rec) {
			const float tw = textWidth("Press keys…", 12, true);
			capsLeft = right - tw;
			drawText(rt, "Press keys…", D2D1::RectF(capsLeft, y + 5, right, y + rowH - 5), 12,
			         chrome().accentText(Chrome::over(withAlpha(accent, prefs().dark ? 0.24f : 0.14f), look.field)), TextAlign::Trailing, true);
		} else if (!k.valid()) {
			capsLeft = right - textWidth("None", 12);
			drawText(rt, "None", D2D1::RectF(capsLeft, y + 5, right, y + rowH - 5), 12, look.dim, TextAlign::Trailing);
		} else {
			const std::vector<std::string> caps = shortcuts::caps(k);
			capsLeft = right - shortcuts::capsWidth(caps);
			shortcuts::drawCaps(rt, caps, right, y + rowH / 2, look.ink);
		}
		D2D1_RECT_F revert = D2D1::RectF(0, 0, 0, 0);
		if (shortcuts::isCustom(a) && !rec) {
			// Back to how it came.
			revert = D2D1::RectF(capsLeft - 30, y + 3, capsLeft - 6, y + rowH - 3);
			drawIcon(rt, Icon::Undo, revert, 12, withAlpha(look.ink, hot ? 0.75f : 0.45f));
		}
		drawText(rt, a.name, D2D1::RectF(14, y + 5, capsLeft - 36, y + rowH - 5), 12.5f, look.ink);
		L.rows.push_back({ &a, r, revert });
		y += rowH;
	}
	if (q.empty()) {
		heading("Fixed");
		struct Fixed { std::vector<std::string> caps; const char* what; };
		static const std::vector<Fixed> fixed = {
			{ { "Space" }, "Tap: zoom to fit. Hold and drag: move around. In Simulation View: pause" },
			{ { "Esc" }, "Cancel a drag, paste or connection; leave Simulation View" },
			{ { "Del" }, "Delete the selection" },
			{ { "←", "↑", "→", "↓" }, "Nudge the selection, or move around" },
			{ { "Shift", "1-0" }, "Jump to a gate category" },
			{ { "Ctrl", "Tab" }, "Switch tabs: tap for the last one, hold for a picture of each" },
			{ { "Alt" }, "Every menu (F10 too)" },
		};
		for (const Fixed& f : fixed) {
			const float capsLeft = right - shortcuts::capsWidth(f.caps);
			drawText(rt, f.what, D2D1::RectF(14, y + 5, capsLeft - 10, y + rowH - 5), 12.5f, look.dim);
			shortcuts::drawCaps(rt, f.caps, right, y + rowH / 2, look.ink);
			y += rowH;
		}
	}
	L.contentH = y + L.scroll + 6;
	if (L.rows.empty() && !q.empty())
		drawText(rt, "No shortcuts match that.", D2D1::RectF(0, 30, w, 50), 12.5f, look.dim, TextAlign::Center);
	rt->PopAxisAlignedClip();
	// A thin bar on the right, when there's more than fits.
	if (L.contentH > h + 1) {
		const float trackH = h - 12, thumbH = std::max(24.0f, trackH * h / L.contentH);
		const float at = 6 + (trackH - thumbH) * (L.scroll / std::max(1.0f, L.contentH - h));
		fillRound(rt, D2D1::RectF(w - 7, at, w - 4, at + thumbH), 1.5f, withAlpha(look.ink, 0.25f));
	}
	// Tabbed to: ringed, as a text box is.
	if (GetFocus() == L.hwnd()) strokeRound(rt, box, 8, withAlpha(accent, 0.8f), 1.5f);
	else strokeRound(rt, box, 8, look.line);
}

// Every window's menus and toolbar show the new keys.
void shortcutsChanged() {
	for (CircuitWindow* w : circuitWindows()) w->prefsChanged();
}

void record(ShortcutList& L, UINT vk) {
	const shortcuts::Action* a = L.recording;
	if (a == nullptr) return;
	const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0, shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
	auto done = [&] {
		L.recording = nullptr;
		shortcutsChanged();
		L.refresh();
	};
	if (vk == VK_ESCAPE && !ctrl && !shift) {
		L.recording = nullptr;
		L.say(kShortcutsNote);
		L.refresh();
		return;
	}
	if ((vk == VK_BACK || vk == VK_DELETE) && !ctrl && !shift) {
		shortcuts::set(*a, shortcuts::Key());
		L.say(std::string("“") + a->name + "” has no shortcut now.");
		done();
		return;
	}
	// Alt alone is the menus'; with Ctrl it's fine (split view's keys are).
	if ((GetKeyState(VK_MENU) & 0x8000) && !ctrl) {
		if (vk != VK_MENU && vk != VK_LMENU && vk != VK_RMENU)
			L.say("Alt on its own is kept for the menus, as everywhere in Windows. Add Ctrl, press other keys, or Escape.");
		return;
	}
	const shortcuts::Key k = shortcuts::pressed(vk);
	if (!k.valid()) return;   // Ctrl or Shift on its own: keep waiting
	// A key with no name to keep it by (a media key, a browser key...).
	if (shortcuts::text(k).empty()) {
		L.say("That key can't be a shortcut. Press other keys, or Escape.");
		return;
	}
	// The fixed keys would never reach it.
	const std::string kept = shortcuts::reserved(k);
	if (!kept.empty()) {
		L.say(shortcuts::label(k) + " is kept for " + kept + ". Press other keys, or Escape.");
		return;
	}
	const std::string loser = shortcuts::set(*a, k);
	const shortcuts::Action* l = loser.empty() ? nullptr : shortcuts::find(loser);
	if (l) {
		const shortcuts::Key left = shortcuts::first(*l);
		L.say(shortcuts::label(k) + " was “" + l->name + "”; " +
		      (left.valid() ? "that one keeps " + shortcuts::label(left) + "." : std::string("that one has no shortcut now.")));
	} else {
		L.say(kShortcutsNote);
	}
	done();
}

LRESULT CALLBACK shortcutListProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
	ShortcutList* L = reinterpret_cast<ShortcutList*>(data);
	const float s = dpiOf(h) / 96.0f;
	const float x = GET_X_LPARAM(lp) / s, y = GET_Y_LPARAM(lp) / s;
	switch (msg) {
	case WM_GETDLGCODE: {
		// While recording, every key is the new shortcut's (Escape and Tab too);
		// else the arrows choose a row and Enter or Space records it.
		if (L->recording) return DLGC_WANTALLKEYS;
		const MSG* m = reinterpret_cast<const MSG*>(lp);
		const bool enter = m && m->message == WM_KEYDOWN && m->wParam == VK_RETURN;
		return DLGC_WANTARROWS | DLGC_WANTCHARS | (enter ? DLGC_WANTMESSAGE : 0);
	}
	case WM_SETFOCUS:
		if (L->hot < 0 && !L->rows.empty()) L->hot = 0;
		L->refresh();
		break;
	case WM_MOUSEMOVE: {
		TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 };
		TrackMouseEvent(&t);
		const int row = L->rowAt(x, y);
		if (row != L->hot) { L->hot = row; L->refresh(); }
		return 0;
	}
	case WM_MOUSELEAVE:
		// (With the keyboard here, the row it's on stays chosen.)
		if (L->hot != -1 && GetFocus() != h) { L->hot = -1; L->refresh(); }
		return 0;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK: {
		const int row = L->rowAt(x, y);
		if (row < 0) return 0;
		const ShortcutList::Row r = L->rows[row];
		if (inRect(r.revert, x, y)) {
			const std::string loser = shortcuts::reset(*r.action);
			const shortcuts::Key k = shortcuts::first(*r.action);
			std::string said = std::string("“") + r.action->name + "” is back to " + (k.valid() ? shortcuts::label(k) : std::string("no shortcut")) + ".";
			// Whoever had been given its key gives it back, as when one is recorded.
			if (const shortcuts::Action* l = loser.empty() ? nullptr : shortcuts::find(loser)) {
				const shortcuts::Key left = shortcuts::first(*l);
				said += std::string(" “") + l->name + "” " + (left.valid() ? "keeps " + shortcuts::label(left) + "." : std::string("has no shortcut now."));
			}
			L->say(said);
			L->recording = nullptr;
			shortcutsChanged();
			L->refresh();
			return 0;
		}
		L->recording = L->recording == r.action ? nullptr : r.action;
		L->say(L->recording ? "Press the new keys. Escape keeps what was there; Backspace removes it." : kShortcutsNote);
		SetFocus(h);
		L->refresh();
		return 0;
	}
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
		if (L->recording) {
			guarded("a shortcut", [&] { record(*L, (UINT)wp); });
			return 0;
		}
		if (msg == WM_KEYDOWN) {
			switch (wp) {
			case VK_DOWN: L->choose(L->hot + 1); return 0;
			case VK_UP: L->choose(L->hot - 1); return 0;
			case VK_NEXT: L->choose(L->hot + 10); return 0;
			case VK_PRIOR: L->choose(L->hot - 10); return 0;
			case VK_HOME: L->choose(0); return 0;
			case VK_END: L->choose((int)L->rows.size() - 1); return 0;
			case VK_RETURN:
			case VK_SPACE:
				if (L->hot >= 0 && L->hot < (int)L->rows.size()) {
					L->recording = L->rows[L->hot].action;
					L->say("Press the new keys. Escape keeps what was there; Backspace removes it.");
					L->refresh();
				}
				return 0;
			default: break;
			}
		}
		break;
	case WM_CHAR:
	case WM_SYSCHAR:
	case WM_SYSKEYUP:
		if (L->recording || msg != WM_SYSKEYUP) return 0;   // no beeps, and no menu from Alt
		break;
	case WM_KILLFOCUS:
		if (L->recording) {
			L->recording = nullptr;
			L->say(kShortcutsNote);
		}
		L->refresh();
		break;
	}
	return DefSubclassProc(h, msg, wp, lp);
}

int g_page = 0;   // the page it opens on (--page, for CI), and the one last shown
std::string g_actionsSearch;   // Settings > Actions' search as it opens (--actions-search, for CI's pictures)

}  // namespace

void setPreferencesPage(int page) { g_page = page; }

// One of Appearance's rows in view, the next time it opens: What's New's Try
// It, and --settings-side-panel (for a picture).
SettingsRow g_toRow = SettingsRow::None;
Form* g_scrolling = nullptr;
int g_scrollTarget = 0;
void setPreferencesScroll(SettingsRow row) { g_toRow = row; }
void CALLBACK scrollToRow(HWND h, UINT, UINT_PTR id, DWORD) {
	KillTimer(h, id);
	if (g_scrolling) g_scrolling->scrollTo(g_scrollTarget);
	g_scrolling = nullptr;
}
void setActionsSearch(const std::string& query) { g_actionsSearch = query; }
const std::string& actionsSearch() { return g_actionsSearch; }

void showPreferencesDialog(HWND parent) {
	Prefs& p = prefs();
	Form f;
	f.title = "Settings";
	f.width = 640;   // the Mac's
	f.okText = "";
	f.cancelText = "";
	f.settingsLayout = true;
	f.pages = { "General", "Appearance", "Canvas", "Toolbar", "Actions", "Shortcuts", "Sync", "Privacy" };
	// A gear, a palette, a mouse, ••• (as the Linux app has it), a pane on the right (the rail), a keyboard, two circling arrows, a lock.
	f.pageIcons = { 0xE713, 0xE790, 0xE962, Icon::More, 0xE90D, 0xE765, 0xE895, 0xE72E };
	f.page = std::max(0, std::min((int)PrivacyPage, g_page));
	// What each field does when it changes.
	std::map<int, std::function<void(Form&, int)>> on;

	// ---- General
	f.adding = General;
	FormField name;
	name.kind = FormField::Text;
	name.label = "Your name:";
	name.value = p.studentName;
	name.widthPt = 260;
	name.placeholder = "First and last name";
	name.tip = "Printed under your circuit when you export it as an image, and on the Lab Page template.";
	const int nameField = f.add(name);
	on[nameField] = [](Form& form, int i) { prefs().studentName = form.text(i); prefs().save(); };

	auto openTip = [] {
		return std::string(prefs().openReplaces
			? "New and opened circuits take the place of the one you're in, like classic CedarLogic. It's saved first, as everything is."
			: "New and opened circuits get a window of their own, so you can have several open side by side.");
	};
	FormField opening = choice("Opening a circuit:", { "Replace the current one", "Open in a new window" }, p.openReplaces ? 0 : 1, openTip());
	opening.tipLines = 2;
	on[f.add(opening)] = [openTip](Form& form, int i) {
		prefs().openReplaces = form.choice(i) == 0;
		prefs().save();
		form.setTip(i, openTip());
	};

	std::vector<std::string> templateNames = { "A blank page" }, templateIds = { "" };
	for (const auto& t : templates::list()) { templateIds.push_back(t.first); templateNames.push_back(t.second); }
	int templateAt = 0;
	for (size_t i = 0; i < templateIds.size(); i++) if (templateIds[i] == p.newTemplate) templateAt = (int)i;
	auto newTip = [] {
		const std::string k = keyOf("newCircuit", "New Circuit");
		return prefs().newTemplate.empty() ? k + " starts a blank page. Pick a template to start every new circuit from it instead."
		                                   : k + " starts from this template. (New from Template… in the File menu still offers them all.)";
	};
	FormField newOnes = choice("New circuits:", templateNames, templateAt, newTip());
	newOnes.tipLines = 2;
	on[f.add(newOnes)] = [templateIds, newTip](Form& form, int i) {
		const int at = form.choice(i);
		if (at >= 0 && at < (int)templateIds.size()) prefs().newTemplate = templateIds[at];
		prefs().save();
		form.setTip(i, newTip());
	};
	// A copy run from the zip (an installed one is in Start already).
	if (integration::offered()) {
		on[f.add(check("Start menu:", "Add CedarLogic to the Start menu", integration::inStartMenu(),
		               "In Start with your other apps, and double-clicking a .cdl file, or Open in the App on the website, opens it "
		               "here. It runs from this folder, so keep the folder where it is."))] = [](Form& form, int i) {
			const bool want = form.checked(i);
			if (integration::setInStartMenu(want)) return;
			form.setChecked(i, integration::inStartMenu());
			showMessage(form.dialog, Tone::Warning, "CedarLogic couldn't add itself to the Start menu",
			            "Windows didn't let it change this account's settings. The installer from the download page does the same, and more.");
		};
	}
	// Double-clicking .cdl files (the Mac's "Opening files" row): which app
	// opens them now, and Windows' own "Open with" to choose CedarLogic (an
	// app can't make itself the default on Windows 10 and 11; the person
	// ticks "Always use this app").
	auto opensHere = [] {
		bool us = false;
		const std::string name = cdlHandler(us);
		return std::make_pair(us, name);
	};
	auto opensTip = [](bool us, const std::string& name) {
		if (us) return std::string("Double-clicking a .cdl file in File Explorer opens it here.");
		return (name.empty() ? std::string("Double-clicking a .cdl file in File Explorer doesn't open CedarLogic right now.")
		                     : "Double-clicking a .cdl file in File Explorer opens it in " + name + " right now.") +
		       " Choose CedarLogic and tick “Always use this app”.";
	};
	{
		const auto now = opensHere();
		FormField files = button(now.first ? "CedarLogic opens them" : "Open them with CedarLogic…", false);
		files.side = "Opening files:";
		files.tip = opensTip(now.first, now.second);
		files.tipLines = 2;
		on[f.add(files)] = [opensHere, opensTip](Form& form, int i) {
			if (opensHere().first) return;
			// Windows' Open with, for a .cdl file (an empty one in the temp
			// folder: nothing is opened, only the choice made).
			wchar_t tmp[MAX_PATH] = L"";
			GetTempPathW(MAX_PATH, tmp);
			const std::wstring file = std::wstring(tmp) + L"CedarLogic circuit.cdl";
			HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
			if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
			OPENASINFO info = {};
			info.pcszFile = file.c_str();
			info.oaifInFlags = OAIF_ALLOW_REGISTRATION | OAIF_REGISTER_EXT;
			SHOpenWithDialog(form.dialog, &info);
			DeleteFileW(file.c_str());
			const auto after = opensHere();
			SetWindowTextW(form.fields[i].hwnd, after.first ? L"CedarLogic opens them" : L"Open them with CedarLogic…");
			EnableWindow(form.fields[i].hwnd, !after.first);
			form.setTip(i, opensTip(after.first, after.second));
		};
	}
	// The launch screen: "When CedarLogic opens" (Intro.h), as the Mac's row
	// (its words): the short intro, the full one, the classic launch screen,
	// or none; what each does under it.
	std::vector<std::string> launchChoices;
	for (int c = intro::AtShort; c <= intro::AtNone; c++) launchChoices.push_back(intro::atLaunchTitle(c));
	const int launchAt = std::min<int>(intro::AtNone, std::max<int>(intro::AtShort, p.introAtLaunch));
	FormField launch = choice("When CedarLogic opens:", launchChoices, launchAt, intro::atLaunchHint(launchAt));
	launch.tipLines = 3;
	on[f.add(launch)] = [](Form& form, int i) {
		prefs().introAtLaunch = std::min<int>(intro::AtNone, std::max<int>(intro::AtShort, form.choice(i)));
		prefs().save();
		form.setTip(i, intro::atLaunchHint(prefs().introAtLaunch));
	};
	on[f.add(check("Quitting:", "Ask before quitting", p.confirmQuit,
	               keyOf("quit", "Quitting") + " shows a question first: Enter quits, Escape doesn't."))] = [](Form& form, int i) {
		prefs().confirmQuit = form.checked(i);
		prefs().save();
	};
	on[f.add(check("Status bar:", "Show zoom, cursor position, and counts", p.showStatus,
	               "The readout along the bottom of the window. Notes (Saved, Copied\u2026) still show there for a moment either way."))] =
		[](Form& form, int i) { prefs().showStatus = form.checked(i); apply(); };
	on[f.add(check("Updates:", "Check for new versions", p.checkUpdates,
	               "New versions install from inside the app: it asks first, and keeps your circuits."))] = [](Form& form, int i) {
		prefs().checkUpdates = form.checked(i);
		prefs().save();
	};
	// The testing group, as the Mac's row (its words), with Check Now beside
	// it; under it, how the last check went (and, once, why a copy from the
	// test builds is a beta tester).
	auto groupTip = [] {
		const std::string status = updater::status();
		return std::string("Beta testers get new versions first, before they're ready for everyone. Normal testers get them once "
		                   "they're settled. Updates install from inside the app.") +
		       (status.empty() ? "" : " " + status);
	};
	FormField group = choice("Testing group:", { "Normal tester", "Beta tester" }, p.betaTester ? 1 : 0, groupTip());
	group.tipLines = 4;
	const int groupField = f.add(group);
	on[groupField] = [groupTip](Form& form, int i) {
		prefs().betaTester = form.choice(i) == 1;
		prefs().testingGroupNotice = false;
		prefs().save();
		updater::groupChanged();
		form.setTip(i, groupTip());
	};
	on[f.add(button("Check Now", true))] = [](Form& form, int) { updater::checkNow(form.dialog); };
	// Shown here: said.
	updater::noticeSeen();

	// ---- Appearance
	f.adding = Appearance;
	on[f.add(choice("Theme at launch:", { "Match Windows", "Light", "Dark", "Same as Last Time" }, p.themeMode,
	                "Which theme the app opens in. The View menu and " + keyOf("darkMode", "the dark mode switch") + " switch it any time."))] =
		[](Form& form, int i) {
			Prefs& q = prefs();
			q.themeMode = form.choice(i);
			if (q.themeMode == 1) q.dark = false;
			else if (q.themeMode == 2) q.dark = true;
			else if (q.themeMode == 0) q.dark = systemPrefersDark();
			q.save();
			applyTheme();
			form.retheme();
		};
	int swatchField = -1, styleField = -1;   // (for the pictures: whether they have the keyboard)
	auto focused = [&f](int field) { return field >= 0 && GetFocus() == f.fields[field].hwnd; };
	const int swatches = f.add(picture("App colour:", 52, [&](ID2D1RenderTarget* rt, float w, float h) { paintSwatches(rt, w, h, focused(swatchField)); },
	                                   "Selections, highlights and buttons. CedarLogic is the icon's green. Wires have colours of their own, under Wire colours below."));
	on[f.add(choice("Tabs:", { "Modern", "Classic" }, p.classicTabs ? 1 : 0,
	                "Modern tabs drag to reorder or to split the view, and rename with a double-click. Classic are plain segments."))] =
		[](Form& form, int i) { prefs().classicTabs = form.choice(i) == 1; apply(); };
	const int showGrid = f.add(check("Canvas:", "Show the grid", p.showGrid, "The background grid gates snap to. Printing never includes it."));
	const int gridStyle = f.add(choice("Grid style:", { "Lines", "Dots" }, p.gridStyle, "Dots are quieter; lines make alignment easier to see."));
	const int major = f.add(check("", "Darker line every 5 squares", p.majorGrid, "Makes distances easy to judge at a glance."));
	on[showGrid] = [gridStyle, major](Form& form, int i) {
		prefs().showGrid = form.checked(i);
		form.enable(gridStyle, prefs().showGrid);
		form.enable(major, prefs().showGrid);
		apply();
	};
	on[gridStyle] = [](Form& form, int i) { prefs().gridStyle = form.choice(i); apply(); };
	on[major] = [](Form& form, int i) { prefs().majorGrid = form.checked(i); apply(); };
	on[f.add(choice("Wire thickness:", { "Thin", "Normal", "Thick" }, p.wireThickness, "On screen only. Printouts always use the standard weight."))] =
		[](Form& form, int i) { prefs().wireThickness = form.choice(i); apply(); };
	const int lowWires = f.add(choice("Low wires:", { "Silver", "Slate blue", "Soft white", "Classic grey" }, p.lowWire, kLowWiresHint));
	int signalField = -1, signalAt = 0;
	const int signals = f.add(picture("Wire colours:", 50, [&](ID2D1RenderTarget* rt, float w, float h) {
		paintSignals(rt, w, h, focused(signalField) ? signalAt : -1);
	}));
	signalField = signals;
	FormField friendly = button("Colour-Blind Friendly", false);
	friendly.tip = wireColorsHint();
	friendly.tipLines = 2;
	const int friendlySet = f.add(friendly);
	const int resetSignals = f.add(button("Reset to Defaults", true));
	auto showSignals = [lowWires, signals, friendlySet, resetSignals](Form& form) {
		double r, g, b;
		const bool ownLow = cl_signal_color(CL_SIGNAL_LOW, prefs().dark, &r, &g, &b);
		form.enable(lowWires, !ownLow);
		form.setTip(lowWires, ownLow ? "Not used now: Low has a colour of its own below." : kLowWiresHint);
		form.setTip(friendlySet, wireColorsHint());
		form.enable(friendlySet, prefs().wireColors() != cl_signal_colors_colorblind(prefs().dark));
		form.enable(resetSignals, !prefs().wireColors().empty());
		form.refresh(signals);
	};
	f.onRetheme = showSignals;   // (each theme has its own colours)
	on[lowWires] = [showSignals](Form& form, int i) { prefs().lowWire = form.choice(i); apply(); showSignals(form); };
	on[friendlySet] = [showSignals](Form& form, int) { prefs().wireColors() = cl_signal_colors_colorblind(prefs().dark); apply(); showSignals(form); };
	on[resetSignals] = [showSignals](Form& form, int) { prefs().wireColors().clear(); apply(); showSignals(form); };
	on[f.add(check("", "Show dots at wire bends", p.wireDots, "Marks every corner of a wire. Junctions where wires join always get a dot."))] =
		[](Form& form, int i) { prefs().wireDots = form.checked(i); apply(); };
	on[f.add(slider("Wire dot size:", 0.08, 0.4, 0.01, p.wireDotSize, "%.2f", "Radius of the dots on wires, in grid units."))] =
		[](Form& form, int i) { prefs().wireDotSize = form.number(i); apply(); };
	on[f.add(slider("Gate size:", 36, 96, 1, p.gateSize, "%.0f", "How big the gates in the side panel are."))] =
		[](Form& form, int i) { prefs().gateSize = (int)std::lround(form.number(i)); apply(); };
	on[f.add(check("Side panel:", "Show gate names", p.showGateNames))] = [](Form& form, int i) { prefs().showGateNames = form.checked(i); apply(); };
	on[f.add(check("", "Show category shortcuts", p.showCategoryKeys,
	               "The names under the gates, and Shift+1…Shift+0 beside the categories that jump to them."))] =
		[](Form& form, int i) { prefs().showCategoryKeys = form.checked(i); apply(); };
	// View > Side Panel's options (Palette.h's sidepanel), as rows of their own.
	const int sortField = f.add(choice("Sort gates:", { "Default order", "By name", "By number of inputs" }, p.paletteSort,
	                "The order of the gates in each category. My Parts keeps the order you saved them in."));
	on[sortField] = [](Form& form, int i) { sidepanel::setSort(form.choice(i)); };
	// Which parts the panel offers: NAND only (or NOR only) to build the rest from.
	const int partsField = f.add(choice("Parts:", { "All parts", "NAND only", "NOR only" }, p.paletteParts,
	                "NAND only or NOR only: the side panel offers just that gate, switches, lights and your own parts, so you build "
	                "the rest yourself. Circuits aren't changed."));
	// The categories in the category menu's order: click one, then move it.
	const int categoryCount = (int)sidepanel::titles().size();
	int categoryAt = 0, categoryField = -1;
	const int categoryList = f.add(picture("Categories:", (int)(categoryCount * kCategoryRowH + 6),
	                                       [&](ID2D1RenderTarget* rt, float w, float h) { paintCategories(rt, w, h, categoryAt, focused(categoryField)); },
	                                       "The order of the side panel's category menu (and of Shift+1…Shift+0). My Parts stays last."));
	const int categoryUp = f.add(button("Move Up", false));
	const int categoryDown = f.add(button("Move Down", true));
	const int categoryReset = f.add(button("Reset", true));
	auto showCategories = [&, categoryList, categoryUp, categoryDown, categoryReset](Form& form) {
		const int n = (int)sidepanel::titles().size();
		categoryAt = std::max(0, std::min(categoryAt, n - 1));
		// They're moved with every part shown (NAND only hides most of them).
		const bool all = prefs().paletteParts == CL_PALETTE_PARTS_ALL;
		form.enable(categoryUp, all && categoryAt > 0);
		form.enable(categoryDown, all && categoryAt < n - 1);
		form.enable(categoryReset, !sidepanel::isDefaultOrder());
		form.refresh(categoryList);
		// For a screen reader: a list, the one chosen as its value.
		const HWND h = form.fields[(size_t)categoryList].hwnd;
		const std::vector<std::string> t = sidepanel::titles();
		a11y::setRole(h, ROLE_SYSTEM_LIST);
		a11y::setValue(h, n > 0 ? strf("%s, %d of %d", t[(size_t)categoryAt].c_str(), categoryAt + 1, n) : std::string());
		a11y::setDescription(h, "Up and Down choose a category; Move Up and Move Down move it.");
		a11y::changed(h);
	};
	auto moveCategory = [&, showCategories](Form& form, int by) {
		const std::vector<std::string> t = sidepanel::titles();
		if (categoryAt < 0 || categoryAt >= (int)t.size() || !sidepanel::canMove(t[(size_t)categoryAt], by)) return;
		sidepanel::move(t[(size_t)categoryAt], by);
		categoryAt += by;
		showCategories(form);
		a11y::announce(GetFocus(), strf("%s moved to %d of %d", t[(size_t)categoryAt - by].c_str(), categoryAt + 1, (int)t.size()));
	};
	// The keyboard's way to choose one (Tab to the list, then the arrows).
	categoryField = categoryList;
	const std::function<void(int)> stepCategory = [&, showCategories](int by) {
		const int n = (int)sidepanel::titles().size();
		if (by == 0 || n == 0) return;
		categoryAt = std::max(0, std::min(n - 1, categoryAt + by));
		showCategories(f);
		const std::vector<std::string> t = sidepanel::titles();
		a11y::announce(f.fields[(size_t)categoryList].hwnd, strf("%s, %d of %d", t[(size_t)categoryAt].c_str(), categoryAt + 1, n));
	};
	on[categoryUp] = [moveCategory](Form& form, int) { moveCategory(form, -1); };
	on[categoryDown] = [moveCategory](Form& form, int) { moveCategory(form, 1); };
	on[categoryReset] = [showCategories](Form& form, int) { sidepanel::resetOrder(); showCategories(form); };
	on[partsField] = [showCategories](Form& form, int i) { sidepanel::setParts(form.choice(i)); showCategories(form); };
	on[f.add(choice("Panel side:", { "Left", "Right" }, p.paletteRight ? 1 : 0,
	                "Which side of the canvas the side panel is on. The Notes and the Actions panel stay at the window's right edge."))] =
		[](Form& form, int i) { sidepanel::setRight(form.choice(i) == 1); };

	// ---- Canvas
	f.adding = CanvasPage;
	on[f.add(check("Wires:", "Show a wire's value when you rest on it", p.wireValueTag,
	               "Pointing at a wire always lights up all of it. This also shows what it carries after a moment: 1 or 0, a bus's "
	               "bits and what they make, or floating, a conflict or unknown."))] =
		[](Form& form, int i) { prefs().wireValueTag = form.checked(i); apply(); };
	on[f.add(choice("Mouse wheel:", { "Zooms", "Moves around" }, p.mouseWheel))] = [](Form& form, int i) { prefs().mouseWheel = form.choice(i); apply(); };
	on[f.add(check("", "Reverse zoom direction", p.reverseWheel,
	               "Rolling the wheel away from you zooms in. Turn this on if it zooms out for you instead (some mice and settings reverse the wheel)."))] =
		[](Form& form, int i) { prefs().reverseWheel = form.checked(i); apply(); };
	on[f.add(choice("Touchpad scroll:", { "Zooms", "Moves around" }, p.touchpadScroll, "Pinching always zooms."))] =
		[](Form& form, int i) { prefs().touchpadScroll = form.choice(i); apply(); };
	on[f.add(check("", "Reverse zoom direction", p.reverseTouchpad,
	               "Only matters when touchpad scrolling zooms. Ctrl+scroll always zooms; Shift+scroll always moves sideways."))] =
		[](Form& form, int i) { prefs().reverseTouchpad = form.checked(i); apply(); };
	on[f.add(check("Right-click:", "Rotates the gate", p.rightClickRotate, "Off: right-clicking a gate opens a menu with Rotate, Delete and more."))] =
		[](Form& form, int i) { prefs().rightClickRotate = form.checked(i); apply(); };
	on[f.add(choice("Duplicate:", { "Leaves the clipboard alone", "Copies to the clipboard too" }, p.duplicateUsesClipboard ? 1 : 0,
	                "Second option: the copy stays on the clipboard, so paste makes more of it."))] =
		[](Form& form, int i) { prefs().duplicateUsesClipboard = form.choice(i) == 1; apply(); };
	on[f.add(choice("New pages:", { "Share links with the other pages", "Start on their own" }, p.newPagesShareLinks ? 0 : 1,
	                "TO and FROM links of the same name connect across pages that share links. Right-click a tab to choose "
	                "which pages connect."))] =
		[](Form& form, int i) { prefs().newPagesShareLinks = form.choice(i) == 0; prefs().applyPageLinks(); apply(); };
	on[f.add(choice("Tidy Up:", { "Keeps my layout", "Rearranges everything" }, p.tidyMode,
	                "Keeps my layout: lines gates up where they are. Rearranges everything: lays the circuit out by signal flow. "
	                "The Circuit menu always has the other one."))] = [](Form& form, int i) { prefs().tidyMode = form.choice(i); apply(); };

	// ---- Toolbar
	f.adding = ToolbarPage;
	// The styles across the page, each by name with its picture, as the Mac's.
	const int styles = f.add(picture("", (int)(3 * kStyleH) - 6,
	                                 [&, parent](ID2D1RenderTarget* rt, float w, float h) { paintStyles(parent, rt, w, h, focused(styleField)); }));
	swatchField = swatches;
	styleField = styles;
	// In the Mac's order, then the circuit's name and Step Clock as it has them,
	// then the dark mode switch (a Windows toolbar's own).
	// Under a heading, across the page, as the Mac's "Show in the toolbar:".
	FormField showHeading;
	showHeading.kind = FormField::Note;
	showHeading.label = "Show in the toolbar:";
	showHeading.heading = true;
	f.add(showHeading);
	static const int groups[] = { TGFile, TGUndo, TGClipboard, TGZoom, TGSim, TGRun, TGDraw, TGLock, TGTab, TGFeedback };
	for (int g : groups) {
		FormField c = check("", toolGroupName(g), (p.toolbarHidden & (1 << g)) == 0);
		c.grid = 2;
		c.wideGrid = true;
		on[f.add(c)] = [g, styles](Form& form, int i) {
			if (form.checked(i)) prefs().toolbarHidden &= ~(1 << g);
			else prefs().toolbarHidden |= 1 << g;
			apply();
			form.refresh(styles);   // the pictures of the styles show it too
		};
	}
	FormField title = check("", "Circuit name", p.showTitle);
	title.grid = 2;
	title.wideGrid = true;
	on[f.add(title)] = [styles](Form& form, int i) { prefs().showTitle = form.checked(i); apply(); form.refresh(styles); };
	FormField stepClock = check("", "Step Clock", p.showStepClock);
	stepClock.grid = 2;
	stepClock.wideGrid = true;
	on[f.add(stepClock)] = [styles](Form& form, int i) { prefs().showStepClock = form.checked(i); apply(); form.refresh(styles); };
	FormField themeSwitch = check("", "Dark mode switch", p.showThemeToggle,
	                              "Applies to every style. Hidden tools are still in the menus and keep their shortcuts. Step Clock "
	                              "shows in Simulation View's bar too; clicking a clock set to \u201COnly on Step Clock\u201D steps it.");
	themeSwitch.grid = 2;
	themeSwitch.wideGrid = true;
	on[f.add(themeSwitch)] = [styles](Form& form, int i) { prefs().showThemeToggle = form.checked(i); apply(); form.refresh(styles); };

	// ---- Actions (the panel, Rail.h; the Mac's CLActionsSettings)
	f.adding = ActionsPage;
	ActionsList actionsList;
	actionsList.query = g_actionsSearch;
	// The panel on or off, and opening on hover under it (greyed when it's off).
	FormField showPanel = check("Actions:", actions::kShowSwitch, p.actionsOn, p.actionsOn ? actions::showHint() : actions::offHint());
	showPanel.tipLines = 2;
	const int showField = f.add(showPanel);
	FormField hoverOpen = check("", actions::kHoverSwitch, p.actionsHoverOpen, actions::hoverHint());
	hoverOpen.tipLines = 2;
	const int hoverField = f.add(hoverOpen);
	FormField orderHeading;
	orderHeading.kind = FormField::Note;
	orderHeading.label = "Show these, in this order:";
	orderHeading.heading = true;
	f.add(orderHeading);
	actionsList.add(f, 300);
	FormField foldNote;
	foldNote.kind = FormField::Note;
	foldNote.label = actions::foldHint();
	foldNote.lines = 2;
	f.add(foldNote);
	on[showField] = [&actionsList, hoverField](Form& form, int i) {
		prefs().actionsOn = form.checked(i);
		actions::changed();
		form.setTip(i, prefs().actionsOn ? actions::showHint() : actions::offHint());
		form.enable(hoverField, prefs().actionsOn);
		actionsList.setDisabled(!prefs().actionsOn);
	};
	on[hoverField] = [](Form& form, int i) {
		prefs().actionsHoverOpen = form.checked(i);
		actions::changed();
	};

	// ---- Shortcuts
	f.adding = ShortcutsPage;
	ShortcutList list;
	list.form = &f;
	FormField search;
	search.kind = FormField::Text;
	search.placeholder = "Search shortcuts";
	search.widthPt = 260;   // the Mac's is a short box, Restore Defaults at the far end
	list.search = f.add(search);
	on[list.search] = [&list](Form& form, int i) {
		list.query = form.text(i);
		list.scroll = 0;
		list.hot = -1;
		list.refresh();
	};
	on[f.add(button("Restore Defaults", true))] = [&list](Form&, int) {
		list.recording = nullptr;
		list.say(shortcuts::anyCustom() ? "Every shortcut is back to how it came." : "Every shortcut is already as it came.");
		shortcuts::resetAll();
		shortcutsChanged();
		list.refresh();
	};
	FormField note;
	note.kind = FormField::Note;
	note.label = kShortcutsNote;
	note.lines = 2;
	list.note = f.add(note);
	list.list = f.add(picture("", 360, [&list](ID2D1RenderTarget* rt, float w, float h) { paintShortcuts(list, rt, w, h); }));

	// ---- Sync
	f.adding = SyncPage;
	syncapp::SettingsPage sync;
	sync.add(f);

	// ---- Privacy (Privacy.h, the Mac's Settings > Privacy): crash reports and
	// usage stats, what's sent, when the last report went, and deleting it.
	// A lab's policy keys grey either switch out.
	f.adding = PrivacyPage;
	FormField crashField = check("Crash reports:", "Send crash reports", privacy::crashAllowed() == 1, privacy::crashHint());
	crashField.tipLines = 3;
	const int crashRow = f.add(crashField);
	FormField usageField = check("Usage stats:", "Send anonymous usage stats", privacy::usageOn(), privacy::usageHint());
	usageField.tipLines = 4;
	const int usageRow = f.add(usageField);
	FormField sentField = button("See What's Sent\u2026", false);
	sentField.side = "What's sent:";
	sentField.tip = "The next report exactly as it would go, and what's never sent.";
	const int sentRow = f.add(sentField);
	const int lastRow = f.add(picture("Last sent:", 20, [](ID2D1RenderTarget* rt, float w, float h) {
		drawText(rt, privacy::lastSentLine(), D2D1::RectF(0, 2, w, h), 12.5f, formLook().dim);
	}));
	FormField deleteField = button("Delete What's Been Sent\u2026", false);
	deleteField.side = "Your data:";
	deleteField.tip = "Deletes every usage report sent from this PC. (Crash reports are deleted by Sentry after its retention period.)";
	deleteField.tipLines = 2;
	const int deleteRow = f.add(deleteField);
	auto privacyEnable = [crashRow, usageRow, deleteRow](Form& form) {
		form.enable(crashRow, privacy::crashOffered());
		form.enable(usageRow, privacy::usageOffered());
		form.enable(deleteRow, usage::Engine::isUsageId(usagestats::engine().id()));
	};
	on[crashRow] = [](Form& form, int i) {
		privacy::record(privacy::Choice::Custom, form.checked(i), privacy::usageOn());
		form.setTip(i, privacy::crashHint());
	};
	on[usageRow] = [lastRow, privacyEnable](Form& form, int i) {
		privacy::record(privacy::Choice::Custom, privacy::crashAllowed() == 1, form.checked(i));
		form.refresh(lastRow);
		privacyEnable(form);
	};
	on[sentRow] = [](Form& form, int) { privacy::showWhatsSent(form.dialog); };
	on[deleteRow] = [deleteRow, lastRow, privacyEnable](Form& form, int) {
		if (!askYesNo(form.dialog, "Delete what's been sent?",
		              "The server forgets every usage report sent from this PC. If usage stats stay on, they start again under a new random id."))
			return;
		form.enable(deleteRow, false);
		form.setTip(deleteRow, "Deleting\u2026");
		usagestats::deleteSent([deleteRow, lastRow, privacyEnable](bool done) {
			Form* open = openPagedForm();
			if (open == nullptr) return;
			open->setTip(deleteRow, done ? std::string("Deleted.") + (privacy::usageOn() ? " Reports start again under a new id." : "")
			                             : "Couldn't reach the server. It's asked again the next time CedarLogic opens.");
			open->refresh(lastRow);
			privacyEnable(*open);
		});
	};
	// A report went (or the switch changed) while it's open: the line again.
	usagestats::onChange([lastRow] {
		if (Form* open = openPagedForm()) open->refresh(lastRow);
	});

	// A colour or a style picked, by a click or the arrows (and said: sayPickers, below).
	std::function<void(Form&)> sayPickersLater;
	const std::function<void(Form&)>* sayAll = &sayPickersLater;
	auto pickAccent = [&f, swatches, sayAll](int i) {
		if (i < 0 || i > 6) return;
		prefs().accent = kAccentOrder[i];
		apply();
		f.retheme();
		f.refresh(swatches);
		if (sayAll) (*sayAll)(f);
	};
	auto pickStyle = [&f, styles, sayAll](int i) {
		if (i < 0 || i > 2) return;
		prefs().toolbarStyle = kStyles[i].id;
		apply();
		f.refresh(styles);
		if (sayAll) (*sayAll)(f);
	};
	const std::function<void(int)> stepAccent = [&](int by) {
		int at = 0;
		for (int i = 0; i < 7; i++) if (kAccentOrder[i] == prefs().accent) at = i;
		pickAccent(std::max(0, std::min(6, at + by)));
	};
	const std::function<void(int)> stepStyle = [&](int by) {
		int at = 0;
		for (int i = 0; i < 3; i++) if (kStyles[i].id == prefs().toolbarStyle) at = i;
		pickStyle(std::max(0, std::min(2, at + by)));
	};

	auto changeSignal = [&f, showSignals](int i) {
		if (i < 0 || i >= CL_SIGNAL_COUNT || !pickSignalColor(f.dialog, i)) return;
		apply();
		showSignals(f);
	};
	const std::function<void(int)> stepSignal = [&](int by) {
		if (by == 0) { changeSignal(signalAt); return; }
		signalAt = std::max(0, std::min(CL_SIGNAL_COUNT - 1, signalAt + by));
		f.refresh(signals);
		if (sayAll) (*sayAll)(f);
	};

	// The colours and the styles for a screen reader: lists, the chosen one their value.
	auto sayPickers = [&, swatches, styles, signals](Form& form) {
		int accentAt = 0, styleAt = 0;
		for (int i = 0; i < 7; i++) if (kAccentOrder[i] == prefs().accent) accentAt = i;
		for (int i = 0; i < 3; i++) if (kStyles[i].id == prefs().toolbarStyle) styleAt = i;
		const struct { int field; std::string value; } said[] = {
			{ swatches, strf("%s, %d of 7", kAccentNames[std::max(0, std::min(6, prefs().accent))], accentAt + 1) },
			{ styles, strf("%s, %d of 3", kStyles[styleAt].name, styleAt + 1) },
			{ signals, strf("%s, %d of %d", kSignalNames[std::max(0, std::min(CL_SIGNAL_COUNT - 1, signalAt))], signalAt + 1, CL_SIGNAL_COUNT) },
		};
		for (const auto& p : said) {
			const HWND h = form.fields[(size_t)p.field].hwnd;
			if (a11y::read(h).value == p.value) continue;
			a11y::setValue(h, p.value);
			a11y::changed(h);
		}
	};
	sayPickersLater = sayPickers;
	f.onInit = [&](Form& form) {
		// (The Toolbar page's styles have no label beside them; the shortcut list neither.)
		a11y::setName(form.fields[(size_t)styles].hwnd, "Toolbar style");
		a11y::setName(list.hwnd(), "Shortcuts");
		a11y::setDescription(list.hwnd(), "Up and Down choose a command; Enter gives it new keys.");
		for (int field : { swatches, styles, signals }) {
			a11y::setRole(form.fields[(size_t)field].hwnd, ROLE_SYSTEM_LIST);
			a11y::setDescription(form.fields[(size_t)field].hwnd,
			                     field == signals ? "Left and Right choose a signal; Space changes its colour." : "Left and Right choose one.");
		}
		sayPickers(form);
		form.enable(gridStyle, prefs().showGrid);
		showSignals(form);
		actionsList.init(form);
		form.enable(hoverField, prefs().actionsOn);
		actionsList.setDisabled(!prefs().actionsOn);
		for (const auto& picker : { std::make_pair(swatches, &stepAccent), std::make_pair(styles, &stepStyle), std::make_pair(signals, &stepSignal),
		                            std::make_pair(categoryList, &stepCategory) }) {
			HWND h = form.fields[picker.first].hwnd;
			SetWindowSubclass(h, arrowPickProc, 2, (DWORD_PTR)picker.second);
			SetWindowLongPtrW(h, GWL_STYLE, GetWindowLongPtrW(h, GWL_STYLE) | WS_TABSTOP);
		}
		form.enable(major, prefs().showGrid);
		showCategories(form);
		if (g_toRow != SettingsRow::None) {
			const int row = g_toRow == SettingsRow::WireColours ? signals : sortField;
			g_toRow = SettingsRow::None;
			g_scrolling = &form;
			g_scrollTarget = form.fields[(size_t)row].top - scaled(60, dpiOf(form.dialog));
			SetTimer(form.dialog, 0x5AE, 60, scrollToRow);
		}
		SetPropW(form.fields[list.note].hwnd, L"clTip", (HANDLE)1);
		SetWindowSubclass(list.hwnd(), shortcutListProc, 1, (DWORD_PTR)&list);
		// The keys pressed are the shortcut, not the start of a word for an
		// input method (Chinese, Japanese, Korean) to compose.
		ImmAssociateContextEx(list.hwnd(), nullptr, 0);
		// Tab reaches the list (the arrows choose a shortcut, Enter changes it).
		SetWindowLongPtrW(list.hwnd(), GWL_STYLE, GetWindowLongPtrW(list.hwnd(), GWL_STYLE) | WS_TABSTOP);
		sync.init(form);
		privacyEnable(form);
	};
	// Sync's state is read again every half minute ("Synced 5 min ago").
	f.timerMs = 30000;
	f.onTimer = [&](Form& form) { sync.tick(form); };
	f.onLeave = [&](Form& form, int field) {
		if (sync.handles(field)) sync.left(form, field);
		if (field == nameField) syncapp::nameChanged();   // your name, on your other devices too
	};
	f.onChange = [&](Form& form, int field) {
		if (sync.handles(field)) { sync.changed(form, field); return; }
		if (actionsList.changed(form, field)) return;
		auto it = on.find(field);
		if (it != on.end()) it->second(form, field);
	};
	f.onClick = [&](Form& form, int field, float x, float y) {
		if (sync.clicked(form, field, x, y)) return;
		if (field == swatches && x >= 0) pickAccent((int)(x / kSwatchW));
		else if (field == signals && x >= 0) changeSignal((int)(x / kSignalW));
		else if (field == styles && y >= 0) pickStyle((int)(y / kStyleH));
		else if (field == categoryList && y >= 0) {
			categoryAt = (int)((y - 3) / kCategoryRowH);
			showCategories(form);
		}
	};
	f.onWheel = [&](Form& form, int field, int delta) {
		if (actionsList.wheel(field, delta)) return;
		if (field == list.list) list.scrollBy(-delta * 84.0f / WHEEL_DELTA);
		// Over the colours or the styles: the page scrolls, when it does.
		else if (form.scrollHeight > 0) form.scrollTo(form.scrollY - MulDiv(delta, scaled(90, dpiOf(form.dialog)), WHEEL_DELTA));
	};
	// Escape on Settings > Actions clears its search first.
	f.onCancel = [&](Form& form) { return !(form.page == ActionsPage && actionsList.clearSearch(form)); };
	f.run(parent);
	usagestats::onChange(nullptr);
	sync.detach();
	syncapp::nameChanged();
	g_page = f.page;
	if (g_page < 0 || g_page > PrivacyPage) g_page = General;
}
