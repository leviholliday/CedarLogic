// Help > Search Commands… (see CommandSearch.h).

#include "CommandSearch.h"
#include "Actions.h"
#include "CommandMatch.h"
#include "Sheet.h"
#include "Shortcuts.h"
#include "Window.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>

GMenuModel* appMenubar();   // main.cpp

namespace cmdsearch {

namespace {

// As its menu item does: the action, with the item's value if it has one.
void activate(CircuitWindow* w, const std::string& action, const std::string& target) {
	if (target.empty()) { w->runAction(action.c_str()); return; }
	const size_t dot = action.find('.');
	const std::string bare = dot == std::string::npos ? action : action.substr(dot + 1);
	GActionGroup* g = action.compare(0, 4, "app.") == 0 ? G_ACTION_GROUP(w->application()) : G_ACTION_GROUP(w->window());
	// g_variant_parse gives a reference of our own (not a floating one), which
	// activating doesn't take: let go of it however it went.
	GVariant* v = g_variant_parse(nullptr, target.c_str(), nullptr, nullptr, nullptr);
	if (g && v && g_action_group_has_action(g, bare.c_str())) g_action_group_activate_action(g, bare.c_str(), v);
	if (v) g_variant_unref(v);
}

const char* const kArrow = " \u25B8 ";

// "Save _As" -> "Save As" ("__" is a real _).
std::string withoutMnemonic(const char* s) {
	std::string out;
	for (const char* p = s ? s : ""; *p; p++) {
		if (*p == '_') {
			if (p[1] == '_') { out += '_'; p++; }
			continue;
		}
		out += *p;
	}
	return out;
}

std::string stringAttribute(GMenuModel* m, int i, const char* name) {
	gchar* v = nullptr;
	std::string out;
	if (g_menu_model_get_item_attribute(m, i, name, "s", &v) && v) out = v;
	g_free(v);
	return out;
}

bool stateOn(CircuitWindow* w, const std::string& action, const std::string& target) {
	const bool onApp = action.compare(0, 4, "app.") == 0;
	const size_t dot = action.find('.');
	const std::string bare = dot == std::string::npos ? action : action.substr(dot + 1);
	GActionGroup* g = onApp ? G_ACTION_GROUP(w->application()) : G_ACTION_GROUP(w->window());
	if (!g || !g_action_group_has_action(g, bare.c_str())) return false;
	GVariant* s = g_action_group_get_action_state(g, bare.c_str());
	bool on = false;
	if (s && target.empty()) on = g_variant_is_of_type(s, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(s);
	else if (s) {   // a radio item: ticked when the action's state is its value
		gchar* now = g_variant_print(s, FALSE);
		on = target == now;
		g_free(now);
	}
	if (s) g_variant_unref(s);
	return on;
}

std::string idFor(const std::string& action) {
	if (const actions::Item* a = actions::byAction(action.c_str())) return a->id;
	// View > Side Panel's (Palette.h), which have no shortcut of their own.
	static const struct { const char* action; const char* id; } kSidePanel[] = {
		{ "win.palette-sort-default", "paletteSortDefault" }, { "win.palette-sort-name", "paletteSortName" },
		{ "win.palette-sort-inputs", "paletteSortInputs" },   { "win.palette-category-up", "paletteCategoryUp" },
		{ "win.palette-parts-all", "paletteAllParts" },       { "win.palette-parts-nand", "paletteNandOnly" },
		{ "win.palette-parts-nor", "paletteNorOnly" },
		{ "win.palette-category-down", "paletteCategoryDown" }, { "win.palette-category-reset", "paletteCategoryReset" },
		{ "win.panel-left", "panelLeft" },                     { "win.panel-right", "panelRight" },
		// The Edit menu's two Tidy Ups (the rail's go by Settings' way): their other words.
		{ "win.tidy", "tidy" },                                { "win.tidy-flow", "tidyFlow" },
	};
	for (const auto& s : kSidePanel) if (action == s.action) return s.id;
	for (const shortcuts::Action& s : shortcuts::all())
		if (s.gaction && action == s.gaction) return s.id;
	return "";
}

// Its keys: the ones the menu writes on it (the canvas's single keys), else its shortcut's.
std::string accelFor(GMenuModel* m, int i, const std::string& action) {
	const std::string shown = stringAttribute(m, i, "accel");
	if (!shown.empty()) return shown;
	for (const shortcuts::Action& s : shortcuts::all())
		if (s.gaction && action == s.gaction) return shortcuts::keys(s);
	return "";
}

void walk(CircuitWindow* w, GMenuModel* m, const std::string& path, std::vector<Entry>& out, std::set<std::string>& seen) {
	for (int i = 0; i < g_menu_model_get_n_items(m); i++) {
		const std::string label = withoutMnemonic(stringAttribute(m, i, G_MENU_ATTRIBUTE_LABEL).c_str());
		if (GMenuModel* sub = g_menu_model_get_item_link(m, i, G_MENU_LINK_SUBMENU)) {
			walk(w, sub, path.empty() ? label : path + kArrow + label, out, seen);
			g_object_unref(sub);
		}
		if (GMenuModel* section = g_menu_model_get_item_link(m, i, G_MENU_LINK_SECTION)) {
			walk(w, section, path, out, seen);
			g_object_unref(section);
		}
		const std::string action = stringAttribute(m, i, G_MENU_ATTRIBUTE_ACTION);
		// Commands only: not the recent circuits or the open windows (lists, not commands).
		if (action.empty() || action == "win.search-commands" || action == "app.open-recent" || action == "app.show-window") continue;
		// An item with a value (Circuit > Colour's colours: win.part-color with "3") is a command of its own.
		std::string target;
		if (GVariant* v = g_menu_model_get_item_attribute_value(m, i, G_MENU_ATTRIBUTE_TARGET, nullptr)) {
			gchar* printed = g_variant_print(v, FALSE);
			target = printed;
			g_free(printed);
			g_variant_unref(v);
		}
		if (seen.count(action + " " + target)) continue;
		seen.insert(action + " " + target);
		Entry e;
		e.action = action;
		e.target = target;
		e.id = idFor(action);
		e.title = label;
		e.path = path;
		e.accel = target.empty() ? accelFor(m, i, action) : stringAttribute(m, i, "accel");
		e.caps = e.accel.empty() ? std::vector<std::string>() : shortcuts::caps(e.accel);
		e.enabled = w->actionEnabled(action.c_str());
		e.checked = stateOn(w, action, target);
		out.push_back(e);
	}
}

std::string joined(const std::vector<std::string>& caps) {
	std::string s;
	for (const std::string& c : caps) s += (s.empty() ? "" : "+") + c;
	return s;
}

float capWidth(const std::string& k) { return std::max(22.0f, textWidth(k, 11, true) + 14); }

float capsWidth(const std::vector<std::string>& keys) {
	float w = 0;
	for (const std::string& k : keys) w += capWidth(k) + 4;
	return keys.empty() ? 0 : w - 4;
}

void drawCaps(cairo_t* cr, const std::vector<std::string>& keys, float right, float cy, const Color& ink) {
	float x = right - capsWidth(keys);
	for (const std::string& k : keys) {
		const float kw = capWidth(k);
		const RectF r = rectF(x, cy - 11, x + kw, cy + 11);
		fillRound(cr, rectF(r.left, r.top + 1, r.right, r.bottom + 1), 5, withAlpha(ink, 0.10f * ink.a));
		fillRound(cr, r, 5, withAlpha(ink, 0.06f * ink.a));
		strokeRound(cr, r, 5, withAlpha(ink, 0.16f * ink.a));
		drawTextMid(cr, k, r, 11, withAlpha(ink, 0.85f * ink.a), TextAlign::Center, true);
		x += kw + 4;
	}
}

// In points.
const float kWidth = 560, kMinWidth = 320, kFieldH = 52, kRowH = 34, kFootH = 30, kPad = 6, kMessageH = 60;
const int kMaxRows = 9, kMinRows = 3;
const float kBelowTop = 62;   // under the menu row, over the toolbar

struct Box {
	CircuitWindow* owner = nullptr;
	Sheet sheet;
	GtkWidget* entry = nullptr;
	std::vector<Entry> all;
	std::vector<int> shown;
	std::string query;
	int selected = 0, top = 0;
	std::string chosen, chosenTarget;
	float margin = 0;   // room for the shadow, where the desktop composites
	float width = kWidth;

	bool hasQuery() const { return query.find_first_not_of(" \t") != std::string::npos; }
	int rowsFit() const {
		const float ownerH = (float)gtk_widget_get_allocated_height(GTK_WIDGET(owner->window()));
		const int n = (int)std::floor((ownerH - kBelowTop - kFieldH - kFootH - 2 * kPad - 12) / kRowH);
		return std::max(kMinRows, std::min(kMaxRows, n));
	}
	int visibleRows() const { return std::min((int)shown.size(), rowsFit()); }
	float listH() const { return shown.empty() ? kMessageH : visibleRows() * kRowH + 2 * kPad; }
	float cardH() const { return kFieldH + 1 + listH() + kFootH; }

	void refilter() {
		shown = search(all, query);
		selected = 0;
		top = 0;
		announce();
	}
	// What a screen reader says for the chosen row, while the keyboard stays in the
	// field: the field's description, which Orca reads out as it changes.
	std::string spoken() const {
		if (shown.empty()) return hasQuery() ? "No commands match \u201C" + query + "\u201D." : std::string("Type part of a command\u2019s name.");
		const Entry& e = all[shown[selected]];
		std::string s = e.title;
		if (e.checked) s += ", ticked";
		if (!e.enabled) s += ", not available right now";
		std::string path = e.path;
		for (size_t at; (at = path.find(kArrow)) != std::string::npos;) path.replace(at, strlen(kArrow), ", ");
		s += ", in " + path;
		if (!e.caps.empty()) s += ", " + joined(e.caps);
		return s + format(", %d of %d", selected + 1, (int)shown.size());
	}
	void announce() {
		if (entry == nullptr) return;
		if (AtkObject* a = gtk_widget_get_accessible(entry)) {
			const std::string now = spoken();
			const char* was = atk_object_get_description(a);
			if (!was || now != was) atk_object_set_description(a, now.c_str());
		}
	}
	// Its size for what it lists.
	void fit() {
		const int w = (int)std::lround(width + 2 * margin), h = (int)std::lround(cardH() + 2 * margin);
		if (sheet.area) gtk_widget_set_size_request(sheet.area, w, h);
		if (sheet.window) gtk_window_resize(GTK_WINDOW(sheet.window), w, h);
		sheet.redraw();
	}
	void select(int k) {
		if (shown.empty()) return;
		selected = std::max(0, std::min((int)shown.size() - 1, k));
		const int rows = visibleRows();
		if (selected < top) top = selected;
		if (selected >= top + rows) top = selected - rows + 1;
		announce();
	}
	void choose(int k) {
		if (k < 0 || k >= (int)shown.size()) return;
		const Entry& e = all[shown[k]];
		if (!e.enabled) { gtk_widget_error_bell(sheet.window); return; }   // greyed, as in its menu
		chosen = e.action;
		chosenTarget = e.target;
		sheet.close();
	}
	RectF rowRect(int k) const {
		const float y = margin + kFieldH + 1 + kPad + (k - top) * kRowH;
		return rectF(margin + kPad, y, margin + width - kPad, y + kRowH);
	}

	void paint(Sheet& sh, cairo_t* cr) {
		const bool dark = prefs().dark;
		const Color paper = dark ? rgb255(32, 35, 41) : rgb255(250, 250, 252);
		const Color ink = dark ? rgb255(226, 230, 238) : rgb255(30, 33, 40);
		const Color accent = chrome().accent();
		const float m = margin, w = width, h = cardH();
		const RectF card = rectF(m, m, m + w, m + h);
		if (m > 0) {
			// A soft shadow, a little below.
			for (int i = 10; i >= 1; i--) {
				const float g = i * 1.3f;
				fillRound(cr, rectF(card.left - g, card.top - g + 4, card.right + g, card.bottom + g + 4), 12 + g,
				          colorF(0, 0, 0, (dark ? 0.05f : 0.03f) * (1 - i / 11.0f)));
			}
			fillRound(cr, card, 12, paper);
			strokeRound(cr, rectF(card.left + 0.5f, card.top + 0.5f, card.right - 0.5f, card.bottom - 0.5f), 12, withAlpha(ink, dark ? 0.16f : 0.12f));
		} else {
			fillRect(cr, card, paper);
			strokeRound(cr, rectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 0, withAlpha(ink, dark ? 0.22f : 0.18f));
		}
		drawIcon(cr, "edit-find-symbolic", rectF(m + 12, m, m + 38, m + kFieldH), 15, withAlpha(ink, 0.5f));
		fillRect(cr, rectF(m, m + kFieldH, m + w, m + kFieldH + 1), withAlpha(ink, 0.10f));

		const float listTop = m + kFieldH + 1;
		if (shown.empty()) {
			const std::string say = hasQuery() ? "No commands match \u201C" + query + "\u201D."
			                                   : std::string("Type part of a command\u2019s name, like tidy or truth table.");
			drawTextMid(cr, say, rectF(m + 16, listTop, m + w - 16, listTop + kMessageH), 13, withAlpha(ink, 0.72f), TextAlign::Center);
		}
		const int rows = visibleRows();
		for (int k = top; k < top + rows; k++) {
			const Entry& e = all[shown[k]];
			const RectF r = rowRect(k);
			if (k == selected) fillRound(cr, r, 7, withAlpha(accent, dark ? 0.28f : 0.16f));
			else if (sh.hotNext()) fillRound(cr, r, 7, withAlpha(ink, 0.05f));
			const int kk = k;
			sh.hit(r, [this, kk] { selected = kk; choose(kk); });
			const float a = e.enabled ? 1.0f : 0.45f;
			if (e.checked) drawTextMid(cr, "\u2713", rectF(r.left + 4, r.top, r.left + 22, r.bottom), 13, withAlpha(ink, 0.8f * a), TextAlign::Center);
			const float capsW = e.caps.empty() ? 0 : capsWidth(e.caps) + 12;
			const float x = r.left + 26, right = r.right - 8 - capsW;
			const float titleW = std::min(textWidth(e.title, 13.5f) + 2, right - x);
			drawTextMid(cr, e.title, rectF(x, r.top, x + titleW, r.bottom), 13.5f, withAlpha(ink, 0.95f * a));
			if (x + titleW + 12 < right) {
				cairo_save(cr);
				cairo_rectangle(cr, x + titleW + 12, r.top, right - (x + titleW + 12), r.bottom - r.top);
				cairo_clip(cr);
				drawTextMid(cr, e.path, rectF(x + titleW + 12, r.top + 1, right + 400, r.bottom), 11.5f, withAlpha(ink, 0.8f * a));   // 4.5:1 on a chosen row
				cairo_restore(cr);
			}
			if (!e.caps.empty()) drawCaps(cr, e.caps, r.right - 8, (r.top + r.bottom) / 2, withAlpha(ink, a));
		}
		// A thin bar when there are more than fit.
		if ((int)shown.size() > rows && rows > 0) {
			const float trackTop = listTop + kPad, trackH = rows * kRowH;
			const float thumbH = std::max(22.0f, trackH * rows / shown.size());
			const float at = trackTop + (trackH - thumbH) * top / std::max(1, (int)shown.size() - rows);
			fillRound(cr, rectF(m + w - 5, at, m + w - 2, at + thumbH), 1.5f, withAlpha(ink, 0.25f));
		}
		const float footTop = listTop + listH();
		fillRect(cr, rectF(m, footTop, m + w, footTop + 1), withAlpha(ink, 0.08f));
		const RectF foot = rectF(m + 14, footTop + 1, m + w - 14, footTop + kFootH);
		drawTextMid(cr, w < 440 ? "\u2191\u2193  Enter  Esc" : "\u2191\u2193 choose    Enter runs it    Esc closes", foot, 11.5f, withAlpha(ink, 0.72f));
		std::string right;
		if (!shown.empty() && !all[shown[selected]].enabled) right = "Not available right now";
		else if (!shown.empty()) right = format("%d command%s", (int)shown.size(), shown.size() == 1 ? "" : "s");
		drawTextMid(cr, right, foot, 11.5f, withAlpha(ink, 0.72f), TextAlign::Trailing);
	}

	bool key(Sheet& sh, guint k, guint state) {
		switch (k) {
		case GDK_KEY_Down: case GDK_KEY_KP_Down: select(selected + 1); return true;
		case GDK_KEY_Up: case GDK_KEY_KP_Up: select(selected - 1); return true;
		case GDK_KEY_Tab: select(selected + ((state & GDK_SHIFT_MASK) ? -1 : 1)); return true;
		case GDK_KEY_ISO_Left_Tab: select(selected - 1); return true;
		case GDK_KEY_Page_Down: select(selected + visibleRows()); return true;
		case GDK_KEY_Page_Up: select(selected - visibleRows()); return true;
		case GDK_KEY_Return: case GDK_KEY_KP_Enter: case GDK_KEY_ISO_Enter: choose(selected); return true;
		case GDK_KEY_Escape: sh.close(); return true;
		default: return false;
		}
	}

	void run(CircuitWindow* w, const std::string& typedFirst) {
		owner = w;
		guarded("the menus' state", [&] { w->refreshActions(); });
		all = collect(w);
		query = typedFirst;
		refilter();
		const int ownerW = gtk_widget_get_allocated_width(GTK_WIDGET(w->window()));
		width = std::max(kMinWidth, std::min(kWidth, (float)ownerW - 24));
		sheet.title = "Search Commands";
		sheet.decorated = false;
		sheet.resizable = false;
		sheet.transparent = true;
		sheet.minWidth = 100;
		sheet.minHeight = 60;
		sheet.width = (int)width;
		sheet.height = (int)cardH();
		sheet.paint = [this](Sheet& sh, cairo_t* cr, float, float) { paint(sh, cr); };
		sheet.onKey = [this](Sheet& sh, guint k, guint state) { return key(sh, k, state); };
		sheet.onScroll = [this](Sheet&, float dy) {
			const int rows = visibleRows();
			top = std::max(0, std::min((int)shown.size() - rows, top + (dy > 0 ? 3 : -3)));
		};
		sheet.onOpen = [this](Sheet& sh) {
			gtk_widget_set_name(sh.window, "command-search");
			margin = sh.composited ? 14 : 0;
			entry = gtk_entry_new();
			gtk_widget_set_name(entry, "command-search-field");
			gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Search commands");
			if (AtkObject* a = gtk_widget_get_accessible(entry)) atk_object_set_name(a, "Search commands");
			gtk_entry_set_text(GTK_ENTRY(entry), query.c_str());
			gtk_widget_set_halign(entry, GTK_ALIGN_START);
			gtk_widget_set_valign(entry, GTK_ALIGN_START);
			gtk_widget_set_margin_start(entry, (int)(margin + 42));
			gtk_widget_set_margin_top(entry, (int)(margin + (kFieldH - 30) / 2));
			gtk_widget_set_size_request(entry, (int)(width - 42 - 14), 30);
			gtk_overlay_add_overlay(GTK_OVERLAY(sh.overlay), entry);
			g_signal_connect(entry, "changed", CL_CALLBACK(+[](GtkEditable* ed, gpointer self) {
				Box* b = static_cast<Box*>(self);
				b->query = gtk_entry_get_text(GTK_ENTRY(ed));
				b->refilter();
				b->fit();
			}), this);
			sh.initialFocus = entry;
			announce();
			// The caret after anything already typed (GTK selects it all on focus).
			g_signal_connect(entry, "grab-focus", CL_CALLBACK(+[](GtkWidget* e, gpointer) {
				g_idle_add([](gpointer w) -> gboolean {
					gtk_editable_select_region(GTK_EDITABLE(w), -1, -1);
					g_object_unref(w);
					return G_SOURCE_REMOVE;
				}, g_object_ref(e));
			}), nullptr);
			fit();
			// Under the window's menu row, in the middle, where the desktop lets a window say
			// where it goes (X11). On Wayland the Sheet's own placement stands: centred over
			// the window, which it's transient for.
			if (placedUnderMenuRow(gtk_widget_get_display(sh.window))) {
				int ox = 0, oy = 0, ow = 0, oh = 0, x = 0, y = 0;
				gtk_window_get_position(owner->window(), &ox, &oy);
				gtk_window_get_size(owner->window(), &ow, &oh);
				underMenuRow(ox, oy, ow, x, y);
				gtk_window_set_position(GTK_WINDOW(sh.window), GTK_WIN_POS_NONE);
				gtk_window_move(GTK_WINDOW(sh.window), x, y);
			}
		};
		g_current = this;
		sheet.run(w->window());
		g_current = nullptr;
		entry = nullptr;
		// As its menu item would, once the box has gone (and only if the window's still there).
		if (!chosen.empty()) {
			struct Later { CircuitWindow* w; std::string action, target; };
			g_idle_add([](gpointer data) -> gboolean {
				Later* l = static_cast<Later*>(data);
				const std::vector<CircuitWindow*>& open = circuitWindows();
				if (std::find(open.begin(), open.end(), l->w) != open.end()) guarded("a command", [&] { activate(l->w, l->action, l->target); });
				delete l;
				return G_SOURCE_REMOVE;
			}, new Later{ w, chosen, chosenTarget });
		}
	}

	static Box* g_current;
};

Box* Box::g_current = nullptr;

}  // namespace

std::vector<Entry> collect(CircuitWindow* w) {
	std::vector<Entry> out;
	std::set<std::string> seen;
	if (w && appMenubar()) walk(w, appMenubar(), "", out, seen);
	return out;
}

std::vector<int> search(const std::vector<Entry>& all, const std::string& query) {
	std::vector<cmdmatch::Candidate> c;
	c.reserve(all.size());
	for (const Entry& e : all) c.push_back({ e.title, e.path, joined(e.caps), e.id, e.enabled });
	return cmdmatch::rank(c, query);
}

void show(CircuitWindow* w, const std::string& query) {
	if (w == nullptr || Box::g_current) return;
	Box b;
	b.run(w, query);
}

GtkWidget* window() { return Box::g_current ? Box::g_current->sheet.window : nullptr; }

bool placedUnderMenuRow(GdkDisplay* display) {
	// By the display's type, so this builds with or without GTK's Wayland backend.
	return display == nullptr || std::strcmp(G_OBJECT_TYPE_NAME(display), "GdkWaylandDisplay") != 0;
}

void underMenuRow(int ox, int oy, int ow, int& x, int& y) {
	const Box* b = Box::g_current;
	const float width = b ? b->width : kWidth, margin = b ? b->margin : 0;
	x = ox + (ow - (int)(width + 2 * margin)) / 2;
	y = oy + (int)(kBelowTop - margin);
}
std::string typed() { return Box::g_current ? Box::g_current->query : std::string(); }
int resultCount() { return Box::g_current ? (int)Box::g_current->shown.size() : 0; }
int selectedIndex() { return Box::g_current && !Box::g_current->shown.empty() ? Box::g_current->selected : -1; }
std::string selectedAction() {
	Box* b = Box::g_current;
	return b && !b->shown.empty() ? b->all[b->shown[b->selected]].action : std::string();
}
// The field's name and description, as a screen reader has them.
std::string fieldName() {
	AtkObject* a = Box::g_current && Box::g_current->entry ? gtk_widget_get_accessible(Box::g_current->entry) : nullptr;
	const char* n = a ? atk_object_get_name(a) : nullptr;
	return n ? n : "";
}
std::string fieldDescription() {
	AtkObject* a = Box::g_current && Box::g_current->entry ? gtk_widget_get_accessible(Box::g_current->entry) : nullptr;
	const char* d = a ? atk_object_get_description(a) : nullptr;
	return d ? d : "";
}
std::string selectedTitle() {
	Box* b = Box::g_current;
	return b && !b->shown.empty() ? b->all[b->shown[b->selected]].title : std::string();
}
bool selectedEnabled() {
	Box* b = Box::g_current;
	return b && !b->shown.empty() && b->all[b->shown[b->selected]].enabled;
}

void rowPoint(int index, double& x, double& y) {
	x = y = 0;
	if (!Box::g_current) return;
	const RectF r = Box::g_current->rowRect(index);
	x = (r.left + r.right) / 2;
	y = (r.top + r.bottom) / 2;
}

// ---- --command-search-check ------------------------------------------------------------

namespace {

int g_step = 0, g_failures = 0, g_passes = 0, g_pages = 0, g_page = 0;
bool g_dark = false;

void check(bool ok, const std::string& what) {
	printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	fflush(stdout);
	(ok ? g_passes : g_failures)++;
}

const Entry* entryFor(const std::vector<Entry>& all, const std::string& action) {
	for (const Entry& e : all) if (e.action == action) return &e;
	return nullptr;
}

std::string firstFound(const std::vector<Entry>& all, const std::string& q) {
	const std::vector<int> r = search(all, q);
	return r.empty() ? std::string() : all[r.front()].action;
}

bool finds(const std::vector<Entry>& all, const std::string& q, const std::string& action) {
	for (int i : search(all, q)) if (all[i].action == action) return true;
	return false;
}

// A key as the keyboard sends it, to a window (as the session check's).
void key(GtkWidget* toplevel, guint keyval, guint state = 0) {
	if (toplevel == nullptr) return;
	for (bool press : { true, false }) {
		GdkWindow* gw = gtk_widget_get_window(toplevel);
		if (gw == nullptr) return;
		GdkEvent* e = gdk_event_new(press ? GDK_KEY_PRESS : GDK_KEY_RELEASE);
		e->key.window = GDK_WINDOW(g_object_ref(gw));
		e->key.time = GDK_CURRENT_TIME;
		e->key.state = state;
		e->key.keyval = keyval;
		GdkKeymapKey* keys = nullptr;
		gint n = 0;
		if (gdk_keymap_get_entries_for_keyval(gdk_keymap_get_for_display(gdk_window_get_display(gw)), keyval, &keys, &n) && n > 0) {
			e->key.hardware_keycode = (guint16)keys[0].keycode;
			e->key.group = (guint8)keys[0].group;
		}
		g_free(keys);
		const gunichar c = gdk_keyval_to_unicode(keyval);
		char utf8[8] = "";
		if (c && !(state & GDK_CONTROL_MASK)) utf8[g_unichar_to_utf8(c, utf8)] = 0;
		e->key.string = g_strdup(utf8);
		e->key.length = (gint)strlen(utf8);
		if (GdkSeat* seat = gdk_display_get_default_seat(gdk_window_get_display(gw)))
			if (GdkDevice* k = gdk_seat_get_keyboard(seat)) { gdk_event_set_device(e, k); gdk_event_set_source_device(e, k); }
		gtk_main_do_event(e);
		gdk_event_free(e);
	}
}

// Done from an idle of its own: a key that opens the box waits there until it closes.
void later(std::function<void()> f) {
	g_idle_add([](gpointer data) -> gboolean {
		auto* fn = static_cast<std::function<void()>*>(data);
		guarded("the command search check", [&] { (*fn)(); });
		delete fn;
		return G_SOURCE_REMOVE;
	}, new std::function<void()>(std::move(f)));
}

void type(const std::string& text) {
	later([text] {
		for (const char* p = text.c_str(); *p; p = g_utf8_next_char(p)) key(window(), gdk_unicode_to_keyval(g_utf8_get_char(p)));
	});
}

void press(guint keyval, guint state = 0) { later([keyval, state] { key(window(), keyval, state); }); }

void click(double x, double y) {
	later([x, y] {
		GtkWidget* top = window();
		GtkWidget* area = nullptr;
		if (top) {
			std::function<GtkWidget*(GtkWidget*)> find = [&](GtkWidget* wdg) -> GtkWidget* {
				if (GTK_IS_DRAWING_AREA(wdg)) return wdg;
				if (!GTK_IS_CONTAINER(wdg)) return nullptr;
				GList* kids = gtk_container_get_children(GTK_CONTAINER(wdg));
				GtkWidget* got = nullptr;
				for (GList* l = kids; l && !got; l = l->next) got = find(GTK_WIDGET(l->data));
				g_list_free(kids);
				return got;
			};
			area = find(top);
		}
		GdkWindow* gw = area ? gtk_widget_get_window(area) : nullptr;
		if (!gw) return;
		GdkDevice* pointer = nullptr;
		if (GdkSeat* seat = gdk_display_get_default_seat(gdk_window_get_display(gw))) pointer = gdk_seat_get_pointer(seat);
		for (bool down : { true, false }) {
			GdkEvent* e = gdk_event_new(down ? GDK_BUTTON_PRESS : GDK_BUTTON_RELEASE);
			e->button.window = GDK_WINDOW(g_object_ref(gw));
			e->button.time = GDK_CURRENT_TIME;
			e->button.x = x;
			e->button.y = y;
			e->button.button = 1;
			if (pointer) { gdk_event_set_device(e, pointer); gdk_event_set_source_device(e, pointer); }
			gtk_main_do_event(e);
			gdk_event_free(e);
		}
	});
}

void matchingChecks(CircuitWindow* w) {
	w->refreshActions();
	const std::vector<Entry> all = collect(w);
	check(all.size() >= 60, format("it lists the menu bar's commands (%d)", (int)all.size()));
	bool named = true, commandsOnly = true;
	for (const Entry& e : all) {
		named = named && !e.title.empty() && !e.path.empty() && e.title.find('_') == std::string::npos;
		commandsOnly = commandsOnly && e.action != "win.search-commands" && e.action != "app.show-window" && e.action != "app.open-recent";
	}
	check(named, "each has its name (no _) and the menus it's in");
	check(commandsOnly, "commands only: no recent circuits or open windows, nor Search Commands itself");
	const Entry* t = entryFor(all, firstFound(all, "tidy"));
	check(t && t->action == "win.tidy" && t->title == "Tidy Up: Keep My Layout" && t->path == "Edit",
	      "\"tidy\" finds Tidy Up: Keep My Layout first, in Edit (" + (t ? t->title + ", " + t->path : std::string("nothing")) + ")");
	check(finds(all, "tidy", "win.tidy-flow") && firstFound(all, "rearrange") == "win.tidy-flow" && firstFound(all, "signal flow") == "win.tidy-flow",
	      "\"tidy\", \"rearrange\" and \"signal flow\" find Tidy Up: Full Rearrange (the last two first)");
	check(firstFound(all, "truth table") == "win.truth-table", "\"truth table\" finds Truth Table first");
	check(firstFound(all, "TRUTH TaBlE") == "win.truth-table" && firstFound(all, "tru tab") == "win.truth-table",
	      "in any case, and from the start of each word (\"TRUTH TaBlE\", \"tru tab\")");
	check(finds(all, "table truth", "win.truth-table"), "the words in any order (\"table truth\")");
	check(firstFound(all, "screenshot") == "win.export-image" && firstFound(all, "preferences") == "win.preferences" &&
	          firstFound(all, "karnaugh") == "win.truth-table",
	      "other words for a command (\"screenshot\": Export as Image, \"preferences\": Settings, \"karnaugh\": Truth Table)");
	const std::string chord = firstFound(all, "ctrl shift s");
	check(chord == "win.save-as", "its shortcut (\"ctrl shift s\": Export as CedarLogic File; found " + chord + ")");
	check(finds(all, "older", "win.export-v2") && finds(all, "older", "win.export-v1"), "the menus it's in (\"older\": both Export for Older CedarLogic)");
	check(search(all, "zzzq").empty() && search(all, "   ").empty(), "nothing for words nothing has, or for nothing typed");
	const Entry* v2 = entryFor(all, "win.export-v2");
	check(v2 && v2->path == "File \u25B8 Export for Older CedarLogic", "a submenu's command has its whole path (" + (v2 ? v2->path : std::string("none")) + ")");
	const Entry* tt = entryFor(all, "win.truth-table");
	const Entry* exp = entryFor(all, "win.export-image");
	check(tt && joined(tt->caps) == "T" && exp && joined(exp->caps) == "Ctrl+E",
	      "shortcuts as the menus show them (Truth Table " + (tt ? joined(tt->caps) : std::string("?")) + ", Export as Image " +
	          (exp ? joined(exp->caps) : std::string("?")) + ")");
	const Entry* split = entryFor(all, "win.close-split");
	const Entry* newTab = entryFor(all, "win.new-tab");
	check(split && !split->enabled && newTab && newTab->enabled, "greyed as its action is (Close Split View with no split; New Tab isn't)");
	const Entry* dark = entryFor(all, "win.dark");
	check(dark && dark->checked == prefs().dark, "ticked as in its menu (Dark Mode)");
	// Circuit > Colour (a part's own colour): one action with a value per item, each a command of its own.
	const Entry* teal = nullptr;
	int colours = 0;
	for (const Entry& e : all)
		if (e.action == "win.part-color") {
			colours++;
			if (e.target == "'4'") teal = &e;
		}
	check(teal && teal->title == cl_part_color(4, nullptr, nullptr, nullptr) && teal->path.find("Colour") != std::string::npos &&
	          colours >= cl_part_color_count() + 2,
	      format("Circuit > Colour's items are listed (%d; %s)", colours, teal ? (teal->title + " in " + teal->path).c_str() : "no Teal"));
	const std::vector<int> tealFound = search(all, "teal"), customFound = search(all, "colour custom"), colorFound = search(all, "color");
	int colorHits = 0;
	for (int i : colorFound) colorHits += all[i].action == "win.part-color";
	check(!tealFound.empty() && all[tealFound[0]].target == "'4'" && !customFound.empty() && all[customFound[0]].target == "'custom'" &&
	          colorHits == colours,
	      format("found by name and menu (\"teal\", \"colour custom\"; \"color\" finds %d of %d)", colorHits, colours));
	// Ctrl+Shift+P, counted by its id.
	const shortcuts::Action* a = shortcuts::find("searchCommands");
	check(a && a->gaction && std::string(a->gaction) == "win.search-commands" && shortcuts::keys(*a) == "<Primary><Shift>p",
	      "Ctrl+Shift+P runs it (Settings > Shortcuts: searchCommands, counted by that id)");
	// Help's first item.
	GMenuModel* bar = appMenubar();
	const int n = bar ? g_menu_model_get_n_items(bar) : 0;
	std::string first;
	if (GMenuModel* help = n ? g_menu_model_get_item_link(bar, n - 1, G_MENU_LINK_SUBMENU) : nullptr) {
		if (GMenuModel* s = g_menu_model_get_item_link(help, 0, G_MENU_LINK_SECTION)) {
			first = stringAttribute(s, 0, G_MENU_ATTRIBUTE_LABEL) + " " + stringAttribute(s, 0, G_MENU_ATTRIBUTE_ACTION);
			g_object_unref(s);
		}
		g_object_unref(help);
	}
	check(first == "Search _Commands\u2026 win.search-commands", "Help's first item is Search Commands\u2026 (" + first + ")");
	// View > Side Panel (Palette.h): real menu-bar items, found by their words and their other words.
	const Entry* sortName = entryFor(all, "win.palette-sort-name");
	check(sortName && sortName->title == "Sort by Name" && sortName->path == "View \u25B8 Side Panel" && sortName->id == "paletteSortName",
	      "View \u25B8 Side Panel \u25B8 Sort by Name is in the list, with its id (" + (sortName ? sortName->path : std::string("none")) + ")");
	check(firstFound(all, "sort name") == "win.palette-sort-name", "\"sort name\" finds Sort by Name first (" + firstFound(all, "sort name") + ")");
	check(firstFound(all, "panel right") == "win.panel-right", "\"panel right\" finds Panel on the Right first (" + firstFound(all, "panel right") + ")");
	check(finds(all, "move category", "win.palette-category-up") && finds(all, "move category", "win.palette-category-down"),
	      "\"move category\" finds Move Category Up and Down");
	check(finds(all, "alphabetical", "win.palette-sort-name"), "\"alphabetical\" finds Sort by Name (its other words)");
	const Entry* left = entryFor(all, "win.panel-left");
	check(left && left->checked == !prefs().panelRight && sortName && sortName->checked == (prefs().paletteSort == CL_PALETTE_SORT_NAME),
	      "ticked as in their menu (Panel on the Left, Sort by Name)");
	// Parts (NAND only): its three items, by name and by the words people use for it.
	const Entry* nand = entryFor(all, "win.palette-parts-nand");
	check(nand && nand->title == "NAND Only" && nand->path == "View \u25B8 Side Panel" && nand->id == "paletteNandOnly" &&
	          entryFor(all, "win.palette-parts-all") && entryFor(all, "win.palette-parts-nor"),
	      "View \u25B8 Side Panel \u25B8 All Parts, NAND Only and NOR Only are in the list");
	check(firstFound(all, "nand") == "win.palette-parts-nand", "\"nand\" finds NAND Only first (" + firstFound(all, "nand") + ")");
	check(firstFound(all, "nor") == "win.palette-parts-nor", "\"nor\" finds NOR Only first (" + firstFound(all, "nor") + ")");
	check(firstFound(all, "only nand") == "win.palette-parts-nand", "\"only nand\" finds NAND Only first");
	check(finds(all, "hardcore", "win.palette-parts-nand") && finds(all, "hardcore", "win.palette-parts-nor"), "\"hardcore\" finds NAND Only and NOR Only");
	check(finds(all, "universal gate", "win.palette-parts-nand"), "\"universal gate\" finds NAND Only");
	check(finds(all, "parts", "win.palette-parts-all"), "\"parts\" finds All Parts");
	check(nand && nand->checked == (prefs().paletteParts == CL_PALETTE_PARTS_NAND), "NAND Only ticked as in its menu");
	// Help > Release Notes: this version's notes on the website.
	const Entry* notes = entryFor(all, "app.release-notes");
	check(notes && notes->title == "Release Notes" && notes->path == "Help" && notes->id == "releaseNotes" && notes->enabled,
	      "Help > Release Notes is listed (" + (notes ? notes->title + " in " + notes->path + ", " + notes->id : std::string("none")) + ")");
	check(firstFound(all, "release notes") == "app.release-notes" && finds(all, "changelog", "app.release-notes") &&
	          finds(all, "notes", "app.release-notes"),
	      "\"release notes\" finds it first; \"changelog\" and \"notes\" find it (" + firstFound(all, "release notes") + ")");
	const std::string version = CL_VERSION, link = releaseNotesUrl();
	const bool dotZero = version.size() > 2 && version.compare(version.size() - 2, 2, ".0") == 0;
	check(link.rfind("https://cedarlogic.netlify.app/whats-new/", 0) == 0 && (dotZero || link.find("#v" + version) == link.size() - version.size() - 2),
	      "release notes: it opens this version's notes (" + link + " for " + version + ")");
}

gboolean tick(gpointer) {
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (!w) { check(false, "a window to search in"); fflush(stdout); _exit(1); }
	CLDocument* doc = w->document();
	GtkWidget* win = GTK_WIDGET(w->window());
	switch (g_step++) {
	case 0:
		matchingChecks(w);
		g_pages = cl_document_page_count(doc);
		gtk_window_present(w->window());
		later([win] { key(win, GDK_KEY_P, GDK_CONTROL_MASK | GDK_SHIFT_MASK); });   // waits here while it's open
		break;
	case 1:
		check(window() && gtk_widget_get_visible(window()) && typed().empty() && resultCount() == 0,
		      "Ctrl+Shift+P opens the box, empty, saying what to type");
		if (window()) {
			// Where it opened: on X11 under the menu row, in the middle, as before; on Wayland
			// (not run in CI) the desktop's choice, over the window it's transient for.
			GtkWindow* box = GTK_WINDOW(window());
			const bool x11 = placedUnderMenuRow(gtk_widget_get_display(window()));
			int ox = 0, oy = 0, ow = 0, oh = 0, wantX = 0, wantY = 0, x = 0, y = 0;
			gtk_window_get_position(w->window(), &ox, &oy);
			gtk_window_get_size(w->window(), &ow, &oh);
			underMenuRow(ox, oy, ow, wantX, wantY);
			gtk_window_get_position(box, &x, &y);
			check(gtk_window_get_transient_for(box) == w->window() && gtk_window_get_modal(box) &&
			          (!x11 || (std::abs(x - wantX) <= 2 && std::abs(y - wantY) <= 2)),
			      x11 ? format("it opens under the menu row, in the middle (%d, %d; asked %d, %d), transient for the window", x, y, wantX, wantY)
			          : std::string("on Wayland it's transient for the window and modal, placed by the desktop"));
		}
		type("new tab");
		break;
	case 2:
		check(typed() == "new tab" && selectedAction() == "win.new-tab", format("typing \"new tab\": New Tab chosen (%d found)", resultCount()));
		check(fieldName() == "Search commands" && fieldDescription().rfind("New Tab, in Window", 0) == 0 &&
		          fieldDescription().find(format("1 of %d", resultCount())) != std::string::npos,
		      "to a screen reader: the field is Search commands, and says the chosen command (" + fieldDescription() + ")");
		press(GDK_KEY_Return);
		break;
	case 3:
		check(!window() && cl_document_page_count(doc) == g_pages + 1, "Enter runs it once the box has gone: a new tab");
		g_page = w->currentPage();
		later([w] { w->runAction("win.search-commands"); });   // as Help's item does
		break;
	case 4:
		check(window() != nullptr, "Help > Search Commands\u2026 opens it too");
		type("close split");
		break;
	case 5:
		check(selectedAction() == "win.close-split" && !selectedEnabled(), "\"close split\": Close Split View, greyed with no split");
		check(fieldDescription().find("not available right now") != std::string::npos, "to a screen reader: a greyed command is said to be not available (" + fieldDescription() + ")");
		press(GDK_KEY_Return);
		break;
	case 6:
		check(window() != nullptr && !w->splitOpen(), "Enter on a greyed command does nothing, and the box stays");
		press(GDK_KEY_a, GDK_CONTROL_MASK);
		type("tab");
		break;
	case 7:
		check(typed() == "tab" && resultCount() > 2 && selectedIndex() == 0, format("typing over it (\"tab\": %d found, the first chosen)", resultCount()));
		press(GDK_KEY_Down);
		press(GDK_KEY_Down);
		press(GDK_KEY_Up);
		break;
	case 8:
		check(selectedIndex() == 1, "Down, Down, Up: the second chosen");
		check(fieldDescription().rfind(selectedTitle() + ",", 0) == 0 && fieldDescription().find(format("2 of %d", resultCount())) != std::string::npos,
		      "to a screen reader: the arrows' choice is said as it changes (" + fieldDescription() + ")");
		press(GDK_KEY_Escape);
		break;
	case 9:
		check(!window() && cl_document_page_count(doc) == g_pages + 1 && w->currentPage() == g_page, "Escape closes it, running nothing");
		later([w] { w->runAction("win.search-commands"); });
		break;
	case 10:
		type("previous tab");
		break;
	case 11: {
		check(selectedAction() == "win.previous-tab", "\"previous tab\": Previous Tab");
		double x = 0, y = 0;
		rowPoint(0, x, y);
		click(x, y);
		break;
	}
	case 12:
		check(!window() && w->currentPage() != g_page, "a click on it runs it: the tab before");
		g_dark = prefs().dark;
		later([w] { w->runAction("win.search-commands"); });
		break;
	case 13:
		type("dark");
		break;
	case 14:
		check(selectedAction() == "win.dark", "\"dark\": Dark Mode");
		press(GDK_KEY_Return);
		break;
	case 15:
		check(prefs().dark != g_dark, "Enter switches dark mode");
		w->runAction("win.dark");
		break;
	case 16:
		w->runAction("win.select-all");
		later([w] { w->runAction("win.search-commands"); });
		break;
	case 17:
		type("teal");
		break;
	case 18:
		check(selectedAction() == "win.part-color" && selectedEnabled(), "\"teal\" with parts selected: Circuit > Colour > Teal, ready");
		press(GDK_KEY_Return);
		break;
	case 19: {
		double r = 0, g = 0, b = 0, tr = 0, tg = 0, tb = 0;
		const int state = cl_edit_selection_color(doc, w->currentPage(), &r, &g, &b);
		cl_part_color(4, &tr, &tg, &tb);
		check(!window() && state == CL_COLOR_OWN && std::fabs(r - tr) < 0.01 && std::fabs(g - tg) < 0.01 && std::fabs(b - tb) < 0.01,
		      "Enter colours them Teal, as the menu item would");
		w->runAction("win.undo");
		break;
	}
	default:
		if (g_failures) printf("command search check: %d of %d failed\n", g_failures, g_passes + g_failures);
		else printf("command search check: all passed (%d)\n", g_passes);
		fflush(stdout);
		fflush(stderr);
		_exit(g_failures ? 1 : 0);
	}
	return G_SOURCE_CONTINUE;
}

}  // namespace

void startCheck() { g_timeout_add(400, tick, nullptr); }

}  // namespace cmdsearch
