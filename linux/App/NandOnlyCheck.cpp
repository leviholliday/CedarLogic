// --nand-only-check (Palette.h): View > Side Panel > NAND Only and NOR Only
// in a window, through its menu actions, the window's own key and pointer
// events, and the settings file. Every part by default, the panel as it
// always was; NAND only: three categories and My Parts, the eight gates, a
// hidden category giving way to the first shown, Shift+1 and Shift+2 going
// by the list shown, the search and Add a Gate finding NAND but not AND, Move
// Category greyed, the items ticked, the right-click menu, Settings >
// Appearance's Parts, the note over the panel and its Show All Parts
// clicked; the setting saved and read back; NOR only offering NOR, not
// NAND; and the settings file keeping a newer copy's keys. Settings of its
// own in a temporary folder (main.cpp). Exits with the result.

#include "Palette.h"
#include "Canvas.h"
#include "Settings.h"
#include "Welcome.h"
#include "Window.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace sidepanel {

namespace {

int g_step = 0, g_failures = 0, g_passes = 0, g_wait = 0;
std::string g_hidden;   // a library category NAND only hides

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

std::vector<std::string> shownNames(GatePalette* p) {
	std::vector<std::string> out;
	for (const GatePalette::Gate& g : p->shownGates()) out.push_back(g.name);
	return out;
}

// Every gate the library categories show, each shown in turn (My Parts left out).
std::vector<std::string> everyShown(GatePalette* p) {
	std::vector<std::string> out;
	const std::vector<std::string> titles = p->menuTitles();
	for (int i = 0; i + 1 < (int)titles.size(); i++) {
		p->showCategory(i);
		for (const std::string& n : shownNames(p)) out.push_back(n);
	}
	return out;
}

// Each library category's tiles as the core sorts them with every part, as before.
bool unchanged(GatePalette* p) {
	const std::vector<std::string> titles = p->menuTitles();
	if (titles.size() != libraryTitles().size() + 1) return false;
	for (int i = 0; i + 1 < (int)titles.size(); i++) {
		int c = -1;
		for (int k = 0; k < cl_library_category_count(); k++)
			if (titles[i] == cl_library_category_title(k)) c = k;
		if (c < 0) return false;
		const int n = cl_library_gate_count(c);
		std::vector<int> order((size_t)std::max(1, n), -1);
		const int got = cl_library_gate_order(c, prefs().paletteSort, order.data(), n);
		std::vector<std::string> want;
		for (int g = 0; g < got && g < n; g++) want.push_back(cl_library_gate(c, order[g]));
		p->showCategory(i);
		if (shownNames(p) != want) return false;
	}
	return true;
}

bool has(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

bool state(CircuitWindow* w, const char* name) {
	GVariant* s = g_action_group_get_action_state(G_ACTION_GROUP(w->window()), name);
	const bool on = s && g_variant_is_of_type(s, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(s);
	if (s) g_variant_unref(s);
	return on;
}

bool enabled(CircuitWindow* w, const char* name) { return g_action_group_get_action_enabled(G_ACTION_GROUP(w->window()), name); }

// The settings file read back: what was saved comes back.
void reread(int want) {
	prefs().paletteParts = -1;
	prefs().load();
	check(prefs().paletteParts == want, format("the settings file keeps it (paletteParts %d, wanted %d)", prefs().paletteParts, want));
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

// A button event on a widget's own window (a drawing area's), at x, y in it.
void button(GtkWidget* area, GdkEventType type, double x, double y, guint which) {
	GdkWindow* gw = area ? gtk_widget_get_window(area) : nullptr;
	if (!gw) return;
	GdkEvent* e = gdk_event_new(type);
	e->button.window = GDK_WINDOW(g_object_ref(gw));
	e->button.time = GDK_CURRENT_TIME;
	e->button.x = x;
	e->button.y = y;
	e->button.button = which;
	int ox = 0, oy = 0;
	gdk_window_get_origin(gw, &ox, &oy);
	e->button.x_root = ox + x;
	e->button.y_root = oy + y;
	if (GdkSeat* seat = gdk_display_get_default_seat(gdk_window_get_display(gw)))
		if (GdkDevice* d = gdk_seat_get_pointer(seat)) { gdk_event_set_device(e, d); gdk_event_set_source_device(e, d); }
	gtk_main_do_event(e);
	gdk_event_free(e);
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

// The right-click menu on a widget of the panel: its items' names.
std::vector<std::string> menuOn(GtkWidget* area, double x, double y) {
	std::vector<GtkWidget*> old;
	for (GList* m = gtk_menu_get_for_attach_widget(area); m; m = m->next) old.push_back(GTK_WIDGET(m->data));
	button(area, GDK_BUTTON_PRESS, x, y, 3);
	button(area, GDK_BUTTON_RELEASE, x, y, 3);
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

int topOf(CircuitWindow* w, GtkWidget* x) {
	int ox = 0, oy = -1;
	if (x && gtk_widget_get_mapped(x)) gtk_widget_translate_coordinates(x, GTK_WIDGET(w->window()), 0, 0, &ox, &oy);
	return oy;
}

const std::vector<std::string> kNand = { "BA_NAND2", "BA_NAND3", "BA_NAND4", "AA_TOGGLE", "BB_CLOCK", "CC_PULSE", "GA_LED", "AA_LABEL" };
const std::vector<std::string> kShown = { "Basic Gates", "Input and Output", "Text", "My Parts" };

bool sameSet(std::vector<std::string> a, std::vector<std::string> b) {
	std::sort(a.begin(), a.end());
	std::sort(b.begin(), b.end());
	return a == b;
}

gboolean tick(gpointer) {
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (!w || !w->gatePalette()) { check(false, "a window with its side panel"); fflush(stdout); _exit(1); }
	GatePalette* p = w->gatePalette();
	if (g_wait > 0) { g_wait--; return G_SOURCE_CONTINUE; }
	switch (g_step++) {
	case 0: {
		gtk_window_present(w->window());
		// Every part: as it always was.
		check(prefs().paletteParts == CL_PALETTE_PARTS_ALL, "a new install: every part");
		check(!p->noteShown(), "no note over the panel");
		const std::vector<std::string> menu = p->menuTitles(), lib = libraryTitles();
		check(menu.size() == lib.size() + 1 && std::equal(lib.begin(), lib.end(), menu.begin()) && menu.back() == "My Parts",
		      "every category in the menu [" + list(menu) + "]");
		check(unchanged(p), "every category's tiles as before");
		check(state(w, "palette-parts-all") && !state(w, "palette-parts-nand") && !state(w, "palette-parts-nor"), "All Parts is ticked");
		p->setSearch("and");
		check(has(shownNames(p), "AA_AND2") && has(shownNames(p), "BA_NAND2"), "a search (\"and\") finds AND and NAND");
		p->setSearch("");
		check(offered("AA_AND2") && offered("BA_NAND2") && offered("BE_NOR2"), "Add a Gate offers AND, NAND and NOR");
		// A category NAND only hides, shown when it's turned on.
		for (int i = 0; i + 1 < (int)menu.size(); i++)
			if (!has(kShown, menu[i])) { g_hidden = menu[i]; p->showCategory(i); }
		check(!g_hidden.empty() && p->categoryTitle() == g_hidden, "showing " + g_hidden + ", which NAND only hides");
		w->runAction("win.palette-parts-nand");
		g_wait = 1;   // the note laid out
		break;
	}
	case 1: {
		check(prefs().paletteParts == CL_PALETTE_PARTS_NAND && state(w, "palette-parts-nand") && !state(w, "palette-parts-all"),
		      "View > Side Panel > NAND Only: ticked");
		check(p->categoryTitle() == "Basic Gates" && p->shownIndex() == 0,
		      g_hidden + " hidden: the first category shown instead (" + p->categoryTitle() + ")");
		check(p->menuTitles() == kShown, "the menu: Basic Gates, Input and Output, Text, My Parts [" + list(p->menuTitles()) + "]");
		const std::vector<std::string> all = everyShown(p);
		check(all.size() == 8 && sameSet(all, kNand), "the eight gates: NAND (2, 3, 4 inputs), toggle, clock, pulse, LED, label [" + list(all) + "]");
		// Move Category: greyed, and not done if asked.
		p->showCategory(1);
		check(!enabled(w, "palette-category-up") && !enabled(w, "palette-category-down"), "Move Category Up and Down greyed");
		check(!moveCategory("Input and Output", -1) && prefs().paletteCategoryOrder.empty(), "and a move does nothing");
		// The search and Add a Gate.
		p->setSearch("and");
		check(has(shownNames(p), "BA_NAND2") && !has(shownNames(p), "AA_AND2"), "a search (\"and\") finds NAND, not AND [" + list(shownNames(p)) + "]");
		p->setSearch("nor");
		check(shownNames(p).empty(), "a search (\"nor\") finds nothing");
		p->setSearch("");
		check(!offered("AA_AND2") && offered("BA_NAND2") && offered("AA_TOGGLE") && !offered("BE_NOR2"), "Add a Gate: NAND and the switch, not AND or NOR");
		// Shift+1 and Shift+2 go by the list shown.
		if (Canvas* c = w->currentCanvas()) gtk_widget_grab_focus(c->widget());
		key(GTK_WIDGET(w->window()), GDK_KEY_at, GDK_SHIFT_MASK);
		check(p->categoryTitle() == "Input and Output", "Shift+2 shows Input and Output (" + p->categoryTitle() + ")");
		key(GTK_WIDGET(w->window()), GDK_KEY_exclam, GDK_SHIFT_MASK);
		check(p->categoryTitle() == "Basic Gates", "Shift+1 shows Basic Gates (" + p->categoryTitle() + ")");
		w->showPaletteCategory(3);
		w->showPaletteCategory(9);
		check(p->categoryTitle() == "Basic Gates", "Shift+4 and Shift+0, past the three listed, do nothing (not My Parts: " + p->categoryTitle() + ")");
		// The note, over the category button.
		GtkWidget* note = p->noteWidget();
		const int noteTop = topOf(w, note), pickTop = topOf(w, p->pickerWidget());
		check(p->noteShown() && note && gtk_widget_get_allocated_height(note) > 30 && noteTop >= 0 && noteTop < pickTop,
		      format("the note shows over the category button (%d high, at %d; the button at %d)", note ? gtk_widget_get_allocated_height(note) : 0,
		             noteTop, pickTop));
		// The right-click menu has the Parts items.
		const std::vector<std::string> want = { "Sort by Default Order", "Sort by Name", "Sort by Number of Inputs", "All Parts", "NAND Only", "NOR Only",
		                                        "Move Category Up", "Move Category Down", "Reset Category Order", "Panel on the Left",
		                                        "Panel on the Right" };
		const std::vector<std::string> got = menuOn(p->pickerWidget(), 20, 10);
		check(got == want, "right-clicking the category button: the Parts items after the sorts [" + list(got) + "]");
		reread(CL_PALETTE_PARTS_NAND);
		p->showCategory(1);   // Input and Output, kept when every part is back
		settings::show(w, 1);
		break;
	}
	case 2: {
		GtkWidget* combo = findNamed(settings::currentPage(), "palette-parts");
		check(combo && GTK_IS_COMBO_BOX(combo) && gtk_combo_box_get_active(GTK_COMBO_BOX(combo)) == CL_PALETTE_PARTS_NAND,
		      "Settings > Appearance > Parts says NAND only");
		if (GtkWidget* sw = settings::window()) gtk_widget_destroy(sw);
		// Show All Parts, clicked.
		double x = 0, y = 0;
		check(p->noteLinkCentre(x, y), format("Show All Parts is on the note (at %.0f, %.0f)", x, y));
		button(p->noteWidget(), GDK_BUTTON_PRESS, x, y, 1);
		button(p->noteWidget(), GDK_BUTTON_RELEASE, x, y, 1);
		g_wait = 1;
		break;
	}
	case 3: {
		check(prefs().paletteParts == CL_PALETTE_PARTS_ALL && state(w, "palette-parts-all") && !p->noteShown(),
		      "Show All Parts: every part, ticked, the note gone");
		const std::vector<std::string> lib = libraryTitles(), menu = p->menuTitles();
		check(menu.size() == lib.size() + 1 && std::equal(lib.begin(), lib.end(), menu.begin()), "every category back in the menu");
		check(p->categoryTitle() == "Input and Output", "the category shown stays (" + p->categoryTitle() + ")");
		reread(CL_PALETTE_PARTS_ALL);
		// NOR only.
		w->runAction("win.palette-parts-nor");
		check(prefs().paletteParts == CL_PALETTE_PARTS_NOR && state(w, "palette-parts-nor") && p->noteShown(), "NOR Only: ticked, the note shows");
		const std::vector<std::string> all = everyShown(p);
		check(all.size() == 8 && has(all, "BE_NOR2") && has(all, "BE_NOR4") && !has(all, "BA_NAND2") && !has(all, "AA_AND2"),
		      "NOR only offers NOR, not NAND [" + list(all) + "]");
		check(offered("BE_NOR2") && !offered("BA_NAND2"), "Add a Gate: NOR, not NAND");
		reread(CL_PALETTE_PARTS_NOR);
		// The note from the keyboard and to a screen reader: Show All Parts, a button
		// Tab reaches, the note its description; Enter on it, the keyboard going on to the search.
		GtkWidget* note = p->noteWidget();
		AtkObject* a = note ? gtk_widget_get_accessible(note) : nullptr;
		const std::string name = a && atk_object_get_name(a) ? atk_object_get_name(a) : "";
		const std::string desc = a && atk_object_get_description(a) ? atk_object_get_description(a) : "";
		check(a && atk_object_get_role(a) == ATK_ROLE_PUSH_BUTTON && name == "Show All Parts" && desc.rfind("NOR only is on. Build other gates from NOR", 0) == 0,
		      "to a screen reader the note is a Show All Parts button, saying what it means (" + name + ": " + desc + ")");
		check(note && gtk_widget_get_can_focus(note), "the keyboard reaches Show All Parts (it takes focus)");
		if (note) gtk_widget_grab_focus(note);
		check(note && gtk_widget_has_focus(note), "Show All Parts has the keyboard");
		key(GTK_WIDGET(w->window()), GDK_KEY_Return, 0);
		GtkWidget* now = gtk_window_get_focus(w->window());
		check(prefs().paletteParts == CL_PALETTE_PARTS_ALL && !p->noteShown() && now && GTK_IS_ENTRY(now),
		      std::string("Enter on Show All Parts: every part, the keyboard in the panel's search (") + (now ? G_OBJECT_TYPE_NAME(now) : "nowhere") + ")");
		if (prefs().paletteParts != CL_PALETTE_PARTS_ALL) w->runAction("win.palette-parts-all");
		check(prefs().paletteParts == CL_PALETTE_PARTS_ALL && !p->noteShown() && unchanged(p), "All Parts: the panel as it was");
		reread(CL_PALETTE_PARTS_ALL);
		// The Guided Tour adds an AND gate: all parts while it runs, said on
		// its first card, and NOR only back when it ends (a choice made during it kept).
		w->runAction("win.palette-parts-nor");
		welcome::startTour(w);
		const std::string first = welcome::tourStepText(0);
		check(welcome::tourActive() && prefs().paletteParts == CL_PALETTE_PARTS_ALL && prefs().paletteTourParts == CL_PALETTE_PARTS_NOR &&
		          !p->noteShown() && offered("AA_AND2"),
		      "Guided Tour with NOR only on: all parts while it runs");
		check(first.find("all parts for the tour; NOR Only comes back after") != std::string::npos, "and its first card says so: " + first);
		welcome::endTourNow();
		check(!welcome::tourActive() && prefs().paletteParts == CL_PALETTE_PARTS_NOR && prefs().paletteTourParts == 0 && p->noteShown(),
		      "closed: NOR only back");
		reread(CL_PALETTE_PARTS_NOR);
		welcome::startTour(w);
		w->runAction("win.palette-parts-nand");
		welcome::endTourNow();
		check(prefs().paletteParts == CL_PALETTE_PARTS_NAND, "NAND only picked during it: kept");
		// Started again after NAND only was picked during it: all parts again,
		// NAND only back at the end.
		w->runAction("win.palette-parts-nor");
		welcome::startTour(w);
		w->runAction("win.palette-parts-nand");
		welcome::startTour(w);
		check(welcome::tourActive() && prefs().paletteParts == CL_PALETTE_PARTS_ALL && offered("AA_AND2"),
		      "started again with NAND only picked during it: all parts again");
		welcome::endTourNow();
		check(prefs().paletteParts == CL_PALETTE_PARTS_NAND && prefs().paletteTourParts == 0, "and NAND only back after");
		w->runAction("win.palette-parts-all");
		welcome::startTour(w);
		check(prefs().paletteTourParts == 0 && welcome::tourStepText(0).find("for the tour") == std::string::npos,
		      "with all parts on: nothing changed, nothing said");
		welcome::endTourNow();
		check(prefs().paletteParts == CL_PALETTE_PARTS_ALL, "and all parts after it");
		reread(CL_PALETTE_PARTS_ALL);
		break;
	}
	case 4: {
		// The settings file keeps a newer copy's keys (Prefs::saveTo), and
		// moves one set of wire colours once (wireColorsMoved).
		gchar* fp = g_build_filename(g_get_user_config_dir(), "CedarLogic", "native.ini", nullptr);
		const std::string f = fp;
		g_free(fp);
		auto read = [&] {
			gchar* t = nullptr;
			std::string text = "\n";
			if (g_file_get_contents(f.c_str(), &t, nullptr, nullptr)) text += t;
			g_free(t);
			return text;
		};
		auto count = [](const std::string& text, const std::string& line) {
			int n = 0;
			for (size_t at = text.find(line); at != std::string::npos; at = text.find(line, at + 1)) n++;
			return n;
		};
		const std::string before = read().substr(1);
		g_file_set_contents(f.c_str(),
		                    "[CedarLogic]\nthemeMode=1\nfutureSetting=on, a=b\nshowGrid=false\npaletteWidth=300\nactionsMode=1\n"
		                    "introEveryLaunch=true\nfeedbackInstallId=old\nwireColors=FF0000,,00AA44,,\n[Future]\nthing=1\n",
		                    -1, nullptr);
		Prefs p;
		p.load();
		p.saveTo(f);
		std::string t = read();
		check(count(t, "\nfutureSetting=on, a=b\n") == 1 && count(t, "\n[Future]\nthing=1\n") == 1,
		      "a key (and a group) this copy doesn't know is kept by a save, as it was");
		check(count(t, "\nshowGrid=") == 1 && t.find("\nshowGrid=false\n") != std::string::npos && count(t, "\nthemeMode=1\n") == 1,
		      "  a key it knows is written once, with its value");
		check(t.find("\npaletteWidth=") == std::string::npos && t.find("\nactionsMode=") == std::string::npos &&
		          t.find("\nintroEveryLaunch=") == std::string::npos && t.find("\nwireColors=") == std::string::npos,
		      "  retired keys (paletteWidth, actionsMode, introEveryLaunch, wireColors) go");
		check(p.wireColorsLight == "FF0000,,00AA44,," && p.wireColorsDark.empty() && t.find("\nwireColorsMoved=true\n") != std::string::npos,
		      "  one set of wire colours moved to light (the theme on), and marked moved (" + p.wireColorsLight + " / " + p.wireColorsDark + ")");
		p.feedbackInstallId.clear();
		p.saveTo(f);
		t = read();
		check(count(t, "\nfutureSetting=") == 1 && t.find("\nfeedbackInstallId=") == std::string::npos,
		      "  saved again: still there once, and a key it writes only sometimes goes when it leaves it out");
		g_file_set_contents(f.c_str(), "[CedarLogic]\nthemeMode=1\nwireColorsMoved=true\nwireColors=FF0000,,00AA44,,\n", -1, nullptr);
		Prefs reset;
		reset.load();
		check(reset.wireColorsLight.empty() && reset.wireColorsDark.empty(), "  once moved, the old set isn't moved again (reset to defaults stays)");
		g_file_set_contents(f.c_str(), before.c_str(), -1, nullptr);
		break;
	}
	default:
		if (g_failures) printf("nand only check: %d of %d failed\n", g_failures, g_passes + g_failures);
		else printf("nand only check: all passed (%d)\n", g_passes);
		fflush(stdout);
		fflush(stderr);
		_exit(g_failures ? 1 : 0);
	}
	return G_SOURCE_CONTINUE;
}

}  // namespace

void startNandOnlyCheck() {
	g_timeout_add(400, [](gpointer d) -> gboolean { return guarded("the NAND only check", [&] { return tick(d); }); }, nullptr);
}

}  // namespace sidepanel
