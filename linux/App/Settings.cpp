// Settings (see Settings.h).

#include "Settings.h"
#include "Privacy.h"
#include "UsageStats.h"
#include "Actions.h"
#include "Anim.h"
#include "Canvas.h"
#include "Collections.h"
#include "Intro.h"
#include "Drawn.h"
#include "Shortcuts.h"
#include "SyncUI.h"
#include "TitleButtons.h"
#include "Toolbar.h"
#include "Palette.h"
#include "Updater.h"
#include "Window.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>

namespace settings {

void formLabel(GtkWidget* l) {
	gtk_label_set_xalign(GTK_LABEL(l), 1);
	gtk_label_set_yalign(GTK_LABEL(l), 0);
	gtk_label_set_justify(GTK_LABEL(l), GTK_JUSTIFY_RIGHT);
	// Wrapping, and asking for no more than the column: a long name takes two
	// lines instead of pushing the controls over.
	gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
	gtk_label_set_line_wrap_mode(GTK_LABEL(l), PANGO_WRAP_WORD_CHAR);
	gtk_label_set_max_width_chars(GTK_LABEL(l), 1);
	gtk_widget_set_size_request(l, 150, -1);
	gtk_widget_set_valign(l, GTK_ALIGN_START);
}

void hintStyle(GtkWidget* h) {
	gtk_style_context_add_class(gtk_widget_get_style_context(h), "hint");
	gtk_label_set_xalign(GTK_LABEL(h), 0);
	gtk_label_set_line_wrap(GTK_LABEL(h), TRUE);
	gtk_label_set_line_wrap_mode(GTK_LABEL(h), PANGO_WRAP_WORD_CHAR);
	// Its natural width kept small, so the column's width (not the text's) sets where it wraps.
	gtk_label_set_max_width_chars(GTK_LABEL(h), 20);
}

void nameControls(GtkWidget* control, GtkWidget* label, const char* name) {
	if (!control || !name || !*name) return;
	AtkObject* by = label ? gtk_widget_get_accessible(label) : nullptr;
	std::function<void(GtkWidget*)> visit = [&](GtkWidget* w) {
		const bool wordless = GTK_IS_COMBO_BOX(w) || GTK_IS_RANGE(w) || GTK_IS_ENTRY(w) || GTK_IS_SWITCH(w);
		if (wordless) {
			AtkObject* a = gtk_widget_get_accessible(w);
			// (A name set on purpose stays; a dropdown's own is only its chosen item.)
			if (a && (!a->name || !*a->name)) {
				atk_object_set_name(a, name);
				if (by) {
					atk_object_add_relationship(a, ATK_RELATION_LABELLED_BY, by);
					atk_object_add_relationship(by, ATK_RELATION_LABEL_FOR, a);
				}
			}
			return;   // (its insides are its own)
		}
		if (GTK_IS_CONTAINER(w) && !GTK_IS_BUTTON(w)) {
			GList* kids = gtk_container_get_children(GTK_CONTAINER(w));
			for (GList* k = kids; k; k = k->next) visit(GTK_WIDGET(k->data));
			g_list_free(kids);
		}
	};
	visit(control);
}

namespace {

enum Page { General, Appearance, CanvasPage, ToolbarPage, ActionsPage, ShortcutsPage, SyncPage, PrivacyPage, PageCount };
const char* kTitles[] = { "General", "Appearance", "Canvas", "Toolbar", "Actions", "Shortcuts", "Sync", "Privacy" };
const char* kIcons[] = { "preferences-system-symbolic", "applications-graphics-symbolic", "input-mouse-symbolic",
                         "view-more-horizontal-symbolic", Icon::Rail, "input-keyboard-symbolic", "emblem-synchronizing-symbolic",
                         "security-high-symbolic" };
static_assert(SyncPage == kSyncPage && ActionsPage == kActionsPage && PrivacyPage == kPrivacyPage && PageCount == 8,
              "Settings.h names the Actions, Sync and Privacy pages by number");
// The window's width (the Mac's) and the page's margins.
const float kBarH = 78, kWidth = 640;
const int kMargin = 28;
// A list on a page (Shortcuts, Actions) is never shorter than this, however small the screen.
const int kMinList = 150;

// Every window takes the change.
void apply() {
	prefs().applyWireDots();
	prefs().save();
	for (CircuitWindow* w : circuitWindows()) w->prefsChanged();
}

CircuitWindow* front() {
	for (CircuitWindow* w : circuitWindows()) if (gtk_window_is_active(w->window())) return w;
	return circuitWindows().empty() ? nullptr : circuitWindows().front();
}

// A callback kept with its widget (for GTK's C signals).
void on(GtkWidget* w, const char* signal, std::function<void()> f) {
	auto* fn = new std::function<void()>(std::move(f));
	g_object_set_data_full(G_OBJECT(w), signal, fn, [](gpointer p) { delete static_cast<std::function<void()>*>(p); });
	g_object_set_data(G_OBJECT(w), "cl-signal", (gpointer)signal);
	g_signal_connect(w, signal, CL_CALLBACK(+[](GtkWidget* self) {
		const char* sig = static_cast<const char*>(g_object_get_data(G_OBJECT(self), "cl-signal"));
		auto* fn = static_cast<std::function<void()>*>(g_object_get_data(G_OBJECT(self), sig));
		if (fn) guarded("a setting", [&] { (*fn)(); });
	}), nullptr);
}

GtkWidget* combo(const std::vector<std::string>& items, int active, std::function<void(int)> changed) {
	GtkWidget* c = gtk_combo_box_text_new();
	for (const std::string& i : items) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(c), i.c_str());
	gtk_combo_box_set_active(GTK_COMBO_BOX(c), active);
	gtk_widget_set_halign(c, GTK_ALIGN_START);
	on(c, "changed", [c, changed] { changed(gtk_combo_box_get_active(GTK_COMBO_BOX(c))); });
	return c;
}

GtkWidget* check(const char* label, bool value, std::function<void(bool)> changed) {
	GtkWidget* c = gtk_check_button_new_with_label(label);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), value);
	gtk_widget_set_halign(c, GTK_ALIGN_START);
	on(c, "toggled", [c, changed] { changed(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(c))); });
	return c;
}

GtkWidget* slider(double lo, double hi, double step, double value, const char* fmt, std::function<void(double)> changed) {
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	GtkWidget* s = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, lo, hi, step);
	gtk_scale_set_draw_value(GTK_SCALE(s), FALSE);
	gtk_range_set_value(GTK_RANGE(s), value);
	gtk_widget_set_size_request(s, 170, -1);
	GtkWidget* v = gtk_label_new(format(fmt, value).c_str());
	gtk_style_context_add_class(gtk_widget_get_style_context(v), "dim-label");
	gtk_box_pack_start(GTK_BOX(box), s, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), v, FALSE, FALSE, 0);
	std::string f = fmt;
	on(s, "value-changed", [s, v, f, changed] {
		const double x = gtk_range_get_value(GTK_RANGE(s));
		gtk_label_set_text(GTK_LABEL(v), format(f.c_str(), x).c_str());
		changed(x);
	});
	gtk_widget_set_halign(box, GTK_ALIGN_START);
	return box;
}

GtkWidget* button(const char* label, std::function<void()> clicked) {
	GtkWidget* b = gtk_button_new_with_label(label);
	gtk_widget_set_halign(b, GTK_ALIGN_START);
	on(b, "clicked", std::move(clicked));
	return b;
}

// One page: "Label:" on the left, the control and a line of help on the right.
struct Rows {
	GtkWidget* grid;
	int row = 0;
	Rows() {
		grid = gtk_grid_new();
		gtk_grid_set_row_spacing(GTK_GRID(grid), 12);
		gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
		gtk_widget_set_margin_start(grid, kMargin);
		gtk_widget_set_margin_end(grid, kMargin);
		gtk_widget_set_margin_top(grid, 22);
		gtk_widget_set_margin_bottom(grid, 24);
	}
	GtkWidget* add(const char* label, GtkWidget* control, const std::string& hint = "") {
		GtkWidget* l = gtk_label_new(*label ? (std::string(label) + ":").c_str() : "");
		formLabel(l);
		gtk_widget_set_margin_top(l, 5);
		gtk_grid_attach(GTK_GRID(grid), l, 0, row, 1, 1);
		GtkWidget* v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
		gtk_widget_set_hexpand(v, TRUE);
		gtk_box_pack_start(GTK_BOX(v), control, FALSE, FALSE, 0);
		GtkWidget* h = nullptr;
		if (!hint.empty()) {
			h = gtk_label_new(hint.c_str());
			hintStyle(h);
			gtk_box_pack_start(GTK_BOX(v), h, FALSE, FALSE, 0);
		}
		gtk_grid_attach(GTK_GRID(grid), v, 1, row, 1, 1);
		nameControls(control, l, label);
		row++;
		return h;
	}
};

// A drawn widget lives as long as its widget does.
template <class T> GtkWidget* owned(T* d) {
	g_signal_connect(d->widget(), "destroy", CL_CALLBACK(+[](GtkWidget*, gpointer p) { delete static_cast<T*>(p); }), d);
	return d->widget();
}

// ---- The app's colour: a row of swatches ----------------------------------------------

// Toggle buttons, the colour in use pressed (as a gate's Colour row is): a
// screen reader says each colour's name and which is marked. Tab reaches
// them, Left and Right move between them, Enter or Space chooses.
struct AccentSwatches {
	static constexpr int kCount = 7;
	GtkWidget* buttons[kCount] = {};
	bool marking = false;

	// Left to right: the accent each is.
	static int accentAt(int i) {
		static const int order[] = { 6, 0, 1, 2, 3, 4, 5 };
		return order[i];
	}
	static const char* nameOf(int accent) {
		static const char* names[] = { "Blue", "Purple", "Pink", "Orange", "Green", "Graphite", "CedarLogic" };
		return names[accent];
	}

	void mark() {
		marking = true;
		for (int i = 0; i < kCount; i++) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(buttons[i]), prefs().accent == accentAt(i));
		marking = false;
	}

	void choose(int i) {
		prefs().accent = accentAt(i);
		prefs().save();
		applyTheme();
		apply();
		mark();
		for (GtkWidget* b : buttons) gtk_widget_queue_draw(b);
	}

	void paint(GtkWidget* area, cairo_t* cr, int i) const {
		const Chrome c = chrome();
		const float w = gtk_widget_get_allocated_width(area), h = gtk_widget_get_allocated_height(area);
		GtkWidget* b = buttons[i];
		const int a = accentAt(i);
		double r, g, bl;
		cl_accent_color(a, c.dark, &r, &g, &bl);
		const PointF mid = pointF(w / 2, 16);
		const bool on = prefs().accent == a;
		const float hot = (gtk_widget_get_state_flags(b) & GTK_STATE_FLAG_PRELIGHT) ? 1 : 0;
		if (on) strokeCircle(cr, mid, 15, withAlpha(c.barInk(), 0.85f), 2);
		fillCircle(cr, mid, 11 + hot, colorF((float)r, (float)g, (float)bl));
		if (on) fillCircle(cr, mid, 4, colorF(1, 1, 1, 0.95f));
		drawText(cr, nameOf(a), rectF(0, h - 16, w, h), 10.5f, withAlpha(c.barInk(), on ? 0.95f : 0.75f), TextAlign::Center, on);
		// The keyboard is on it (not after a click, as GTK has its own rings).
		GtkWidget* top = gtk_widget_get_toplevel(b);
		if (gtk_widget_is_focus(b) && GTK_IS_WINDOW(top) && gtk_window_get_focus_visible(GTK_WINDOW(top)))
			strokeRound(cr, rectF(1, 1, w - 1, h - 1), 6, c.accent(), 2);
	}
};

GtkWidget* accentSwatches() {
	AccentSwatches* s = new AccentSwatches();
	static GtkCssProvider* flat = nullptr;
	if (!flat) {
		flat = gtk_css_provider_new();
		gtk_css_provider_load_from_data(flat,
			"button.cl-accent, button.cl-accent:checked, button.cl-accent:hover, button.cl-accent:active, button.cl-accent:focus "
			"{ padding: 0; margin: 0; min-width: 0; min-height: 0; border: none; background: none; box-shadow: none; outline-width: 0; }", -1, nullptr);
	}
	GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	gtk_widget_set_halign(row, GTK_ALIGN_START);
	if (AtkObject* a = gtk_widget_get_accessible(row)) atk_object_set_name(a, "App colour");
	g_signal_connect(row, "destroy", CL_CALLBACK(+[](GtkWidget*, gpointer p) { delete static_cast<AccentSwatches*>(p); }), s);
	for (int i = 0; i < AccentSwatches::kCount; i++) {
		const char* name = AccentSwatches::nameOf(AccentSwatches::accentAt(i));
		GtkWidget* b = gtk_toggle_button_new();
		s->buttons[i] = b;
		GtkStyleContext* sc = gtk_widget_get_style_context(b);
		gtk_style_context_add_class(sc, "cl-accent");
		gtk_style_context_add_provider(sc, GTK_STYLE_PROVIDER(flat), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
		gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
		if (AtkObject* a = gtk_widget_get_accessible(b)) atk_object_set_name(a, name);
		GtkWidget* area = gtk_drawing_area_new();
		// Wide enough for its name (seven fit the value column even beside
		// PiXflat's wide scroll bar).
		gtk_widget_set_size_request(area, std::max(50, (int)std::ceil(textWidth(name, 10.5f, true)) + 4), 52);
		g_object_set_data(G_OBJECT(area), "index", GINT_TO_POINTER(i));
		g_signal_connect(area, "draw", CL_CALLBACK(+[](GtkWidget* a, cairo_t* cr, gpointer p) -> gboolean {
			static_cast<AccentSwatches*>(p)->paint(a, cr, GPOINTER_TO_INT(g_object_get_data(G_OBJECT(a), "index")));
			return TRUE;
		}), s);
		gtk_container_add(GTK_CONTAINER(b), area);
		g_object_set_data(G_OBJECT(b), "index", GINT_TO_POINTER(i));
		g_signal_connect(b, "clicked", CL_CALLBACK(+[](GtkButton* btn, gpointer p) {
			AccentSwatches* s = static_cast<AccentSwatches*>(p);
			if (s->marking) return;
			guarded("a setting", [&] { s->choose(GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "index"))); });
		}), s);
		g_signal_connect(b, "key-press-event", CL_CALLBACK(+[](GtkWidget* w, GdkEventKey* e, gpointer p) -> gboolean {
			AccentSwatches* s = static_cast<AccentSwatches*>(p);
			if (e->state & gtk_accelerator_get_default_mod_mask()) return FALSE;
			const bool left = e->keyval == GDK_KEY_Left || e->keyval == GDK_KEY_KP_Left;
			if (!left && e->keyval != GDK_KEY_Right && e->keyval != GDK_KEY_KP_Right) return FALSE;
			const int i = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "index")) + (left ? -1 : 1);
			if (i >= 0 && i < AccentSwatches::kCount) gtk_widget_grab_focus(s->buttons[i]);
			GtkWidget* top = gtk_widget_get_toplevel(w);
			if (GTK_IS_WINDOW(top)) gtk_window_set_focus_visible(GTK_WINDOW(top), TRUE);
			return TRUE;
		}), s);
		gtk_box_pack_start(GTK_BOX(row), b, FALSE, FALSE, 0);
	}
	s->mark();
	return row;
}

// ---- Wire colours: one of the desktop's colour buttons for each signal ---------------

const char* const kLowWiresHint =
	"The colour of wires carrying a 0 on the dark background, so they stand apart from the grid. Light mode keeps black.";
const char* const kLowWiresOwnHint = "Not used now: Low has a colour of its own below.";

// Which set the buttons change: the theme's that's on.
const char* wireColorsHint() {
	return prefs().dark ? "For dark mode, and Simulation View: what each signal looks like on wires, switches, lights and displays. Light mode keeps its own. They're yours alone: circuits you save or share don't carry them."
	                    : "For light mode: what each signal looks like on wires, switches, lights and displays. Dark mode and Simulation View keep their own. They're yours alone: circuits you save or share don't carry them.";
}

struct WireColors {
	GtkWidget* pick[CL_SIGNAL_COUNT] = {};
	GtkWidget *box = nullptr, *set = nullptr, *reset = nullptr, *low = nullptr, *lowHint = nullptr, *hint = nullptr;
	bool shown = false;

	WireColors() {
		static const char* names[] = { "High (1)", "Low (0)", "Floating (Z)", "Unknown (X)", "Conflict (!)" };
		box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
		GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);   // (the Pi's wide font just fits)
		for (int i = 0; i < CL_SIGNAL_COUNT; i++) {
			GtkWidget* one = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
			pick[i] = gtk_color_button_new();
			gtk_color_button_set_title(GTK_COLOR_BUTTON(pick[i]), (std::string("Colour for ") + names[i]).c_str());
			gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(pick[i]), FALSE);
			gtk_widget_set_halign(pick[i], GTK_ALIGN_CENTER);
			if (AtkObject* a = gtk_widget_get_accessible(pick[i])) atk_object_set_name(a, names[i]);
			on(pick[i], "color-set", [this, i] {
				GdkRGBA c;
				gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(pick[i]), &c);
				char spec[64];
				cl_signal_colors_with(prefs().wireColors().c_str(), prefs().dark, i, c.red, c.green, c.blue, spec, sizeof spec);
				change(spec);
			});
			GtkWidget* name = gtk_label_new(names[i]);
			gtk_style_context_add_class(gtk_widget_get_style_context(name), "hint");
			gtk_box_pack_start(GTK_BOX(one), pick[i], FALSE, FALSE, 0);
			gtk_box_pack_start(GTK_BOX(one), name, FALSE, FALSE, 0);
			gtk_box_pack_start(GTK_BOX(row), one, FALSE, FALSE, 0);
		}
		gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
		GtkWidget* buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
		set = button("Colour-Blind Friendly", [this] { change(cl_signal_colors_colorblind(prefs().dark)); });
		gtk_widget_set_tooltip_text(set, "Okabe and Ito's published colours, chosen to stay apart with any kind of colour blindness");
		reset = button("Reset to Defaults", [this] { change(""); });
		gtk_box_pack_start(GTK_BOX(buttons), set, FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(buttons), reset, FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(box), buttons, FALSE, FALSE, 0);
		// The other theme has a set of its own.
		g_signal_connect(box, "style-updated", CL_CALLBACK(+[](GtkWidget*, gpointer p) { static_cast<WireColors*>(p)->show(); }), this);
		g_signal_connect(box, "destroy", CL_CALLBACK(+[](GtkWidget*, gpointer p) { delete static_cast<WireColors*>(p); }), this);
	}

	void change(const std::string& spec) {
		prefs().wireColors() = spec;
		apply();
		show();
	}

	// The colours as the canvas draws them now.
	void show() {
		for (int i = 0; i < CL_SIGNAL_COUNT; i++) {
			double r = 0, g = 0, b = 0;
			const bool own = cl_signal_color(i, prefs().dark, &r, &g, &b);
			GdkRGBA is, c;
			c.red = r; c.green = g; c.blue = b; c.alpha = 1;
			gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(pick[i]), &is);
			// (A new button says it's black but shows nothing until it's told.)
			if (!shown || !gdk_rgba_equal(&is, &c)) gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(pick[i]), &c);
			if (i != CL_SIGNAL_LOW) continue;
			if (low) gtk_widget_set_sensitive(low, !own);
			if (lowHint) gtk_label_set_text(GTK_LABEL(lowHint), own ? kLowWiresOwnHint : kLowWiresHint);
		}
		shown = true;
		if (hint) gtk_label_set_text(GTK_LABEL(hint), wireColorsHint());
		gtk_widget_set_sensitive(set, prefs().wireColors() != cl_signal_colors_colorblind(prefs().dark));
		gtk_widget_set_sensitive(reset, !prefs().wireColors().empty());
	}
};

// ---- A toolbar style, as a picture -------------------------------------------------

class StylePicture : public Drawn {
public:
	explicit StylePicture(int s) : style(s) {
		create();
		gtk_widget_set_size_request(area, (int)(520 * 0.82f), (int)(48 * 0.82f));
		gtk_widget_set_halign(area, GTK_ALIGN_START);
	}

protected:
	void paint(cairo_t* cr, float w, float h) override {
		const float k = 0.74f;
		cairo_save(cr);
		roundedPath(cr, rectF(0, 0, w, h), 8);
		cairo_clip(cr);
		CircuitWindow* f = front();
		if (f && f->toolbarWidget()) {
			cairo_scale(cr, k, k);
			f->toolbarWidget()->paintPicture(cr, w / k, h / k, style);
		} else {
			fillRect(cr, rectF(0, 0, w, h), withAlpha(chrome().barInk(), 0.1f));
		}
		cairo_restore(cr);
		strokeRound(cr, rectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 8, withAlpha(chrome().barInk(), 0.15f));
	}

private:
	int style;
};

// ---- The page bar (the window's top row) -------------------------------------------

struct SettingsWindow;
void select(SettingsWindow* s, int page, bool animated);

class PageBar : public Drawn {
public:
	PageBar(SettingsWindow* s) : owner(s) {
		create();
		gtk_widget_set_size_request(area, (int)kWidth, (int)kBarH);
		buttons.load();
		// Settings has no maximize.
		buttons.list.erase(std::remove_if(buttons.list.begin(), buttons.list.end(), [](const TitleButtons::Button& b) {
			return b.kind == TitleButtons::Max; }), buttons.list.end());
		hover.in = 0.12;
		hover.out = 0.18;
		pick.in = pick.out = 0.2;
	}
	int page = General;

protected:
	void paint(cairo_t* cr, float w, float h) override;
	void mouseMove(float x, float y) override {
		buttons.setHot(buttons.at(x, y));
		hover.setHot(itemAt(x, y));
		animate();
	}
	void mouseLeave() override { buttons.setHot(-1); hover.setHot(-1); animate(); }
	void mouseDown(int b, float x, float y, bool dbl, GdkEventButton* e) override;
	void mouseUp(int b, float x, float y) override {
		if (b != 1 || buttons.pressed < 0) return;
		const int i = buttons.pressed;
		buttons.pressed = -1;
		if (buttons.at(x, y) == i) buttons.activate(i, GTK_WINDOW(gtk_widget_get_toplevel(area)));
	}
	bool animating() override { return hover.active() || pick.active() || buttons.animating(); }

private:
	SettingsWindow* owner;
	TitleButtons buttons;
	anim::HoverFade hover, pick;
	RectF itemRect(int i, float w) const {
		const float iw = 72, total = iw * PageCount;
		const float x = (w - total) / 2 + i * iw;
		return rectF(x + 2, 26, x + iw - 2, kBarH - 6);
	}
	int itemAt(float x, float y) const {
		for (int i = 0; i < PageCount; i++) if (inRect(itemRect(i, width()), x, y)) return i;
		return -1;
	}
};

void PageBar::paint(cairo_t* cr, float w, float h) {
	const Chrome c = chrome();
	const Color ink = c.barInk();
	cairo_pattern_t* g = cairo_pattern_create_linear(0, 0, 0, h);
	const Color top = c.tabBarTop(), bottom = c.tabBar();
	cairo_pattern_add_color_stop_rgb(g, 0, top.r, top.g, top.b);
	cairo_pattern_add_color_stop_rgb(g, 1, bottom.r, bottom.g, bottom.b);
	cairo_rectangle(cr, 0, 0, w, h);
	cairo_set_source(cr, g);
	cairo_fill(cr);
	cairo_pattern_destroy(g);
	fillRect(cr, rectF(0, h - 1, w, h), withAlpha(ink, 0.12f));
	drawTextMid(cr, kTitles[page], rectF(0, 2, w, 24), 12.5f, withAlpha(ink, 0.85f), TextAlign::Center, true);
	pick.setHot(page);
	const Color accent = c.accent();
	// The chosen page's name and icon in the accent, made to read on its tint.
	const Color accentInk = readableOn(accent, mixColor(bottom, accent, 0.16f));
	for (int i = 0; i < PageCount; i++) {
		const RectF r = itemRect(i, w);
		const float on = (float)pick.amount(i), hot = (float)hover.amount(i);
		fillRound(cr, r, 9, withAlpha(on > 0.01f ? accent : ink, on > 0.01f ? 0.16f * on : 0.07f * hot));
		const Color fg = on > 0.5f ? accentInk : withAlpha(ink, 0.8f + 0.2f * hot);
		drawIcon(cr, kIcons[i], rectF(r.left, r.top + 4, r.right, r.top + 26), 20, fg);
		drawTextMid(cr, kTitles[i], rectF(r.left, r.top + 28, r.right, r.bottom - 2), 10.5f, fg, TextAlign::Center, on > 0.5f);
	}
	buttons.layout(w, 30);
	buttons.paint(cr, GTK_WINDOW(gtk_widget_get_toplevel(area)), ink);
	if (pick.active()) animate();
}

// ---- The window --------------------------------------------------------------------

struct SettingsWindow {
	GtkWidget* win = nullptr;
	GtkWidget* holder = nullptr;
	// The page scrolls when it's taller than the screen has room for.
	GtkWidget* scroll = nullptr;
	GtkWidget* pageWidget = nullptr;
	PageBar* bar = nullptr;
	int page = General;
	bool swapping = false;   // the old page fading out, the new one not in yet
	guint settle = 0;        // the window's first height, until it's placed (show)
	// The Shortcuts page: the action being given new keys.
	const shortcuts::Action* recording = nullptr;
	GtkWidget* recordButton = nullptr;
	GtkWidget* shortcutNote = nullptr;
	GtkWidget* shortcutList = nullptr;
	std::string shortcutSearch;
};

SettingsWindow* g_settings = nullptr;

// ---- Pages -------------------------------------------------------------------------

GtkWidget* generalPage() {
	Rows r;
	Prefs& p = prefs();
	GtkWidget* name = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(name), p.studentName.c_str());
	gtk_entry_set_placeholder_text(GTK_ENTRY(name), "First and last name");
	gtk_widget_set_size_request(name, 240, -1);
	gtk_widget_set_halign(name, GTK_ALIGN_START);
	on(name, "changed", [name] { prefs().studentName = gtk_entry_get_text(GTK_ENTRY(name)); prefs().save(); });
	r.add("Your name", name, "Printed under your circuit when you export it as an image, and on the Lab Page template.");

	GtkWidget** openHint = new GtkWidget*(nullptr);
	auto openText = [] {
		return std::string(prefs().openReplaces
			? "New and opened circuits take the place of the one you're in, like classic CedarLogic. It's saved first, as everything is."
			: "New and opened circuits get a window of their own, so you can have several open side by side.");
	};
	*openHint = r.add("Opening a circuit", combo({ "Replace the current one", "Open in a new window" }, p.openReplaces ? 0 : 1, [openHint, openText](int i) {
		prefs().openReplaces = i == 0;
		prefs().openReplacesSet = true;
		prefs().save();
		if (*openHint) gtk_label_set_text(GTK_LABEL(*openHint), openText().c_str());
	}), openText());

	std::vector<std::string> names = { "A blank page" };
	std::vector<std::string> ids = { "" };
	for (const auto& t : templates::list()) { names.push_back(t.second); ids.push_back(t.first); }
	int at = 0;
	for (size_t i = 0; i < ids.size(); i++) if (ids[i] == p.newTemplate) at = (int)i;
	r.add("New circuits", combo(names, at, [ids](int i) {
		if (i >= 0 && i < (int)ids.size()) { prefs().newTemplate = ids[i]; prefs().save(); }
	}), "Ctrl+N starts a blank page, or every new circuit from the template you pick. (New from Template… still offers them all.)");

	// Double-clicking .cdl files.
	auto isUs = [] {
		gchar* out = nullptr;
		const gchar* argv[] = { "xdg-mime", "query", "default", "application/x-cedarlogic-circuit", nullptr };
		g_spawn_sync(nullptr, (gchar**)argv, nullptr, (GSpawnFlags)(G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL), nullptr, nullptr, &out,
		             nullptr, nullptr, nullptr);
		const bool us = out && g_strrstr(out, "cedarlogic");
		g_free(out);
		return us;
	};
	GtkWidget* files = gtk_button_new_with_label(isUs() ? "CedarLogic opens them" : "Open them with CedarLogic");
	gtk_widget_set_halign(files, GTK_ALIGN_START);
	gtk_widget_set_sensitive(files, !isUs());
	on(files, "clicked", [files, isUs] {
		const gchar* argv[] = { "xdg-mime", "default", "cedarlogic.desktop", "application/x-cedarlogic-circuit", nullptr };
		g_spawn_sync(nullptr, (gchar**)argv, nullptr, (GSpawnFlags)(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL),
		             nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
		const bool us = isUs();
		gtk_button_set_label(GTK_BUTTON(files), us ? "CedarLogic opens them" : "Open them with CedarLogic");
		gtk_widget_set_sensitive(files, !us);
	});
	r.add("Opening files", files, "Double-clicking a .cdl file in your files opens it in CedarLogic.");
	// "When CedarLogic opens" (the Mac's picker): the short intro, the full one,
	// the classic launch screen or none (Intro.h's AtLaunch).
	{
		GtkWidget* launch = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
		GtkWidget* when = gtk_label_new("When CedarLogic opens:");
		gtk_label_set_xalign(GTK_LABEL(when), 0);
		gtk_label_set_line_wrap(GTK_LABEL(when), TRUE);
		gtk_label_set_line_wrap_mode(GTK_LABEL(when), PANGO_WRAP_WORD_CHAR);
		gtk_label_set_max_width_chars(GTK_LABEL(when), 24);
		gtk_widget_set_name(when, "launch-choice-label");
		std::vector<std::string> choices;
		for (int i = 0; i < intro::kAtCount; i++) choices.push_back(intro::atLaunchTitle(i));
		GtkWidget** launchHint = new GtkWidget*(nullptr);
		GtkWidget* pick = combo(choices, std::max(0, std::min(intro::kAtCount - 1, p.introAtLaunch)), [launchHint](int i) {
			if (i < 0 || i >= intro::kAtCount) return;
			prefs().introAtLaunch = i;
			prefs().save();
			if (*launchHint) gtk_label_set_text(GTK_LABEL(*launchHint), intro::atLaunchHint(i).c_str());
		});
		gtk_widget_set_name(pick, "launch-choice");
		nameControls(pick, when, "When CedarLogic opens");
		gtk_box_pack_start(GTK_BOX(launch), when, FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(launch), pick, FALSE, FALSE, 0);
		gtk_widget_set_halign(launch, GTK_ALIGN_START);
		*launchHint = r.add("Launch screen", launch, intro::atLaunchHint(p.introAtLaunch));
	}
	r.add("Quitting", check("Ask before quitting", p.confirmQuit, [](bool on) { prefs().confirmQuit = on; prefs().save(); }),
	      "Ctrl+Q shows a question first: Enter quits, Escape doesn't.");
	r.add("Status bar", check("Show zoom, cursor position, and counts", p.showStatus, [](bool on) { prefs().showStatus = on; apply(); }),
	      "The readout in the bottom-right corner of the window. Notes (Saved, Copied…) still show there for a moment either way.");
	// The Mac's Testing group row (Normal / Beta tester), with Check Now.
	GtkWidget* group = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
	GtkWidget** groupHint = new GtkWidget*(nullptr);
	const std::string groupText = "Beta testers get new versions first, before they're ready for everyone. Normal testers get them once "
	                              "they're settled. Updates install from inside the app.";
	gtk_box_pack_start(GTK_BOX(group), combo({ "Normal tester", "Beta tester" }, p.updateChannel == 1 ? 1 : 0, [groupHint, groupText](int i) {
		if (i < 0 || i == prefs().updateChannel) return;
		prefs().updateChannel = i;
		prefs().save();
		if (*groupHint) gtk_label_set_text(GTK_LABEL(*groupHint), groupText.c_str());
		if (CircuitWindow* w = front()) Updater_ChannelChanged(w->application());
	}), FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(group), button("Check Now", [] {
		if (CircuitWindow* w = front()) g_action_group_activate_action(G_ACTION_GROUP(w->application()), "check-updates", nullptr);
	}), FALSE, FALSE, 0);
	// A test build's copy, made a Beta tester: said here too until it's been said.
	const char* notice = Updater_ChannelNotice();
	*groupHint = r.add("Testing group", group, notice ? std::string(notice) : groupText);
	r.add("Updates", check("Check for new versions", p.checkUpdates, [](bool on) { prefs().checkUpdates = on; prefs().save(); }),
	      "New versions install from inside the app: it asks first, and keeps your circuits.");
	return r.grid;
}

// ---- The side panel's sort, categories and side (View > Side Panel too) ---------------

// Appearance's rows, while the page is up (View > Side Panel's changes show in them).
struct SidePanelRows {
	GtkWidget *sort = nullptr, *parts = nullptr, *list = nullptr, *up = nullptr, *down = nullptr, *reset = nullptr, *side = nullptr;
	bool filling = false;
};
SidePanelRows* g_sideRows = nullptr;

std::string selectedCategory(SidePanelRows* s) {
	GtkListBoxRow* row = gtk_list_box_get_selected_row(GTK_LIST_BOX(s->list));
	if (!row) return "";
	const char* t = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "cl-title"));
	return t ? t : "";
}

// The rows as the settings are now; `keep`: the category to leave selected.
void showSidePanelRows(SidePanelRows* s, std::string keep) {
	// Where the keyboard is, so it isn't lost when the rows are made again or a button greys.
	GtkWidget* top = gtk_widget_get_toplevel(s->list);
	GtkWidget* had = GTK_IS_WINDOW(top) ? gtk_window_get_focus(GTK_WINDOW(top)) : nullptr;
	const bool inList = had && (had == s->list || gtk_widget_is_ancestor(had, s->list));
	const bool onMove = had && (had == s->up || had == s->down);
	s->filling = true;
	if (gtk_combo_box_get_active(GTK_COMBO_BOX(s->sort)) != prefs().paletteSort) gtk_combo_box_set_active(GTK_COMBO_BOX(s->sort), prefs().paletteSort);
	if (gtk_combo_box_get_active(GTK_COMBO_BOX(s->parts)) != prefs().paletteParts) gtk_combo_box_set_active(GTK_COMBO_BOX(s->parts), prefs().paletteParts);
	if (gtk_combo_box_get_active(GTK_COMBO_BOX(s->side)) != (prefs().panelRight ? 1 : 0)) gtk_combo_box_set_active(GTK_COMBO_BOX(s->side), prefs().panelRight ? 1 : 0);
	GList* kids = gtk_container_get_children(GTK_CONTAINER(s->list));
	for (GList* k = kids; k; k = k->next) gtk_widget_destroy(GTK_WIDGET(k->data));
	g_list_free(kids);
	const std::vector<std::string> titles = sidepanel::titles();
	if (keep.empty() && !titles.empty()) keep = titles.front();
	int selected = -1;
	for (int i = 0; i < (int)titles.size(); i++) {
		GtkWidget* l = gtk_label_new(titles[i].c_str());
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		gtk_widget_set_margin_start(l, 10);
		gtk_widget_set_margin_end(l, 10);
		gtk_widget_set_margin_top(l, 4);
		gtk_widget_set_margin_bottom(l, 4);
		GtkWidget* row = gtk_list_box_row_new();
		gtk_container_add(GTK_CONTAINER(row), l);
		g_object_set_data_full(G_OBJECT(row), "cl-title", g_strdup(titles[i].c_str()), g_free);
		gtk_list_box_insert(GTK_LIST_BOX(s->list), row, -1);
		if (titles[i] == keep) selected = i;
	}
	gtk_widget_show_all(s->list);
	if (selected >= 0) gtk_list_box_select_row(GTK_LIST_BOX(s->list), gtk_list_box_get_row_at_index(GTK_LIST_BOX(s->list), selected));
	const int n = (int)titles.size();
	// NAND only (or NOR only) hides most categories: they move with every part shown.
	const bool all = prefs().paletteParts == CL_PALETTE_PARTS_ALL;
	gtk_widget_set_sensitive(s->up, all && selected > 0);
	gtk_widget_set_sensitive(s->down, all && selected >= 0 && selected < n - 1);
	gtk_widget_set_sensitive(s->reset, !sidepanel::orderIsDefault());
	s->filling = false;
	GtkListBoxRow* row = selected >= 0 ? gtk_list_box_get_row_at_index(GTK_LIST_BOX(s->list), selected) : nullptr;
	if (inList && row) gtk_widget_grab_focus(GTK_WIDGET(row));
	else if (onMove && !gtk_widget_is_sensitive(had)) {
		GtkWidget* other = had == s->up ? s->down : s->up;
		if (gtk_widget_is_sensitive(other)) gtk_widget_grab_focus(other);
		else if (row) gtk_widget_grab_focus(GTK_WIDGET(row));
	}
}

void addSidePanelRows(Rows& r) {
	SidePanelRows* s = new SidePanelRows();
	g_sideRows = s;
	s->sort = combo({ "Default order", "By name", "By number of inputs" }, prefs().paletteSort, [s](int i) {
		if (!s->filling && i >= 0) sidepanel::setSort(i);
	});
	r.add("Sort gates", s->sort, "Within each category. My Parts keep the order you saved them in.");
	if (AtkObject* a = gtk_widget_get_accessible(s->sort)) atk_object_set_name(a, "Sort gates");
	s->parts = combo({ "All parts", "NAND only", "NOR only" }, prefs().paletteParts, [s](int i) {
		if (!s->filling && i >= 0) sidepanel::setParts(i);
	});
	gtk_widget_set_name(s->parts, "palette-parts");
	if (AtkObject* a = gtk_widget_get_accessible(s->parts)) atk_object_set_name(a, "Parts");
	r.add("Parts", s->parts,
	      "NAND only or NOR only: the side panel offers just that gate, switches, lights and your own parts, so you build the rest yourself. "
	      "Circuits aren't changed.");
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	s->list = gtk_list_box_new();
	gtk_widget_set_name(s->list, "category-order");
	gtk_list_box_set_selection_mode(GTK_LIST_BOX(s->list), GTK_SELECTION_BROWSE);
	gtk_widget_set_tooltip_text(s->list, "Alt+Up and Alt+Down move the selected category.");
	if (AtkObject* a = gtk_widget_get_accessible(s->list)) {
		atk_object_set_name(a, "Categories");
		atk_object_set_description(a, "The order of the category menu. Alt+Up and Alt+Down move the selected category.");
	}
	GtkWidget* frame = gtk_frame_new(nullptr);
	gtk_container_add(GTK_CONTAINER(frame), s->list);
	gtk_widget_set_halign(frame, GTK_ALIGN_START);
	gtk_widget_set_size_request(frame, 260, -1);
	gtk_box_pack_start(GTK_BOX(box), frame, FALSE, FALSE, 0);
	GtkWidget* buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	auto move = [s](int delta) {
		const std::string t = selectedCategory(s);
		if (!t.empty()) sidepanel::moveCategory(t, delta);
	};
	s->up = button("Move Up", [move] { move(-1); });
	s->down = button("Move Down", [move] { move(1); });
	s->reset = button("Reset", [] { sidepanel::resetOrder(); });
	gtk_box_pack_start(GTK_BOX(buttons), s->up, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(buttons), s->down, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(buttons), s->reset, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), buttons, FALSE, FALSE, 0);
	r.add("Categories", box, "The order of the category menu, and of Shift+1…Shift+0. My Parts stays last.");
	s->side = combo({ "Left", "Right" }, prefs().panelRight ? 1 : 0, [s](int i) {
		if (!s->filling && i >= 0) sidepanel::setRight(i == 1);
	});
	r.add("Panel side", s->side, "Which side of the canvas the side panel sits on.");
	if (AtkObject* a = gtk_widget_get_accessible(s->side)) atk_object_set_name(a, "Panel side");
	// The list from the keyboard: Alt+Up and Alt+Down move the selected category (as Move Up and Down).
	g_signal_connect(s->list, "key-press-event", CL_CALLBACK(+[](GtkWidget*, GdkEventKey* e, gpointer p) -> gboolean {
		SidePanelRows* s = static_cast<SidePanelRows*>(p);
		if ((e->state & gtk_accelerator_get_default_mod_mask()) != GDK_MOD1_MASK) return FALSE;
		const bool up = e->keyval == GDK_KEY_Up || e->keyval == GDK_KEY_KP_Up, down = e->keyval == GDK_KEY_Down || e->keyval == GDK_KEY_KP_Down;
		if (!up && !down) return FALSE;
		GtkWidget* b = up ? s->up : s->down;
		if (gtk_widget_is_sensitive(b)) gtk_button_clicked(GTK_BUTTON(b));
		else gtk_widget_error_bell(b);
		return TRUE;
	}), s);
	g_signal_connect(s->list, "row-selected", CL_CALLBACK(+[](GtkListBox*, GtkListBoxRow* row, gpointer p) {
		SidePanelRows* s = static_cast<SidePanelRows*>(p);
		if (s->filling) return;
		const int i = row ? gtk_list_box_row_get_index(row) : -1;
		const int n = (int)sidepanel::titles().size();
		const bool all = prefs().paletteParts == CL_PALETTE_PARTS_ALL;
		gtk_widget_set_sensitive(s->up, all && i > 0);
		gtk_widget_set_sensitive(s->down, all && i >= 0 && i < n - 1);
	}), s);
	// Gone with the list (before its rows go, so their going reaches nothing).
	g_signal_connect(s->list, "destroy", CL_CALLBACK(+[](GtkWidget* list, gpointer p) {
		g_signal_handlers_disconnect_by_data(list, p);
		if (g_sideRows == p) g_sideRows = nullptr;
		delete static_cast<SidePanelRows*>(p);
	}), s);
	showSidePanelRows(s, "");
}

GtkWidget* appearancePage() {
	Rows r;
	Prefs& p = prefs();
	r.add("Theme at launch", combo({ "Match System", "Light", "Dark", "Same as Last Time" }, p.themeMode, [](int i) {
		prefs().themeMode = i;
		if (i == 1) prefs().dark = false;
		else if (i == 2) prefs().dark = true;
		else if (i == 0) prefs().dark = systemPrefersDark();
		prefs().save();
		applyTheme();
	}), "Which theme the app opens in. The View menu and Ctrl+Shift+D switch it any time.");
	r.add("App colour", accentSwatches(),
	      "Selections, highlights and buttons. CedarLogic is the icon's green. Wires have colours of their own, under Wire colours below.");
	r.add("Tabs", combo({ "Modern", "Classic" }, p.classicTabs ? 1 : 0, [](int i) { prefs().classicTabs = i == 1; apply(); }),
	      "Modern tabs drag to reorder or to split the view, and rename with a double-click. Classic are plain segments.");
	r.add("Canvas", check("Show the grid", p.showGrid, [](bool on) { prefs().showGrid = on; apply(); }),
	      "The background grid gates snap to. Printing never includes it.");
	r.add("Grid style", combo({ "Lines", "Dots" }, p.gridStyle, [](int i) { prefs().gridStyle = i; apply(); }),
	      "Dots are quieter; lines make alignment easier to see.");
	r.add("", check("Darker line every 5 squares", p.majorGrid, [](bool on) { prefs().majorGrid = on; apply(); }),
	      "Makes distances easy to judge at a glance.");
	r.add("Wire thickness", combo({ "Thin", "Normal", "Thick" }, p.wireThickness, [](int i) { prefs().wireThickness = i; apply(); }),
	      "On screen only. Printouts always use the standard weight.");
	WireColors* colors = new WireColors();   // (goes with its widget)
	colors->low = combo({ "Silver", "Slate blue", "Soft white", "Classic grey" }, p.lowWire, [colors](int i) {
		prefs().lowWire = i;
		apply();
		colors->show();
	});
	colors->lowHint = r.add("Low wires", colors->low, kLowWiresHint);
	colors->hint = r.add("Wire colours", colors->box, wireColorsHint());
	colors->show();
	r.add("", check("Show dots at wire bends", p.wireDots, [](bool on) { prefs().wireDots = on; apply(); }),
	      "Marks every corner of a wire. Junctions where wires join always get a dot.");
	r.add("Wire dot size", slider(0.08, 0.4, 0.01, p.wireDotSize, "%.2f", [](double v) { prefs().wireDotSize = v; apply(); }),
	      "Radius of the dots on wires, in grid units.");
	r.add("Gate size", slider(36, 96, 1, p.gateSize, "%.0f", [](double v) { prefs().gateSize = (int)v; apply(); }),
	      "How big the gates in the side panel are; the panel widens to fit them.");
	GtkWidget* side = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_box_pack_start(GTK_BOX(side), check("Show gate names", p.showGateNames, [](bool on) { prefs().showGateNames = on; apply(); }), FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(side), check("Show category shortcuts", p.showCategoryKeys, [](bool on) { prefs().showCategoryKeys = on; apply(); }),
	                   FALSE, FALSE, 0);
	r.add("Side panel", side, "The names under the gates, and Shift+1…Shift+0 beside the categories that jump to them.");
	addSidePanelRows(r);
	return r.grid;
}

GtkWidget* canvasPage() {
	Rows r;
	Prefs& p = prefs();
	r.add("Wires", check("Show a wire's value when you rest on it", p.wireValueTag, [](bool on) { prefs().wireValueTag = on; apply(); }),
	      "Pointing at a wire always lights up all of it. This also shows what it carries after a moment: 0, 1, Z (floating) or ! (a conflict).");
	r.add("Mouse wheel", combo({ "Zooms", "Moves around" }, p.mouseWheel, [](int i) { prefs().mouseWheel = i; apply(); }));
	r.add("", check("Reverse zoom direction", p.reverseWheel, [](bool on) { prefs().reverseWheel = on; apply(); }),
	      "Rolling the wheel away from you zooms in. Turn this on if it zooms out for you instead (some mice and settings reverse the wheel).");
	r.add("Touchpad scroll", combo({ "Zooms", "Moves around" }, p.touchpadScroll, [](int i) { prefs().touchpadScroll = i; apply(); }),
	      "Pinching always zooms.");
	r.add("", check("Reverse zoom direction", p.reverseTouchpad, [](bool on) { prefs().reverseTouchpad = on; apply(); }),
	      "Only matters when touchpad scrolling zooms. Ctrl+scroll always zooms; Shift+scroll always moves sideways.");
	r.add("Right-click", check("Rotates the gate", p.rightClickRotate, [](bool on) { prefs().rightClickRotate = on; apply(); }),
	      "Off: right-clicking a gate opens a menu with Rotate, Delete and more.");
	r.add("Duplicate", combo({ "Leaves the clipboard alone", "Copies to the clipboard too" }, p.duplicateUsesClipboard ? 1 : 0,
	                         [](int i) { prefs().duplicateUsesClipboard = i == 1; apply(); }),
	      "Second option: the copy stays on the clipboard, so paste makes more of it.");
	r.add("New pages", combo({ "Share links with the other pages", "Start on their own" }, p.newPagesShareLinks ? 0 : 1,
	                         [](int i) { prefs().newPagesShareLinks = i == 0; apply(); }),
	      "TO and FROM links of the same name connect across pages that share links. Right-click a tab to choose which pages connect.");
	r.add("Tidy Up", combo({ "Keeps my layout", "Rearranges everything" }, p.tidyMode, [](int i) { prefs().tidyMode = i; apply(); }),
	      "Keeps my layout: lines gates up where they are. Rearranges everything: lays the circuit out by signal flow. The Edit menu always has the other one.");
	return r.grid;
}

GtkWidget* toolbarPage() {
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_widget_set_margin_start(box, kMargin);
	gtk_widget_set_margin_end(box, kMargin);
	gtk_widget_set_margin_top(box, 18);
	gtk_widget_set_margin_bottom(box, 22);
	struct Style { int id; const char* name; const char* blurb; };
	static const Style styles[] = {
		{ 3, "Seamless", "Blends into the canvas like one surface. Tools stay quiet until you point at them." },
		{ 0, "Classic", "Tools in tidy rounded groups, everything in reach." },
		{ 2, "Minimal", "Just the essentials and your file name; the rest is in the menus." },
	};
	GSList* group = nullptr;
	for (const Style& st : styles) {
		GtkWidget* item = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
		gtk_widget_set_margin_top(item, 6);
		gtk_widget_set_margin_bottom(item, 6);
		GtkWidget* radio = gtk_radio_button_new_with_label(group, st.name);
		group = gtk_radio_button_get_group(GTK_RADIO_BUTTON(radio));
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(radio), prefs().toolbarStyle == st.id);
		gtk_style_context_add_class(gtk_widget_get_style_context(radio), "style-name");
		const int id = st.id;
		on(radio, "toggled", [radio, id] {
			if (!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(radio))) return;
			prefs().toolbarStyle = id;
			apply();
		});
		GtkWidget* blurb = gtk_label_new(st.blurb);
		hintStyle(blurb);
		gtk_widget_set_margin_start(blurb, 26);
		StylePicture* pic = new StylePicture(st.id);
		gtk_widget_set_margin_start(pic->widget(), 26);
		gtk_widget_set_margin_top(pic->widget(), 2);
		owned(pic);
		gtk_box_pack_start(GTK_BOX(item), radio, FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(item), blurb, FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(item), pic->widget(), FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(box), item, FALSE, FALSE, 0);
	}
	GtkWidget* heading = gtk_label_new("Show in the toolbar:");
	gtk_style_context_add_class(gtk_widget_get_style_context(heading), "heading");
	gtk_label_set_xalign(GTK_LABEL(heading), 0);
	gtk_widget_set_margin_top(heading, 14);
	gtk_box_pack_start(GTK_BOX(box), heading, FALSE, FALSE, 0);
	GtkWidget* grid = gtk_grid_new();
	gtk_grid_set_column_spacing(GTK_GRID(grid), 18);
	gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
	gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);   // three even columns; a long name wraps in its own
	gtk_widget_set_margin_top(grid, 10);
	const int groups[] = { TGFile, TGUndo, TGClipboard, TGZoom, TGSim, TGRun, TGDraw, TGLock, TGTab, TGFeedback };
	int i = 0;
	for (int g : groups) {
		GtkWidget* c = check(toolGroupName(g), (prefs().toolbarHidden & (1 << g)) == 0, [g](bool on) {
			if (on) prefs().toolbarHidden &= ~(1 << g);
			else prefs().toolbarHidden |= 1 << g;
			apply();
		});
		gtk_grid_attach(GTK_GRID(grid), c, i % 3, i / 3, 1, 1);
		i++;
	}
	gtk_grid_attach(GTK_GRID(grid), check("Circuit name", prefs().showTitle, [](bool on) { prefs().showTitle = on; apply(); }), i % 3, i / 3, 1, 1);
	i++;
	GtkWidget* stepClock = check("Step Clock", prefs().showStepClock, [](bool on) { prefs().showStepClock = on; apply(); });
	gtk_widget_set_tooltip_text(stepClock, "Show Step Clock in the toolbar and the Simulation View bar. "
	                                       "Clicking a clock set to \u201COnly on Step Clock\u201D steps it too.");
	gtk_grid_attach(GTK_GRID(grid), stepClock, i % 3, i / 3, 1, 1);
	i++;
	gtk_grid_attach(GTK_GRID(grid), check("Dark mode switch", prefs().showThemeToggle, [](bool on) { prefs().showThemeToggle = on; apply(); }),
	                i % 3, i / 3, 1, 1);
	gtk_box_pack_start(GTK_BOX(box), grid, FALSE, FALSE, 0);
	GtkWidget* hint = gtk_label_new("Applies to every style. Hidden tools are still in the menus and keep their shortcuts.");
	hintStyle(hint);
	gtk_widget_set_margin_top(hint, 10);
	gtk_box_pack_start(GTK_BOX(box), hint, FALSE, FALSE, 0);
	return box;
}

// ---- Shortcuts -----------------------------------------------------------------------

GtkWidget* keyCaps(const std::string& accel) {
	GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3);
	for (const std::string& cap : shortcuts::caps(accel)) {
		GtkWidget* l = gtk_label_new(cap.c_str());
		gtk_style_context_add_class(gtk_widget_get_style_context(l), "keycap");
		gtk_box_pack_start(GTK_BOX(row), l, FALSE, FALSE, 0);
	}
	return row;
}

void fillShortcuts(SettingsWindow* s);

void stopRecording(SettingsWindow* s) {
	s->recording = nullptr;
	s->recordButton = nullptr;
}

void shortcutRow(SettingsWindow* s, GtkWidget* list, const shortcuts::Action& a) {
	GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	GtkWidget* name = gtk_label_new(a.name);
	gtk_label_set_xalign(GTK_LABEL(name), 0);
	gtk_box_pack_start(GTK_BOX(row), name, TRUE, TRUE, 0);
	if (shortcuts::isCustom(a)) {
		const std::string def = a.keys;
		GtkWidget* back = gtk_button_new_from_icon_name("edit-undo-symbolic", GTK_ICON_SIZE_MENU);
		gtk_button_set_relief(GTK_BUTTON(back), GTK_RELIEF_NONE);
		const std::string first = def.substr(0, def.find('|'));
		const std::string backTo = "Back to " + (first.empty() ? std::string("none") : shortcuts::label(first));
		gtk_widget_set_tooltip_text(back, backTo.c_str());
		if (AtkObject* acc = gtk_widget_get_accessible(back)) atk_object_set_name(acc, (std::string(a.name) + ": " + backTo).c_str());
		const shortcuts::Action* ap = &a;
		on(back, "clicked", [s, ap] {
			shortcuts::reset(*ap);
			if (CircuitWindow* w = front()) shortcuts::apply(w->application());
			fillShortcuts(s);
		});
		gtk_box_pack_start(GTK_BOX(row), back, FALSE, FALSE, 0);
	}
	GtkWidget* keys = gtk_button_new();
	gtk_widget_set_name(keys, "shortcut-keys");
	gtk_button_set_relief(GTK_BUTTON(keys), GTK_RELIEF_NONE);
	gtk_widget_set_size_request(keys, 130, -1);
	const std::string k = shortcuts::keys(a);
	if (s->recording == &a) {
		GtkWidget* l = gtk_label_new("Press keys…");
		gtk_style_context_add_class(gtk_widget_get_style_context(l), "recording");
		gtk_container_add(GTK_CONTAINER(keys), l);
		s->recordButton = keys;
	} else if (k.empty()) {
		GtkWidget* l = gtk_label_new("None");
		gtk_style_context_add_class(gtk_widget_get_style_context(l), "dim-label");
		gtk_container_add(GTK_CONTAINER(keys), l);
	} else {
		GtkWidget* caps = keyCaps(k);
		gtk_widget_set_halign(caps, GTK_ALIGN_END);
		gtk_container_add(GTK_CONTAINER(keys), caps);
	}
	// For a screen reader: the command and its keys ("Duplicate: Ctrl+D"), not the first key cap alone.
	if (AtkObject* acc = gtk_widget_get_accessible(keys))
		atk_object_set_name(acc, (std::string(a.name) + ": " + (s->recording == &a ? std::string("press the new keys") : k.empty() ? std::string("none")
		                                                                                                                       : shortcuts::label(k.substr(0, k.find('|'))))).c_str());
	const shortcuts::Action* ap = &a;
	on(keys, "clicked", [s, ap] {
		s->recording = s->recording == ap ? nullptr : ap;
		gtk_label_set_text(GTK_LABEL(s->shortcutNote), "Press the new keys. Escape keeps what was there; Backspace removes it.");
		fillShortcuts(s);
		gtk_widget_grab_focus(s->win);
	});
	gtk_box_pack_start(GTK_BOX(row), keys, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(list), row, FALSE, FALSE, 0);
}

void fillShortcuts(SettingsWindow* s) {
	GtkWidget* list = s->shortcutList;
	if (list == nullptr) return;
	GList* kids = gtk_container_get_children(GTK_CONTAINER(list));
	for (GList* k = kids; k; k = k->next) gtk_widget_destroy(GTK_WIDGET(k->data));
	g_list_free(kids);
	gchar* q = g_utf8_strdown(s->shortcutSearch.c_str(), -1);
	const std::string query = q ? q : "";
	g_free(q);
	std::string section;
	for (const shortcuts::Action& a : shortcuts::all()) {
		gchar* n = g_utf8_strdown((std::string(a.name) + " " + a.section).c_str(), -1);
		const bool match = query.empty() || (n && std::string(n).find(query) != std::string::npos);
		g_free(n);
		if (!match) continue;
		if (section != a.section) {
			section = a.section;
			gchar* up = g_utf8_strup(a.section, -1);
			GtkWidget* h = gtk_label_new(up);
			g_free(up);
			gtk_style_context_add_class(gtk_widget_get_style_context(h), "section");
			gtk_label_set_xalign(GTK_LABEL(h), 0);
			gtk_widget_set_margin_top(h, 10);
			gtk_box_pack_start(GTK_BOX(list), h, FALSE, FALSE, 0);
		}
		shortcutRow(s, list, a);
	}
	if (query.empty()) {
		GtkWidget* h = gtk_label_new("FIXED");
		gtk_style_context_add_class(gtk_widget_get_style_context(h), "section");
		gtk_label_set_xalign(GTK_LABEL(h), 0);
		gtk_widget_set_margin_top(h, 10);
		gtk_box_pack_start(GTK_BOX(list), h, FALSE, FALSE, 0);
		struct Fixed { const char* keys; const char* what; };
		static const Fixed fixed[] = {
			{ "space", "Tap: zoom to fit. Hold and drag: move around. In Simulation View: pause" },
			{ "Escape", "Cancel a drag, paste or connection; leave Simulation View" },
			{ "Delete", "Delete the selection" },
			{ "Up", "Arrows nudge the selection, or move around" },
			{ "<Shift>1", "Shift+1…Shift+0: jump to a gate category" },
			{ "<Primary>Tab", "Switch tabs: tap for the last one, hold for a picture of each" },
		};
		for (const Fixed& f : fixed) {
			GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
			GtkWidget* l = gtk_label_new(f.what);
			gtk_style_context_add_class(gtk_widget_get_style_context(l), "dim-label");
			gtk_label_set_xalign(GTK_LABEL(l), 0);
			gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
			gtk_box_pack_start(GTK_BOX(row), l, TRUE, TRUE, 0);
			GtkWidget* caps = keyCaps(f.keys);
			gtk_widget_set_margin_end(caps, 12);
			gtk_box_pack_start(GTK_BOX(row), caps, FALSE, FALSE, 0);
			gtk_box_pack_start(GTK_BOX(list), row, FALSE, FALSE, 0);
		}
	}
	gtk_widget_show_all(list);
}

GtkWidget* shortcutsPage(SettingsWindow* s) {
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
	gtk_widget_set_margin_start(box, kMargin);
	gtk_widget_set_margin_end(box, kMargin);
	gtk_widget_set_margin_top(box, 18);
	gtk_widget_set_margin_bottom(box, 20);
	GtkWidget* top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	GtkWidget* search = gtk_search_entry_new();
	gtk_entry_set_placeholder_text(GTK_ENTRY(search), "Search shortcuts");
	if (AtkObject* acc = gtk_widget_get_accessible(search)) atk_object_set_name(acc, "Search shortcuts");
	gtk_widget_set_size_request(search, 220, -1);
	on(search, "search-changed", [s, search] { s->shortcutSearch = gtk_entry_get_text(GTK_ENTRY(search)); fillShortcuts(s); });
	gtk_box_pack_start(GTK_BOX(top), search, FALSE, FALSE, 0);
	GtkWidget* restore = button("Restore Defaults", [s] {
		shortcuts::resetAll();
		if (CircuitWindow* w = front()) shortcuts::apply(w->application());
		gtk_label_set_text(GTK_LABEL(s->shortcutNote), "Every shortcut is back to how it came.");
		fillShortcuts(s);
	});
	gtk_box_pack_end(GTK_BOX(top), restore, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), top, FALSE, FALSE, 0);
	s->shortcutNote = gtk_label_new("Click a shortcut, then press the new keys. Keys without Ctrl or Alt work while the canvas has the keyboard.");
	hintStyle(s->shortcutNote);
	gtk_box_pack_start(GTK_BOX(box), s->shortcutNote, FALSE, FALSE, 0);
	GtkWidget* scroll = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
	// As tall as the screen leaves room for, up to 380 (fitPage).
	gtk_widget_set_size_request(scroll, -1, 380);
	g_object_set_data(G_OBJECT(scroll), kFitList, GINT_TO_POINTER(380));
	s->shortcutList = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
	gtk_container_add(GTK_CONTAINER(scroll), s->shortcutList);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	fillShortcuts(s);
	return box;
}

// ---- Privacy: crash reports and usage stats (Privacy.h) -------------------------------

// A switch for a page row (left-aligned; greyed out when `enabled` is false).
GtkWidget* toggle(bool value, bool enabled, std::function<void(bool)> changed) {
	GtkWidget* sw = gtk_switch_new();
	gtk_switch_set_active(GTK_SWITCH(sw), value);
	gtk_widget_set_halign(sw, GTK_ALIGN_START);
	gtk_widget_set_sensitive(sw, enabled);
	on(sw, "notify::active", [sw, changed] { changed(gtk_switch_get_active(GTK_SWITCH(sw)) != FALSE); });
	return sw;
}

GtkWidget* privacyPage() {
	Rows r;
	// Crash reports (CrashReports.h): on starts them now, off takes effect the next time CedarLogic opens.
	r.add("Crash reports", toggle(privacy::crashAllowed() == 1 && !privacy::crashPolicyOff(), !privacy::crashPolicyOff(), [](bool v) {
		privacy::record(privacy::Choice::Custom, v, privacy::usageOn());
	}), privacy::crashHint());
	GtkWidget* usageSwitch = toggle(privacy::usageOn() && privacy::usageOffered(), privacy::usageOffered(), [](bool v) {
		privacy::record(privacy::Choice::Custom, privacy::crashAllowed() == 1, v);
	});
	gtk_widget_set_name(usageSwitch, "privacy-usage-switch");
	r.add("Usage stats", usageSwitch, privacy::usageHint());
	GtkWidget* see = button("See exactly what's sent", [] {
		GtkWidget* w = settings::window();
		privacy::showWhatsSent(w ? GTK_WINDOW(w) : nullptr);
	});
	r.add("What's sent", see, privacy::kIdLine);
	GtkWidget* last = gtk_label_new(privacy::lastSentLine().c_str());
	gtk_label_set_xalign(GTK_LABEL(last), 0);
	gtk_label_set_line_wrap(GTK_LABEL(last), TRUE);
	gtk_label_set_max_width_chars(GTK_LABEL(last), 20);
	gtk_widget_set_margin_top(last, 5);
	r.add("Last sent", last);
	GtkWidget* forget = gtk_button_new_with_label("Delete what's been sent");
	gtk_widget_set_halign(forget, GTK_ALIGN_START);
	GtkWidget* forgetHint = r.add("", forget, "The server deletes everything sent under this computer's id; if usage stats stay on, a new id starts.");
	gtk_widget_set_sensitive(forget, privacy::usageOn() && privacy::usageOffered());
	// The page's lines as things change (the switch, a send, a delete); gone with the page.
	struct Live { GtkWidget* last; GtkWidget* forget; GtkWidget* hint; };
	Live* live = new Live{ last, forget, forgetHint };
	g_object_set_data_full(G_OBJECT(last), "cl-live", live, [](gpointer p) { delete static_cast<Live*>(p); });
	static Live* g_live = nullptr;
	g_live = live;
	g_signal_connect(last, "destroy", CL_CALLBACK(+[](GtkWidget*, gpointer p) { if (g_live == p) g_live = nullptr; }), live);
	usagestats::onChange([] {
		if (g_live == nullptr) return;
		gtk_label_set_text(GTK_LABEL(g_live->last), privacy::lastSentLine().c_str());
		gtk_widget_set_sensitive(g_live->forget, privacy::usageOn() && privacy::usageOffered());
	});
	on(forget, "clicked", [] {
		if (g_live == nullptr) return;
		gtk_widget_set_sensitive(g_live->forget, FALSE);
		if (g_live->hint) gtk_label_set_text(GTK_LABEL(g_live->hint), "Deleting\u2026");
		usagestats::deleteSent([](bool done) {
			if (g_live == nullptr) return;
			if (g_live->hint)
				gtk_label_set_text(GTK_LABEL(g_live->hint), done ? "Deleted: the server has nothing from this computer now."
				                                               : "Couldn't reach the server. It's asked again the next time CedarLogic opens.");
			gtk_label_set_text(GTK_LABEL(g_live->last), privacy::lastSentLine().c_str());
			gtk_widget_set_sensitive(g_live->forget, privacy::usageOn() && privacy::usageOffered());
		});
	});
	return r.grid;
}

GtkWidget* buildPage(SettingsWindow* s, int page) {
	s->shortcutList = nullptr;
	s->recording = nullptr;
	switch (page) {
	case Appearance: return appearancePage();
	case CanvasPage: return canvasPage();
	case ToolbarPage: return toolbarPage();
	case ActionsPage: return actions::settingsPage();
	case ShortcutsPage: return shortcutsPage(s);
	case SyncPage: return syncui::settingsPage();
	case PrivacyPage: return privacyPage();
	default: return generalPage();
	}
}

void walk(GtkWidget* w, const std::function<void(GtkWidget*)>& f) {
	f(w);
	if (!GTK_IS_CONTAINER(w)) return;
	GList* kids = gtk_container_get_children(GTK_CONTAINER(w));
	for (GList* k = kids; k; k = k->next) walk(GTK_WIDGET(k->data), f);
	g_list_free(kids);
}

// A page's checkboxes and choices wrap their words rather than widening it.
void tidy(GtkWidget* page) {
	walk(page, [](GtkWidget* w) {
		if (!GTK_IS_CHECK_BUTTON(w)) return;
		GtkWidget* l = gtk_bin_get_child(GTK_BIN(w));
		if (!l || !GTK_IS_LABEL(l) || gtk_label_get_line_wrap(GTK_LABEL(l))) return;
		gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
		gtk_label_set_line_wrap_mode(GTK_LABEL(l), PANGO_WRAP_WORD_CHAR);
		gtk_label_set_xalign(GTK_LABEL(l), 0);
	});
}

// The page's width: the Mac's 640, or the screen's, if that's less. Every
// page has the same.
int pageWidth(SettingsWindow* s) { return std::min((int)kWidth, usableArea(s->win).width); }

// The most a page can be before it scrolls: the room on the screen
// (usableArea) under the page bar.
int roomForPage(SettingsWindow* s) { return std::max(160, usableArea(s->win).height - (int)kBarH); }

// The page's lists (kFitList) as tall as they can be with all of the page on
// the screen: their tallest, less what the page is over, down to kMinList.
void fitLists(SettingsWindow* s, int width, int room) {
	std::vector<GtkWidget*> lists;
	walk(s->pageWidget, [&](GtkWidget* w) { if (g_object_get_data(G_OBJECT(w), kFitList)) lists.push_back(w); });
	if (lists.empty()) return;
	for (GtkWidget* l : lists) gtk_widget_set_size_request(l, -1, GPOINTER_TO_INT(g_object_get_data(G_OBJECT(l), kFitList)));
	int minH = 0, natH = 0;
	gtk_widget_get_preferred_height_for_width(s->pageWidget, width, &minH, &natH);
	const int over = natH - room;
	if (over <= 0) return;
	const int n = (int)lists.size();
	for (GtkWidget* l : lists) {
		const int tallest = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(l), kFitList));
		gtk_widget_set_size_request(l, -1, std::max(kMinList, tallest - (over + n - 1) / n));
	}
}

// After a page grows, its bottom stays on the screen: on X, where a window
// can be moved, it moves up as far as it needs. (Wayland places windows
// itself; there the first height, show's, keeps it clear.)
void keepOnScreen(SettingsWindow* s, int height) {
	if (!gtk_widget_get_realized(s->win) || strcmp(G_OBJECT_TYPE_NAME(gtk_widget_get_display(s->win)), "GdkX11Display") != 0) return;
	const GdkRectangle a = usableArea(s->win);
	int x = 0, y = 0;
	gtk_window_get_position(GTK_WINDOW(s->win), &x, &y);
	if (y + height > a.y + a.height) gtk_window_move(GTK_WINDOW(s->win), x, std::max(a.y, a.y + a.height - height));
}

// When the page scrolls, its right margin makes room for the scroll bar,
// which GTK lays over the page: a thin one (Adwaita's) fits in the margin,
// a wide one (PiXflat's, 30 points) would cover the ends of the lines.
void roomForBar(SettingsWindow* s, bool scrolls) {
	GtkWidget* pg = s->pageWidget;
	if (!g_object_get_data(G_OBJECT(pg), "cl-margin-end"))
		g_object_set_data(G_OBJECT(pg), "cl-margin-end", GINT_TO_POINTER(gtk_widget_get_margin_end(pg) + 1));
	const int own = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(pg), "cl-margin-end")) - 1;
	int bar = 0;
	if (GtkWidget* sb = gtk_scrolled_window_get_vscrollbar(GTK_SCROLLED_WINDOW(s->scroll))) gtk_widget_get_preferred_width(sb, nullptr, &bar);
	gtk_widget_set_margin_end(pg, own + (scrolls ? std::max(0, bar - 8) : 0));
}

// The page's size: the page width, and its own height or as much as the
// screen has room for (it scrolls then), so every setting can be reached on
// a small screen. The window follows (it isn't resizable: it takes the size
// of what's in it). Until it's placed (show), as tall as there's room for.
void fitPage(SettingsWindow* s) {
	if (s->pageWidget == nullptr) return;
	tidy(s->pageWidget);
	const int width = pageWidth(s), room = roomForPage(s);
	roomForBar(s, false);
	fitLists(s, width, room);
	int minH = 0, natH = 0;
	gtk_widget_get_preferred_height_for_width(s->pageWidget, width, &minH, &natH);
	if (natH > room) {
		roomForBar(s, true);
		fitLists(s, width, room);
		gtk_widget_get_preferred_height_for_width(s->pageWidget, width, &minH, &natH);
	}
	const int height = s->settle ? room : std::min(natH, room);
	gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(s->scroll), width);
	gtk_widget_set_size_request(s->scroll, width, height);
	gtk_widget_set_size_request(s->bar->widget(), width, (int)kBarH);
	keepOnScreen(s, height + (int)kBarH);
}

void putPage(SettingsWindow* s) {
	// The old page goes with the viewport the scroller wrapped it in (the
	// scroller's child), so the new one has the place to itself.
	if (GtkWidget* old = gtk_bin_get_child(GTK_BIN(s->scroll))) gtk_widget_destroy(old);
	s->pageWidget = nullptr;
	GtkWidget* pg = buildPage(s, s->page);
	gtk_widget_show_all(pg);
	s->pageWidget = pg;
	gtk_container_add(GTK_CONTAINER(s->scroll), pg);
	gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(s->scroll)), 0);
	fitPage(s);
}

// The page switch, as the Mac's: the old page fades out, the window takes
// the new one's height (in one step, while nothing shows, so a slow screen
// doesn't resize it frame by frame), then the new page fades in. About
// 0.25 s in all; none of it without the desktop's animations, and a slow
// frame skips to the end (anim::fadeTo).
void select(SettingsWindow* s, int page, bool animated) {
	s->page = page;
	s->bar->page = page;
	s->bar->redraw();
	gtk_window_set_title(GTK_WINDOW(s->win), kTitles[page]);
	if (!animated || !anim::enabled() || s->pageWidget == nullptr || !gtk_widget_get_mapped(s->scroll)) {
		s->swapping = false;
		putPage(s);
		anim::fadeTo(s->scroll, 1, 0);
		return;
	}
	if (s->swapping) return;   // already on its way out: the newest page goes in
	s->swapping = true;
	anim::fadeTo(s->scroll, 0, 0.09, [](GtkWidget* scroll, gpointer data) {
		SettingsWindow* s = static_cast<SettingsWindow*>(data);
		if (g_settings != s) return;
		s->swapping = false;
		putPage(s);
		anim::fadeTo(scroll, 1, 0.16);
	}, s);
}

void PageBar::mouseDown(int b, float x, float y, bool, GdkEventButton* e) {
	const int bi = buttons.at(x, y);
	if (bi >= 0) { if (b == 1) buttons.pressed = bi; return; }
	const int i = itemAt(x, y);
	if (i >= 0 && b == 1) {
		if (i != page) select(owner, i, true);
		return;
	}
	titleRowPress(GTK_WINDOW(gtk_widget_get_toplevel(area)), e, false);
}

}  // namespace

void show(CircuitWindow* from, int page) {
	if (g_settings) {
		if (page >= 0 && page != g_settings->page) select(g_settings, page, true);
		gtk_window_present(GTK_WINDOW(g_settings->win));
		return;
	}
	SettingsWindow* s = new SettingsWindow();
	g_settings = s;
	s->win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(s->win, "settings");
	gtk_window_set_resizable(GTK_WINDOW(s->win), FALSE);
	gtk_window_set_icon_name(GTK_WINDOW(s->win), "cedarlogic");
	if (from) gtk_window_set_transient_for(GTK_WINDOW(s->win), from->window());
	gtk_window_set_position(GTK_WINDOW(s->win), GTK_WIN_POS_CENTER_ON_PARENT);
	s->bar = new PageBar(s);
	gtk_window_set_titlebar(GTK_WINDOW(s->win), s->bar->widget());
	s->holder = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_container_add(GTK_CONTAINER(s->win), s->holder);
	s->scroll = gtk_scrolled_window_new(nullptr, nullptr);
	// Across, the page has the window's width and no more (EXTERNAL: no
	// scroll bar, and the page's own width never widens the window); down,
	// it scrolls when the screen is too short for it.
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(s->scroll), GTK_POLICY_EXTERNAL, GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(s->scroll), GTK_SHADOW_NONE);
	gtk_box_pack_start(GTK_BOX(s->holder), s->scroll, TRUE, TRUE, 0);
	g_signal_connect(s->win, "key-press-event", CL_CALLBACK(+[](GtkWidget* w, GdkEventKey* e, gpointer data) -> gboolean {
		SettingsWindow* s = static_cast<SettingsWindow*>(data);
		if (s->recording) {
			// The keys for the action being changed.
			if (e->keyval == GDK_KEY_Escape) { s->recording = nullptr; fillShortcuts(s); return TRUE; }
			const shortcuts::Action* a = s->recording;
			if (e->keyval == GDK_KEY_BackSpace || e->keyval == GDK_KEY_Delete) {
				shortcuts::set(*a, "");
			} else {
				const std::string accel = shortcuts::fromEvent(e);
				if (accel.empty()) return TRUE;   // a modifier on its own: keep waiting
				// The fixed keys would never reach it (or a menu's would stop them working).
				const std::string kept = shortcuts::reserved(e);
				if (!kept.empty()) {
					gtk_label_set_text(GTK_LABEL(s->shortcutNote),
					                   (shortcuts::label(accel) + " is kept for " + kept + ". Press other keys, or Escape.").c_str());
					return TRUE;
				}
				const std::string loser = shortcuts::set(*a, accel);
				if (!loser.empty())
					if (const shortcuts::Action* l = shortcuts::find(loser)) {
						const std::string left = shortcuts::keys(*l);
						gtk_label_set_text(GTK_LABEL(s->shortcutNote),
						                   (shortcuts::label(accel) + " was “" + l->name + "”; " +
						                    (left.empty() ? std::string("that one has no shortcut now.") : "that one keeps " + shortcuts::label(left) + ".")).c_str());
					}
			}
			s->recording = nullptr;
			if (CircuitWindow* f = front()) shortcuts::apply(f->application());
			fillShortcuts(s);
			return TRUE;
		}
		// Escape closes, as every other window does; a field being typed in lets go first.
		if (e->keyval == GDK_KEY_Escape) {
			GtkWidget* focus = gtk_window_get_focus(GTK_WINDOW(w));
			// A search with something in it: cleared first.
			if (focus && GTK_IS_SEARCH_ENTRY(focus) && *gtk_entry_get_text(GTK_ENTRY(focus))) { gtk_entry_set_text(GTK_ENTRY(focus), ""); return TRUE; }
			if (focus && GTK_IS_ENTRY(focus)) { gtk_window_set_focus(GTK_WINDOW(w), nullptr); return TRUE; }
			gtk_widget_destroy(w);
			return TRUE;
		}
		// Ctrl+Tab and Ctrl+Shift+Tab go through the pages.
		if ((e->state & GDK_CONTROL_MASK) && (e->keyval == GDK_KEY_Tab || e->keyval == GDK_KEY_ISO_Left_Tab)) {
			const int d = e->keyval == GDK_KEY_ISO_Left_Tab || (e->state & GDK_SHIFT_MASK) ? PageCount - 1 : 1;
			select(s, (s->page + d) % PageCount, true);
			return TRUE;
		}
		return FALSE;
	}), s);
	g_signal_connect(s->win, "destroy", CL_CALLBACK(+[](GtkWidget*, gpointer data) {
		SettingsWindow* s = static_cast<SettingsWindow*>(data);
		if (g_settings == s) g_settings = nullptr;
		if (s->settle) g_source_remove(s->settle);
		delete s->bar;
		delete s;
	}), s);
	// It first shows as tall as the screen has room for, so the desktop places
	// it where every page fits (a page's height changes keep its top where it
	// is); a moment later, the page's own height.
	s->settle = g_timeout_add(150, [](gpointer data) -> gboolean {
		SettingsWindow* s = static_cast<SettingsWindow*>(data);
		s->settle = 0;
		fitPage(s);
		return G_SOURCE_REMOVE;
	}, s);
	select(s, page >= 0 ? page : General, false);
	// The window fades in, as a sheet arrives (transparent from its first frame).
	anim::fadeIn(s->win, 0.18);
	gtk_widget_show_all(s->win);
	fitPage(s);   // now it's on a screen: that screen's room
}

// Once the window has settled (show's 150 ms) and the page is laid out.
void scrollToRow(const char* label) {
	static std::string wanted;
	wanted = std::string(label) + ":";
	g_timeout_add(300, [](gpointer) -> gboolean {
		SettingsWindow* s = g_settings;
		if (s == nullptr || s->pageWidget == nullptr) return G_SOURCE_REMOVE;
		std::function<GtkWidget*(GtkWidget*)> find = [&](GtkWidget* w) -> GtkWidget* {
			if (GTK_IS_LABEL(w) && wanted == gtk_label_get_text(GTK_LABEL(w))) return w;
			GtkWidget* found = nullptr;
			if (GTK_IS_CONTAINER(w)) {
				GList* kids = gtk_container_get_children(GTK_CONTAINER(w));
				for (GList* l = kids; l && !found; l = l->next) found = find(GTK_WIDGET(l->data));
				g_list_free(kids);
			}
			return found;
		};
		GtkWidget* row = find(s->pageWidget);
		int x = 0, y = 0;
		if (row && gtk_widget_translate_coordinates(row, s->pageWidget, 0, 0, &x, &y)) {
			GtkAdjustment* a = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(s->scroll));
			gtk_adjustment_set_value(a, std::max(0.0, std::min((double)y - 24, gtk_adjustment_get_upper(a) - gtk_adjustment_get_page_size(a))));
		}
		return G_SOURCE_REMOVE;
	}, nullptr);
}

GtkWidget* window() { return g_settings ? g_settings->win : nullptr; }

void pageChanged() {
	if (g_settings == nullptr || g_settings->swapping) return;
	fitPage(g_settings);
}

void themeChanged() {
	if (g_settings == nullptr) return;
	g_settings->bar->redraw();
	if (g_settings->pageWidget) gtk_widget_queue_draw(g_settings->pageWidget);
}

void sidePanelChanged() {
	if (g_sideRows) showSidePanelRows(g_sideRows, selectedCategory(g_sideRows));
}

int pageCount() { return PageCount; }
const char* pageTitle(int page) { return page >= 0 && page < PageCount ? kTitles[page] : ""; }
void selectNow(int page) { if (g_settings) select(g_settings, page, false); }
GtkWidget* pageScroller() { return g_settings ? g_settings->scroll : nullptr; }
GtkWidget* currentPage() { return g_settings ? g_settings->pageWidget : nullptr; }

}  // namespace settings
