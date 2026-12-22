// --side-panel-check (see SidePanelCheck.h).

#include "SidePanelCheck.h"
#include "Canvas.h"
#include "Commands.h"
#include "Palette.h"
#include "Rail.h"
#include "Window.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

namespace sidepanelcheck {

namespace {

std::function<void(const std::string&)> gOut;
int gFailed = 0, gPassed = 0;

void check(bool ok, const std::string& what) {
	(ok ? gPassed : gFailed)++;
	gOut(std::string(ok ? "PASS " : "FAIL ") + what + "\n");
}

std::string join(const std::vector<std::string>& v) {
	std::string s;
	for (const std::string& x : v) s += (s.empty() ? "" : ", ") + x;
	return "[" + s + "]";
}

void pump(double seconds) {
	const double until = nowSeconds() + seconds;
	while (nowSeconds() < until) {
		MSG m;
		while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&m);
			DispatchMessageW(&m);
		}
		Sleep(5);
	}
}

// "Sort by &Name" -> "Sort by Name".
std::string plain(const std::string& s) {
	std::string out;
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] == '&') {
			if (i + 1 < s.size() && s[i + 1] == '&') { out += '&'; i++; }
			continue;
		}
		if (s[i] == '\t') break;
		out += s[i];
	}
	return out;
}

std::string menuText(HMENU m, int at) {
	wchar_t buf[256] = L"";
	GetMenuStringW(m, (UINT)at, buf, 255, MF_BYPOSITION);
	return plain(U(buf));
}

// The library's categories with gates, in the library's order, and each one's index.
struct LibCat { int index; std::string title; };
std::vector<LibCat> libraryCategories() {
	std::vector<LibCat> out;
	for (int c = 0; c < cl_library_category_count(); c++)
		if (cl_library_gate_count(c) > 0) out.push_back({ c, cl_library_category_title(c) });
	return out;
}

std::vector<std::string> coreOrder(int category, int sort) {
	const int n = cl_library_gate_count(category);
	std::vector<int> at((size_t)std::max(1, n));
	const int got = std::min(n, cl_library_gate_order(category, sort, at.data(), n));
	std::vector<std::string> out;
	for (int k = 0; k < got; k++) out.push_back(cl_library_gate(category, at[k]));
	return out;
}

int indexOf(const std::vector<std::string>& v, const std::string& s) {
	const auto it = std::find(v.begin(), v.end(), s);
	return it == v.end() ? -1 : (int)(it - v.begin());
}

RECT rectOf(HWND h) {
	RECT r{};
	GetWindowRect(h, &r);
	return r;
}

std::string rectText(const RECT& r) { return strf("%ld..%ld", r.left, r.right); }

// A gate dragged from the panel onto the canvas in one motion, as
// --click-test's drag (the panel reads where the pointer really is).
void dragGate(CircuitWindow* w, const std::string& where) {
	GatePalette* pal = w->paletteWidget();
	Canvas* c = w->currentCanvas();
	POINT tile;
	if (pal == nullptr || c == nullptr || !IsWindowVisible(pal->widget()) || !pal->firstTilePoint(tile)) {
		check(false, "drag a gate " + where + ": no gate in the side panel to drag");
		return;
	}
	const RECT cr = rectOf(c->widget());
	const int in = scaled(140, dpiOf(c->widget()));
	const POINT target = { (cr.left + cr.right) / 2, cr.top + in };
	POINT before, now;
	GetCursorPos(&before);
	SetCursorPos(target.x, target.y);
	GetCursorPos(&now);
	if (now.x != target.x || now.y != target.y || WindowFromPoint(target) != c->widget()) {
		SetCursorPos(before.x, before.y);
		gOut("SKIP drag a gate " + where + ": the pointer can't be put over the canvas here\n");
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
	check(after == gates + 1 && following && !w->isFloating(),
	      strf("a gate dragged from the panel %s lands on the canvas (%d gates, then %d%s)", where.c_str(), gates, after,
	           following ? "" : "; it didn't follow the pointer"));
	SetCursorPos(before.x, before.y);
	if (after == gates + 1) {
		cl_edit_undo(doc);
		w->edited();
	}
}

}  // namespace

int run(CircuitWindow* w, std::function<void(const std::string&)> out) {
	gOut = std::move(out);
	gFailed = gPassed = 0;
	GatePalette* pal = w ? w->paletteWidget() : nullptr;
	if (pal == nullptr) {
		gOut("FAIL no window with a side panel\n");
		return 1;
	}
	// From the defaults.
	prefs().paletteSort = 0;
	prefs().paletteCategories.clear();
	prefs().paletteRight = false;
	prefs().showPalette = true;
	prefs().save();
	sidepanel::changed();
	w->prefsChanged();
	pump(0.3);

	// ---- The menu bar's View > Side Panel.
	{
		const HMENU bar = w->menuBarMenus();
		HMENU view = nullptr, side = nullptr;
		for (int i = 0; bar && i < GetMenuItemCount(bar); i++)
			if (menuText(bar, i) == "View") view = GetSubMenu(bar, i);
		for (int i = 0; view && i < GetMenuItemCount(view); i++)
			if (menuText(view, i) == "Side Panel") side = GetSubMenu(view, i);
		std::vector<std::string> items;
		std::vector<UINT> ids;
		for (int i = 0; side && i < GetMenuItemCount(side); i++) {
			const UINT id = GetMenuItemID(side, i);
			items.push_back(id == 0 ? "---" : menuText(side, i));
			ids.push_back(id);
		}
		const std::vector<std::string> want = { "Sort by Default Order", "Sort by Name", "Sort by Number of Inputs", "---",
		                                        "Move Category Up", "Move Category Down", "Reset Category Order", "---",
		                                        "Panel on the Left", "Panel on the Right" };
		check(items == want, "View > Side Panel has its items, in order " + join(items));
		const std::vector<UINT> wantIds = { CMD_SORT_DEFAULT, CMD_SORT_NAME, CMD_SORT_INPUTS, 0, CMD_CATEGORY_UP, CMD_CATEGORY_DOWN,
		                                    CMD_CATEGORY_RESET, 0, CMD_PANEL_LEFT, CMD_PANEL_RIGHT };
		check(ids == wantIds, "and each runs its command");
		if (side) w->refreshMenu(side);
		const bool ticks = side && (GetMenuState(side, CMD_SORT_DEFAULT, MF_BYCOMMAND) & MF_CHECKED) &&
		                   !(GetMenuState(side, CMD_SORT_NAME, MF_BYCOMMAND) & MF_CHECKED) &&
		                   (GetMenuState(side, CMD_PANEL_LEFT, MF_BYCOMMAND) & MF_CHECKED) &&
		                   !(GetMenuState(side, CMD_PANEL_RIGHT, MF_BYCOMMAND) & MF_CHECKED) &&
		                   (GetMenuState(side, CMD_CATEGORY_RESET, MF_BYCOMMAND) & MF_GRAYED);
		check(ticks, "ticked: Sort by Default Order and Panel on the Left; Reset Category Order greyed");
	}

	// ---- The defaults: the library's order.
	const std::vector<LibCat> lib = libraryCategories();
	std::vector<std::string> libTitles;
	for (const LibCat& c : lib) libTitles.push_back(c.title);
	{
		std::vector<std::string> shown = pal->categoryTitles();
		if (!shown.empty() && shown.back() == "My Parts") shown.pop_back();
		check(shown == libTitles, "by default the categories are in the library's order " + join(shown));
		bool same = true;
		for (int k = 0; k < (int)lib.size(); k++) {
			pal->showCategory(k);
			std::vector<std::string> want;
			for (int i = 0; i < cl_library_gate_count(lib[(size_t)k].index); i++) want.push_back(cl_library_gate(lib[(size_t)k].index, i));
			if (pal->shownGates() != want) { same = false; gOut("  " + lib[(size_t)k].title + ": " + join(pal->shownGates()) + "\n"); }
		}
		check(same, "and each category's gates in the library's order");
		check(sidepanel::isDefaultOrder() && !w->commandEnabled(CMD_CATEGORY_RESET), "Reset Category Order greyed while it's the library's order");
	}

	// ---- Each sort.
	const char* sortNames[] = { "Default Order", "Name", "Number of Inputs" };
	for (int sort : { CL_PALETTE_SORT_NAME, CL_PALETTE_SORT_INPUTS, CL_PALETTE_SORT_DEFAULT }) {
		w->run(CMD_SORT_DEFAULT + sort);
		pump(0.05);
		bool same = true, ordered = true;
		for (int k = 0; k < (int)lib.size(); k++) {
			pal->showCategory(k);
			const std::vector<std::string> got = pal->shownGates(), want = coreOrder(lib[(size_t)k].index, sort);
			if (got != want) { same = false; gOut("  " + lib[(size_t)k].title + ": " + join(got) + " (the core: " + join(want) + ")\n"); }
			for (size_t i = 1; i < got.size(); i++) {
				if (sort == CL_PALETTE_SORT_NAME) {
					std::string a = cl_library_gate_caption(got[i - 1].c_str()), b = cl_library_gate_caption(got[i].c_str());
					if (a.empty()) a = got[i - 1];
					if (b.empty()) b = got[i];
					if (cl_library_compare_names(a.c_str(), b.c_str()) > 0) ordered = false;
				}
				if (sort == CL_PALETTE_SORT_INPUTS && cl_library_gate_inputs(got[i - 1].c_str()) > cl_library_gate_inputs(got[i].c_str())) ordered = false;
			}
		}
		check(same && ordered, std::string("Sort by ") + sortNames[sort] + ": every category's gates in the core's order" +
		                           (sort == CL_PALETTE_SORT_NAME ? " (A to Z)" : sort == CL_PALETTE_SORT_INPUTS ? " (fewest inputs first)" : ""));
		check(prefs().paletteSort == sort && w->commandChecked(CMD_SORT_DEFAULT + sort) == 1 &&
		          w->commandChecked(CMD_SORT_DEFAULT + (sort + 1) % 3) == 0,
		      std::string("  ticked in the menu, and saved (sidePanelSort=") + std::to_string(prefs().paletteSort) + ")");
	}
	{
		// The search's results keep their own order.
		w->run(CMD_SORT_NAME);
		pal->setSearch("and");
		pump(0.05);
		const std::vector<std::string> byName = pal->shownGates();
		w->run(CMD_SORT_DEFAULT);
		pal->setSearch("and");
		pump(0.05);
		check(!byName.empty() && pal->categoryTitle() == "Search", strf("a search shows its results (%d for \"and\")", (int)byName.size()));
		check(!w->commandEnabled(CMD_CATEGORY_UP) && !w->commandEnabled(CMD_CATEGORY_DOWN), "Move Category Up and Down greyed while searching");
		pal->setSearch("");
		pump(0.05);
	}

	// ---- Moving a category.
	if (lib.size() >= 3) {
		const std::string moved = lib[2].title;
		pal->showCategory(2);
		check(pal->shownLibraryCategory() == moved && w->commandEnabled(CMD_CATEGORY_UP) && w->commandEnabled(CMD_CATEGORY_DOWN),
		      "the third category (" + moved + ") can move up and down");
		w->run(CMD_CATEGORY_UP);
		pump(0.05);
		std::vector<std::string> titles = pal->categoryTitles();
		check(indexOf(titles, moved) == 1 && indexOf(titles, lib[1].title) == 2, "Move Category Up: " + join(titles));
		check(pal->shownLibraryCategory() == moved && pal->shownCategory() == 1, "  the panel still shows it");
		check(w->commandEnabled(CMD_CATEGORY_RESET) && !sidepanel::isDefaultOrder(), "  Reset Category Order can be chosen now");
		w->run(CMD_CATEGORY_UP);
		pump(0.05);
		titles = pal->categoryTitles();
		check(indexOf(titles, moved) == 0 && !w->commandEnabled(CMD_CATEGORY_UP) && w->commandEnabled(CMD_CATEGORY_DOWN),
		      "up again: first, and Move Category Up greyed " + join(titles));
		// Kept in the settings file, and read back.
		std::string saved;
		{
			std::ifstream in(W(settingsDir() + "\\native.ini").c_str(), std::ios::binary);
			std::string line;
			while (std::getline(in, line)) if (line.rfind("sidePanelCategories=", 0) == 0) saved = line;
		}
		Prefs back;
		back.loadFrom(settingsDir() + "\\native.ini");
		int order[64] = {};
		const int n = cl_library_category_order(back.paletteCategories.c_str(), order, 64);
		check(!saved.empty() && back.paletteCategories == prefs().paletteCategories && n > 0 && cl_library_category_title(order[0]) == moved,
		      "kept in the settings file (native.ini's sidePanelCategories) and read back with " + moved + " first");
		// Shift+1 is the first category as listed: the moved one.
		pal->showCategory(3);
		w->showPaletteCategory(0);
		check(pal->shownLibraryCategory() == moved, "Shift+1 picks the first category as listed: " + pal->shownLibraryCategory());
		// Down at the end; My Parts never moves.
		const int last = (int)libTitles.size() - 1;
		pal->showCategory(last);
		check(!w->commandEnabled(CMD_CATEGORY_DOWN) && w->commandEnabled(CMD_CATEGORY_UP),
		      "the last category (" + pal->shownLibraryCategory() + "): Move Category Down greyed");
		titles = pal->categoryTitles();
		if (!titles.empty() && titles.back() == "My Parts") {
			pal->showCategory((int)titles.size() - 1);
			check(pal->shownLibraryCategory().empty() && !w->commandEnabled(CMD_CATEGORY_UP) && !w->commandEnabled(CMD_CATEGORY_DOWN),
			      "My Parts: last, and it doesn't move");
		}
		// Down, and back to the library's order: nothing kept.
		pal->showCategory(0);
		w->run(CMD_CATEGORY_DOWN);
		w->run(CMD_CATEGORY_DOWN);
		pump(0.05);
		check(pal->categoryTitles().size() >= libTitles.size() && sidepanel::titles() == libTitles && prefs().paletteCategories.empty(),
		      "moved back down to its place: the library's order, nothing kept");
		// Reset.
		pal->showCategory(4 < (int)lib.size() ? 4 : 0);
		w->run(CMD_CATEGORY_UP);
		const std::string up = pal->shownLibraryCategory();
		check(!prefs().paletteCategories.empty(), "moved again (" + up + ")");
		w->run(CMD_CATEGORY_RESET);
		pump(0.05);
		check(sidepanel::titles() == libTitles && prefs().paletteCategories.empty() && !w->commandEnabled(CMD_CATEGORY_RESET) &&
		          pal->shownLibraryCategory() == up,
		      "Reset Category Order: the library's order back, nothing kept, greyed, the same category shown");
	} else {
		check(false, "the library has fewer than three categories");
	}

	// ---- Which side.
	{
		Canvas* c = w->currentCanvas();
		const HWND panel = pal->widget();
		RECT pr = rectOf(panel), cr = rectOf(c->widget());
		check(pr.right <= cr.left, "on the left: the panel " + rectText(pr) + " is left of the canvas " + rectText(cr));
		w->run(CMD_PANEL_RIGHT);
		pump(0.3);
		pr = rectOf(panel);
		cr = rectOf(c->widget());
		RECT client;
		GetClientRect(w->window(), &client);
		POINT topRight = { client.right, 0 };
		ClientToScreen(w->window(), &topRight);
		check(prefs().paletteRight && pr.left > cr.right - 1 && pr.right <= topRight.x && IsWindowVisible(panel),
		      "Panel on the Right: the panel " + rectText(pr) + " is right of the canvas " + rectText(cr));
		check(w->commandChecked(CMD_PANEL_RIGHT) == 1 && w->commandChecked(CMD_PANEL_LEFT) == 0, "  ticked in the menu");
		Prefs back;
		back.loadFrom(settingsDir() + "\\native.ini");
		check(back.paletteRight, "  kept in the settings file (sidePanelRight)");
		if (ActionsRail* r = w->railWidget(); r && r->onScreen() && IsWindowVisible(r->widget())) {
			const RECT rr = rectOf(r->widget());
			check(rr.left >= pr.right - 1 && rr.right >= topRight.x - 1,
			      "  the Actions panel " + rectText(rr) + " stays at the window's right edge, right of the side panel");
		}
		dragGate(w, "on the right");
		// The notes open: the panel stays beside the canvas, the notes to its right.
		if (!w->notesShown()) w->toggleNotes();
		pump(0.3);
		pr = rectOf(panel);
		cr = rectOf(c->widget());
		check(w->notesShown() && pr.left >= cr.right && pr.right <= topRight.x, "  with the notes open, still beside the canvas " + rectText(pr));
		if (w->notesShown()) w->toggleNotes();
		pump(0.2);
		// Split view: right of both sides.
		w->toggleSplit();
		pump(0.3);
		Canvas* a = w->paneCanvas(0);
		Canvas* b = w->paneCanvas(1);
		pr = rectOf(panel);
		const bool split = w->splitOpen() && a && b;
		check(split && pr.left >= rectOf(a->widget()).right && pr.left >= rectOf(b->widget()).right,
		      "  in a split view, right of both sides " + rectText(pr));
		if (w->splitOpen()) w->run(CMD_CLOSE_SPLIT);
		pump(0.3);
		// Focus mode hides it, and brings it back on the right.
		w->toggleFocusMode();
		pump(0.6);
		const bool hidden = !IsWindowVisible(panel);
		w->toggleFocusMode();
		pump(0.6);
		c = w->currentCanvas();
		pr = rectOf(panel);
		cr = rectOf(c->widget());
		check(hidden && IsWindowVisible(panel) && pr.left >= cr.right, "  focus mode hides it, and it comes back on the right");
		w->run(CMD_PANEL_LEFT);
		pump(0.3);
		pr = rectOf(panel);
		cr = rectOf(c->widget());
		check(!prefs().paletteRight && pr.right <= cr.left, "Panel on the Left: back on the left " + rectText(pr) + " of " + rectText(cr));
		dragGate(w, "on the left");
	}

	gOut(gFailed ? strf("side panel check: %d of %d failed\n", gFailed, gPassed + gFailed)
	             : strf("side panel check: all passed (%d)\n", gPassed));
	return gFailed ? 1 : 0;
}

}  // namespace sidepanelcheck
