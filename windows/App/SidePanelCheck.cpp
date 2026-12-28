// --side-panel-check (see SidePanelCheck.h).

#include "SidePanelCheck.h"
#include "Canvas.h"
#include "Collections.h"
#include "Commands.h"
#include "Palette.h"
#include "Rail.h"
#include "Welcome.h"
#include "Window.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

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

// The settings as a new install has them, in every window.
void fromDefaults(CircuitWindow* w) {
	prefs().paletteSort = 0;
	prefs().paletteCategories.clear();
	prefs().paletteRight = false;
	prefs().paletteParts = 0;
	prefs().showPalette = true;
	prefs().save();
	sidepanel::changed();
	w->prefsChanged();
	pump(0.3);
}

// The menu bar's View > Side Panel.
HMENU sideSubmenu(CircuitWindow* w) {
	const HMENU bar = w->menuBarMenus();
	HMENU view = nullptr, side = nullptr;
	for (int i = 0; bar && i < GetMenuItemCount(bar); i++)
		if (menuText(bar, i) == "View") view = GetSubMenu(bar, i);
	for (int i = 0; view && i < GetMenuItemCount(view); i++)
		if (menuText(view, i) == "Side Panel") side = GetSubMenu(view, i);
	return side;
}

// The categories the panel lists, without My Parts.
std::vector<std::string> libraryShown(GatePalette* pal) {
	std::vector<std::string> t = pal->categoryTitles();
	if (!t.empty() && t.back() == "My Parts") t.pop_back();
	return t;
}

// Every library gate the panel lists, category by category (each shown in turn).
std::vector<std::string> everyGateShown(GatePalette* pal) {
	std::vector<std::string> out;
	const std::vector<std::string> t = libraryShown(pal);
	for (int k = 0; k < (int)t.size(); k++) {
		pal->showCategory(k);
		for (const std::string& g : pal->shownGates()) out.push_back(g);
	}
	return out;
}

bool has(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

std::string settingsLine(const std::string& key) {
	std::ifstream in(W(settingsDir() + "\\native.ini").c_str(), std::ios::binary);
	std::string line, found;
	while (std::getline(in, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (line.rfind(key + "=", 0) == 0) found = line;
	}
	return found;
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
	fromDefaults(w);

	// ---- The menu bar's View > Side Panel.
	{
		const HMENU side = sideSubmenu(w);
		std::vector<std::string> items;
		std::vector<UINT> ids;
		for (int i = 0; side && i < GetMenuItemCount(side); i++) {
			const UINT id = GetMenuItemID(side, i);
			items.push_back(id == 0 ? "---" : menuText(side, i));
			ids.push_back(id);
		}
		const std::vector<std::string> want = { "Sort by Default Order", "Sort by Name", "Sort by Number of Inputs", "---",
		                                        "All Parts", "NAND Only", "NOR Only", "---",
		                                        "Move Category Up", "Move Category Down", "Reset Category Order", "---",
		                                        "Panel on the Left", "Panel on the Right" };
		check(items == want, "View > Side Panel has its items, in order " + join(items));
		const std::vector<UINT> wantIds = { CMD_SORT_DEFAULT, CMD_SORT_NAME, CMD_SORT_INPUTS, 0, CMD_PARTS_ALL, CMD_PARTS_NAND, CMD_PARTS_NOR, 0,
		                                    CMD_CATEGORY_UP, CMD_CATEGORY_DOWN, CMD_CATEGORY_RESET, 0, CMD_PANEL_LEFT, CMD_PANEL_RIGHT };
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

	// ---- The settings file keeps a newer copy's keys (Prefs::saveTo).
	{
		const std::string f = settingsDir() + "\\keep-keys-check.ini";
		auto read = [&] {
			std::ifstream in(W(f).c_str(), std::ios::binary);
			return "\n" + std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
		};
		auto count = [](const std::string& text, const std::string& line) {
			int n = 0;
			for (size_t at = text.find(line); at != std::string::npos; at = text.find(line, at + 1)) n++;
			return n;
		};
		{
			std::ofstream o(W(f).c_str(), std::ios::binary);
			o << "[CedarLogic]\r\nthemeMode=1\r\nfutureSetting=on, a=b\r\nshowGrid=false\r\npaletteWidth=300\r\nactionsMode=1\r\n"
			     "introEveryLaunch=true\r\nrecent0=C:\\a.cdl\r\nrecent7=C:\\old.cdl\r\nsidePanelPartsTour=1\r\nwireColors=FF0000,,00AA44,,\r\n";
		}
		Prefs p;
		p.loadFrom(f);
		p.saveTo(f);
		std::string t = read();
		check(count(t, "\nfutureSetting=on, a=b\n") == 1, "a key this copy doesn't know is kept by a save, as it was");
		check(count(t, "\nshowGrid=") == 1 && t.find("\nshowGrid=false\n") != std::string::npos && count(t, "\nthemeMode=") == 1,
		      "  a key it knows is written once, with its value");
		check(t.find("\npaletteWidth=") == std::string::npos && t.find("\nactionsMode=") == std::string::npos &&
		          t.find("\nintroEveryLaunch=") == std::string::npos && t.find("\nwireColors=") == std::string::npos,
		      "  retired keys (paletteWidth, actionsMode, introEveryLaunch, wireColors) go");
		check(t.find("\nrecent0=C:\\a.cdl\n") != std::string::npos && t.find("\nrecent7=") == std::string::npos &&
		          t.find("\nsidePanelPartsTour=") == std::string::npos,
		      "  keys it writes only sometimes (recent7, sidePanelPartsTour) go when it leaves them out");
		check(p.wireColorsLight == "FF0000,,00AA44,," && p.wireColorsDark.empty() && t.find("\nwireColorsMoved=1\n") != std::string::npos,
		      "  one set of wire colours moved to light (the theme on), and marked moved (" + p.wireColorsLight + " / " + p.wireColorsDark + ")");
		Prefs again;
		again.loadFrom(f);
		again.saveTo(f);
		check(count(read(), "\nfutureSetting=") == 1, "  saved again: still there, once");
		{
			std::ofstream o(W(f).c_str(), std::ios::binary);
			o << "themeMode=1\nwireColorsMoved=1\nwireColors=FF0000,,00AA44,,\n";
		}
		Prefs reset;
		reset.loadFrom(f);
		check(reset.wireColorsLight.empty() && reset.wireColorsDark.empty(), "  once moved, the old set isn't moved again (reset to defaults stays)");
		DeleteFileW(W(f).c_str());
	}

	gOut(gFailed ? strf("side panel check: %d of %d failed\n", gFailed, gPassed + gFailed)
	             : strf("side panel check: all passed (%d)\n", gPassed));
	return gFailed ? 1 : 0;
}

// ---- NAND only (--nand-only-check) ------------------------------------------------

int runNandOnly(CircuitWindow* w, std::function<void(const std::string&)> out) {
	gOut = std::move(out);
	gFailed = gPassed = 0;
	GatePalette* pal = w ? w->paletteWidget() : nullptr;
	if (pal == nullptr) {
		gOut("FAIL no window with a side panel\n");
		return 1;
	}
	fromDefaults(w);
	const std::vector<LibCat> lib = libraryCategories();
	std::vector<std::string> libTitles;
	for (const LibCat& c : lib) libTitles.push_back(c.title);
	std::vector<std::string> defaultGates;
	for (const LibCat& c : lib)
		for (int i = 0; i < cl_library_gate_count(c.index); i++) defaultGates.push_back(cl_library_gate(c.index, i));

	// ---- The default: every part, as before.
	check(prefs().paletteParts == CL_PALETTE_PARTS_ALL && !pal->noteShown(), "by default: all parts, and no note over the panel");
	check(libraryShown(pal) == libTitles, "  every category listed " + join(libraryShown(pal)));
	check(everyGateShown(pal) == defaultGates, strf("  every gate, in the library's order (%d)", (int)defaultGates.size()));
	check(w->commandChecked(CMD_PARTS_ALL) == 1 && w->commandChecked(CMD_PARTS_NAND) == 0 && w->commandChecked(CMD_PARTS_NOR) == 0,
	      "  All Parts ticked in the menu");
	{
		const HMENU side = sideSubmenu(w);
		bool radio = side != nullptr;
		for (UINT id : { (UINT)CMD_PARTS_ALL, (UINT)CMD_PARTS_NAND, (UINT)CMD_PARTS_NOR }) {
			MENUITEMINFOW mi = {};
			mi.cbSize = sizeof mi;
			mi.fMask = MIIM_FTYPE;
			radio = radio && GetMenuItemInfoW(side, id, FALSE, &mi) && (mi.fType & MFT_RADIOCHECK);
		}
		check(radio, "  View > Side Panel's All Parts, NAND Only and NOR Only are a choice of one (ticked with a dot)");
	}
	check(!settingsLine("sidePanelParts").empty() && settingsLine("sidePanelParts") == "sidePanelParts=0",
	      "  saved as " + settingsLine("sidePanelParts"));

	// ---- NAND only, while a category it hides is shown.
	int hiddenAt = -1;
	for (int k = 0; k < (int)lib.size() && hiddenAt < 0; k++)
		if (cl_library_palette_gates(lib[(size_t)k].index, 0, CL_PALETTE_PARTS_NAND, nullptr, 0) == 0) hiddenAt = k;
	check(hiddenAt >= 0, "a category NAND only hides: " + (hiddenAt >= 0 ? lib[(size_t)hiddenAt].title : std::string("none")));
	if (hiddenAt >= 0) pal->showCategory(hiddenAt);
	w->run(CMD_PARTS_NAND);
	pump(0.2);
	const std::vector<std::string> nandTitles = { "Basic Gates", "Input and Output", "Text" };
	check(prefs().paletteParts == CL_PALETTE_PARTS_NAND && w->commandChecked(CMD_PARTS_NAND) == 1 && w->commandChecked(CMD_PARTS_ALL) == 0,
	      "View > Side Panel > NAND Only: on, and ticked");
	check(libraryShown(pal) == nandTitles, "  it lists " + join(libraryShown(pal)));
	{
		const std::vector<std::string> t = pal->categoryTitles();
		const bool mine = parts::all().empty() ? !has(t, "My Parts") : (!t.empty() && t.back() == "My Parts");
		check(mine, strf("  then My Parts, whole, when there are any (%d saved)", (int)parts::all().size()));
	}
	check(pal->shownCategory() == 0 && pal->shownLibraryCategory() == nandTitles[0],
	      "  the category it was showing is hidden: the first listed is shown (" + pal->shownLibraryCategory() + ")");
	std::vector<std::string> gates = everyGateShown(pal);
	std::vector<std::string> sorted = gates;
	std::sort(sorted.begin(), sorted.end());
	const std::vector<std::string> nandGates = { "AA_LABEL", "AA_TOGGLE", "BA_NAND2", "BA_NAND3", "BA_NAND4", "BB_CLOCK", "CC_PULSE", "GA_LED" };
	check(sorted == nandGates, "  it offers " + join(gates));
	w->showPaletteCategory(1);
	check(pal->shownLibraryCategory() == nandTitles[1], "  Shift+2 follows the list shown: " + pal->shownLibraryCategory());
	w->showPaletteCategory(0);
	w->showPaletteCategory(3);
	w->showPaletteCategory(9);
	check(pal->shownLibraryCategory() == nandTitles[0], "  Shift+4 and Shift+0, past the three listed, do nothing (not My Parts): " +
	                                                        (pal->shownLibraryCategory().empty() ? std::string("My Parts") : pal->shownLibraryCategory()));
	pal->setSearch("nand");
	pump(0.05);
	const std::vector<std::string> foundNand = pal->shownGates();
	pal->setSearch("and");
	pump(0.05);
	const std::vector<std::string> foundAnd = pal->shownGates();
	check(has(foundNand, "BA_NAND2") && !has(foundAnd, "AA_AND2") && !has(foundAnd, "AA_AND3"),
	      "  the search finds NAND " + join(foundNand) + " but not AND (\"and\": " + join(foundAnd) + ")");
	pal->setSearch("");
	pump(0.05);
	check(!sidepanel::offered("AA_AND2") && sidepanel::offered("BA_NAND2") && sidepanel::offered("GA_LED") && !sidepanel::offered("BE_NOR2"),
	      "  Add a Gate's list the same: NAND, not AND or NOR");
	// The note: over the panel, above the category button and the gates.
	{
		const bool shown = pal->noteShown();
		const RECT nr = rectOf(pal->noteWidget()), tr = rectOf(pal->tilesWidget());
		check(shown && nr.bottom <= tr.top && nr.bottom > nr.top,
		      strf("  the note shows at the top of the panel (%ld..%ld), above the gates (from %ld)", nr.top, nr.bottom, tr.top));
	}
	{
		std::string movable;
		for (int k = 0; k < (int)nandTitles.size(); k++) {
			pal->showCategory(k);
			if (w->commandEnabled(CMD_CATEGORY_UP) || w->commandEnabled(CMD_CATEGORY_DOWN)) movable += " " + pal->shownLibraryCategory();
		}
		check(movable.empty(), "  Move Category Up and Down greyed for each category" + (movable.empty() ? std::string() : " (not for" + movable + ")"));
	}
	{
		const size_t before = prefs().paletteCategories.size();
		pal->showCategory(1);
		w->run(CMD_CATEGORY_UP);
		check(prefs().paletteCategories.size() == before && libraryShown(pal) == nandTitles, "  and running Move Category Up changes nothing");
	}
	// Kept in the settings file, and read back.
	{
		Prefs back;
		back.loadFrom(settingsDir() + "\\native.ini");
		check(settingsLine("sidePanelParts") == "sidePanelParts=1" && back.paletteParts == CL_PALETTE_PARTS_NAND,
		      "  kept in the settings file (" + settingsLine("sidePanelParts") + ") and read back");
		const std::string odd = settingsDir() + "\\nand-only-check.ini";
		std::string read;
		bool allParts = true;
		for (const char* v : { "7", "-1", "x", "2" }) {
			{
				std::ofstream o(W(odd).c_str(), std::ios::binary);
				o << "sidePanelParts=" << v << "\n";
			}
			Prefs p;
			p.loadFrom(odd);
			read += std::string(read.empty() ? "" : ", ") + v + " as " + std::to_string(p.paletteParts);
			if (p.paletteParts != (std::string(v) == "2" ? 2 : 0)) allParts = false;
		}
		DeleteFileW(W(odd).c_str());
		check(allParts, "  a value this copy doesn't know reads as all parts (" + read + ")");
	}

	// ---- Show All Parts, on the note.
	{
		POINT at{};
		const bool link = pal->showAllPartsPoint(at);
		const HWND n = pal->noteWidget();
		if (link) {
			SendMessageW(n, WM_MOUSEMOVE, 0, MAKELPARAM(at.x, at.y));
			SendMessageW(n, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(at.x, at.y));
			SendMessageW(n, WM_LBUTTONUP, 0, MAKELPARAM(at.x, at.y));
		}
		pump(0.2);
		check(link && prefs().paletteParts == CL_PALETTE_PARTS_ALL && !pal->noteShown() && libraryShown(pal) == libTitles &&
		          settingsLine("sidePanelParts") == "sidePanelParts=0",
		      "Show All Parts (clicked on the note): every category back, the note gone, saved");
		check(everyGateShown(pal) == defaultGates && w->commandEnabled(CMD_CATEGORY_DOWN) == (pal->shownCategory() + 1 < (int)lib.size()),
		      "  every gate as before, and the categories can move again");
	}

	// ---- Show All Parts, from the keyboard: Tab from the search box reaches it
	// (keys posted, so they go through the app's own loop as typed ones do),
	// Tab goes back, Escape leaves it for the canvas, Enter and Space follow it.
	{
		auto post = [](HWND h, UINT vk) {
			PostMessageW(h, WM_KEYDOWN, vk, 1);
			PostMessageW(h, WM_CHAR, vk == VK_RETURN ? '\r' : vk == VK_SPACE ? ' ' : vk == VK_TAB ? '\t' : 27, 1);
			PostMessageW(h, WM_KEYUP, vk, 0xC0000001);
		};
		auto searchBox = [&] { return FindWindowExW(pal->widget(), nullptr, L"EDIT", nullptr); };
		SetForegroundWindow(w->window());
		for (UINT vk : { (UINT)VK_RETURN, (UINT)VK_SPACE }) {
			const char* name = vk == VK_RETURN ? "Enter" : "Space";
			w->run(CMD_PARTS_NAND);
			pump(0.2);
			const HWND n = pal->noteWidget();
			const LONG style = n ? GetWindowLongW(n, GWL_STYLE) : 0;
			pal->focusSearch();
			pump(0.05);
			post(searchBox(), VK_TAB);
			pump(0.15);
			const bool reached = n && GetFocus() == n;
			check(pal->noteShown() && (style & WS_TABSTOP) && reached,
			      strf("Show All Parts (%s): Tab from the panel's search box reaches it", name));
			if (vk == VK_RETURN) {
				post(n, VK_TAB);
				pump(0.15);
				const bool back = GetFocus() == searchBox();
				post(searchBox(), VK_TAB);
				pump(0.15);
				const bool again = GetFocus() == n;
				post(n, VK_ESCAPE);
				pump(0.15);
				const Canvas* c = w->currentCanvas();
				check(back && again && c && GetFocus() == c->widget() && prefs().paletteParts == CL_PALETTE_PARTS_NAND,
				      "  Tab goes back to the search box and to it again; Escape leaves it for the canvas, changing nothing");
				pal->focusSearch();
				pump(0.05);
				post(searchBox(), VK_TAB);
				pump(0.15);
			}
			post(n, vk);
			pump(0.3);
			check(prefs().paletteParts == CL_PALETTE_PARTS_ALL && !pal->noteShown() && libraryShown(pal) == libTitles &&
			          settingsLine("sidePanelParts") == "sidePanelParts=0" && GetFocus() == searchBox(),
			      strf("  %s follows it: every category back, the note gone, saved, the keyboard in the search box", name));
		}
	}

	// ---- NOR only.
	{
		w->run(CMD_PARTS_NOR);
		pump(0.2);
		const std::vector<std::string> g = everyGateShown(pal);
		check(prefs().paletteParts == CL_PALETTE_PARTS_NOR && pal->noteShown() && w->commandChecked(CMD_PARTS_NOR) == 1,
		      "View > Side Panel > NOR Only: on, ticked, the note shown");
		check(g.size() == 8 && has(g, "BE_NOR2") && has(g, "BE_NOR4") && !has(g, "BA_NAND2") && has(g, "AA_TOGGLE"),
		      "  it offers NOR, not NAND " + join(g));
		check(libraryShown(pal) == nandTitles, "  the same three categories " + join(libraryShown(pal)));
		pal->setSearch("nand");
		pump(0.05);
		const std::vector<std::string> found = pal->shownGates();
		pal->setSearch("");
		check(!has(found, "BA_NAND2"), "  the search doesn't find NAND " + join(found));
		w->run(CMD_PARTS_ALL);
		pump(0.2);
		check(prefs().paletteParts == CL_PALETTE_PARTS_ALL && !pal->noteShown() && everyGateShown(pal) == defaultGates,
		      "View > Side Panel > All Parts: every gate back, no note");
	}

	// ---- The Guided Tour adds an AND gate: all parts while it runs, said on
	// its first card, and NOR only back when it ends (a choice made during it kept).
	{
		w->run(CMD_PARTS_NOR);
		pump(0.1);
		welcome::startTour(w);
		pump(0.2);
		const std::string first = welcome::tourStepText(0);
		check(welcome::tourWindow() != nullptr && prefs().paletteParts == CL_PALETTE_PARTS_ALL && !pal->noteShown() &&
		          sidepanel::offered("AA_AND2") && settingsLine("sidePanelPartsTour") == "sidePanelPartsTour=2",
		      "Guided Tour with NOR only on: all parts while it runs (" + settingsLine("sidePanelParts") + ", " + settingsLine("sidePanelPartsTour") + ")");
		check(first.find("all parts for the tour; NOR Only comes back after") != std::string::npos, "  and its first card says so: " + first);
		welcome::stopTour();
		pump(0.2);
		check(prefs().paletteParts == CL_PALETTE_PARTS_NOR && pal->noteShown() && settingsLine("sidePanelParts") == "sidePanelParts=2" &&
		          settingsLine("sidePanelPartsTour").empty(),
		      "  closed: NOR only back, saved");
		welcome::startTour(w);
		pump(0.1);
		w->run(CMD_PARTS_NAND);
		welcome::stopTour();
		pump(0.1);
		check(prefs().paletteParts == CL_PALETTE_PARTS_NAND, "  NAND only picked during it: kept");
		// Started again after NAND only was picked during it: all parts
		// again, NAND only back at the end.
		w->run(CMD_PARTS_NOR);
		welcome::startTour(w);
		pump(0.1);
		w->run(CMD_PARTS_NAND);
		welcome::startTour(w);
		pump(0.1);
		check(prefs().paletteParts == CL_PALETTE_PARTS_ALL && sidepanel::offered("AA_AND2"),
		      "  started again with NAND only picked during it: all parts again");
		welcome::stopTour();
		pump(0.1);
		check(prefs().paletteParts == CL_PALETTE_PARTS_NAND && settingsLine("sidePanelPartsTour").empty(), "  and NAND only back after");
		w->run(CMD_PARTS_ALL);
		welcome::startTour(w);
		pump(0.1);
		check(welcome::tourStepText(0).find("for the tour") == std::string::npos && settingsLine("sidePanelPartsTour").empty(),
		      "  with all parts on: nothing changed, nothing said");
		welcome::stopTour();
		pump(0.1);
		check(prefs().paletteParts == CL_PALETTE_PARTS_ALL, "  and all parts after it");
	}

	gOut(gFailed ? strf("nand only check: %d of %d failed\n", gFailed, gPassed + gFailed)
	             : strf("nand only check: all passed (%d)\n", gPassed));
	return gFailed ? 1 : 0;
}

}  // namespace sidepanelcheck
