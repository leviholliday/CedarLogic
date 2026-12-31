// Help > Search Commands… (see CommandSearch.h).

#include "CommandSearch.h"
#include "A11y.h"
#include "Actions.h"
#include "Canvas.h"
#include "Chrome.h"
#include "CommandMatch.h"
#include "Commands.h"
#include "Shortcuts.h"
#include "Window.h"

#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

namespace cmdsearch {

namespace {

const char* const kArrow = " \u25B8 ";

// "Save &As" -> "Save As" ("&&" is a real &).
std::string withoutMnemonic(const std::string& s) {
	std::string out;
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] == '&') {
			if (i + 1 < s.size() && s[i + 1] == '&') { out += '&'; i++; }
			continue;
		}
		out += s[i];
	}
	return out;
}

void walk(CircuitWindow* w, HMENU m, const std::string& path, std::vector<Entry>& out, std::set<int>& seen) {
	// As it is when it opens: its wording (Hide Actions, Done Drawing), keys and greying.
	w->refreshMenu(m);
	const int n = GetMenuItemCount(m);
	for (int i = 0; i < n; i++) {
		wchar_t buf[256] = L"";
		MENUITEMINFOW mi = {};
		mi.cbSize = sizeof mi;
		mi.fMask = MIIM_FTYPE | MIIM_ID | MIIM_STATE | MIIM_SUBMENU | MIIM_STRING;
		mi.dwTypeData = buf;
		mi.cch = 255;
		if (!GetMenuItemInfoW(m, (UINT)i, TRUE, &mi) || (mi.fType & MFT_SEPARATOR)) continue;
		const std::string label = U(buf);
		const size_t tab = label.find('\t');
		const std::string title = withoutMnemonic(label.substr(0, tab));
		if (mi.hSubMenu) {
			walk(w, mi.hSubMenu, path.empty() ? title : path + kArrow + title, out, seen);
			continue;
		}
		const int id = (int)mi.wID;
		// Commands only: not the recent circuits or the open windows.
		if (id < CMD_NEW || id >= CMD_RECENT || id == CMD_SEARCH_COMMANDS || seen.count(id)) continue;
		seen.insert(id);
		Entry e;
		e.command = id;
		if (const actions::Def* d = actions::forCommand(id)) e.id = d->id;
		else if (const shortcuts::Action* a = shortcuts::forCommand(id)) e.id = a->id;
		e.title = title;
		e.path = path;
		e.keys = tab == std::string::npos ? std::string() : label.substr(tab + 1);
		e.enabled = !(mi.fState & MFS_GRAYED);
		e.checked = (mi.fState & MFS_CHECKED) != 0;
		out.push_back(e);
	}
}

// "Ctrl+Shift+S" as key caps; "Ctrl+=" keeps its =.
std::vector<std::string> capsOf(const std::string& keys) {
	std::vector<std::string> out;
	std::string k;
	for (size_t i = 0; i < keys.size(); i++) {
		if (keys[i] == '+' && !k.empty()) { out.push_back(k); k.clear(); continue; }
		k += keys[i];
	}
	if (!k.empty()) out.push_back(k);
	return out;
}

// In points.
const float kWidth = 600, kMinWidth = 340, kFieldH = 54, kRowH = 38, kFootH = 32, kPad = 8, kMessageH = 64;
const int kMaxRows = 9, kMinRows = 3;
const float kBelowTop = 62;
// The dimmer text (a command's menus, the footer, what to type): ink at
// these, 4.5:1 or more on the box and on a chosen row in either theme with
// any accent (WCAG AA; --a11y-check works it out).
const float kSecondary = 0.7f, kSecondaryOnSelected = 0.85f;   // under the title row (the menus), over the toolbar
const wchar_t* kClass = L"CedarLogicCommandSearch";

HFONT fieldFont(UINT dpi) {
	static UINT made = 0;
	static HFONT font = nullptr;
	if (font && made == dpi) return font;
	if (font) DeleteObject(font);
	NONCLIENTMETRICSW ncm = { sizeof ncm };
	SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0, dpi);
	LOGFONTW lf = ncm.lfMessageFont;
	lf.lfHeight = -MulDiv(16, (int)dpi, 96);
	font = CreateFontIndirectW(&lf);
	made = dpi;
	return font;
}

class Box;
Box* g_box = nullptr;

class Box {
public:
	CircuitWindow* owner = nullptr;
	// The owner's window, kept: the owner can be deleted before its window
	// goes (CircuitWindow::destroy), and that window's going can deactivate
	// the box, so WM_ACTIVATE mustn't ask the owner for it.
	HWND ownerWindow = nullptr;
	HWND hwnd = nullptr, edit = nullptr;
	std::vector<Entry> all;
	std::vector<int> shown;
	int selected = 0, hot = -1, top = 0;   // top: the first row in view
	int chosen = 0;
	int wheel = 0;   // a touchpad's part-notches, kept till they make a whole one
	bool done = false, gone = false;
	bool leftFor = false;   // closed by another window taking the keyboard (not its own)

	void run(CircuitWindow* w, const std::string& query) {
		owner = w;
		all = collect(w);
		static bool registered = false;
		if (!registered) {
			registered = true;
			WNDCLASSEXW wc = {};
			wc.cbSize = sizeof wc;
			wc.style = CS_DROPSHADOW;
			wc.lpfnWndProc = proc;
			wc.hInstance = appInstance();
			wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
			wc.lpszClassName = kClass;
			RegisterClassExW(&wc);
		}
		const HWND o = ownerWindow = owner->window();
		hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, kClass, L"Search Commands", WS_POPUP | WS_BORDER | WS_CLIPCHILDREN, 0, 0, 10, 10, o, nullptr,
		                       appInstance(), this);
		if (hwnd == nullptr) return;
		// Windows 11's rounded corners (Windows 10 keeps them square).
		const DWORD round = 2;   // DWMWCP_ROUND
		DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof round);
		edit = CreateWindowExW(0, L"EDIT", W(query).c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, nullptr, appInstance(), nullptr);
		SendMessageW(edit, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search commands");
		SendMessageW(edit, WM_SETFONT, (WPARAM)fieldFont(dpiOf(hwnd)), TRUE);
		SetWindowSubclass(edit, editProc, 1, (DWORD_PTR)this);
		// For a screen reader: what the box is (its cue goes once there's
		// typing), and the chosen result said as it changes (say()), the
		// keyboard staying in the box.
		a11y::setName(edit, "Search commands");
		a11y::setDescription(edit, "Up and Down choose a command, Enter runs it, Escape closes.");
		refilter();
		place();
		ShowWindow(hwnd, SW_SHOW);
		SetForegroundWindow(hwnd);
		SetFocus(edit);
		// The caret after anything already typed.
		const int len = GetWindowTextLengthW(edit);
		SendMessageW(edit, EM_SETSEL, (WPARAM)len, len);
		g_box = this;
		say();
		MSG m = {};
		while (!done && GetMessageW(&m, nullptr, 0, 0) > 0) {
			TranslateMessage(&m);
			DispatchMessageW(&m);
		}
		if (m.message == WM_QUIT) PostQuitMessage((int)m.wParam);
		g_box = nullptr;
		if (gone) return;   // its window went (and the box with it)
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
		DestroyWindow(hwnd);
		hwnd = edit = nullptr;
		// Back to its window -- unless another (another circuit's, another
		// app's) was chosen, which keeps it.
		if (!leftFor) {
			SetForegroundWindow(o);
			if (Canvas* c = owner->currentCanvas()) c->focus();
		}
		// As its menu item would: through the window's run(), counted there,
		// and only if it can still run once the box has gone.
		if (chosen && owner->commandEnabled(chosen)) PostMessageW(o, WM_COMMAND, (WPARAM)chosen, 0);
		else if (chosen) MessageBeep(MB_OK);
	}

	float scale() const { return dpiOf(hwnd) / 96.0f; }
	float clientW() const { RECT rc; GetClientRect(hwnd, &rc); return rc.right / scale(); }
	std::string query() const { return edit ? windowText(edit) : std::string(); }
	bool hasQuery() const { return query().find_first_not_of(" \t") != std::string::npos; }

	// How many rows fit over the window (at least kMinRows, at most kMaxRows).
	int rowsFit() const {
		RECT c;
		GetClientRect(owner->window(), &c);
		const float ownerH = c.bottom / (dpiOf(owner->window()) / 96.0f);
		const int n = (int)std::floor((ownerH - kBelowTop - kFieldH - kFootH - 2 * kPad - 16) / kRowH);
		return std::max(kMinRows, std::min(kMaxRows, n));
	}
	int visibleRows() const { return std::min((int)shown.size(), rowsFit()); }
	float listH() const { return shown.empty() ? kMessageH : visibleRows() * kRowH + 2 * kPad; }

	void refilter() {
		shown = search(all, query());
		selected = 0;
		top = 0;
		hot = -1;
	}

	// Its size for what it lists, at the top of the window, in the middle.
	void place() {
		const HWND o = owner->window();
		const float os = dpiOf(o) / 96.0f;
		RECT c;
		GetClientRect(o, &c);
		POINT origin = { 0, 0 };
		ClientToScreen(o, &origin);
		const float wPt = std::max(kMinWidth, std::min(kWidth, c.right / os - 32));
		const float hPt = kFieldH + 1 + listH() + kFootH;
		RECT r = { 0, 0, (LONG)std::lround(wPt * os), (LONG)std::lround(hPt * os) };
		AdjustWindowRectExForDpi(&r, WS_POPUP | WS_BORDER, FALSE, WS_EX_TOOLWINDOW, dpiOf(o));
		const int w = r.right - r.left, h = r.bottom - r.top;
		const int x = origin.x + (c.right - w) / 2, y = origin.y + (int)std::lround(kBelowTop * os);
		SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
		layoutField();
		redraw();
	}

	void layoutField() {
		if (!edit) return;
		const float s = scale();
		HDC dc = GetDC(edit);
		TEXTMETRICW tm = {};
		HGDIOBJ old = SelectObject(dc, fieldFont(dpiOf(hwnd)));
		GetTextMetricsW(dc, &tm);
		SelectObject(dc, old);
		ReleaseDC(edit, dc);
		const float left = 46, right = clientW() - 18;
		MoveWindow(edit, (int)(left * s), (int)(kFieldH / 2 * s) - tm.tmHeight / 2, (int)((right - left) * s), tm.tmHeight, TRUE);
	}

	void redraw() { if (hwnd) InvalidateRect(hwnd, nullptr, FALSE); }

	// What a screen reader says for the result chosen now (or that nothing
	// matches): its name, menus and keys, greyed or ticked, which of how many.
	std::string spoken() const {
		if (shown.empty())
			return hasQuery() ? "No commands match." : std::string("Type part of a command's name, like tidy or truth table.");
		const Entry& e = all[shown[selected]];
		std::string s = e.title;
		if (e.checked) s += ", ticked";
		if (!e.enabled) s += ", not available right now";
		if (!e.path.empty()) {
			std::string path = e.path;
			for (size_t at; (at = path.find(kArrow)) != std::string::npos;) path.replace(at, strlen(kArrow), ", ");
			s += ", in " + path;
		}
		if (!e.keys.empty()) s += ", " + e.keys;
		return s + strf(", %d of %d", selected + 1, (int)shown.size());
	}
	void say() { if (edit) a11y::announce(edit, spoken()); }

	void select(int k) {
		if (shown.empty()) return;
		selected = std::max(0, std::min((int)shown.size() - 1, k));
		const int rows = visibleRows();
		if (selected < top) top = selected;
		if (selected >= top + rows) top = selected - rows + 1;
		redraw();
		say();
	}

	void choose(int k) {
		if (k < 0 || k >= (int)shown.size()) return;
		Entry& e = all[shown[k]];
		// Greyed, as in its menu: asked again now, not as it was when the box
		// opened (a simulation or another window may have changed it since).
		const bool now = owner && owner->commandEnabled(e.command);
		if (now != e.enabled) { e.enabled = now; redraw(); }
		if (!e.enabled) { MessageBeep(MB_OK); say(); return; }
		chosen = e.command;
		done = true;
	}

	D2D1_RECT_F rowRect(int k) const {
		const float y = kFieldH + 1 + kPad + (k - top) * kRowH;
		return D2D1::RectF(kPad, y, clientW() - kPad, y + kRowH);
	}
	int rowAt(float x, float y) const {
		for (int k = top; k < top + visibleRows(); k++) if (inRect(rowRect(k), x, y)) return k;
		return -1;
	}

	void paint() {
		PAINTSTRUCT ps;
		BeginPaint(hwnd, &ps);
		ID2D1HwndRenderTarget* rt = surface.begin(hwnd);
		if (rt == nullptr) { EndPaint(hwnd, &ps); return; }
		const bool dark = prefs().dark;
		const D2D1_COLOR_F paper = dark ? rgb255(32, 35, 41) : rgb255(250, 250, 252);
		const D2D1_COLOR_F ink = dark ? rgb255(226, 230, 238) : rgb255(30, 33, 40);
		const D2D1_COLOR_F accent = chrome().accent();
		const float w = clientW();
		rt->Clear(paper);
		drawIcon(rt, Icon::Search, D2D1::RectF(14, 0, 40, kFieldH), 15, withAlpha(ink, 0.5f));
		fillRect(rt, D2D1::RectF(0, kFieldH, w, kFieldH + 1), withAlpha(ink, 0.10f));

		const float listTop = kFieldH + 1;
		if (shown.empty()) {
			const std::string q = query();
			const std::string say = hasQuery() ? "No commands match \u201C" + q + "\u201D."
			                                   : std::string("Type part of a command\u2019s name, like tidy or truth table.");
			drawText(rt, say, D2D1::RectF(20, listTop, w - 20, listTop + kMessageH), 13, withAlpha(ink, kSecondary), TextAlign::Center);
		}
		const int rows = visibleRows();
		for (int k = top; k < top + rows; k++) {
			const Entry& e = all[shown[k]];
			const D2D1_RECT_F r = rowRect(k);
			if (k == selected) fillRound(rt, r, 7, withAlpha(accent, dark ? 0.26f : 0.15f));
			else if (k == hot) fillRound(rt, r, 7, withAlpha(ink, 0.05f));
			const float a = e.enabled ? 1.0f : 0.42f;
			if (e.checked) drawText(rt, "\u2713", D2D1::RectF(r.left + 6, r.top, r.left + 24, r.bottom), 13, withAlpha(ink, 0.8f * a), TextAlign::Center);
			const std::vector<std::string> caps = capsOf(e.keys);
			const float capsW = caps.empty() ? 0 : shortcuts::capsWidth(caps) + 14;
			const float x = r.left + 28, right = r.right - 10 - capsW;
			const float titleW = std::min(textWidth(e.title, 13.5f) + 2, right - x);
			drawText(rt, e.title, D2D1::RectF(x, r.top, x + titleW, r.bottom), 13.5f, withAlpha(ink, 0.95f * a));
			if (x + titleW + 12 < right)
				drawText(rt, e.path, D2D1::RectF(x + titleW + 12, r.top + 1, right, r.bottom), 11.5f, withAlpha(ink, (k == selected ? kSecondaryOnSelected : kSecondary) * a));
			if (!caps.empty()) shortcuts::drawCaps(rt, caps, r.right - 10, (r.top + r.bottom) / 2, withAlpha(ink, a));
		}
		// A thin bar when there are more than fit.
		if ((int)shown.size() > rows && rows > 0) {
			const float trackTop = listTop + kPad, trackH = rows * kRowH;
			const float thumbH = std::max(24.0f, trackH * rows / shown.size());
			const float at = trackTop + (trackH - thumbH) * top / std::max(1, (int)shown.size() - rows);
			fillRound(rt, D2D1::RectF(w - 5, at, w - 2, at + thumbH), 1.5f, withAlpha(ink, 0.25f));
		}

		// What the keys do, and how many there are (or why the chosen one won't run).
		const float footTop = listTop + listH();
		fillRect(rt, D2D1::RectF(0, footTop, w, footTop + 1), withAlpha(ink, 0.08f));
		const D2D1_RECT_F foot = D2D1::RectF(16, footTop + 1, w - 16, footTop + kFootH);
		drawText(rt, "\u2191\u2193 choose    Enter runs it    Esc closes", foot, 11.5f, withAlpha(ink, kSecondary));
		std::string right;
		if (!shown.empty() && !all[shown[selected]].enabled) right = "Not available right now";
		else if (!shown.empty()) right = strf("%d command%s", (int)shown.size(), shown.size() == 1 ? "" : "s");
		drawText(rt, right, foot, 11.5f, withAlpha(ink, kSecondary), TextAlign::Trailing);
		surface.end();
		EndPaint(hwnd, &ps);
	}

	bool key(UINT vk) {
		const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
		switch (vk) {
		case VK_DOWN: select(selected + 1); return true;
		case VK_UP: select(selected - 1); return true;
		case VK_TAB: select(selected + (shift ? -1 : 1)); return true;
		case VK_NEXT: select(selected + visibleRows()); return true;
		case VK_PRIOR: select(selected - visibleRows()); return true;
		case VK_RETURN: choose(selected); return true;
		case VK_ESCAPE: done = true; return true;
		default: return false;
		}
	}

	static LRESULT CALLBACK editProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
		Box* b = reinterpret_cast<Box*>(data);
		if (msg == WM_KEYDOWN) {
			bool used = false;
			guarded("searching commands", [&] { used = b->key((UINT)wp); });
			if (used) return 0;
		}
		if (msg == WM_GETDLGCODE) return DLGC_WANTALLKEYS | DefSubclassProc(h, msg, wp, lp);
		// No beep for the keys it takes.
		if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) return 0;
		return DefSubclassProc(h, msg, wp, lp);
	}

	static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
		if (msg == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
		Box* b = reinterpret_cast<Box*>(GetWindowLongPtrW(h, GWLP_USERDATA));
		if (b == nullptr) return DefWindowProcW(h, msg, wp, lp);
		if (msg == WM_NCCREATE) b->hwnd = h;
		LRESULT r = 0;
		bool handled = false;
		guarded("searching commands", [&] { handled = b->handle(msg, wp, lp, r); });
		return handled ? r : DefWindowProcW(h, msg, wp, lp);
	}

	bool handle(UINT msg, WPARAM wp, LPARAM lp, LRESULT& r) {
		const float sc = scale();
		const float x = GET_X_LPARAM(lp) / sc, y = GET_Y_LPARAM(lp) / sc;
		switch (msg) {
		case WM_PAINT: paint(); return true;
		case WM_ERASEBKGND: r = 1; return true;
		case WM_SIZE: layoutField(); redraw(); return true;
		case WM_DPICHANGED: SendMessageW(edit, WM_SETFONT, (WPARAM)fieldFont(dpiOf(hwnd)), TRUE); place(); return true;
		case WM_ACTIVATE:
			// Another window (another app, or the circuit clicked): it goes, as a menu would.
			if (LOWORD(wp) == WA_INACTIVE) {
				done = true;
				if ((HWND)lp != ownerWindow) leftFor = true;
			}
			return false;
		case WM_SETFOCUS: SetFocus(edit); return true;
		case WM_CLOSE: done = true; return true;
		case WM_DESTROY:
			// Not by run() (which lets go of it first): its window is going
			// (that circuit closed), and the box with it -- even when the box
			// was already done (gone to another window first), as the window
			// may be deleted by now.
			gone = done = true;
			chosen = 0;
			hwnd = nullptr;
			return false;
		case WM_COMMAND:
			if ((HWND)lp == edit && HIWORD(wp) == EN_CHANGE) { refilter(); place(); say(); }
			return true;
		case WM_CTLCOLOREDIT: {
			static HBRUSH light = CreateSolidBrush(RGB(250, 250, 252)), dark = CreateSolidBrush(RGB(32, 35, 41));
			SetBkColor((HDC)wp, prefs().dark ? RGB(32, 35, 41) : RGB(250, 250, 252));
			SetTextColor((HDC)wp, prefs().dark ? RGB(226, 230, 238) : RGB(30, 33, 40));
			r = (LRESULT)(prefs().dark ? dark : light);
			return true;
		}
		case WM_MOUSEMOVE: {
			TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, hwnd, 0 };
			TrackMouseEvent(&t);
			const int k = rowAt(x, y);
			if (k != hot) { hot = k; redraw(); }
			return true;
		}
		case WM_MOUSELEAVE: hot = -1; redraw(); return true;
		case WM_LBUTTONDOWN: {
			const int k = rowAt(x, y);
			if (k >= 0) { selected = k; redraw(); }
			return true;
		}
		case WM_LBUTTONUP: {
			const int k = rowAt(x, y);
			if (k >= 0 && k == selected) choose(k);
			SetFocus(edit);
			return true;
		}
		case WM_MOUSEWHEEL: {
			const int rows = visibleRows();
			wheel += GET_WHEEL_DELTA_WPARAM(wp);
			const int notches = wheel / WHEEL_DELTA;
			wheel -= notches * WHEEL_DELTA;
			const int steps = -notches * 3;
			top = std::max(0, std::min((int)shown.size() - rows, top + steps));
			hot = -1;
			redraw();
			return true;
		}
		}
		return false;
	}

private:
	WindowSurface surface;
};

}  // namespace

std::vector<Entry> collect(CircuitWindow* w) {
	std::vector<Entry> out;
	std::set<int> seen;
	if (w && w->menuBarMenus()) walk(w, w->menuBarMenus(), "", out, seen);
	return out;
}

std::vector<int> search(const std::vector<Entry>& all, const std::string& query) {
	std::vector<cmdmatch::Candidate> c;
	c.reserve(all.size());
	for (const Entry& e : all) c.push_back({ e.title, e.path, e.keys, e.id, e.enabled });
	return cmdmatch::rank(c, query);
}

void show(CircuitWindow* w, const std::string& query) {
	if (w == nullptr || g_box) return;
	Box b;
	b.run(w, query);
}

HWND window() { return g_box ? g_box->hwnd : nullptr; }
std::string typed() { return g_box ? g_box->query() : std::string(); }
int resultCount() { return g_box ? (int)g_box->shown.size() : 0; }
int selectedIndex() { return g_box && !g_box->shown.empty() ? g_box->selected : -1; }
int selectedCommand() { return g_box && !g_box->shown.empty() ? g_box->all[g_box->shown[g_box->selected]].command : 0; }
bool selectedEnabled() { return g_box && !g_box->shown.empty() && g_box->all[g_box->shown[g_box->selected]].enabled; }

POINT rowPoint(int index) {
	POINT p = { 0, 0 };
	if (!g_box) return p;
	const D2D1_RECT_F r = g_box->rowRect(index);
	const float s = g_box->scale();
	p.x = (LONG)std::lround((r.left + r.right) / 2 * s);
	p.y = (LONG)std::lround((r.top + r.bottom) / 2 * s);
	return p;
}

// ---- --command-search-check ---------------------------------------------------------

namespace {

std::function<void(const std::string&)> g_out;
std::function<void(int)> g_finish;
int g_step = 0, g_failures = 0, g_passes = 0, g_pages = 0, g_page = 0;
bool g_dark = false;

void check(bool ok, const std::string& what) {
	g_out(strf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str()));
	(ok ? g_passes : g_failures)++;
}

const Entry* entryFor(const std::vector<Entry>& all, int command) {
	for (const Entry& e : all) if (e.command == command) return &e;
	return nullptr;
}

int firstFound(const std::vector<Entry>& all, const std::string& q) {
	const std::vector<int> r = search(all, q);
	return r.empty() ? 0 : all[r.front()].command;
}

bool finds(const std::vector<Entry>& all, const std::string& q, int command) {
	for (int i : search(all, q)) if (all[i].command == command) return true;
	return false;
}

// Typed into the box as the keyboard types (after what's there, or over it all).
void type(const std::string& text, bool replace) {
	const HWND e = g_box ? g_box->edit : nullptr;
	if (!e) return;
	if (replace) PostMessageW(e, EM_SETSEL, 0, -1);
	for (wchar_t c : W(text)) PostMessageW(e, WM_CHAR, c, 1);
}

void press(UINT vk) {
	if (g_box && g_box->edit) PostMessageW(g_box->edit, WM_KEYDOWN, vk, 1);
}

void open(CircuitWindow* w) { PostMessageW(w->window(), WM_COMMAND, CMD_SEARCH_COMMANDS, 0); }   // as Help's item does

// Tidy Up goes the way Settings > Canvas says: its key is on that menu item,
// CMD_TIDY (the key, the rail) runs that way and the rail's other item the
// other, and the preview's bar offers the one not on show.
void tidyChecks(CircuitWindow* w) {
	CLDocument* doc = w->document();
	const int before = prefs().tidyMode;
	int previews = 0;
	for (int way = 0; way < 2; way++) {
		prefs().tidyMode = way;
		const std::vector<Entry> all = collect(w);
		const Entry* keep = entryFor(all, CMD_TIDY_LAYOUT);
		const Entry* full = entryFor(all, CMD_TIDY_FLOW);
		check(keep && full && full->title == "Tidy Up: Full Rearrange" && keep->keys == (way == 0 ? "Shift+S" : "") &&
		          full->keys == (way == 1 ? "Shift+S" : ""),
		      strf("tidy: Settings at \"%s\": Shift+S is on that menu item only", way ? "Rearranges everything" : "Keeps my layout"));
		struct Run { int command, mode; };
		for (const Run r : { Run{ CMD_TIDY, way }, Run{ CMD_TIDY_OTHER, 1 - way }, Run{ CMD_TIDY_LAYOUT, 0 }, Run{ CMD_TIDY_FLOW, 1 } }) {
			w->run(r.command);
			if (!w->tidyActive()) continue;   // nothing to tidy that way
			previews++;
			std::string text;
			std::vector<CircuitWindow::BannerButton> buttons;
			const bool shown = w->banner(text, buttons);
			const std::string other = r.mode == 1 ? "Keep My Layout Instead" : "Full Rearrange Instead";
			check(cl_edit_tidy_mode(doc) == r.mode && shown && text == "Tidy Up preview" && buttons.size() == 3 && buttons[2].label == other,
			      strf("tidy: Settings at %d, command %d previews way %d, its bar offering \"%s\"", way, r.command, r.mode, other.c_str()));
			w->endTidy(false);
		}
	}
	check(previews >= 4, strf("tidy: the previews came up (%d of 8)", previews));
	prefs().tidyMode = before;
}

void matchingChecks(CircuitWindow* w) {
	const std::vector<Entry> all = collect(w);
	check(all.size() >= 60, strf("it lists the menu bar's commands (%d)", (int)all.size()));
	bool named = true, once = true, commandsOnly = true;
	std::set<int> seen;
	for (const Entry& e : all) {
		named = named && !e.title.empty() && !e.path.empty() && e.title.find('&') == std::string::npos;
		once = once && seen.insert(e.command).second;
		commandsOnly = commandsOnly && e.command >= CMD_NEW && e.command < CMD_RECENT && e.command != CMD_SEARCH_COMMANDS;
	}
	check(named, "each has its name (no & or keys in it) and the menus it's in");
	check(once && commandsOnly, "each command once; no recent circuits or open windows, nor Search Commands itself");
	const int tidy = firstFound(all, "tidy");
	const Entry* t = entryFor(all, tidy);
	check(tidy == CMD_TIDY_LAYOUT && t && t->title == "Tidy Up: Keep My Layout" && t->path == "Circuit",
	      "\"tidy\" finds Tidy Up: Keep My Layout first, in Circuit (" + (t ? t->title + ", " + t->path : std::string("nothing")) + ")");
	check(finds(all, "tidy", CMD_TIDY_FLOW) && firstFound(all, "rearrange") == CMD_TIDY_FLOW && firstFound(all, "signal flow") == CMD_TIDY_FLOW,
	      "\"tidy\", \"rearrange\" and \"signal flow\" find Tidy Up: Full Rearrange (the last two first)");
	tidyChecks(w);
	check(firstFound(all, "truth table") == CMD_TRUTH_TABLE, "\"truth table\" finds Truth Table first");
	check(firstFound(all, "TRUTH TaBlE") == CMD_TRUTH_TABLE && firstFound(all, "tru tab") == CMD_TRUTH_TABLE,
	      "in any case, and from the start of each word (\"TRUTH TaBlE\", \"tru tab\")");
	check(finds(all, "table truth", CMD_TRUTH_TABLE), "the words in any order (\"table truth\")");
	check(firstFound(all, "screenshot") == CMD_EXPORT_IMAGE && firstFound(all, "preferences") == CMD_PREFERENCES &&
	          firstFound(all, "karnaugh") == CMD_TRUTH_TABLE,
	      "other words for a command (\"screenshot\": Export as Image, \"preferences\": Settings, \"karnaugh\": Truth Table)");
	check(firstFound(all, "ctrl shift s") == CMD_SAVE_AS, "its shortcut (\"ctrl shift s\": Export as CedarLogic File)");
	check(finds(all, "older", CMD_EXPORT_V2) && finds(all, "older", CMD_EXPORT_V1), "the menus it's in (\"older\": both Export for Older CedarLogic)");
	check(search(all, "zzzq").empty() && search(all, "   ").empty(), "nothing for words nothing has, or for nothing typed");
	const Entry* v2 = entryFor(all, CMD_EXPORT_V2);
	check(v2 && v2->path == "File \u25B8 Export for Older CedarLogic", "a submenu's command has its whole path (" + (v2 ? v2->path : std::string("none")) + ")");
	const Entry* tt = entryFor(all, CMD_TRUTH_TABLE);
	const Entry* exp = entryFor(all, CMD_EXPORT_IMAGE);
	check(tt && tt->keys == "T" && exp && exp->keys == "Ctrl+E", "shortcuts as the menus show them (Truth Table T, Export as Image Ctrl+E)");
	const Entry* split = entryFor(all, CMD_CLOSE_SPLIT);
	const Entry* newTab = entryFor(all, CMD_NEW_TAB);
	check(split && !split->enabled && newTab && newTab->enabled, "greyed as in its menu (Close Split View with no split; New Tab isn't)");
	const Entry* actionsItem = entryFor(all, CMD_TOGGLE_ACTIONS);
	check(actionsItem && (actionsItem->title == "Hide Actions" || actionsItem->title == "Show Actions"),
	      "worded as its menu is now (" + (actionsItem ? actionsItem->title : std::string("none")) + ")");
	const Entry* dark = entryFor(all, CMD_DARK);
	check(dark && dark->checked == prefs().dark, "ticked as in its menu (Dark Mode)");
	// Circuit > Colour (a part's own colour): each colour, Default and Custom… are commands of their own.
	const Entry* teal = entryFor(all, CMD_PART_COLOR + 4);
	const Entry* custom = entryFor(all, CMD_PART_COLOR_CUSTOM);
	check(teal && teal->title == cl_part_color(4, nullptr, nullptr, nullptr) && teal->path.find("Colour") != std::string::npos &&
	          entryFor(all, CMD_PART_COLOR_DEFAULT) && custom,
	      "Circuit > Colour's items are listed (" + (teal ? teal->title + " in " + teal->path : std::string("no Teal")) + ")");
	int colours = 0;
	for (int i : search(all, "color"))
		if (all[i].command == CMD_PART_COLOR_DEFAULT || all[i].command == CMD_PART_COLOR_CUSTOM ||
		    (all[i].command >= CMD_PART_COLOR && all[i].command <= CMD_PART_COLOR_LAST)) colours++;
	check(firstFound(all, "teal") == CMD_PART_COLOR + 4 && firstFound(all, "colour custom") == CMD_PART_COLOR_CUSTOM &&
	          colours >= cl_part_color_count() + 2,
	      strf("found by name and menu (\"teal\", \"colour custom\"; \"color\" finds %d of them)", colours));
	// View > Side Panel's items (Palette.h's sidepanel), by their names and other words.
	const Entry* sortName = entryFor(all, CMD_SORT_NAME);
	check(sortName && sortName->path == "View \u25B8 Side Panel" && sortName->title == "Sort by Name",
	      "View > Side Panel's items are listed (" + (sortName ? sortName->title + " in " + sortName->path : std::string("no Sort by Name")) + ")");
	check(firstFound(all, "sort name") == CMD_SORT_NAME, "\"sort name\": Sort by Name");
	check(finds(all, "alphabetical", CMD_SORT_NAME), "\"alphabetical\" finds Sort by Name");
	check(firstFound(all, "panel right") == CMD_PANEL_RIGHT, "\"panel right\": Panel on the Right");
	check(finds(all, "move category", CMD_CATEGORY_UP) && finds(all, "move category", CMD_CATEGORY_DOWN),
	      "\"move category\" finds Move Category Up and Down");
	check(finds(all, "sort inputs", CMD_SORT_INPUTS) && finds(all, "reset category", CMD_CATEGORY_RESET),
	      "\"sort inputs\" and \"reset category\" find theirs");
	// Its parts: NAND Only, NOR Only, All Parts.
	const Entry* nandOnly = entryFor(all, CMD_PARTS_NAND);
	check(nandOnly && nandOnly->path == "View \u25B8 Side Panel" && nandOnly->title == "NAND Only",
	      "View > Side Panel's NAND Only is listed (" + (nandOnly ? nandOnly->title + " in " + nandOnly->path : std::string("no NAND Only")) + ")");
	check(firstFound(all, "nand") == CMD_PARTS_NAND && firstFound(all, "nor only") == CMD_PARTS_NOR && firstFound(all, "all parts") == CMD_PARTS_ALL,
	      "\"nand\", \"nor only\" and \"all parts\" find theirs first");
	check(finds(all, "hardcore", CMD_PARTS_NAND) && finds(all, "hardcore", CMD_PARTS_NOR) && finds(all, "universal gate", CMD_PARTS_NAND) &&
	          finds(all, "only nand", CMD_PARTS_NAND),
	      "\"hardcore\", \"universal gate\" and \"only nand\" find NAND Only (and NOR Only)");
	// Help > Release Notes: this version's notes on the website.
	const Entry* notes = entryFor(all, CMD_RELEASE_NOTES);
	check(notes && notes->path == "Help" && notes->title == "Release Notes" && notes->id == "releaseNotes" && notes->enabled,
	      "Help > Release Notes is listed (" + (notes ? notes->title + " in " + notes->path + ", " + notes->id : std::string("none")) + ")");
	check(firstFound(all, "release notes") == CMD_RELEASE_NOTES && finds(all, "changelog", CMD_RELEASE_NOTES) && finds(all, "notes", CMD_RELEASE_NOTES),
	      "\"release notes\" finds it first; \"changelog\" and \"notes\" find it");
	const std::string version = CL_VERSION, link = releaseNotesUrl();
	const bool dotZero = version.size() > 2 && version.compare(version.size() - 2, 2, ".0") == 0;
	check(link.rfind("https://cedarlogic.netlify.app/whats-new/", 0) == 0 && (dotZero || link.find("#v" + version) == link.size() - version.size() - 2),
	      "release notes: it opens this version's notes (" + link + " for " + version + ")");
	// Opening it: Ctrl+Shift+P, Help's first item; counted as searchCommands.
	shortcuts::Key k;
	k.vk = 'P';
	k.ctrl = k.shift = true;
	const shortcuts::Action* a = shortcuts::match(k, false);
	check(a && a->command == CMD_SEARCH_COMMANDS && std::string(a->id) == "searchCommands",
	      "Ctrl+Shift+P opens it (Settings > Shortcuts: searchCommands, counted by that id)");
	const HMENU bar = w->menuBarMenus();
	const HMENU help = bar ? GetSubMenu(bar, GetMenuItemCount(bar) - 1) : nullptr;
	wchar_t label[128] = L"";
	if (help) GetMenuStringW(help, 0, label, 127, MF_BYPOSITION);
	check(help && GetMenuItemID(help, 0) == CMD_SEARCH_COMMANDS && U(label) == "Search &Commands\u2026\tCtrl+Shift+P",
	      "Help's first item is Search Commands\u2026 with its keys (" + U(label) + ")");
}

void CALLBACK tick(HWND, UINT, UINT_PTR id, DWORD) {
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (!w) { KillTimer(nullptr, id); check(false, "a window to search in"); g_finish(1); return; }
	CLDocument* doc = w->document();
	switch (g_step++) {
	case 0:
		matchingChecks(w);
		g_pages = cl_document_page_count(doc);
		open(w);
		break;
	case 1:
		check(window() && IsWindowVisible(window()) && typed().empty() && resultCount() == 0,
		      "Help > Search Commands\u2026 opens the box, empty, saying what to type");
		type("new tab", false);
		break;
	case 2:
		check(typed() == "new tab" && selectedCommand() == CMD_NEW_TAB, strf("typing \"new tab\": New Tab chosen (%d found)", resultCount()));
		press(VK_RETURN);
		break;
	case 3:
		check(!window() && cl_document_page_count(doc) == g_pages + 1, "Enter runs it once the box has gone: a new tab");
		g_page = w->currentPage();
		open(w);
		break;
	case 4:
		type("close split", false);
		break;
	case 5:
		check(selectedCommand() == CMD_CLOSE_SPLIT && !selectedEnabled(), "\"close split\": Close Split View, greyed with no split");
		press(VK_RETURN);
		break;
	case 6:
		check(window() != nullptr && !w->splitOpen(), "Enter on a greyed command does nothing, and the box stays");
		type("tab", true);
		break;
	case 7:
		check(resultCount() > 2 && selectedIndex() == 0, strf("typing over it (\"tab\": %d found, the first chosen)", resultCount()));
		press(VK_DOWN);
		press(VK_DOWN);
		press(VK_UP);
		break;
	case 8:
		check(selectedIndex() == 1, "Down, Down, Up: the second chosen");
		press(VK_ESCAPE);
		break;
	case 9:
		check(!window() && cl_document_page_count(doc) == g_pages + 1 && w->currentPage() == g_page, "Escape closes it, running nothing");
		open(w);
		break;
	case 10:
		type("previous tab", false);
		break;
	case 11: {
		check(selectedCommand() == CMD_PREVIOUS_TAB, "\"previous tab\": Previous Tab");
		const POINT p = rowPoint(0);
		PostMessageW(window(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(p.x, p.y));
		PostMessageW(window(), WM_LBUTTONUP, 0, MAKELPARAM(p.x, p.y));
		break;
	}
	case 12:
		check(!window() && w->currentPage() != g_page, "a click on it runs it: the tab before");
		g_dark = prefs().dark;
		open(w);
		break;
	case 13:
		type("dark", false);
		break;
	case 14:
		check(selectedCommand() == CMD_DARK, "\"dark\": Dark Mode");
		press(VK_RETURN);
		break;
	case 15:
		check(prefs().dark != g_dark, "Enter switches dark mode");
		w->run(CMD_DARK);
		open(w);
		break;
	case 16:
		type("connect all pages", false);
		break;
	case 17: {
		// Greyed since the box opened: asked again when it's chosen, not run.
		check(selectedCommand() == CMD_CONNECT_ALL_PAGES && selectedEnabled() && cl_document_page_count(doc) == g_pages + 1,
		      strf("\"connect all pages\": Connect All Pages, available with %d tabs", cl_document_page_count(doc)));
		cl_pages_connect_all(doc);   // behind the box's back, as another way in would
		press(VK_RETURN);
		break;
	}
	case 18:
		check(window() != nullptr && !selectedEnabled() && cl_pages_all_linked(doc) && !w->commandEnabled(CMD_CONNECT_ALL_PAGES),
		      "the pages connected while the box is up: Enter on Connect All Pages, no longer available, runs nothing, and the box stays");
		press(VK_ESCAPE);
		break;
	case 19:
		check(!window(), "Escape closes it");
		cl_pages_disconnect_all(doc);
		break;
	default:
		KillTimer(nullptr, id);
		g_out(g_failures ? strf("command search check: %d of %d failed\n", g_failures, g_passes + g_failures)
		                 : strf("command search check: all passed (%d)\n", g_passes));
		g_finish(g_failures ? 1 : 0);
		break;
	}
}

}  // namespace

void startCheck(std::function<void(const std::string&)> out, std::function<void(int)> finish) {
	g_out = std::move(out);
	g_finish = std::move(finish);
	SetTimer(nullptr, 0, 400, tick);
}

}  // namespace cmdsearch
