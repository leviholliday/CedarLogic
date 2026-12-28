// --side-panel-check (Palette.h): View > Side Panel in a window, through its
// menu actions, the window's own key and pointer events, and the settings
// file. The library's order by default; each sort giving the core's order
// (cl_library_gate_order) in the tiles actually shown, a search keeping the
// library's; a category moved up and down (the category menu's order,
// written to the settings file and read back, Shift+1 then showing it, the
// shown category kept), Reset, and a move back to the library's order
// keeping nothing; the panel right of the canvas (and left of the Actions
// rail) and back; the items' ticks and greying; a right-click's menu; and a
// tile dragged onto the canvas with the panel on the right; then its edge
// dragged (wider, on the right, to its limits, in split view, through focus
// mode, the width saved and read back, kept through a gate size change) and
// double-clicked back to the gate size's width. Settings of its own in a
// temporary folder (main.cpp). Exits with the result.

#include "Palette.h"
#include "Canvas.h"
#include "Rail.h"
#include "Settings.h"
#include "Window.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace sidepanel {

namespace {

int g_step = 0, g_failures = 0, g_passes = 0, g_gates = 0, g_wait = 0;
int g_auto = 0, g_winW = 0, g_gateSize = 48, g_width = 0;
std::string g_moved;

void check(bool ok, const std::string& what) {
	printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	fflush(stdout);
	(ok ? g_passes : g_failures)++;
}

std::string list(const std::vector<std::string>& v) {
	std::string s;
	for (const std::string& t : v) s += (s.empty() ? "" : ", ") + t;
	return s;
}

int libraryIndex(const std::string& title) {
	for (int c = 0; c < cl_library_category_count(); c++)
		if (title == cl_library_category_title(c)) return c;
	return -1;
}

// The gates a category shows with a sort, by the core.
std::vector<std::string> coreOrder(const std::string& title, int sort) {
	std::vector<std::string> out;
	const int c = libraryIndex(title);
	if (c < 0) return out;
	const int n = cl_library_gate_count(c);
	std::vector<int> order((size_t)std::max(1, n), -1);
	const int got = cl_library_gate_order(c, sort, order.data(), n);
	for (int i = 0; i < got && i < n; i++) out.push_back(cl_library_gate(c, order[i]));
	return out;
}

std::vector<std::string> shownNames(GatePalette* p) {
	std::vector<std::string> out;
	for (const GatePalette::Gate& g : p->shownGates()) out.push_back(g.name);
	return out;
}

// Every library category, shown in turn, against the core's order.
bool everyCategoryIs(GatePalette* p, int sort, std::string& bad) {
	const std::vector<std::string> titles = p->menuTitles();
	bool ok = true;
	for (int i = 0; i + 1 < (int)titles.size(); i++) {
		p->showCategory(i);
		if (shownNames(p) != coreOrder(titles[i], sort)) { ok = false; bad = titles[i]; }
	}
	p->showCategory(0);
	return ok;
}

bool state(CircuitWindow* w, const char* name) {
	GVariant* s = g_action_group_get_action_state(G_ACTION_GROUP(w->window()), name);
	const bool on = s && g_variant_is_of_type(s, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(s);
	if (s) g_variant_unref(s);
	return on;
}

bool enabled(CircuitWindow* w, const char* name) { return g_action_group_get_action_enabled(G_ACTION_GROUP(w->window()), name); }

// Where a widget is across the window.
bool placeOf(CircuitWindow* w, GtkWidget* x, int& left, int& right) {
	if (!x || !gtk_widget_get_mapped(x)) return false;
	int ox = 0, oy = 0;
	if (!gtk_widget_translate_coordinates(x, GTK_WIDGET(w->window()), 0, 0, &ox, &oy)) return false;
	left = ox;
	right = ox + gtk_widget_get_allocated_width(x);
	return true;
}

// The settings file read back: what was saved is what comes back.
void reread() {
	const int sort = prefs().paletteSort;
	const bool right = prefs().panelRight;
	const std::vector<std::string> order = prefs().paletteCategoryOrder;
	prefs().paletteSort = -1;
	prefs().panelRight = !right;
	prefs().paletteCategoryOrder = { "nothing" };
	prefs().load();
	check(prefs().paletteSort == sort && prefs().panelRight == right && prefs().paletteCategoryOrder == order,
	      "the settings file keeps it (sort " + std::to_string(prefs().paletteSort) + ", " + (prefs().panelRight ? "right" : "left") +
	          ", order [" + list(prefs().paletteCategoryOrder) + "])");
}

void key(GtkWidget* toplevel, guint keyval, guint mods) {
	GdkWindow* gw = toplevel ? gtk_widget_get_window(toplevel) : nullptr;
	if (gw == nullptr) return;
	for (bool press : { true, false }) {
		GdkEvent* e = gdk_event_new(press ? GDK_KEY_PRESS : GDK_KEY_RELEASE);
		e->key.window = GDK_WINDOW(g_object_ref(gw));
		e->key.time = GDK_CURRENT_TIME;
		e->key.state = mods;
		e->key.keyval = keyval;
		GdkKeymapKey* keys = nullptr;
		gint n = 0;
		if (gdk_keymap_get_entries_for_keyval(gdk_keymap_get_for_display(gdk_window_get_display(gw)), keyval, &keys, &n) && n > 0) {
			e->key.hardware_keycode = (guint16)keys[0].keycode;
			e->key.group = (guint8)keys[0].group;
		}
		g_free(keys);
		e->key.string = g_strdup("");
		e->key.length = 0;
		if (GdkSeat* seat = gdk_display_get_default_seat(gdk_window_get_display(gw)))
			if (GdkDevice* k = gdk_seat_get_keyboard(seat)) { gdk_event_set_device(e, k); gdk_event_set_source_device(e, k); }
		gtk_main_do_event(e);
		gdk_event_free(e);
	}
}

// A pointer event on a widget's own window (a drawing area's), at x, y in it.
void pointer(GtkWidget* area, GdkEventType type, double x, double y, guint button, guint mods) {
	GdkWindow* gw = area ? gtk_widget_get_window(area) : nullptr;
	if (!gw) return;
	GdkDevice* dev = nullptr;
	if (GdkSeat* seat = gdk_display_get_default_seat(gdk_window_get_display(gw))) dev = gdk_seat_get_pointer(seat);
	GdkEvent* e = gdk_event_new(type);
	if (type == GDK_MOTION_NOTIFY) {
		e->motion.window = GDK_WINDOW(g_object_ref(gw));
		e->motion.time = GDK_CURRENT_TIME;
		e->motion.x = x;
		e->motion.y = y;
		e->motion.state = mods;
		int ox = 0, oy = 0;
		gdk_window_get_origin(gw, &ox, &oy);
		e->motion.x_root = ox + x;
		e->motion.y_root = oy + y;
	} else {
		e->button.window = GDK_WINDOW(g_object_ref(gw));
		e->button.time = GDK_CURRENT_TIME;
		e->button.x = x;
		e->button.y = y;
		e->button.button = button;
		e->button.state = mods;
		int ox = 0, oy = 0;
		gdk_window_get_origin(gw, &ox, &oy);
		e->button.x_root = ox + x;
		e->button.y_root = oy + y;
	}
	if (dev) { gdk_event_set_device(e, dev); gdk_event_set_source_device(e, dev); }
	gtk_main_do_event(e);
	gdk_event_free(e);
}

// The side panel's edge pulled dx points (right is +), in steps, as a pointer would.
void dragEdge(GtkWidget* grip, double dx) {
	const double x = 3, y = 120;
	pointer(grip, GDK_BUTTON_PRESS, x, y, 1, 0);
	for (int i = 1; i <= 6; i++) pointer(grip, GDK_MOTION_NOTIFY, x + dx * i / 6, y, 0, GDK_BUTTON1_MASK);
	pointer(grip, GDK_BUTTON_RELEASE, x + dx, y, 1, GDK_BUTTON1_MASK);
}

bool mapped(GtkWidget* w) { return w && gtk_widget_get_visible(w) && gtk_widget_get_mapped(w); }

int windowWidth(CircuitWindow* w) { return gtk_widget_get_allocated_width(GTK_WIDGET(w->window())); }

// The width as saved: the settings file read back.
bool widthSaved(int want) {
	prefs().sidePanelWidth = -7;
	prefs().load();
	return prefs().sidePanelWidth == want;
}

std::string labelIn(GtkWidget* w) {
	if (GTK_IS_LABEL(w)) return gtk_label_get_text(GTK_LABEL(w));
	if (!GTK_IS_CONTAINER(w)) return "";
	std::string got;
	GList* kids = gtk_container_get_children(GTK_CONTAINER(w));
	for (GList* k = kids; k && got.empty(); k = k->next) got = labelIn(GTK_WIDGET(k->data));
	g_list_free(kids);
	return got;
}

// The right-click menu on a widget of the panel (the one it opens): its items' names.
std::vector<std::string> menuOn(GtkWidget* area, double x, double y) {
	GList* before = gtk_menu_get_for_attach_widget(area);
	std::vector<GtkWidget*> old;
	for (GList* m = before; m; m = m->next) old.push_back(GTK_WIDGET(m->data));
	pointer(area, GDK_BUTTON_PRESS, x, y, 3, 0);
	pointer(area, GDK_BUTTON_RELEASE, x, y, 3, 0);
	std::vector<std::string> names;
	for (GList* m = gtk_menu_get_for_attach_widget(area); m; m = m->next) {
		if (std::find(old.begin(), old.end(), GTK_WIDGET(m->data)) != old.end()) continue;
		GList* items = gtk_container_get_children(GTK_CONTAINER(m->data));
		for (GList* i = items; i; i = i->next) {
			if (!GTK_IS_MENU_ITEM(i->data) || GTK_IS_SEPARATOR_MENU_ITEM(i->data)) continue;
			const std::string t = labelIn(GTK_WIDGET(i->data));
			if (!t.empty()) names.push_back(t);
		}
		g_list_free(items);
		gtk_menu_shell_deactivate(GTK_MENU_SHELL(m->data));
	}
	return names;
}

GtkWidget* findNamed(GtkWidget* root, const char* name) {
	if (!root) return nullptr;
	if (strcmp(gtk_widget_get_name(root), name) == 0) return root;
	if (!GTK_IS_CONTAINER(root)) return nullptr;
	GList* kids = gtk_container_get_children(GTK_CONTAINER(root));
	GtkWidget* got = nullptr;
	for (GList* k = kids; k && !got; k = k->next) got = findNamed(GTK_WIDGET(k->data), name);
	g_list_free(kids);
	return got;
}

// Settings > Appearance's category list, top to bottom.
std::vector<std::string> settingsList() {
	std::vector<std::string> out;
	GtkWidget* l = findNamed(settings::currentPage(), "category-order");
	if (!l) return out;
	GList* rows = gtk_container_get_children(GTK_CONTAINER(l));
	for (GList* r = rows; r; r = r->next) {
		const char* t = static_cast<const char*>(g_object_get_data(G_OBJECT(r->data), "cl-title"));
		out.push_back(t ? t : "?");
	}
	g_list_free(rows);
	return out;
}

std::string atkName(GtkWidget* w) {
	AtkObject* a = w ? gtk_widget_get_accessible(w) : nullptr;
	const char* n = a ? atk_object_get_name(a) : nullptr;
	return n ? n : "";
}

GtkWidget* buttonLabelled(GtkWidget* root, const char* label) {
	if (!root) return nullptr;
	if (GTK_IS_BUTTON(root) && gtk_button_get_label(GTK_BUTTON(root)) && strcmp(gtk_button_get_label(GTK_BUTTON(root)), label) == 0) return root;
	if (!GTK_IS_CONTAINER(root)) return nullptr;
	GList* kids = gtk_container_get_children(GTK_CONTAINER(root));
	GtkWidget* got = nullptr;
	for (GList* k = kids; k && !got; k = k->next) got = buttonLabelled(GTK_WIDGET(k->data), label);
	g_list_free(kids);
	return got;
}

// Settings' category list from the keyboard and to a screen reader: named, Alt+Up and
// Alt+Down on a row moving it (the keyboard staying on it), Move Up keeping the keyboard
// when it greys. Leaves the order as it found it.
void keyboardChecks() {
	GtkWidget* page = settings::currentPage();
	GtkWidget* sw = settings::window();
	GtkWidget* l = findNamed(page, "category-order");
	GtkWidget* parts = findNamed(page, "palette-parts");
	check(l && atkName(l) == "Categories" && atkName(parts) == "Parts",
	      "to a screen reader: Settings' category list is Categories, the Parts menu Parts (" + atkName(l) + ", " + atkName(parts) + ")");
	if (!l || !sw) return;
	const std::vector<std::string> before = settingsList();
	gtk_window_present(GTK_WINDOW(sw));
	gtk_list_box_select_row(GTK_LIST_BOX(l), gtk_list_box_get_row_at_index(GTK_LIST_BOX(l), 2));
	gtk_widget_grab_focus(GTK_WIDGET(gtk_list_box_get_row_at_index(GTK_LIST_BOX(l), 2)));
	key(sw, GDK_KEY_Up, GDK_MOD1_MASK);
	std::vector<std::string> after = settingsList();
	GtkWidget* f = gtk_window_get_focus(GTK_WINDOW(sw));
	const char* ft = f && GTK_IS_LIST_BOX_ROW(f) ? static_cast<const char*>(g_object_get_data(G_OBJECT(f), "cl-title")) : nullptr;
	check(before.size() > 3 && after.size() == before.size() && after[1] == before[2] && after[2] == before[1] && ft && before[2] == ft,
	      "Alt+Up on a category in Settings moves it up, the keyboard staying on it [" + list(after) + "] (" + (ft ? ft : "focus lost") + ")");
	key(sw, GDK_KEY_Down, GDK_MOD1_MASK);
	check(settingsList() == before, "Alt+Down moves it back [" + list(settingsList()) + "]");
	// Move Up on the second: it's first, Move Up greys, and the keyboard doesn't go nowhere.
	GtkWidget* up = buttonLabelled(page, "Move Up");
	GtkWidget* down = buttonLabelled(page, "Move Down");
	gtk_list_box_select_row(GTK_LIST_BOX(l), gtk_list_box_get_row_at_index(GTK_LIST_BOX(l), 1));
	if (up) gtk_widget_grab_focus(up);
	if (up) gtk_button_clicked(GTK_BUTTON(up));
	f = gtk_window_get_focus(GTK_WINDOW(sw));
	check(up && down && !settingsList().empty() && settingsList()[0] == before[1] && !gtk_widget_is_sensitive(up) && f && f != up,
	      std::string("Move Up to the top: greyed, the keyboard moves on (to ") + (f ? G_OBJECT_TYPE_NAME(f) : "nothing") + ")");
	gtk_list_box_select_row(GTK_LIST_BOX(l), gtk_list_box_get_row_at_index(GTK_LIST_BOX(l), 0));
	if (down) gtk_button_clicked(GTK_BUTTON(down));
	check(settingsList() == before, "and Move Down puts it back [" + list(settingsList()) + "]");
}

gboolean tick(gpointer) {
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (!w || !w->gatePalette()) { check(false, "a window with its side panel"); fflush(stdout); _exit(1); }
	GatePalette* p = w->gatePalette();
	CLDocument* doc = w->document();
	if (g_wait > 0) { g_wait--; return G_SOURCE_CONTINUE; }
	switch (g_step++) {
	case 0: {
		gtk_window_present(w->window());
		const std::vector<std::string> menu = p->menuTitles();
		std::vector<std::string> lib = libraryTitles();
		check(prefs().paletteSort == CL_PALETTE_SORT_DEFAULT && prefs().paletteCategoryOrder.empty() && !prefs().panelRight,
		      "a new install: the library's order, sorted as the library is, on the left");
		check(menu.size() == lib.size() + 1 && std::equal(lib.begin(), lib.end(), menu.begin()) && menu.back() == "My Parts",
		      "the category menu is the library's order, My Parts last [" + list(menu) + "]");
		check(lib.size() >= 3 && orderIsDefault(), format("the library's categories (%d)", (int)lib.size()));
		std::string bad;
		check(everyCategoryIs(p, CL_PALETTE_SORT_DEFAULT, bad), "every category's tiles are the library's order, as before" + (bad.empty() ? "" : " (not " + bad + ")"));
		check(state(w, "palette-sort-default") && !state(w, "palette-sort-name") && !state(w, "palette-sort-inputs") && state(w, "panel-left") &&
		          !state(w, "panel-right"),
		      "Sort by Default Order and Panel on the Left are ticked");
		check(!enabled(w, "palette-category-up") && enabled(w, "palette-category-down") && !enabled(w, "palette-category-reset"),
		      "the first category: Move Up and Reset greyed, Move Down not");
		int pl = 0, pr = 0, cl = 0, cr = 0;
		Canvas* c = w->currentCanvas();
		check(c && placeOf(w, w->sidePanelWidget(), pl, pr) && placeOf(w, c->widget(), cl, cr) && pr <= cl,
		      format("the panel is left of the canvas (panel %d-%d, canvas %d-%d)", pl, pr, cl, cr));
		break;
	}
	case 1: {
		w->runAction("win.palette-sort-name");
		std::string bad;
		check(prefs().paletteSort == CL_PALETTE_SORT_NAME && state(w, "palette-sort-name") && !state(w, "palette-sort-default"),
		      "View > Side Panel > Sort by Name: ticked");
		check(everyCategoryIs(p, CL_PALETTE_SORT_NAME, bad), "by name: every category's tiles in the core's order" + (bad.empty() ? "" : " (not " + bad + ")"));
		p->showCategory(0);
		const std::vector<std::string> basic = shownNames(p);
		check(basic != coreOrder(p->menuTitles()[0], CL_PALETTE_SORT_DEFAULT), "by name, " + p->menuTitles()[0] + " is in another order than the library's");
		w->runAction("win.palette-sort-inputs");
		bad.clear();
		check(prefs().paletteSort == CL_PALETTE_SORT_INPUTS && state(w, "palette-sort-inputs") && !state(w, "palette-sort-name"),
		      "Sort by Number of Inputs: ticked");
		check(everyCategoryIs(p, CL_PALETTE_SORT_INPUTS, bad),
		      "by number of inputs: every category's tiles in the core's order" + (bad.empty() ? "" : " (not " + bad + ")"));
		reread();
		// A search keeps the library's order, whatever the sort.
		p->setSearch("and");
		std::vector<std::string> want;
		for (int ci = 0; ci < cl_library_category_count(); ci++)
			for (int g = 0; g < cl_library_gate_count(ci); g++) {
				const std::string name = cl_library_gate(ci, g);
				std::string cap = cl_library_gate_caption(name.c_str());
				if (cap.empty()) cap = name;
				gchar* lc = g_utf8_strdown(cap.c_str(), -1);
				gchar* ln = g_utf8_strdown(name.c_str(), -1);
				if (strstr(lc, "and") || strstr(ln, "and")) want.push_back(name);
				g_free(lc);
				g_free(ln);
			}
		check(!want.empty() && shownNames(p) == want, format("a search (\"and\") lists the library's order (%d found)", (int)want.size()));
		check(!enabled(w, "palette-category-up") && !enabled(w, "palette-category-down"), "Move Up and Down are greyed while searching");
		p->setSearch("");
		p->showCategory((int)p->menuTitles().size() - 1);
		check(!enabled(w, "palette-category-up") && !enabled(w, "palette-category-down"), "and while My Parts shows");
		w->runAction("win.palette-sort-default");
		bad.clear();
		check(prefs().paletteSort == CL_PALETTE_SORT_DEFAULT && everyCategoryIs(p, CL_PALETTE_SORT_DEFAULT, bad),
		      "Sort by Default Order puts the library's order back");
		break;
	}
	case 2: {
		// The third category, moved up twice: first.
		std::vector<std::string> before = p->menuTitles();
		g_moved = before[2];
		p->showCategory(2);
		check(enabled(w, "palette-category-up") && enabled(w, "palette-category-down"), "a middle category: Move Up and Down ready");
		w->runAction("win.palette-category-up");
		std::vector<std::string> after = p->menuTitles();
		check(after[1] == g_moved && after[2] == before[1] && p->shownIndex() == 1 && p->categoryTitle() == g_moved,
		      "Move Category Up: " + g_moved + " is second, and still shown [" + list(after) + "]");
		check(enabled(w, "palette-category-reset") && !orderIsDefault(), "Reset Category Order is ready");
		reread();
		w->runAction("win.palette-category-up");
		after = p->menuTitles();
		check(after[0] == g_moved && p->shownIndex() == 0 && !enabled(w, "palette-category-up") && after.back() == "My Parts",
		      "again: first, Move Up greyed, My Parts still last [" + list(after) + "]");
		check(titles() == std::vector<std::string>(after.begin(), after.end() - 1) && prefs().paletteCategoryOrder == titles(),
		      "the setting is the menu's order, by title");
		reread();
		// Shift+1 from the canvas: the first as listed now.
		p->showCategory(4);
		if (Canvas* c = w->currentCanvas()) gtk_widget_grab_focus(c->widget());
		key(GTK_WIDGET(w->window()), GDK_KEY_exclam, GDK_SHIFT_MASK);
		check(p->shownIndex() == 0 && p->categoryTitle() == g_moved, "Shift+1 shows " + g_moved + ", the first as listed (" + p->categoryTitle() + ")");
		key(GTK_WIDGET(w->window()), GDK_KEY_at, GDK_SHIFT_MASK);
		check(p->categoryTitle() == p->menuTitles()[1], "Shift+2 the second (" + p->categoryTitle() + ")");
		// Every window takes it: Settings' list too.
		settings::show(w, 1);
		break;
	}
	case 3: {
		const std::vector<std::string> s = settingsList();
		check(s == titles(), "Settings > Appearance lists the categories in the same order [" + list(s) + "]");
		keyboardChecks();
		p->showCategory(0);
		w->runAction("win.palette-category-down");
		check(p->menuTitles()[1] == g_moved && p->shownIndex() == 1, "Move Category Down: second again");
		check(settingsList() == titles(), "and Settings' list follows");
		w->runAction("win.palette-category-reset");
		const std::vector<std::string> lib = libraryTitles();
		const std::vector<std::string> menu = p->menuTitles();
		check(std::equal(lib.begin(), lib.end(), menu.begin()) && prefs().paletteCategoryOrder.empty() && orderIsDefault() &&
		          !enabled(w, "palette-category-reset") && p->categoryTitle() == g_moved,
		      "Reset Category Order: the library's order, nothing kept, " + g_moved + " still shown");
		reread();
		// Up then down again: back in the library's order, so nothing's kept.
		p->showCategory(2);
		w->runAction("win.palette-category-up");
		w->runAction("win.palette-category-down");
		check(prefs().paletteCategoryOrder.empty() && orderIsDefault(), "up and back down: the library's order, nothing kept");
		if (GtkWidget* sw = settings::window()) gtk_widget_destroy(sw);
		// The panel on the right.
		w->runAction("win.panel-right");
		check(prefs().panelRight && state(w, "panel-right") && !state(w, "panel-left"), "Panel on the Right: ticked");
		g_wait = 2;   // laid out
		break;
	}
	case 4: {
		int pl = 0, pr = 0, cl = 0, cr = 0;
		Canvas* c = w->currentCanvas();
		check(c && placeOf(w, w->sidePanelWidget(), pl, pr) && placeOf(w, c->widget(), cl, cr) && pl >= cr,
		      format("the panel is right of the canvas (canvas %d-%d, panel %d-%d)", cl, cr, pl, pr));
		int rl = 0, rr = 0;
		GtkWidget* dock = w->rail() ? w->rail()->dockWidget() : nullptr;
		if (dock && gtk_widget_get_mapped(dock) && placeOf(w, dock, rl, rr)) check(pr <= rl, format("and left of the Actions rail (%d-%d)", rl, rr));
		reread();
		// A right-click: the category button's and the tiles' background.
		const std::vector<std::string> want = { "Sort by Default Order", "Sort by Name", "Sort by Number of Inputs", "All Parts", "NAND Only",
		                                        "NOR Only", "Move Category Up", "Move Category Down", "Reset Category Order", "Panel on the Left",
		                                        "Panel on the Right" };
		check(menuOn(p->pickerWidget(), 20, 10) == want, "right-clicking the category button: the eleven items");
		GtkWidget* t = p->tilesWidget();
		check(menuOn(t, 4, gtk_widget_get_allocated_height(t) - 4) == want, "right-clicking the tiles' background: the same");
		double x = 0, y = 0;
		p->tileCentre(0, x, y);
		check(menuOn(t, x, y) == want, "right-clicking a library tile: the same");
		// A tile dragged onto the canvas, out to the panel's left.
		p->showCategory(0);
		g_gates = cl_document_gate_count(doc, w->currentPage());
		pointer(t, GDK_BUTTON_PRESS, x, y, 1, 0);
		for (int i = 1; i <= 8; i++) pointer(t, GDK_MOTION_NOTIFY, x - i * 40, y + i * 10, 0, GDK_BUTTON1_MASK);
		pointer(t, GDK_BUTTON_RELEASE, x - 320, y + 80, 1, GDK_BUTTON1_MASK);
		break;
	}
	case 5: {
		const int now = cl_document_gate_count(doc, w->currentPage());
		check(now == g_gates + 1 && !w->isFloating(), format("a tile dragged onto the canvas with the panel on the right: placed (%d to %d gates)", g_gates, now));
		// Focus mode hides it, and brings it back on the right.
		w->toggleFocusMode();
		g_wait = 3;
		break;
	}
	case 6:
		w->toggleFocusMode();
		g_wait = 3;
		break;
	case 7: {
		int pl = 0, pr = 0, cl = 0, cr = 0;
		Canvas* c = w->currentCanvas();
		check(c && placeOf(w, w->sidePanelWidget(), pl, pr) && placeOf(w, c->widget(), cl, cr) && pl >= cr,
		      "after focus mode, still on the right");
		w->runAction("win.panel-left");
		g_wait = 2;
		break;
	}
	case 8: {
		int pl = 0, pr = 0, cl = 0, cr = 0;
		Canvas* c = w->currentCanvas();
		check(!prefs().panelRight && state(w, "panel-left") && c && placeOf(w, w->sidePanelWidget(), pl, pr) && placeOf(w, c->widget(), cl, cr) &&
		          pr <= cl,
		      format("Panel on the Left: back left of the canvas (panel %d-%d, canvas %d-%d)", pl, pr, cl, cr));
		reread();
		break;
	}
	// ---- Its edge ----
	// (Places are measured before each check's words: an argument's order isn't fixed.)
	case 9: {
		GtkWidget* g = w->sidePanelGrip();
		g_auto = w->sidePanelShownWidth();
		g_gateSize = prefs().gateSize;
		g_winW = windowWidth(w);
		check(prefs().sidePanelWidth == 0 && g_auto >= CircuitWindow::gateSizePanelWidth() && g_auto <= CircuitWindow::gateSizePanelWidth() + 40,
		      format("a new install: the side panel is the gate size's width (%d asked, %d shown)", CircuitWindow::gateSizePanelWidth(), g_auto));
		int gl = 0, gr = 0, pl = 0, pr = 0;
		const bool placed = mapped(g) && placeOf(w, g, gl, gr) && placeOf(w, w->sidePanelWidget(), pl, pr);
		check(placed && gl <= pr - 1 && gr >= pr + 1, format("its edge is over the line at its right (edge %d-%d, panel %d-%d)", gl, gr, pl, pr));
		check(g && gtk_widget_get_window(g) && gdk_window_get_cursor(gtk_widget_get_window(g)) != nullptr, "with the resize pointer");
		dragEdge(g, 80);
		g_wait = 2;
		break;
	}
	case 10: {
		g_width = g_auto + 80;
		const int set = prefs().sidePanelWidth, shown = w->sidePanelShownWidth(), ww = windowWidth(w);
		check(set == g_width && shown == g_width, format("its edge dragged 80 points right: %d wide (%d shown, %d wanted)", set, shown, g_width));
		check(ww == g_winW, format("the window stays %d wide (%d)", g_winW, ww));
		const bool saved = widthSaved(g_width);
		check(saved, format("the settings file keeps the width (%d read back)", prefs().sidePanelWidth));
		// The gate size changes the tiles, not a dragged panel.
		prefs().gateSize = 72;
		w->prefsChanged();
		g_wait = 2;
		break;
	}
	case 11: {
		const int shown = w->sidePanelShownWidth();
		check(shown == g_width, format("a bigger gate size keeps the dragged width (%d)", shown));
		w->runAction("win.panel-right");
		g_wait = 2;
		break;
	}
	case 12: {
		GtkWidget* g = w->sidePanelGrip();
		int gl = 0, gr = 0, pl = 0, pr = 0;
		const bool placed = mapped(g) && placeOf(w, g, gl, gr) && placeOf(w, w->sidePanelWidget(), pl, pr);
		const int shown = w->sidePanelShownWidth();
		check(shown == g_width && placed && gl <= pl && gr >= pl + 2,
		      format("on the right, the same width (%d), its edge over the line at its left (edge %d-%d, panel %d-%d)", shown, gl, gr, pl, pr));
		dragEdge(g, -40);
		g_wait = 2;
		break;
	}
	case 13: {
		g_width += 40;
		const int set = prefs().sidePanelWidth, shown = w->sidePanelShownWidth();
		check(set == g_width && shown == g_width, format("on the right, dragged 40 points left: 40 wider (%d, %d shown)", set, shown));
		dragEdge(w->sidePanelGrip(), -3000);
		g_wait = 2;
		break;
	}
	case 14: {
		int cl = 0, cr = 0;
		Canvas* c = w->currentCanvas();
		const bool placed = c && placeOf(w, c->widget(), cl, cr);
		const int set = prefs().sidePanelWidth, shown = w->sidePanelShownWidth(), ww = windowWidth(w);
		check(set <= CircuitWindow::kPanelMax && set > g_width && shown == set && ww == g_winW && placed && cr - cl >= CircuitWindow::kCanvasRoom - 60,
		      format("dragged far: as wide as leaves the canvas room (%d wide, canvas %d, window %d)", shown, cr - cl, ww));
		dragEdge(w->sidePanelGrip(), 3000);
		g_wait = 2;
		break;
	}
	case 15: {
		const int least = w->sidePanelNarrowest(), set = prefs().sidePanelWidth, shown = w->sidePanelShownWidth();
		check(least >= CircuitWindow::kPanelMin && set == least && shown == least,
		      format("dragged far the other way: never narrower than 160 or its contents (%d; %d, %d shown)", least, set, shown));
		g_width = least;
		w->runAction("win.split-view");
		g_wait = 3;
		break;
	}
	case 16: {
		GtkWidget* g = w->sidePanelGrip();
		int gl = 0, gr = 0, pl = 0, pr = 0;
		const bool placed = mapped(g) && placeOf(w, g, gl, gr) && placeOf(w, w->sidePanelWidget(), pl, pr);
		check(w->splitOpen() && placed && gl <= pl && gr >= pl + 2, format("in split view, its edge is there (edge %d-%d, panel %d-%d)", gl, gr, pl, pr));
		dragEdge(g, -60);
		g_wait = 2;
		break;
	}
	case 17: {
		g_width += 60;
		const int set = prefs().sidePanelWidth, shown = w->sidePanelShownWidth(), ww = windowWidth(w);
		check(set == g_width && shown == g_width && ww == g_winW,
		      format("in split view, dragged 60 points: %d wide (%d shown, %d wanted), the window as it was (%d)", set, shown, g_width, ww));
		w->runAction("win.split-view");
		w->toggleFocusMode();
		g_wait = 3;
		break;
	}
	case 18:
		check(!mapped(w->sidePanelGrip()), "in focus mode, no edge to drag");
		w->toggleFocusMode();
		g_wait = 3;
		break;
	case 19: {
		GtkWidget* g = w->sidePanelGrip();
		const int shown = w->sidePanelShownWidth();
		check(mapped(g) && shown == g_width, format("after focus mode, the edge and the width (%d) back", shown));
		// A double-click: the gate size's width again.
		pointer(g, GDK_BUTTON_PRESS, 3, 120, 1, 0);
		pointer(g, GDK_BUTTON_RELEASE, 3, 120, 1, GDK_BUTTON1_MASK);
		pointer(g, GDK_2BUTTON_PRESS, 3, 120, 1, 0);
		pointer(g, GDK_BUTTON_RELEASE, 3, 120, 1, GDK_BUTTON1_MASK);
		g_wait = 2;
		break;
	}
	case 20: {
		const int gate = CircuitWindow::gateSizePanelWidth(), set = prefs().sidePanelWidth, shown = w->sidePanelShownWidth();
		check(set == 0 && shown == gate, format("double-clicking its edge: the gate size's width again (%d; %d shown)", gate, shown));
		const bool saved = widthSaved(0);
		check(saved, "and the settings file keeps nothing");
		prefs().gateSize = g_gateSize;
		w->prefsChanged();
		w->runAction("win.panel-left");
		g_wait = 2;
		break;
	}
	case 21: {
		const int shown = w->sidePanelShownWidth();
		check(shown == g_auto && !prefs().panelRight, format("and it follows the gate size again (%d at %d, %d before)", shown, prefs().gateSize, g_auto));
		break;
	}
	default:
		if (g_failures) printf("side panel check: %d of %d failed\n", g_failures, g_passes + g_failures);
		else printf("side panel check: all passed (%d)\n", g_passes);
		fflush(stdout);
		fflush(stderr);
		_exit(g_failures ? 1 : 0);
	}
	return G_SOURCE_CONTINUE;
}

}  // namespace

void startCheck() {
	g_timeout_add(400, [](gpointer d) -> gboolean { return guarded("the side panel check", [&] { return tick(d); }); }, nullptr);
}

}  // namespace sidepanel
