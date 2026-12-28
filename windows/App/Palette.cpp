// The gate palette and the minimap (see Palette.h).

#include "Palette.h"
#include "A11y.h"
#include "Canvas.h"
#include "Chrome.h"
#include "Drawn.h"
#include "Collections.h"
#include "DragLog.h"
#include "Window.h"
#include "SessionCheck.h"
#include "Fade.h"

#include <algorithm>
#include <cmath>

namespace {

const wchar_t* kHostClass = L"CedarLogicPalette";
const wchar_t* kTilesClass = L"CedarLogicTiles";
const wchar_t* kMapClass = L"CedarLogicMiniMap";
const int kSearchId = 1;
// In points.
const float kTileW = 78, kArtH = 46, kCaptionH = 16, kGap = 2, kPad = 8, kMapH = 132, kPickerH = 28, kFieldH = 28;
// Settings > Appearance's gate size (48, the standard, is these sizes).
float gateScale() { return std::min(96, std::max(36, prefs().gateSize)) / 48.0f; }
float artH() { return kArtH * gateScale(); }

}  // namespace

// The category picker at the top of the panel: the category's name in a
// soft rounded box, with a chevron; a click lists them all.
class CategoryButton : public Drawn {
public:
	CategoryButton(GatePalette* palette, HWND parent) : palette(palette) { create(parent); }

protected:
	void paint(ID2D1RenderTarget* rt, float w, float h) override {
		const Chrome c = chrome();
		rt->Clear(c.panel());
		const D2D1_RECT_F r = D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f);
		fillRound(rt, r, 7, c.dark ? D2D1::ColorF(1, 1, 1, hot ? 0.10f : 0.06f) : D2D1::ColorF(0, 0, 0, hot ? 0.07f : 0.045f));
		strokeRound(rt, r, 7, c.hairline());
		const D2D1_COLOR_F ink = c.barInk();
		drawText(rt, palette->categoryTitle(), D2D1::RectF(10, 0, w - 26, h), 12, ink, TextAlign::Center, true);
		drawIcon(rt, Icon::ChevronDown, D2D1::RectF(w - 24, 0, w - 8, h), 9, withAlpha(ink, 0.6f));
	}
	void mouseMove(float, float) override { if (!hot) { hot = true; redraw(); } }
	void mouseLeave() override { hot = false; redraw(); }
	void mouseDown(int button, float, float, bool) override {
		if (button == 3) {
			// View > Side Panel's items.
			POINT p;
			GetCursorPos(&p);
			palette->sideMenu(p);
			return;
		}
		if (button != 1) return;
		if (GetCapture() == hwnd) ReleaseCapture();
		RECT rc;
		GetClientRect(hwnd, &rc);
		POINT p = { 0, rc.bottom + 2 };
		ClientToScreen(hwnd, &p);
		palette->chooseCategory(p);
		hot = false;
		redraw();
	}

private:
	GatePalette* palette;
	bool hot = false;
};

// Over the panel while NAND only (or NOR only) is on, as the Mac's PartsNote:
// what it means, and Show All Parts, a link back to every part. A soft
// accent-tinted box in the panel's own style, light and dark. The link takes
// the keyboard too: Tab from the panel's search box reaches it (a focus ring
// round it), Enter or Space follows it, Tab goes back to the search box and
// Escape to the canvas.
class PartsNote : public Drawn {
public:
	PartsNote(GatePalette* palette, HWND parent) : palette(palette) {
		create(parent, WS_CHILD | WS_TABSTOP);
		describe();
	}

	// For a screen reader: a link, Show All Parts, with the note as its
	// description ("NAND only is on. Build other gates..."). Again when NAND
	// only becomes NOR only.
	void describe() {
		a11y::setRole(hwnd, ROLE_SYSTEM_LINK);
		a11y::setName(hwnd, kLink);
		a11y::setDescription(hwnd, title() + ". " + body());
	}

	bool focused() const { return GetFocus() == hwnd; }
	// Show All Parts: every part back, the keyboard left in the search box.
	void follow() {
		const bool hadKeys = focused();
		hot = false;
		if (hadKeys) palette->focusSearch();   // before the note hides
		sidepanel::setParts(CL_PALETTE_PARTS_ALL);
	}

	static std::string gate() { return prefs().paletteParts == CL_PALETTE_PARTS_NOR ? "NOR" : "NAND"; }
	static std::string title() { return gate() + " only is on"; }
	static std::string body() { return "Build other gates from " + gate() + " gates. Save each as a part to use it again."; }
	static constexpr const char* kLink = "Show All Parts";

	// Its height (points) at a width (points): the body wraps.
	static float heightFor(float w) { return kInset + kTitleH + 2 + wrap(body(), w - 2 * kSide).size() * kLineH + 4 + kLinkH + kInset; }

	// The link's box (points), for a click and --side-panel-check.
	D2D1_RECT_F linkBox() const {
		const float w = (float)width();
		const float top = kInset + kTitleH + 2 + wrap(body(), w - 2 * kSide).size() * kLineH + 4;
		return D2D1::RectF(kSide - 2, top, kSide + textWidth(kLink, kLinkSize, true) + 2, top + kLinkH);
	}

protected:
	void paint(ID2D1RenderTarget* rt, float w, float h) override {
		const Chrome c = chrome();
		rt->Clear(c.panel());
		const D2D1_COLOR_F tint = withAlpha(c.accent(), c.dark ? 0.16f : 0.09f);
		fillRound(rt, D2D1::RectF(0, 0, w, h), 8, tint);
		const D2D1_COLOR_F ink = c.barInk();
		float y = kInset;
		drawText(rt, title(), D2D1::RectF(kSide, y, w - kSide, y + kTitleH), 12, ink, TextAlign::Leading, true);
		y += kTitleH + 2;
		for (const std::string& line : wrap(body(), w - 2 * kSide)) {
			drawText(rt, line, D2D1::RectF(kSide, y, w - kSide + 4, y + kLineH), kBodySize, withAlpha(ink, 0.76f));   // (A11y.cpp checks this: 4.5:1 with room)
			y += kLineH;
		}
		const D2D1_RECT_F l = linkBox();
		const D2D1_COLOR_F link = c.accentText(Chrome::over(tint, c.panel()));
		drawText(rt, kLink, D2D1::RectF(kSide, l.top, w - kSide, l.bottom), kLinkSize, link, TextAlign::Leading, true);
		// The keyboard's here: a ring round the link, as round a focused button.
		if (focused()) strokeRound(rt, D2D1::RectF(l.left - 3, l.top - 1, l.right + 3, l.bottom + 1), 5, withAlpha(c.accent(), 0.9f), 2);
		if (hot) {
			ID2D1SolidColorBrush* b = nullptr;
			if (SUCCEEDED(rt->CreateSolidColorBrush(link, &b))) {
				const float u = l.bottom - 2.5f;
				rt->DrawLine(D2D1::Point2F(kSide, u), D2D1::Point2F(l.right - 2, u), b, 1);
				b->Release();
			}
		}
	}
	void mouseMove(float x, float y) override {
		const bool on = inLink(x, y);
		if (on != hot) { hot = on; redraw(); }
	}
	void mouseLeave() override { if (hot) { hot = false; redraw(); } }
	void mouseDown(int button, float x, float y, bool) override { pressedLink = button == 1 && inLink(x, y); }
	void mouseUp(int button, float x, float y) override {
		const bool go = button == 1 && pressedLink && inLink(x, y);
		pressedLink = false;
		if (go) follow();
	}
	LRESULT message(UINT msg, WPARAM wp, LPARAM, bool& handled) override {
		switch (msg) {
		case WM_SETFOCUS: case WM_KILLFOCUS: redraw(); break;
		case WM_GETDLGCODE: handled = true; return DLGC_WANTALLKEYS;
		case WM_KEYDOWN:
			handled = true;
			if (wp == VK_RETURN || wp == VK_SPACE) follow();
			else if (wp == VK_TAB) palette->focusNext(false);
			else if (wp == VK_ESCAPE) palette->focusCanvas();
			return 0;
		case WM_CHAR:
			handled = true;   // no beep for Enter, Space or Tab
			return 0;
		}
		// A hand over the link, as over a link anywhere.
		if (msg == WM_SETCURSOR && hot) {
			SetCursor(LoadCursor(nullptr, IDC_HAND));
			handled = true;
			return TRUE;
		}
		handled = false;
		return 0;
	}

private:
	static constexpr float kInset = 8, kSide = 10, kTitleH = 17, kLineH = 15, kLinkH = 18, kBodySize = 11, kLinkSize = 11.5f;
	GatePalette* palette;
	bool hot = false, pressedLink = false;

	bool inLink(float x, float y) const {
		const D2D1_RECT_F l = linkBox();
		return x >= l.left && x < l.right && y >= l.top && y < l.bottom;
	}
	// Words onto lines no wider than `w` points.
	static std::vector<std::string> wrap(const std::string& text, float w) {
		std::vector<std::string> lines;
		std::string line, word;
		auto put = [&](const std::string& wd) {
			const std::string with = line.empty() ? wd : line + " " + wd;
			if (!line.empty() && textWidth(with, kBodySize) > w) {
				lines.push_back(line);
				line = wd;
			} else {
				line = with;
			}
		};
		for (char ch : text) {
			if (ch == ' ') { if (!word.empty()) put(word); word.clear(); }
			else word += ch;
		}
		if (!word.empty()) put(word);
		if (!line.empty()) lines.push_back(line);
		return lines;
	}
};

void registerPaletteClasses() {
	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof wc;
	wc.lpfnWndProc = GatePalette::hostProc;
	wc.hInstance = appInstance();
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.lpszClassName = kHostClass;
	RegisterClassExW(&wc);
	wc.lpfnWndProc = GatePalette::tilesProc;
	wc.lpszClassName = kTilesClass;
	RegisterClassExW(&wc);
	wc.lpfnWndProc = MiniMap::proc;
	wc.lpszClassName = kMapClass;
	RegisterClassExW(&wc);
}

// ---- The palette -------------------------------------------------------------------

GatePalette::GatePalette(CircuitWindow* window, HWND parent) : win(window) {
	host = CreateWindowExW(WS_EX_CONTROLPARENT, kHostClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 10, 10,
	                       parent, nullptr, appInstance(), this);
	search = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10,
	                         host, (HMENU)(INT_PTR)kSearchId, appInstance(), nullptr);
	SendMessageW(search, EM_SETCUEBANNER, TRUE, (LPARAM)L"Find a gate");
	SetWindowSubclass(search, searchProc, 1, (DWORD_PTR)this);
	note = new PartsNote(this, host);
	picker = new CategoryButton(this, host);
	tiles = CreateWindowExW(0, kTilesClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, host, nullptr, appInstance(), this);
	map = new MiniMap(window, host);

	loadCategories();
	dpiChanged();
	fill();
}

GatePalette::~GatePalette() {
	delete map;
	map = nullptr;
	delete picker;
	picker = nullptr;
	delete note;
	note = nullptr;
	if (fieldBrush) DeleteObject(fieldBrush);
	if (host) {
		SetWindowLongPtrW(tiles, GWLP_USERDATA, 0);
		SetWindowLongPtrW(host, GWLP_USERDATA, 0);
		DestroyWindow(host);
	}
}

void GatePalette::dpiChanged() {
	setFontTree(host, uiFont(dpiOf(host)));
	layout();
}

void GatePalette::loadCategories() {
	categories.clear();
	// The library's categories in the order chosen (View > Side Panel), each
	// one's gates sorted as chosen, less those NAND only (or NOR only) hides;
	// a category left with none isn't listed.
	for (int c : sidepanel::order()) {
		Category cat;
		cat.title = cl_library_category_title(c);
		const int count = cl_library_gate_count(c);
		std::vector<int> at((size_t)std::max(1, count));
		const int n = std::min(count, cl_library_palette_gates(c, prefs().paletteSort, prefs().paletteParts, at.data(), count));
		for (int k = 0; k < n; k++) {
			Gate g;
			g.name = cl_library_gate(c, at[k]);
			g.caption = cl_library_gate_caption(g.name.c_str());
			if (g.caption.empty()) g.caption = g.name;
			cat.gates.push_back(g);
		}
		if (!cat.gates.empty()) categories.push_back(cat);
	}
	// Your own parts, last (Edit > Save as Part), in the order you saved them.
	Category mine;
	mine.title = "My Parts";
	mine.library = false;
	for (const parts::Part& p : parts::all()) mine.gates.push_back({ p.gate(), p.name });
	if (!mine.gates.empty()) categories.push_back(mine);
}

void GatePalette::partsChanged() { reload(); }

void GatePalette::reload() {
	const std::string was = category >= 0 && category < (int)categories.size() ? categories[category].title : std::string();
	loadCategories();
	// The category you last chose, if it's listed (NAND only may have hidden
	// it, and every part brings it back, as on the Mac and Linux); else the
	// one shown; else the first.
	int at = -1;
	for (const std::string& want : { picked, was })
		for (int i = 0; at < 0 && !want.empty() && i < (int)categories.size(); i++)
			if (categories[i].title == want) at = i;
	category = at >= 0 ? at : 0;
	layout();   // the note over the panel, shown or not
	if (note) note->redraw();
	fill();
}

bool GatePalette::noteShown() const { return note && IsWindowVisible(note->widget()); }

bool GatePalette::showAllPartsPoint(POINT& at) const {
	if (!noteShown()) return false;
	const D2D1_RECT_F l = note->linkBox();
	const double s = note->scale();
	at = { (LONG)((l.left + l.right) / 2 * s), (LONG)((l.top + l.bottom) / 2 * s) };
	return true;
}

HWND GatePalette::noteWidget() const { return note ? note->widget() : nullptr; }

std::string GatePalette::shownLibraryCategory() const {
	if (GetWindowTextLengthW(search) > 0 || category < 0 || category >= (int)categories.size() || !categories[category].library) return "";
	return categories[category].title;
}

std::vector<std::string> GatePalette::categoryTitles() const {
	std::vector<std::string> out;
	for (const Category& c : categories) out.push_back(c.title);
	return out;
}

std::vector<std::string> GatePalette::shownGates() const {
	std::vector<std::string> out;
	for (const Gate& g : shown) out.push_back(g.name);
	return out;
}

void GatePalette::setSearch(const std::string& text) { SetWindowTextW(search, W(text).c_str()); }   // fills

void GatePalette::sideMenu(POINT screen) {
	HMENU m = CreatePopupMenu();
	sidepanel::addItems(m);
	win->refreshMenu(m);   // ticked and greyed as View's are
	const int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN, screen.x, screen.y, 0, host, nullptr);
	DestroyMenu(m);
	if (r > 0) win->run(r);
}

std::string GatePalette::categoryTitle() const {
	if (GetWindowTextLengthW(search) > 0) return "Search";
	return category >= 0 && category < (int)categories.size() ? categories[category].title : std::string();
}

void GatePalette::chooseCategory(POINT screen) {
	HMENU m = CreatePopupMenu();
	for (int i = 0; i < (int)categories.size(); i++) {
		std::string label = categories[i].title;
		if (i < 10 && prefs().showCategoryKeys && categories[i].library) label += strf("\tShift+%d", (i + 1) % 10);
		AppendMenuW(m, MF_STRING | (i == category ? MF_CHECKED : 0), i + 1, W(label).c_str());
	}
	const int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, screen.x, screen.y, 0, host, nullptr);
	DestroyMenu(m);
	if (r > 0) showCategory(r - 1);
}

void GatePalette::showCategory(int index) {
	if (index < 0 || index >= (int)categories.size()) return;
	// The gates of the new category fade in over the old ones (the Mac's
	// grid changes with an .opacity transition, 0.15 s).
	if (index != category || GetWindowTextLengthW(search) > 0) fade::crossfade(tiles, nullptr, 150);
	category = index;
	picked = categories[index].title;
	if (GetWindowTextLengthW(search) > 0) SetWindowTextW(search, L"");   // fills
	else fill();
	picker->redraw();
}

void GatePalette::focusSearch() { SetFocus(search); }

void GatePalette::focusNext(bool fromSearch) {
	// Two stops for now: the search box and, while it's there, Show All Parts.
	if (fromSearch && noteShown()) SetFocus(note->widget());
	else if (!fromSearch) SetFocus(search);
}

void GatePalette::focusCanvas() {
	if (Canvas* c = win->currentCanvas()) c->focus();
}

LRESULT CALLBACK GatePalette::searchProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
	GatePalette* self = reinterpret_cast<GatePalette*>(data);
	// Tab (or Shift+Tab) to Show All Parts, while NAND only's note is there.
	if (self && self->noteShown() && (GetKeyState(VK_CONTROL) & 0x8000) == 0) {
		if (msg == WM_KEYDOWN && wp == VK_TAB) { self->focusNext(true); return 0; }
		if (msg == WM_CHAR && wp == '\t') return 0;   // no beep
	}
	return DefSubclassProc(h, msg, wp, lp);
}

void GatePalette::themeChanged() {
	if (fieldBrush) { DeleteObject(fieldBrush); fieldBrush = nullptr; }
	clampScroll();   // smaller gates (Settings' gate size, or no names): not scrolled past the end
	InvalidateRect(host, nullptr, TRUE);
	InvalidateRect(search, nullptr, TRUE);
	InvalidateRect(tiles, nullptr, FALSE);
	if (picker) picker->redraw();
	if (note) note->redraw();
	if (map) map->themeChanged();
}

void GatePalette::fill() {
	shown.clear();
	const std::string query = lowerCase(windowText(search));
	if (!query.empty()) {
		// Searching looks through every category.
		for (const Category& c : categories)
			for (const Gate& g : c.gates)
				if (lowerCase(g.caption).find(query) != std::string::npos || lowerCase(g.name).find(query) != std::string::npos)
					shown.push_back(g);
	} else if (category >= 0 && category < (int)categories.size()) {
		shown = categories[category].gates;
	}
	scrollY = 0;
	hover = pressed = -1;
	if (picker) picker->redraw();
	InvalidateRect(tiles, nullptr, FALSE);
}

RECT GatePalette::searchFrame() const {
	RECT rc;
	GetClientRect(host, &rc);
	const UINT dpi = dpiOf(host);
	const int pad = scaled((int)kPad, dpi);
	const int top = pad + noteSpace + scaled((int)kPickerH, dpi) + scaled(6, dpi);
	return RECT{ pad, top, rc.right - pad, top + scaled((int)kFieldH, dpi) };
}

void GatePalette::layout() {
	if (tiles == nullptr || search == nullptr || picker == nullptr) return;   // still being made
	RECT rc;
	GetClientRect(host, &rc);
	const UINT dpi = dpiOf(host);
	const int w = rc.right, h = rc.bottom, pad = scaled((int)kPad, dpi);
	// NAND only (or NOR only): its note at the top, the rest under it.
	noteSpace = 0;
	if (note) {
		if (prefs().paletteParts != CL_PALETTE_PARTS_ALL) {
			const int nw = std::max(10, w - 2 * pad);
			const int nh = (int)std::ceil(PartsNote::heightFor((float)(nw * 96.0 / dpi)) * dpi / 96.0);
			MoveWindow(note->widget(), pad, pad, nw, nh, TRUE);
			note->describe();
			ShowWindow(note->widget(), SW_SHOWNA);
			noteSpace = nh + scaled(6, dpi);
		} else {
			// Hiding a window doesn't move the keyboard off it: with the note
			// focused (Tab to Show All Parts, then All Parts from a menu or a
			// shortcut), keys would go to a hidden window that eats them.
			if (GetFocus() == note->widget()) focusSearch();
			ShowWindow(note->widget(), SW_HIDE);
		}
	}
	MoveWindow(picker->widget(), pad, pad + noteSpace, std::max(10, w - 2 * pad), scaled((int)kPickerH, dpi), TRUE);
	// The edit sits inside the drawn field, its text centred on the line.
	const RECT f = searchFrame();
	HDC dc = GetDC(search);
	HGDIOBJ old = SelectObject(dc, uiFont(dpi));
	TEXTMETRICW tm = {};
	GetTextMetricsW(dc, &tm);
	SelectObject(dc, old);
	ReleaseDC(search, dc);
	const int lineH = tm.tmHeight;
	const int iconW = scaled(26, dpi);
	MoveWindow(search, f.left + iconW, f.top + (f.bottom - f.top - lineH) / 2, std::max(10, (int)(f.right - f.left) - iconW - scaled(8, dpi)), lineH, TRUE);
	const int top = f.bottom + scaled(6, dpi);
	const int mapH = scaled((int)kMapH, dpi);
	MoveWindow(tiles, 0, top, w, std::max(10, h - top - mapH), TRUE);
	if (map) MoveWindow(map->widget(), 0, h - mapH, w, mapH, TRUE);
	clampScroll();
	InvalidateRect(host, nullptr, TRUE);
}

void GatePalette::paintHost(HDC dc) {
	const Chrome c = chrome();
	RECT rc;
	GetClientRect(host, &rc);
	HBRUSH bg = CreateSolidBrush(c.gdi(c.panel()));
	FillRect(dc, &rc, bg);
	DeleteObject(bg);
	// The search field: a rounded box a shade off the panel, a hairline round
	// it, the magnifier in front.
	const RECT f = searchFrame();
	const UINT dpi = dpiOf(host);
	const D2D1_COLOR_F field = c.dark ? D2D1::ColorF(0.16f, 0.17f, 0.20f) : D2D1::ColorF(1, 1, 1);
	HBRUSH fb = CreateSolidBrush(c.gdi(field));
	HPEN pen = CreatePen(PS_SOLID, 1, c.dark ? RGB(58, 62, 72) : RGB(214, 216, 222));
	HGDIOBJ ob = SelectObject(dc, fb), op = SelectObject(dc, pen);
	const int r = scaled(14, dpi);
	RoundRect(dc, f.left, f.top, f.right, f.bottom, r, r);
	SelectObject(dc, ob);
	SelectObject(dc, op);
	DeleteObject(fb);
	DeleteObject(pen);
	LOGFONTW lf = {};
	lf.lfHeight = -scaled(12, dpi);
	wcscpy(lf.lfFaceName, L"Segoe MDL2 Assets");
	HFONT icons = CreateFontIndirectW(&lf);
	HGDIOBJ of = SelectObject(dc, icons);
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, c.dark ? RGB(140, 146, 158) : RGB(120, 124, 132));
	RECT ir = { f.left + scaled(4, dpi), f.top, f.left + scaled(26, dpi), f.bottom };
	const wchar_t glass = Icon::Search;
	DrawTextW(dc, &glass, 1, &ir, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	SelectObject(dc, of);
	DeleteObject(icons);
}

// In points.
void GatePalette::layoutTiles(int& columns, float& tileW, float& tileH) const {
	RECT rc;
	GetClientRect(tiles, &rc);
	const double s = dpiOf(tiles) / 96.0;
	const float width = (float)(rc.right / s);
	tileH = artH() + (prefs().showGateNames ? kCaptionH : 0);
	columns = std::max(1, (int)((width - 2 * kPad + kGap) / (kTileW * gateScale() + kGap)));
	// Spread whatever width is left over the columns.
	tileW = std::max(kTileW * gateScale(), (width - 2 * kPad - (columns - 1) * kGap) / columns);
}

float GatePalette::contentHeight() const {
	int columns;
	float tileW, tileH;
	layoutTiles(columns, tileW, tileH);
	const int rows = ((int)shown.size() + columns - 1) / columns;
	return 2 * kPad + rows * tileH + std::max(0, rows - 1) * kGap;
}

float GatePalette::viewHeight() const {
	RECT rc;
	GetClientRect(tiles, &rc);
	return (float)(rc.bottom / (dpiOf(tiles) / 96.0));
}

void GatePalette::clampScroll() {
	if (tiles == nullptr) return;
	scrollY = std::max(0.0f, std::min(scrollY, contentHeight() - viewHeight()));
}

// The overlay scrollbar's thumb (points), or an empty rect when everything fits.
D2D1_RECT_F GatePalette::scrollThumb() const {
	const float view = viewHeight(), total = contentHeight();
	if (total <= view + 1) return D2D1::RectF(0, 0, 0, 0);
	RECT rc;
	GetClientRect(tiles, &rc);
	const float w = (float)(rc.right / (dpiOf(tiles) / 96.0));
	const float th = std::max(28.0f, view * view / total);
	const float ty = (view - th) * scrollY / (total - view);
	return D2D1::RectF(w - 9, ty + 2, w - 3, ty + th - 2);
}

bool GatePalette::firstTilePoint(POINT& at) const {
	if (shown.empty() || tiles == nullptr) return false;
	int columns;
	float tileW, tileH;
	layoutTiles(columns, tileW, tileH);
	const double s = dpiOf(tiles) / 96.0;
	at = { (LONG)((kPad + tileW / 2) * s), (LONG)((kPad + tileH / 2 - scrollY) * s) };
	return at.y > 0;
}

int GatePalette::tileAt(float px, float py) const {
	py += scrollY;
	int columns;
	float tileW, tileH;
	layoutTiles(columns, tileW, tileH);
	if (px < kPad || py < kPad) return -1;
	const int col = (int)((px - kPad) / (tileW + kGap)), row = (int)((py - kPad) / (tileH + kGap));
	if (col >= columns) return -1;
	if (std::fmod(px - kPad, tileW + kGap) >= tileW || std::fmod(py - kPad, tileH + kGap) >= tileH) return -1;
	const int i = row * columns + col;
	return i >= 0 && i < (int)shown.size() ? i : -1;
}

void GatePalette::paintTiles() {
	PAINTSTRUCT ps;
	BeginPaint(tiles, &ps);
	ID2D1HwndRenderTarget* rt = surface.begin(tiles);
	if (rt) {
		const Chrome c = chrome();
		const bool dark = c.dark;
		const double s = surface.scale();
		rt->Clear(c.panel());
		RECT rc;
		GetClientRect(tiles, &rc);
		const float viewW = (float)(rc.right / s), viewH = (float)(rc.bottom / s);
		int columns;
		float tileW, tileH;
		layoutTiles(columns, tileW, tileH);
		const D2D1_COLOR_F ink = c.barInk();
		for (int i = 0; i < (int)shown.size(); i++) {
			const int row = i / columns, col = i % columns;
			const float x = kPad + col * (tileW + kGap);
			const float y = kPad + row * (tileH + kGap) - scrollY;
			if (y + tileH < 0 || y > viewH) continue;
			if (i == hover || i == pressed)
				fillRound(rt, D2D1::RectF(x, y, x + tileW, y + tileH), 8, withAlpha(ink, i == pressed ? 0.14f : 0.07f));
			// The engine draws the gate in the tile's own points.
			rt->SetTransform(D2D1::Matrix3x2F::Translation(x, y + 2) * D2D1::Matrix3x2F::Scale((float)s, (float)s));
			guarded("drawing the palette", [&] {
				if (parts::isPart(shown[i].name)) parts::draw(shown[i].name, rt, tileW, artH() - 4, s, dark);
				else cl_library_draw_gate(shown[i].name.c_str(), rt, tileW, artH() - 4, s, dark);
			});
			rt->SetTransform(D2D1::Matrix3x2F::Scale((float)s, (float)s));
			if (prefs().showGateNames)
				drawText(rt, shown[i].caption, D2D1::RectF(x + 2, y + artH() - 2, x + tileW - 2, y + tileH - 2), 10,
				         withAlpha(ink, 0.55f), TextAlign::Center);
		}
		if (shown.empty())
			drawText(rt, "No gates match.", D2D1::RectF(0, 8, viewW, 40), 12, withAlpha(ink, 0.5f), TextAlign::Center);
		// The overlay scrollbar, quiet until the pointer's over the panel.
		const D2D1_RECT_F thumb = scrollThumb();
		if (thumb.bottom > thumb.top)
			fillRound(rt, thumb, 3, withAlpha(ink, scrollDrag || scrollHot ? 0.45f : (hover >= 0 ? 0.22f : 0.14f)));
		surface.end();
	}
	EndPaint(tiles, &ps);
}

// Dragged out of the panel, the gate is on the canvas at once, even while
// the pointer is still over the panel (the canvas only draws inside itself,
// so it slides out from under the panel's edge), and follows the pointer
// until the button comes up -- as the Mac's and the Linux app's do. In a
// split it's on the side under the pointer: crossing to the other side takes
// it back from the side it left (as switching sides does) and puts it on
// there. Still over the panel, it starts on the side next to the panel (as
// on Linux), so it's that side's edge it slides out from under.
void GatePalette::dragTo() {
	if (win->currentCanvas() == nullptr || pressed < 0 || pressed >= (int)shown.size()) return;
	if (!win->canEdit()) {
		if (!refused) { refused = true; win->lockNudge(); }
		return;
	}
	POINT p;
	GetCursorPos(&p);
	const HWND under = WindowFromPoint(p);
	int side = -1, nearest = -1;
	LONG nearestEdge = 0;
	const bool onRight = prefs().paletteRight;   // the panel's on the canvas's right: the side nearest it is the rightmost
	for (int pane = 0; pane < 2; pane++) {
		Canvas* pc = win->paneCanvas(pane);
		if (pc == nullptr) continue;
		if (pc->widget() == under) side = pane;
		RECT r;
		GetWindowRect(pc->widget(), &r);
		const LONG edge = onRight ? -r.right : r.left;
		if (nearest < 0 || edge < nearestEdge) { nearest = pane; nearestEdge = edge; }
	}
	if (side < 0 && !placed) side = nearest;
	Canvas* to = side >= 0 ? win->paneCanvas(side) : nullptr;
	if (to && to != win->currentCanvas()) {
		const bool carried = placed && win->isFloating();   // not after Escape took it back
		win->activatePane(side);
		if (carried) placed = false;
	}
	Canvas* c = win->currentCanvas();
	if (c == nullptr) return;
	double vx, vy, wx, wy;
	c->screenToView(p, vx, vy);
	c->worldPoint(vx, vy, wx, wy);
	win->pointerMoved(wx, wy);
	if (!placed) {
		placed = win->addGateFloating(shown[pressed].name, wx, wy);
		if (placed) {
			// It takes over from a gate clicked earlier and not yet on the
			// canvas, and the canvas takes the keys (Escape takes it back;
			// only in the window in front: focus would activate one behind).
			win->clearPendingGate();
			if (GetForegroundWindow() == win->window()) c->focus();
		}
	} else if (win->isFloating()) {
		const int page = c->page();
		const double t0 = draglog::on() ? nowSeconds() : 0;
		const bool changed = page >= 0 && cl_edit_hover(win->document(), page, wx, wy, c->unitsPerPoint());
		if (draglog::on() && page >= 0) {
			double ox, oy;
			c->origin(ox, oy);
			draglog::motion(draglog::View{ c->widget(), win->document(), page, ox, oy, c->unitsPerPoint() }, "palette", 0, false, vx, vy, wx,
			                wy, (nowSeconds() - t0) * 1000);
		}
		if (changed) c->redrawWhileMoving();
	}
}

// Let go over the canvas (the side it's on): it's put down there, as a
// click would. Anywhere else: never mind. (Escape on the way took it back
// already.)
void GatePalette::drop() {
	const bool was = placed;
	placed = false;
	Canvas* c = win->currentCanvas();
	if (!was || c == nullptr || !win->isFloating()) return;
	POINT p;
	GetCursorPos(&p);
	double vx, vy;
	c->screenToView(p, vx, vy);
	const int page = c->page();
	if (page >= 0 && WindowFromPoint(p) == c->widget() && vx >= 0 && vy >= 0 && vx < c->width() && vy < c->height()) {
		double wx, wy;
		c->worldPoint(vx, vy, wx, wy);
		cl_edit_press(win->document(), page, wx, wy, 0, c->unitsPerPoint());
		cl_edit_release(win->document(), wx, wy);
		if (draglog::on()) {
			double ox, oy;
			c->origin(ox, oy);
			draglog::release(draglog::View{ c->widget(), win->document(), page, ox, oy, c->unitsPerPoint() }, wx, wy);
		}
		win->edited();
		c->focus();
	} else {
		win->cancelFloating();
	}
}

LRESULT CALLBACK GatePalette::hostProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
	if (msg == WM_NCCREATE) {
		auto* self = static_cast<GatePalette*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
		self->host = h;
		SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
	}
	auto* self = reinterpret_cast<GatePalette*>(GetWindowLongPtrW(h, GWLP_USERDATA));
	if (self == nullptr) return DefWindowProcW(h, msg, wp, lp);
	LRESULT r = 0;
	bool ok = false;
	guarded("the palette", [&] { r = self->hostMessage(msg, wp, lp); ok = true; });
	return ok ? r : DefWindowProcW(h, msg, wp, lp);
}

LRESULT GatePalette::hostMessage(UINT msg, WPARAM wp, LPARAM lp) {
	switch (msg) {
	case WM_SIZE:
		layout();
		return 0;
	case WM_ERASEBKGND:
		paintHost((HDC)wp);
		return 1;
	case WM_CTLCOLOREDIT: {
		// The search box in the field's colours.
		const Chrome c = chrome();
		const D2D1_COLOR_F field = c.dark ? D2D1::ColorF(0.16f, 0.17f, 0.20f) : D2D1::ColorF(1, 1, 1);
		if (fieldBrush == nullptr) fieldBrush = CreateSolidBrush(c.gdi(field));
		SetBkColor((HDC)wp, c.gdi(field));
		SetTextColor((HDC)wp, c.gdi(c.barInk()));
		return (LRESULT)fieldBrush;
	}
	case WM_COMMAND:
		if (LOWORD(wp) == kSearchId && HIWORD(wp) == EN_CHANGE) { fill(); return 0; }
		break;
	}
	return DefWindowProcW(host, msg, wp, lp);
}

LRESULT CALLBACK GatePalette::tilesProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
	if (msg == WM_NCCREATE) {
		auto* self = static_cast<GatePalette*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
		self->tiles = h;
		SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
	}
	auto* self = reinterpret_cast<GatePalette*>(GetWindowLongPtrW(h, GWLP_USERDATA));
	if (self == nullptr) return DefWindowProcW(h, msg, wp, lp);
	LRESULT r = 0;
	bool ok = false;
	guarded("the palette", [&] { r = self->tilesMessage(msg, wp, lp); ok = true; });
	return ok ? r : DefWindowProcW(h, msg, wp, lp);
}

LRESULT GatePalette::tilesMessage(UINT msg, WPARAM wp, LPARAM lp) {
	const double s = dpiOf(tiles) / 96.0;
	const float x = (float)(GET_X_LPARAM(lp) / s), y = (float)(GET_Y_LPARAM(lp) / s);
	switch (msg) {
	case WM_PAINT:
		paintTiles();
		return 0;
	case WM_ERASEBKGND:
		return 1;
	case WM_SIZE:
		clampScroll();
		InvalidateRect(tiles, nullptr, FALSE);
		return 0;
	case WM_MOUSEWHEEL:
		scrollY -= GET_WHEEL_DELTA_WPARAM(wp) * 60.0f / WHEEL_DELTA;
		clampScroll();
		InvalidateRect(tiles, nullptr, FALSE);
		return 0;
	case WM_MOUSEMOVE: {
		TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, tiles, 0 };
		TrackMouseEvent(&t);
		if (scrollDrag) {
			const float view = viewHeight(), total = contentHeight();
			const D2D1_RECT_F th = scrollThumb();
			const float travel = std::max(1.0f, view - (th.bottom - th.top + 4));
			scrollY = (y - scrollGrab) / travel * (total - view);
			clampScroll();
			InvalidateRect(tiles, nullptr, FALSE);
			return 0;
		}
		if (pressed >= 0) {
			const int slop = scaled(4, dpiOf(tiles));
			if (!dragging && (std::abs(GET_X_LPARAM(lp) - pressAt.x) > slop || std::abs(GET_Y_LPARAM(lp) - pressAt.y) > slop)) {
				dragging = true;
				SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
			}
			if (dragging) dragTo();
			return 0;
		}
		const D2D1_RECT_F th = scrollThumb();
		const bool overBar = th.bottom > th.top && x >= th.left - 4;
		const int i = overBar ? -1 : tileAt(x, y);
		if (i != hover || overBar != scrollHot) {
			hover = i;
			scrollHot = overBar;
			InvalidateRect(tiles, nullptr, FALSE);
		}
		return 0;
	}
	case WM_MOUSELEAVE:
		if (hover >= 0 || scrollHot) { hover = -1; scrollHot = false; InvalidateRect(tiles, nullptr, FALSE); }
		return 0;
	case WM_LBUTTONDOWN: {
		const D2D1_RECT_F th = scrollThumb();
		if (th.bottom > th.top && x >= th.left - 4) {
			// On the bar: grab the thumb (a click above or below it jumps there).
			if (y < th.top || y > th.bottom) {
				const float view = viewHeight(), total = contentHeight();
				scrollY = (y - (th.bottom - th.top) / 2) / std::max(1.0f, view - (th.bottom - th.top)) * (total - view);
				clampScroll();
			}
			scrollDrag = true;
			const D2D1_RECT_F now = scrollThumb();
			scrollGrab = y - (now.top - 2);
			SetCapture(tiles);
			InvalidateRect(tiles, nullptr, FALSE);
			return 0;
		}
		pressed = tileAt(x, y);
		if (pressed >= 0) {
			pressAt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
			dragging = placed = refused = false;
			SetCapture(tiles);
			InvalidateRect(tiles, nullptr, FALSE);
		}
		return 0;
	}
	case WM_RBUTTONUP: {
		// A part of yours: rename or delete it. Anywhere else (a gate of the
		// library's, or between them): View > Side Panel's items.
		const int i = tileAt(x, y);
		POINT p;
		GetCursorPos(&p);
		if (i >= 0 && parts::isPart(shown[i].name)) parts::tileMenu(tiles, shown[i].name, p);
		else sideMenu(p);
		return 0;
	}
	case WM_LBUTTONUP:
		if (scrollDrag) {
			scrollDrag = false;
			if (GetCapture() == tiles) ReleaseCapture();
			InvalidateRect(tiles, nullptr, FALSE);
			return 0;
		}
		if (pressed >= 0) {
			const int was = pressed;
			const bool dragged = dragging;
			if (GetCapture() == tiles) {
				releasing = true;
				ReleaseCapture();
				releasing = false;
			}
			pressed = was;
			if (dragged) drop();
			else win->addGateOnNextMove(shown[was].name);
			pressed = -1;
			dragging = false;
			InvalidateRect(tiles, nullptr, FALSE);
		}
		return 0;
	case WM_CAPTURECHANGED:
		if ((HWND)lp != tiles && !releasing) {
			// Something took the pointer mid-drag: the gate goes back.
			if (placed) { placed = false; win->cancelFloating(); }
			pressed = -1;
			dragging = scrollDrag = false;
			InvalidateRect(tiles, nullptr, FALSE);
		}
		return 0;
	}
	return DefWindowProcW(tiles, msg, wp, lp);
}

// ---- The minimap ---------------------------------------------------------------------

MiniMap::MiniMap(CircuitWindow* window, HWND parent) : win(window) {
	hwnd = CreateWindowExW(0, kMapClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, parent, nullptr, appInstance(), this);
}

MiniMap::~MiniMap() {
	if (cache) cache->Release();
	if (hwnd) {
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
		DestroyWindow(hwnd);
	}
}

void MiniMap::queueDraw() { InvalidateRect(hwnd, nullptr, FALSE); }

bool MiniMap::fit(double w, double h, double& left, double& bottom, double& right, double& top, double& upp) const {
	Canvas* c = win->currentCanvas();
	if (c == nullptr || w < 4 || h < 4) return false;
	const int page = c->page();
	double ox, oy;
	c->origin(ox, oy);
	const double cw = c->width(), ch = c->height(), cupp = c->unitsPerPoint();
	// The visible area (world space), unioned with the page's own bounds so
	// panning past the drawn content never runs the outline off the picture.
	double l = ox, t = oy, r = ox + cw * cupp, b = oy - ch * cupp;
	double pl, pb, pr, pt;
	if (page >= 0 && cl_document_page_bounds(win->document(), page, &pl, &pb, &pr, &pt)) {
		l = std::min(l, pl); b = std::min(b, pb); r = std::max(r, pr); t = std::max(t, pt);
	}
	l -= 2; b -= 2; r += 2; t += 2;
	upp = std::max((r - l) / w, (t - b) / h);
	if (!(upp > 0)) return false;
	const double cx = (l + r) / 2, cy = (b + t) / 2;
	left = cx - w / 2 * upp;
	top = cy + h / 2 * upp;
	bottom = top - h * upp;
	right = left + w * upp;
	return true;
}

void MiniMap::paint() {
	PAINTSTRUCT ps;
	BeginPaint(hwnd, &ps);
	ID2D1HwndRenderTarget* rt = surface.begin(hwnd);
	if (rt == nullptr) { EndPaint(hwnd, &ps); return; }
	const double s = surface.scale();
	RECT rc;
	GetClientRect(hwnd, &rc);
	const double w = rc.right / s, h = rc.bottom / s;
	const bool dark = prefs().dark;
	const RGBA bg = Palette{ dark, false }.canvas();
	rt->Clear(d2dColor(bg));

	Canvas* c = win->currentCanvas();
	double left = 0, bottom = 0, right = 0, top = 0, upp = 1;
	if (c && fit(w, h, left, bottom, right, top, upp)) {
		const int page = c->page();
		// The circuit, drawn once into a layer and kept while nothing it
		// shows has changed: the canvas redraws often while a circuit runs.
		const std::string key = strf("%d|%d|%d|%d|%.3f|%.4f|%.4f|%u|%u", page, dark ? 1 : 0, (int)rc.right, (int)rc.bottom, s,
		                             left, top, win->editStamp(), (unsigned)surface.generation());
		if (cache == nullptr || key != cacheKey) {
			if (cache) { cache->Release(); cache = nullptr; }
			if (SUCCEEDED(rt->CreateCompatibleRenderTarget(&cache))) {
				cache->BeginDraw();
				cache->SetTransform(D2D1::Matrix3x2F::Scale((float)s, (float)s));
				cache->Clear(d2dColor(bg));
				if (page >= 0) {
					CLDrawOptions o{};
					o.dark = dark;
					o.accent = prefs().accent;
					o.wireScale = 1.0;
					o.simView = false;
					o.thumbnail = true;
					o.showSelection = false;
					o.selectionFade = 1;
					cl_document_draw_ex(win->document(), page, cache, s, left, top, upp, &o);
				}
				const HRESULT hr = cache->EndDraw();
				if (FAILED(hr)) { health::noteD2dFailure(hr, "the minimap's EndDraw"); cache->Release(); cache = nullptr; }
				cacheKey = key;
			}
		}
		if (cache) {
			ID2D1Bitmap* bmp = nullptr;
			if (SUCCEEDED(cache->GetBitmap(&bmp))) {
				rt->DrawBitmap(bmp, D2D1::RectF(0, 0, (float)w, (float)h));
				bmp->Release();
			}
		}
		// The visible area, outlined.
		double ox, oy;
		c->origin(ox, oy);
		const double cw = c->width(), ch = c->height(), cupp = c->unitsPerPoint();
		const float x = (float)((ox - left) / upp), y = (float)((top - oy) / upp);
		const float vw = (float)std::max(3.0, cw * cupp / upp), vh = (float)std::max(3.0, ch * cupp / upp);
		const RGBA accent = accentColor(dark);
		ID2D1SolidColorBrush* brush = nullptr;
		if (SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF((float)accent.r, (float)accent.g, (float)accent.b, 0.9f), &brush))) {
			const float px = (float)(1 / s);
			rt->DrawRectangle(D2D1::RectF(x + px / 2, y + px / 2, x + vw, y + vh), brush, px);
			brush->Release();
		}
	}
	surface.end();
	EndPaint(hwnd, &ps);
}

void MiniMap::goTo(double vx, double vy) {
	Canvas* c = win->currentCanvas();
	RECT rc;
	GetClientRect(hwnd, &rc);
	const double s = dpiOf(hwnd) / 96.0;
	double left = 0, bottom = 0, right = 0, top = 0, upp = 1;
	if (c == nullptr || !fit(rc.right / s, rc.bottom / s, left, bottom, right, top, upp)) return;
	c->panTo(left + vx * upp, top - vy * upp);
}

LRESULT CALLBACK MiniMap::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
	if (msg == WM_NCCREATE) {
		auto* self = static_cast<MiniMap*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
		self->hwnd = h;
		SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
	}
	auto* self = reinterpret_cast<MiniMap*>(GetWindowLongPtrW(h, GWLP_USERDATA));
	if (self == nullptr) return DefWindowProcW(h, msg, wp, lp);
	LRESULT r = 0;
	bool ok = false;
	guarded("the minimap", [&] { r = self->handle(msg, wp, lp); ok = true; });
	return ok ? r : DefWindowProcW(h, msg, wp, lp);
}

LRESULT MiniMap::handle(UINT msg, WPARAM wp, LPARAM lp) {
	const double s = dpiOf(hwnd) / 96.0;
	switch (msg) {
	case WM_PAINT:
		paint();
		return 0;
	case WM_ERASEBKGND:
		return 1;
	case WM_SIZE:
		InvalidateRect(hwnd, nullptr, FALSE);
		return 0;
	case WM_LBUTTONDOWN:
		dragging = true;
		SetCapture(hwnd);
		goTo(GET_X_LPARAM(lp) / s, GET_Y_LPARAM(lp) / s);
		return 0;
	case WM_MOUSEMOVE:
		if (dragging) goTo(GET_X_LPARAM(lp) / s, GET_Y_LPARAM(lp) / s);
		return 0;
	case WM_LBUTTONUP:
		dragging = false;
		if (GetCapture() == hwnd) ReleaseCapture();
		return 0;
	case WM_CAPTURECHANGED:
		dragging = false;
		return 0;
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---- The side panel's options ----------------------------------------------------------

namespace sidepanel {

namespace {

std::vector<std::string> defaultTitles() {
	std::vector<std::string> out;
	for (int c = 0; c < cl_library_category_count(); c++)
		if (cl_library_gate_count(c) > 0) out.push_back(cl_library_category_title(c));
	return out;
}

}  // namespace

std::vector<int> order() {
	const int n = cl_library_category_count();
	std::vector<int> out((size_t)std::max(1, n));
	const int got = std::min(n, cl_library_category_order(prefs().paletteCategories.c_str(), out.data(), n));
	out.resize((size_t)std::max(0, got));
	return out;
}

std::vector<std::string> titles() {
	std::vector<std::string> out;
	for (int c : order())
		if (cl_library_gate_count(c) > 0) out.push_back(cl_library_category_title(c));
	return out;
}

bool isDefaultOrder() { return titles() == defaultTitles(); }

bool canMove(const std::string& title, int by) {
	// NAND only hides most categories: they're moved with every part shown.
	if (title.empty() || prefs().paletteParts != CL_PALETTE_PARTS_ALL) return false;
	const std::vector<std::string> t = titles();
	const auto it = std::find(t.begin(), t.end(), title);
	if (it == t.end()) return false;
	const int to = (int)(it - t.begin()) + by;
	return to >= 0 && to < (int)t.size();
}

void move(const std::string& title, int by) {
	if (!canMove(title, by)) return;
	std::vector<std::string> t = titles();
	const int from = (int)(std::find(t.begin(), t.end(), title) - t.begin());
	std::swap(t[(size_t)from], t[(size_t)(from + by)]);
	std::string saved;
	// Back to the library's order: nothing to keep.
	if (t != defaultTitles())
		for (const std::string& s : t) saved += (saved.empty() ? "" : "\n") + s;
	prefs().paletteCategories = saved;
	prefs().save();
	changed();
}

void resetOrder() {
	prefs().paletteCategories.clear();
	prefs().save();
	changed();
}

void setSort(int sort) {
	if (sort < CL_PALETTE_SORT_DEFAULT || sort > CL_PALETTE_SORT_INPUTS) sort = CL_PALETTE_SORT_DEFAULT;
	if (sort == prefs().paletteSort) return;
	prefs().paletteSort = sort;
	prefs().save();
	changed();
}

void setParts(int parts) {
	if (parts < CL_PALETTE_PARTS_ALL || parts > CL_PALETTE_PARTS_NOR) parts = CL_PALETTE_PARTS_ALL;
	if (parts == prefs().paletteParts) return;
	prefs().paletteParts = parts;
	prefs().save();
	changed();
}

bool offered(const std::string& libGateName) { return cl_library_gate_offered(libGateName.c_str(), prefs().paletteParts); }

void setRight(bool right) {
	if (right == prefs().paletteRight) return;
	prefs().paletteRight = right;
	prefs().save();
	// It moves with a short fade, as the panel comes and goes.
	for (CircuitWindow* w : circuitWindows()) {
		fade::crossfade(w->window(), nullptr, 170);
		w->prefsChanged();
	}
}

void changed() {
	for (CircuitWindow* w : circuitWindows())
		if (GatePalette* p = w->paletteWidget()) p->reload();
}

void addItems(HMENU m) {
	auto item = [m](int command, const wchar_t* label) { AppendMenuW(m, MF_STRING, command, label); };
	item(CMD_SORT_DEFAULT, L"Sort by &Default Order");
	item(CMD_SORT_NAME, L"Sort by &Name");
	item(CMD_SORT_INPUTS, L"Sort by Number of &Inputs");
	AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
	item(CMD_PARTS_ALL, L"&All Parts");
	item(CMD_PARTS_NAND, L"NAND &Only");
	item(CMD_PARTS_NOR, L"NOR Onl&y");
	AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
	item(CMD_CATEGORY_UP, L"Move Category &Up");
	item(CMD_CATEGORY_DOWN, L"Move Category Do&wn");
	item(CMD_CATEGORY_RESET, L"&Reset Category Order");
	AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
	item(CMD_PANEL_LEFT, L"Panel on the &Left");
	item(CMD_PANEL_RIGHT, L"Panel on the &Right");
	// Ticked with a dot, as a choice of one.
	for (int i = 0; i < GetMenuItemCount(m); i++) {
		const UINT id = GetMenuItemID(m, i);
		if ((id >= CMD_SORT_DEFAULT && id <= CMD_SORT_INPUTS) || (id >= CMD_PARTS_ALL && id <= CMD_PARTS_NOR) || id == CMD_PANEL_LEFT ||
		    id == CMD_PANEL_RIGHT) {
			MENUITEMINFOW mi = {};
			mi.cbSize = sizeof mi;
			mi.fMask = MIIM_FTYPE;
			mi.fType = MFT_STRING | MFT_RADIOCHECK;
			SetMenuItemInfoW(m, (UINT)i, TRUE, &mi);
		}
	}
}

}  // namespace sidepanel
