// Part colours (see PartColors.h).

#include "PartColors.h"
#include "Window.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>

namespace partcolors {

namespace {

int byte(double v) { return (int)std::lround(std::min(1.0, std::max(0.0, v)) * 255); }

// A small round swatch for a menu item, kept for the app's life (one per colour).
GIcon* swatchIcon(double r, double g, double b) {
	static std::map<int, GdkPixbuf*> made;
	const int key = (byte(r) << 16) | (byte(g) << 8) | byte(b);
	auto it = made.find(key);
	if (it != made.end()) return G_ICON(it->second);
	const int size = 16;
	cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
	cairo_t* cr = cairo_create(s);
	cairo_arc(cr, size / 2.0, size / 2.0, size / 2.0 - 1.5, 0, 2 * M_PI);
	cairo_set_source_rgb(cr, r, g, b);
	cairo_fill_preserve(cr);
	cairo_set_source_rgba(cr, 0, 0, 0, 0.25);
	cairo_set_line_width(cr, 1);
	cairo_stroke(cr);
	cairo_destroy(cr);
	GdkPixbuf* p = gdk_pixbuf_get_from_surface(s, 0, 0, size, size);
	cairo_surface_destroy(s);
	made[key] = p;
	return G_ICON(p);
}

GSimpleAction* action(CircuitWindow* w, const char* name) {
	GAction* a = g_action_map_lookup_action(G_ACTION_MAP(w->window()), name);
	return a ? G_SIMPLE_ACTION(a) : nullptr;
}

// The gate Apply to All works from: the one selected part.
long applyAllGate(CircuitWindow* w) { return cl_edit_single_gate(w->document(), w->currentPage()); }

struct Custom { CircuitWindow* w; };

// Custom…: after the menu has gone (the chooser runs its own loop).
gboolean customCb(gpointer data) {
	Custom* c = static_cast<Custom*>(data);
	CircuitWindow* w = c->w;
	delete c;
	std::vector<CircuitWindow*>& all = circuitWindows();
	if (std::find(all.begin(), all.end(), w) == all.end()) return G_SOURCE_REMOVE;
	double r = 0.5, g = 0.5, b = 0.5;
	cl_edit_selection_color(w->document(), w->currentPage(), &r, &g, &b);
	if (chooseCustom(w->window(), r, g, b)) w->colorSelection(true, r, g, b);
	return G_SOURCE_REMOVE;
}

void colorCb(GSimpleAction*, GVariant* v, gpointer data) {
	CircuitWindow* w = static_cast<CircuitWindow*>(data);
	const std::string choice = v ? g_variant_get_string(v, nullptr) : "";
	guarded("colouring parts", [&] {
		if (!w->canEdit()) { w->lockNudge(); return; }
		if (choice == "default") {
			w->colorSelection(false, 0, 0, 0);
		} else if (choice == "custom") {
			g_idle_add(customCb, new Custom{ w });
		} else if (!choice.empty() && choice[0] >= '0' && choice[0] <= '9') {
			double r, g, b;
			cl_part_color(atoi(choice.c_str()), &r, &g, &b);
			w->colorSelection(true, r, g, b);
		}
	});
}

void colorAllCb(GSimpleAction*, GVariant*, gpointer data) {
	CircuitWindow* w = static_cast<CircuitWindow*>(data);
	guarded("colouring parts", [&] {
		if (!w->canEdit()) { w->lockNudge(); return; }
		w->colorAllOfType(applyAllGate(w));
	});
}

// The menu bar's Apply to All says which parts, for the window in front.
void relabelAll(GMenuModel* model, const char* label) {
	for (int i = 0; i < g_menu_model_get_n_items(model); i++) {
		gchar* a = nullptr;
		if (G_IS_MENU(model) && g_menu_model_get_item_attribute(model, i, G_MENU_ATTRIBUTE_ACTION, "s", &a) && a &&
		    std::strcmp(a, "win.part-color-all") == 0) {
			gchar* now = nullptr;
			g_menu_model_get_item_attribute(model, i, G_MENU_ATTRIBUTE_LABEL, "s", &now);
			if (!now || std::strcmp(now, label) != 0) {
				GMenuItem* item = g_menu_item_new_from_model(model, i);
				g_menu_item_set_label(item, label);
				g_menu_remove(G_MENU(model), i);
				g_menu_insert_item(G_MENU(model), i, item);
				g_object_unref(item);
			}
			g_free(now);
		}
		g_free(a);
		GMenuLinkIter* links = g_menu_model_iterate_item_links(model, i);
		GMenuModel* sub = nullptr;
		while (g_menu_link_iter_get_next(links, nullptr, &sub)) {
			relabelAll(sub, label);
			g_object_unref(sub);
		}
		g_object_unref(links);
	}
}

}  // namespace

std::string choiceOf(bool own, double r, double g, double b) {
	if (!own) return "default";
	for (int i = 0; i < cl_part_color_count(); i++) {
		double pr, pg, pb;
		cl_part_color(i, &pr, &pg, &pb);
		if (byte(pr) == byte(r) && byte(pg) == byte(g) && byte(pb) == byte(b)) return format("%d", i);
	}
	return "custom";
}

std::string selectionChoice(CLDocument* doc, int page) {
	double r = 0, g = 0, b = 0;
	switch (cl_edit_selection_color(doc, page, &r, &g, &b)) {
	case CL_COLOR_DEFAULT: return "default";
	case CL_COLOR_OWN: return choiceOf(true, r, g, b);
	case CL_COLOR_MIXED: return "mixed";
	default: return "none";
	}
}

std::string applyAllTitle(CLDocument* doc, int page, long gate) {
	if (gate < 0 || cl_document_count_same_type(doc, page, gate) < 2) return "";
	const char* caption = cl_gate_caption(doc, gate);
	return std::string("Apply to All ") + (caption && *caption ? caption : "These") + " Parts";
}

void addActions(CircuitWindow* w) {
	GSimpleAction* a = g_simple_action_new_stateful("part-color", G_VARIANT_TYPE_STRING, g_variant_new_string("none"));
	g_signal_connect(a, "activate", G_CALLBACK(colorCb), w);
	g_action_map_add_action(G_ACTION_MAP(w->window()), G_ACTION(a));
	g_object_unref(a);
	a = g_simple_action_new("part-color-all", nullptr);
	g_signal_connect(a, "activate", G_CALLBACK(colorAllCb), w);
	g_action_map_add_action(G_ACTION_MAP(w->window()), G_ACTION(a));
	g_object_unref(a);
}

void update(CircuitWindow* w) {
	CLDocument* doc = w->document();
	const int page = w->currentPage();
	const std::string choice = selectionChoice(doc, page);
	if (GSimpleAction* a = action(w, "part-color")) {
		GVariant* s = g_action_get_state(G_ACTION(a));
		if (!s || choice != g_variant_get_string(s, nullptr)) g_simple_action_set_state(a, g_variant_new_string(choice.c_str()));
		if (s) g_variant_unref(s);
		g_simple_action_set_enabled(a, w->canEdit() && choice != "none");
	}
	const std::string all = applyAllTitle(doc, page, applyAllGate(w));
	if (GSimpleAction* a = action(w, "part-color-all")) g_simple_action_set_enabled(a, w->canEdit() && !all.empty());
	if (GMenuModel* bar = appMenubar())
		if (!all.empty() && (gtk_window_is_active(w->window()) || circuitWindows().size() == 1)) relabelAll(bar, all.c_str());
}

void fillMenu(GMenu* menu, const std::string& applyAll) {
	GMenu* s = g_menu_new();
	GMenuItem* item = g_menu_item_new("_Default", nullptr);
	g_menu_item_set_action_and_target_value(item, "win.part-color", g_variant_new_string("default"));
	g_menu_append_item(s, item);
	g_object_unref(item);
	for (int i = 0; i < cl_part_color_count(); i++) {
		double r, g, b;
		const char* name = cl_part_color(i, &r, &g, &b);
		item = g_menu_item_new(name, nullptr);
		g_menu_item_set_action_and_target_value(item, "win.part-color", g_variant_new_string(format("%d", i).c_str()));
		g_menu_item_set_icon(item, swatchIcon(r, g, b));
		g_menu_append_item(s, item);
		g_object_unref(item);
	}
	item = g_menu_item_new("_Custom…", nullptr);
	g_menu_item_set_action_and_target_value(item, "win.part-color", g_variant_new_string("custom"));
	g_menu_append_item(s, item);
	g_object_unref(item);
	g_menu_append_section(menu, nullptr, G_MENU_MODEL(s));
	g_object_unref(s);
	if (applyAll.empty()) return;
	s = g_menu_new();
	item = g_menu_item_new(applyAll.c_str(), "win.part-color-all");
	g_menu_item_set_attribute(item, "hidden-when", "s", "action-disabled");
	g_menu_append_item(s, item);
	g_object_unref(item);
	g_menu_append_section(menu, nullptr, G_MENU_MODEL(s));
	g_object_unref(s);
}

bool chooseCustom(GtkWindow* parent, double& r, double& g, double& b) {
	GtkWidget* d = gtk_color_chooser_dialog_new("Part Colour", parent);
	gtk_window_set_modal(GTK_WINDOW(d), TRUE);
	gtk_window_set_destroy_with_parent(GTK_WINDOW(d), TRUE);
	gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(d), FALSE);
	GdkRGBA c = { r, g, b, 1 };
	gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(d), &c);
	const bool ok = gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK;
	if (ok) {
		gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(d), &c);
		r = c.red;
		g = c.green;
		b = c.blue;
	}
	gtk_widget_destroy(d);
	return ok;
}

}  // namespace partcolors

// ---- The window's side ---------------------------------------------------------------

void CircuitWindow::colorSelection(bool own, double r, double g, double b) {
	if (!canEdit()) { lockNudge(); return; }
	const int n = cl_edit_color_selection(doc, currentPage(), own, r, g, b);
	if (n <= 0) return;
	edited();
	const std::string parts = n == 1 ? std::string("1 part") : format("%d parts", n);
	note(own ? "Coloured " + parts + "." : "Put " + parts + " back to the default colour.");
}

void CircuitWindow::colorAllOfType(long gate) {
	if (!canEdit()) { lockNudge(); return; }
	if (gate < 0) return;
	double r = 0, g = 0, b = 0;
	const bool own = cl_gate_color(doc, gate, &r, &g, &b);
	const int n = cl_edit_color_same_type(doc, currentPage(), gate, own, r, g, b);
	if (n > 0) edited();
	const int all = cl_document_count_same_type(doc, currentPage(), gate);
	const char* caption = cl_gate_caption(doc, gate);
	note(n <= 0 ? format("Every %s part already has that colour.", caption ? caption : "")
	            : format("All %d %s parts have that colour now.", all, caption ? caption : ""));
}
