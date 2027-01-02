// The welcome, the lesson ("Learn Logic: Guided Tour") and What's New (see
// Welcome.h), as the Mac app's Welcome.swift and WhatsNew.swift and the
// Windows app's: in the
// brand's look (Brand.h), with the wx and Mac page slide -- the new page
// drifts in as it fades up, the old one away as it fades out.

#include "Welcome.h"
#include "Brand.h"
#include "Privacy.h"
#include "Canvas.h"
#include "Palette.h"
#include "Settings.h"
#include "Actions.h"
#include "Shortcuts.h"
#include "ShowMeAround.h"
#include "Sync.h"
#include "Window.h"

#include "CedarStatsAsk.h"
#include "CedarWhatsNew.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <vector>

using namespace brand;

namespace {

double nowSeconds() { return g_get_monotonic_time() / 1e6; }

bool windowAlive(CircuitWindow* w) {
	return w && std::find(circuitWindows().begin(), circuitWindows().end(), w) != circuitWindows().end();
}

bool reduceMotion() {
	gboolean animations = TRUE;
	if (GtkSettings* s = gtk_settings_get_default()) g_object_get(s, "gtk-enable-animations", &animations, nullptr);
	return !animations;
}

// ---- A brand window -----------------------------------------------------------
// A plain window whose drawing, clicks and keys lambdas handle; it can be
// dragged by any part that isn't a control. It redraws every frame while
// `animating` says so.

struct Hit { RectF r; int id; };

struct Panel {
	GtkWidget* win = nullptr;
	GtkWidget* area = nullptr;
	GtkWidget* overlay = nullptr;
	// On a screen too small for it (the Raspberry Pi's 800x480, a Wayland
	// desktop's panels): the window takes what the work area has, and its
	// drawing scrolls in it at its own size.
	GtkWidget* scroll = nullptr;
	std::vector<Hit> hits;            // this frame's controls
	int hot = -1, pressed = -1;
	bool composited = false;
	guint tickId = 0;
	std::function<void(cairo_t*, float, float)> paint;
	std::function<void(int id)> click;
	std::function<bool(guint key, guint state)> key;
	std::function<bool()> animating;

	void addHit(const RectF& r, int id) { hits.push_back({ r, id }); }
	int hitAt(float x, float y) const {
		for (auto it = hits.rbegin(); it != hits.rend(); ++it) if (inRect(it->r, x, y)) return it->id;
		return -1;
	}
	void redraw() { if (area) gtk_widget_queue_draw(area); }

	void create(GtkWindow* owner, int w, int h) {
		// The room the screen has for it (Settings' fit, Style.cpp's usableArea).
		const GdkRectangle room = usableArea(owner ? GTK_WIDGET(owner) : nullptr);
		const bool fits = w <= room.width && h <= room.height;
		win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
		gtk_window_set_title(GTK_WINDOW(win), "CedarLogic");
		gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
		gtk_window_set_resizable(GTK_WINDOW(win), FALSE);
		gtk_window_set_default_size(GTK_WINDOW(win), std::min(w, room.width), std::min(h, room.height));
		gtk_window_set_skip_taskbar_hint(GTK_WINDOW(win), TRUE);
		if (owner) {
			gtk_window_set_transient_for(GTK_WINDOW(win), owner);
			gtk_window_set_modal(GTK_WINDOW(win), TRUE);
			gtk_window_set_position(GTK_WINDOW(win), GTK_WIN_POS_CENTER_ON_PARENT);
		} else {
			gtk_window_set_position(GTK_WINDOW(win), GTK_WIN_POS_CENTER);
		}
		GdkScreen* screen = gtk_widget_get_screen(win);
		GdkVisual* rgba = gdk_screen_get_rgba_visual(screen);
		composited = fits && rgba && gdk_screen_is_composited(screen);
		if (composited) {
			gtk_widget_set_visual(win, rgba);
			gtk_widget_set_app_paintable(win, TRUE);
		}
		overlay = gtk_overlay_new();
		area = gtk_drawing_area_new();
		gtk_widget_set_can_focus(area, TRUE);
		gtk_widget_add_events(area, GDK_POINTER_MOTION_MASK | GDK_LEAVE_NOTIFY_MASK | GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
		gtk_container_add(GTK_CONTAINER(overlay), area);
		if (fits) {
			gtk_container_add(GTK_CONTAINER(win), overlay);
		} else {
			gtk_widget_set_size_request(area, w, h);
			scroll = gtk_scrolled_window_new(nullptr, nullptr);
			gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), w > room.width ? GTK_POLICY_AUTOMATIC : GTK_POLICY_NEVER,
			                               h > room.height ? GTK_POLICY_AUTOMATIC : GTK_POLICY_NEVER);
			gtk_widget_set_size_request(scroll, std::min(w, room.width), std::min(h, room.height));
			gtk_container_add(GTK_CONTAINER(scroll), overlay);
			gtk_container_add(GTK_CONTAINER(win), scroll);
		}
		g_signal_connect(area, "draw", G_CALLBACK(drawCb), this);
		g_signal_connect(area, "motion-notify-event", G_CALLBACK(motionCb), this);
		g_signal_connect(area, "leave-notify-event", G_CALLBACK(leaveCb), this);
		g_signal_connect(area, "button-press-event", G_CALLBACK(pressCb), this);
		g_signal_connect(area, "button-release-event", G_CALLBACK(releaseCb), this);
		g_signal_connect(win, "key-press-event", G_CALLBACK(keyCb), this);
		g_signal_connect(win, "delete-event", CL_CALLBACK(+[](GtkWidget*, GdkEvent*, gpointer self) -> gboolean {
			Panel* p = static_cast<Panel*>(self);
			if (p->key) p->key(GDK_KEY_Escape, 0);
			return TRUE;
		}), this);
		tickId = gtk_widget_add_tick_callback(area, tickCb, this, nullptr);
	}
	void show() {
		gtk_widget_show_all(win);
		gtk_window_present(GTK_WINDOW(win));
		gtk_widget_grab_focus(area);
	}
	void destroy() {
		if (win == nullptr) return;
		gtk_widget_remove_tick_callback(area, tickId);
		g_signal_handlers_disconnect_by_data(area, this);
		g_signal_handlers_disconnect_by_data(win, this);
		gtk_widget_destroy(win);
		win = area = overlay = scroll = nullptr;
	}
	// A rectangle of the drawing scrolled into view (when it scrolls).
	void reveal(const RectF& r) {
		if (scroll == nullptr) return;
		auto one = [](GtkAdjustment* a, float lo, float hi) {
			const double page = gtk_adjustment_get_page_size(a), at = gtk_adjustment_get_value(a);
			if (lo >= at && hi <= at + page) return;
			const double to = hi - lo > page ? lo - 8 : (lo + hi) / 2 - page / 2;
			gtk_adjustment_set_value(a, std::max(gtk_adjustment_get_lower(a), std::min(to, gtk_adjustment_get_upper(a) - page)));
		};
		one(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll)), r.top, r.bottom);
		one(gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(scroll)), r.left, r.right);
	}
	// A point of the drawing on the screen (as it's scrolled now).
	bool toScreen(float x, float y, int& sx, int& sy) const {
		GdkWindow* gw = area ? gtk_widget_get_window(area) : nullptr;
		if (gw == nullptr) return false;
		int ox = 0, oy = 0;
		gdk_window_get_origin(gw, &ox, &oy);
		GtkAllocation a;
		gtk_widget_get_allocation(area, &a);
		if (!gtk_widget_get_has_window(area)) { ox += a.x; oy += a.y; }
		sx = ox + (int)std::lround(x);
		sy = oy + (int)std::lround(y);
		return true;
	}

	static gboolean drawCb(GtkWidget* w, cairo_t* cr, gpointer self) {
		Panel* p = static_cast<Panel*>(self);
		guarded("a window", [&] {
			const float ww = gtk_widget_get_allocated_width(w), wh = gtk_widget_get_allocated_height(w);
			if (p->composited) {
				cairo_save(cr);
				cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
				cairo_set_source_rgba(cr, 0, 0, 0, 0);
				cairo_paint(cr);
				cairo_restore(cr);
				roundedPath(cr, rectF(0, 0, ww, wh), 14);
				cairo_clip(cr);
			}
			p->hits.clear();
			if (p->paint) p->paint(cr, ww, wh);
			if (p->composited) strokeRound(cr, rectF(0.5f, 0.5f, ww - 0.5f, wh - 0.5f), 13.5f, colorF(1, 1, 1, 0.1f));
		});
		return TRUE;
	}
	static gboolean motionCb(GtkWidget* w, GdkEventMotion* e, gpointer self) {
		Panel* p = static_cast<Panel*>(self);
		const int id = p->hitAt((float)e->x, (float)e->y);
		if (id != p->hot) {
			p->hot = id;
			GdkWindow* gw = gtk_widget_get_window(w);
			GdkCursor* c = id >= 0 ? gdk_cursor_new_from_name(gdk_window_get_display(gw), "pointer") : nullptr;
			gdk_window_set_cursor(gw, c);
			if (c) g_object_unref(c);
			p->redraw();
		}
		return TRUE;
	}
	static gboolean leaveCb(GtkWidget*, GdkEventCrossing*, gpointer self) {
		Panel* p = static_cast<Panel*>(self);
		if (p->hot != -1) { p->hot = -1; p->redraw(); }
		return FALSE;
	}
	static gboolean pressCb(GtkWidget* w, GdkEventButton* e, gpointer self) {
		Panel* p = static_cast<Panel*>(self);
		gtk_widget_grab_focus(w);
		if (e->type != GDK_BUTTON_PRESS || e->button != 1) return TRUE;
		p->pressed = p->hitAt((float)e->x, (float)e->y);
		// Dragged by its ground; the controls take clicks.
		if (p->pressed < 0)
			gtk_window_begin_move_drag(GTK_WINDOW(p->win), (gint)e->button, (gint)e->x_root, (gint)e->y_root, e->time);
		return TRUE;
	}
	static gboolean releaseCb(GtkWidget*, GdkEventButton* e, gpointer self) {
		Panel* p = static_cast<Panel*>(self);
		if (e->button != 1) return TRUE;
		const int id = p->hitAt((float)e->x, (float)e->y);
		const int was = p->pressed;
		p->pressed = -1;
		if (id >= 0 && id == was && p->click) {
			auto click = p->click;   // the panel may go in it
			guarded("a click", [&] { click(id); });
		}
		return TRUE;
	}
	static gboolean keyCb(GtkWidget* w, GdkEventKey* e, gpointer self) {
		Panel* p = static_cast<Panel*>(self);
		// A text field keeps its own keys, but Return, Escape and Tab.
		GtkWidget* focus = gtk_window_get_focus(GTK_WINDOW(w));
		if (focus && GTK_IS_ENTRY(focus) && e->keyval != GDK_KEY_Return && e->keyval != GDK_KEY_KP_Enter && e->keyval != GDK_KEY_Escape &&
		    e->keyval != GDK_KEY_Tab)
			return FALSE;
		if (focus && GTK_IS_ENTRY(focus) && e->keyval == GDK_KEY_Tab) { gtk_widget_grab_focus(p->area); p->redraw(); return TRUE; }
		if (!p->key) return FALSE;
		auto key = p->key;
		return guarded("a key", [&] { return key(e->keyval, e->state); }) ? TRUE : FALSE;
	}
	static gboolean tickCb(GtkWidget*, GdkFrameClock*, gpointer self) {
		Panel* p = static_cast<Panel*>(self);
		if (p->animating && guarded("an animation", [&] { return p->animating(); })) p->redraw();
		return G_SOURCE_CONTINUE;
	}
};

// The page slide: 0.32 s; the new page drifts 60 points in as it fades up,
// the old one 60 points away as it fades out.
struct Pager {
	int page = 0, from = -1;
	bool forward = true;
	double changedAt = -10;
	bool calm = reduceMotion();

	void go(int to) {
		if (to == page) return;
		forward = to > page;
		from = page;
		page = to;
		changedAt = nowSeconds();
	}
	double progress() const { return calm ? 1 : std::min(1.0, (nowSeconds() - changedAt) / 0.32); }
	bool sliding() const { return from >= 0 && progress() < 1; }
	void draw(cairo_t* cr, Panel& panel, const RectF& area, const std::function<void(int page)>& paintPage) {
		cairo_save(cr);
		cairo_rectangle(cr, area.left, area.top, area.right - area.left, area.bottom - area.top);
		cairo_clip(cr);
		const double e = slideCurve(progress());
		auto one = [&](int pg, float dx, float opacity, bool live) {
			if (opacity <= 0.003f) return;
			const size_t hitsBefore = panel.hits.size();
			cairo_save(cr);
			cairo_translate(cr, dx, 0);
			cairo_push_group(cr);
			paintPage(pg);
			cairo_pop_group_to_source(cr);
			cairo_paint_with_alpha(cr, opacity);
			cairo_restore(cr);
			// Only the page arriving takes clicks; its controls are where it's going.
			if (!live) panel.hits.resize(hitsBefore);
		};
		if (sliding()) {
			one(from, (float)((forward ? -60 : 60) * e), (float)(1 - e), false);
			one(page, (float)((forward ? 60 : -60) * (1 - e)), (float)e, true);
		} else {
			one(page, 0, 1, true);
		}
		cairo_restore(cr);
	}
};

// The footer: the page dots (the one you're on a neon capsule).
void dots(cairo_t* cr, float x, float cy, int count, int current) {
	for (int i = 0; i < count; i++) {
		const bool on = i == current;
		const float w = on ? 22.0f : 8.0f;
		const RectF r = rectF(x, cy - 4, x + w, cy + 4);
		if (on) glow(cr, r, 4, alpha(kNeon, 0.6f), 5);
		fillRound(cr, r, 4, on ? kNeon : colorF(1, 1, 1, 0.18f));
		x += w + 6;
	}
}

// An icon from the desktop's symbolic set, in neon.
void glyph(cairo_t* cr, const char* icon, float x, float y, float size, Color c = kNeon) {
	drawIcon(cr, icon, rectF(x, y, x + size * 1.6f, y + size * 1.6f), size, c);
}

void runAction(CircuitWindow* w, const char* action) {
	if (windowAlive(w)) w->runAction(action);
}

RectF inflate(const RectF& r, float d) { return rectF(r.left - d, r.top - d, r.right + d, r.bottom + d); }

// ---- The Actions panel's switches and picture ----------------------------------------
// The welcome's page (the Mac's
// ActionsPanelChoice): "Show the Actions panel" and "Open on hover" beside a
// small picture of a window with the panel in it. They change the real
// setting as they're flipped.

// A neon switch: a capsule with a knob, lit when on.
void brandSwitch(cairo_t* cr, float x, float y, bool on, bool hot) {
	const RectF r = rectF(x, y, x + 40, y + 23);
	if (on) glow(cr, r, 11.5f, alpha(kNeon, 0.45f), 7);
	fillRound(cr, r, 11.5f, on ? kNeon : colorF(1, 1, 1, hot ? 0.2f : 0.14f));
	strokeRound(cr, rectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 11, colorF(1, 1, 1, on ? 0.35f : 0.16f));
	fillCircle(cr, pointF(on ? r.right - 11.5f : r.left + 11.5f, y + 11.5f), 8.5f, on ? kInk : colorF(1, 1, 1, 0.85f));
}

// A small window, dark: the toolbar, the side panel, a gate and a light on
// the canvas, and (when on) the panel down the right edge, its first button
// named as the pointer rests on it. With `hover`, a pointer waits at the edge.
void panelPicture(cairo_t* cr, float x, float y, bool on, bool hover) {
	const float W = 300, H = 200;
	const Chrome ch{ true };
	const RectF win = rectF(x, y, x + W, y + H);
	fillRound(cr, rectF(win.left - 4, win.top + 4, win.right + 4, win.bottom + 12), 14, colorF(0, 0, 0, 0.25f));
	if (on) glow(cr, win, 10, alpha(kNeon, 0.12f), 16);
	cairo_save(cr);
	roundedPath(cr, win, 10);
	cairo_clip(cr);
	fillRect(cr, win, ch.canvas());
	// The toolbar.
	fillRect(cr, rectF(x, y, x + W, y + 22), ch.bar());
	for (int i = 0; i < 4; i++) fillRound(cr, rectF(x + 10 + i * 17, y + 7, x + 22 + i * 17, y + 15), 2, withAlpha(ch.barInk(), 0.35f));
	for (int i = 0; i < 3; i++) fillCircle(cr, pointF(x + W - 12 - i * 13, y + 11), 3.5f, withAlpha(ch.barInk(), 0.3f));
	cairo_move_to(cr, x + W - 54, y + 7);
	cairo_line_to(cr, x + W - 47, y + 11);
	cairo_line_to(cr, x + W - 54, y + 15);
	cairo_close_path(cr);
	setColor(cr, alpha(kNeon, 0.8f));
	cairo_fill(cr);
	// The side panel.
	const float top = y + 22;
	fillRect(cr, rectF(x, top, x + 54, y + H), ch.tabBar());
	fillRect(cr, rectF(x + 54, top, x + 55, y + H), ch.sash());
	for (int r = 0; r < 5; r++)
		for (int c = 0; c < 2; c++)
			strokeRound(cr, rectF(x + 7 + c * 23 + 0.5f, top + 8 + r * 21 + 0.5f, x + 25 + c * 23 - 0.5f, top + 24 + r * 21 - 0.5f), 3,
			            withAlpha(ch.barInk(), 0.3f));
	// The canvas: dots, two switches into a gate, and a light.
	const float cl = x + 55, cr2 = x + W - (on ? 30 : 0);
	setColor(cr, colorF(1, 1, 1, 0.12f));
	for (float dx = cl + 8; dx < cr2; dx += 12)
		for (float dy = top + 8; dy < y + H; dy += 12) cairo_rectangle(cr, dx, dy, 1, 1);
	cairo_fill(cr);
	const float cy = top + (H - 22) / 2, gx = (cl + cr2) / 2 - 26;
	for (float wy : { cy - 10, cy + 10 }) {
		drawLine(cr, pointF(cl + 18, wy), pointF(gx, wy), kNeon, 1.6f);
		strokeRound(cr, rectF(cl + 6, wy - 6, cl + 18, wy + 6), 3, kNeon, 1.3f);
	}
	drawLine(cr, pointF(gx + 40, cy), pointF(gx + 70, cy), kNeon, 1.6f);
	cairo_move_to(cr, gx, cy - 18);
	cairo_line_to(cr, gx + 18, cy - 18);
	cairo_curve_to(cr, gx + 42, cy - 18, gx + 42, cy + 18, gx + 18, cy + 18);
	cairo_line_to(cr, gx, cy + 18);
	cairo_close_path(cr);
	setColor(cr, alpha(kNeon, 0.12f));
	cairo_fill_preserve(cr);
	setColor(cr, kNeon);
	cairo_set_line_width(cr, 1.6);
	cairo_stroke(cr);
	const Color lamp = colorF(1, 0.77f, 0.25f);
	fillCircle(cr, pointF(gx + 78, cy), 13, alpha(lamp, 0.18f));
	fillCircle(cr, pointF(gx + 78, cy), 8, lamp);
	if (on) {
		// The panel, its first button named.
		const float rl = x + W - 30;
		fillRect(cr, rectF(rl, top, x + W, y + H), ch.canvas());
		fillRect(cr, rectF(rl, top, rl + 1, y + H), hover ? alpha(kNeon, 0.5f) : ch.sash());
		const std::vector<std::string>& ids = actions::defaults();
		for (size_t i = 0; i < ids.size(); i++) {
			const RectF b = rectF(rl + 4, top + 6 + i * 25, rl + 26, top + 27 + i * 25);
			if (i == 0) {
				fillRound(cr, b, 4, alpha(kNeon, 0.14f));
				strokeRound(cr, b, 4, alpha(kNeon, 0.9f), 1);
			}
			if (const actions::Item* a = actions::find(ids[i])) actions::drawIcon(cr, *a, b, 10, withAlpha(ch.barInk(), 0.9f));
		}
		const float tw = textWidth("Check My Circuit", 8.5f, Medium);
		const RectF tip = rectF(rl - 8 - tw - 10, top + 9, rl - 8, top + 24);
		fillRound(cr, tip, 4, ch.tabCard());
		strokeRound(cr, tip, 4, colorF(1, 1, 1, 0.12f));
		text(cr, "Check My Circuit", tip.left + 5, tip.top + 2, 8.5f, Medium, ch.tabInk());
		if (hover) {
			// A pointer resting at the edge.
			const float px = rl - 12, py = top + 120;
			cairo_move_to(cr, px, py);
			cairo_line_to(cr, px, py + 15);
			cairo_line_to(cr, px + 4, py + 11);
			cairo_line_to(cr, px + 7, py + 17);
			cairo_line_to(cr, px + 9.5f, py + 16);
			cairo_line_to(cr, px + 6.5f, py + 10);
			cairo_line_to(cr, px + 11, py + 10);
			cairo_close_path(cr);
			setColor(cr, colorF(1, 1, 1));
			cairo_fill_preserve(cr);
			setColor(cr, colorF(0, 0, 0, 0.8f));
			cairo_set_line_width(cr, 1);
			cairo_stroke(cr);
		}
	}
	cairo_restore(cr);
	strokeRound(cr, rectF(win.left + 0.5f, win.top + 0.5f, win.right - 0.5f, win.bottom - 0.5f), 10, colorF(1, 1, 1, 0.16f));
	text(cr, on ? (hover ? "On, and it opens on hover when folded." : "On. Folded, a click on its edge opens it.") : "Off. Everything is still in the menus.",
	     x, y + H + 10, 10.5f, SemiBold, on ? kNeon : kFaint, W, TextAlign::Center, 0.4f);
}

std::string toggleActionsKey() {
	const shortcuts::Action* a = shortcuts::find("toggleActions");
	const std::string k = a ? shortcuts::label(shortcuts::keys(*a)) : std::string();
	return k.empty() ? std::string() : " (" + k + ")";
}

// The two switch rows and the picture, at (x, y); a click on a row's
// `showId` / `hoverId` hit flips it (choiceClick). Returns the bottom.
float panelChoice(cairo_t* cr, Panel& panel, float x, float y, int showId, int hoverId) {
	const float colW = 290;
	const bool on = prefs().actionsOn, hover = prefs().actionsHoverOpen;
	float ry = y;
	struct Row { const char* title; const char* line; bool value; int id; bool enabled; };
	const Row rows[] = {
		{ actions::kShowSwitch, "The commands you use most, a click each, down the window\u2019s right edge.", on, showId, true },
		{ actions::kHoverSwitch, "Folded away, it slides out when the pointer reaches the right edge, and goes back when you move off.", hover, hoverId, on },
	};
	for (const Row& r : rows) {
		const float lw = colW - 40 - 14;
		const float lh = text(nullptr, r.line, 0, 0, 11.5f, Normal, kSecondary, lw);
		const float h = std::max(23.0f, 18 + 4 + lh);
		if (!r.enabled) cairo_push_group(cr);
		text(cr, r.title, x, ry, 13.5f, Bold, kPrimary, lw);
		text(cr, r.line, x, ry + 22, 11.5f, Normal, kSecondary, lw);
		brandSwitch(cr, x + colW - 40, ry + 1, r.value, panel.hot == r.id);
		if (!r.enabled) {
			cairo_pop_group_to_source(cr);
			cairo_paint_with_alpha(cr, 0.45);
		} else {
			panel.addHit(rectF(x - 6, ry - 6, x + colW + 6, ry + h + 6), r.id);
		}
		ry += h + 16;
	}
	const std::string note = std::string("Change it any time: Settings \u25B8 Actions, or View \u25B8 ") + (on ? "Hide" : "Show") + " Actions" +
	                         toggleActionsKey() + ".";
	ry += text(cr, note, x, ry, 11.5f, Normal, kFaint, colW);
	panelPicture(cr, x + colW + 30, y, on, hover);
	return std::max(ry, y + 200 + 30);
}

// A click on one of panelChoice's switches.
bool choiceClick(int id, int showId, int hoverId) {
	if (id == showId) prefs().actionsOn = !prefs().actionsOn;
	else if (id == hoverId && prefs().actionsOn) prefs().actionsHoverOpen = !prefs().actionsHoverOpen;
	else return false;
	guarded("the Actions panel", [] { actions::changed(); });
	return true;
}

}  // namespace

// ---- "A small favour": the privacy question (Privacy.h) ----------------------------
// The welcome's page and the updaters' sheet draw it the same way: the
// eyebrow and title, a card with a lit LED (glowing once, as it arrives)
// and the note signed "-- Levi", the two equal buttons, "Choose what to
// send" (two switches and Continue with these instead of the buttons), "See
// exactly what's sent" and the line about Settings > Privacy. The re-ask
// after a normal update (CedarStatsAsk.h) is drawn alike, with its own words
// and three buttons (paintReask).

namespace {

// (In privacy::Control's order: kAskNotNow is the re-ask's.)
enum { kAskYes = 700, kAskNo, kAskChoose, kAskSent, kAskCrash, kAskUsage, kAskContinue, kAskNotNow, kAskEnd };

struct Ask {
	bool choosing = false;
	bool crash = false, usage = false;
	double shownAt = -1;   // the glow's clock (from the first frame)
	privacy::Choice answered = privacy::Choice::None;
	RectF rects[kAskEnd - kAskYes] = {};
	bool drawn[kAskEnd - kAskYes] = {};
	void reset() {
		choosing = false;
		crash = privacy::crashAllowed() == 1;
		usage = privacy::usageOn();
		shownAt = -1;
		answered = privacy::Choice::None;
		for (bool& d : drawn) d = false;
	}
};

// The card's glow: up as it arrives, held a moment, then gone (once).
float askGlow(double t) {
	if (t < 0.25) return 0;
	if (t < 0.75) return (float)easeOut((t - 0.25) / 0.5);
	if (t < 1.6) return 1;
	if (t < 2.5) return (float)(1 - easeOut((t - 1.6) / 0.9));
	return 0;
}
bool askAnimating(const Ask& a) { return a.shownAt < 0 || nowSeconds() - a.shownAt < 2.7; }

void askHit(Panel& panel, Ask& a, const RectF& r, int id) {
	panel.addHit(r, id);
	a.rects[id - kAskYes] = r;
	a.drawn[id - kAskYes] = true;
}

// One of the two equal buttons: glass with a neon edge, the label in the
// ground's text colour (a tick on the one chosen).
void choiceButton(cairo_t* cr, const RectF& r, const std::string& label, bool chosen, bool hot, float size = 13.5f) {
	const float rad = (r.bottom - r.top) / 2;
	fillRound(cr, r, rad, colorF(1, 1, 1, hot ? 0.15f : 0.08f));
	strokeRound(cr, rectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), rad, alpha(kNeon, hot ? 0.75f : 0.45f));
	const std::string shown = chosen ? "✓  " + label : label;
	const float th = text(nullptr, shown, 0, 0, size, SemiBold, kPrimary);
	text(cr, shown, r.left, (r.top + r.bottom - th) / 2, size, SemiBold, kPrimary, r.right - r.left, TextAlign::Center);
}

// The keyboard's ring round a control (the re-ask's Tab).
void focusRing(cairo_t* cr, const RectF& r, float radius) {
	strokeRound(cr, rectF(r.left - 3.5f, r.top - 3.5f, r.right + 3.5f, r.bottom + 3.5f), radius + 3.5f, alpha(kNeon, 0.95f), 2);
}

// The note's card: a lit LED (glowing once, `t` seconds after it arrived) and
// the note in quotes, signed "-- <name>". Returns its height; with no `cr`, only measures.
float noteCard(cairo_t* cr, double t, float x, float y, float w, float noteSize, const std::string& note, const std::string& name) {
	const float textX = x + 18 + 34 + 16, textW = x + w - 18 - textX;
	const std::string quote = std::string("“") + note + "”";
	const float nh = text(nullptr, quote, 0, 0, noteSize, Normal, kPrimary, textW);
	const std::string signature = std::string("— ") + name;
	const float sh = text(nullptr, signature, 0, 0, 12, Normal, kSecondary);
	const float cardH = 18 + nh + 10 + sh + 18;
	const RectF cardR = rectF(x, y, x + w, y + cardH);
	if (cr) {
		const float g = askGlow(t);
		if (g > 0.01f) glow(cr, cardR, 14, alpha(kNeon, 0.3f * g), 14);
		fillRound(cr, cardR, 14, alpha(kNeon, 0.05f + 0.05f * g));
		strokeRound(cr, rectF(cardR.left + 0.5f, cardR.top + 0.5f, cardR.right - 0.5f, cardR.bottom - 0.5f), 14, alpha(kNeon, 0.22f + 0.48f * g));
		fillRound(cr, rectF(x, y + 14, x + 3, y + cardH - 14), 1.5f, alpha(kNeon, 0.8f));
		// The LED, lit (a warm amber, as the canvas's lights).
		const Color lamp = colorF(1, 196 / 255.0f, 64 / 255.0f), rim = colorF(230 / 255.0f, 160 / 255.0f, 20 / 255.0f);
		const PointF lc = pointF(x + 18 + 17, y + 20 + 17);
		fillCircle(cr, lc, 17, alpha(lamp, 0.18f));
		glow(cr, rectF(lc.x - 9, lc.y - 9, lc.x + 9, lc.y + 9), 9, alpha(lamp, 0.8f), 8);
		fillCircle(cr, lc, 9, lamp);
		strokeCircle(cr, lc, 8, rim, 2);
		text(cr, quote, textX, y + 18, noteSize, Normal, kPrimary, textW);
		text(cr, signature, textX, y + 18 + nh + 10, 12, Normal, kSecondary);
	}
	return cardH;
}

// A switch row: its title and line on the left, the switch at the right.
float askSwitchRow(cairo_t* cr, Panel& panel, float x, float y, float w, const char* title, const std::string& line, bool on, bool ok, int id) {
	const float lw = w - 40 - 14;
	const float lh = text(nullptr, line, 0, 0, 11.5f, Normal, kSecondary, lw);
	const float h = std::max(23.0f, 18 + 4 + lh);
	if (cr == nullptr) return h;
	if (!ok) cairo_push_group(cr);
	text(cr, title, x, y, 13.5f, Bold, kPrimary, lw);
	text(cr, line, x, y + 22, 11.5f, Normal, kSecondary, lw);
	brandSwitch(cr, x + w - 40, y + 1, on, ok && panel.hot == id);
	if (!ok) {
		cairo_pop_group_to_source(cr);
		cairo_paint_with_alpha(cr, 0.5);
	}
	return h;
}

// The question at (x, y), `w` wide; returns its height. With no `cr`, only measures.
float paintAsk(cairo_t* cr, Panel& panel, Ask& a, float x, float y, float w, bool compact) {
	if (cr && a.shownAt < 0) a.shownAt = nowSeconds();
	const double t = a.shownAt < 0 ? 0 : nowSeconds() - a.shownAt;
	const float gap = compact ? 14.0f : 18.0f;
	float at = y;
	std::string eyebrow = privacy::kEyebrow;
	for (char& c : eyebrow) c = (char)toupper((unsigned char)c);
	at += text(cr, eyebrow, x, at, 11, Bold, kNeon, 0, TextAlign::Leading, 1.6f) + 8;
	at += text(cr, privacy::kTitle, x, at, compact ? 26 : 28, Bold, kPrimary, w) + gap;

	at += noteCard(cr, t, x, at, w, compact ? 13.5f : 14.5f, privacy::kNote, privacy::kSignature) + gap;

	if (!a.choosing) {
		const float bw = (w - 14) / 2;
		const RectF no = rectF(x, at, x + bw, at + 40), yes = rectF(x + bw + 14, at, x + w, at + 40);
		if (cr) {
			choiceButton(cr, no, privacy::kNo, a.answered == privacy::Choice::No, panel.hot == kAskNo);
			choiceButton(cr, yes, privacy::kYes, a.answered == privacy::Choice::Yes, panel.hot == kAskYes);
		}
		askHit(panel, a, no, kAskNo);
		askHit(panel, a, yes, kAskYes);
		at += 40;
	} else {
		const bool crashOk = privacy::crashOffered(), usageOk = privacy::usageOffered();
		const std::string crashLine = crashOk ? "Where it went wrong, if CedarLogic crashes."
		                            : privacy::crashPolicyOff() ? "Turned off on this computer by its administrator."
		                                                        : "Not in this build.";
		const std::string usageLine = usageOk ? "How often it's open and for how long, and which features are used."
		                                      : "Turned off on this computer by its administrator.";
		const float rowW = std::min(w, 520.0f);
		// Crash reports' switch takes a click unless a policy says no (kept for a build that has them).
		const bool crashSwitch = !privacy::crashPolicyOff();
		struct Row { const char* title; const std::string* line; bool on, ok; int id; };
		const Row rows[] = { { "Send crash reports", &crashLine, a.crash && crashSwitch, crashSwitch, kAskCrash },
		                     { "Send anonymous usage stats", &usageLine, a.usage && usageOk, usageOk, kAskUsage } };
		for (const Row& r : rows) {
			const float h = askSwitchRow(cr, panel, x, at, rowW, r.title, *r.line, r.on, r.ok, r.id);
			if (r.ok) askHit(panel, a, rectF(x - 4, at - 4, x + rowW + 4, at + h + 4), r.id);
			at += h + 10;
		}
		const RectF go = rectF(x, at + 2, x + 260, at + 42);
		if (cr) choiceButton(cr, go, "Continue with these", a.answered == privacy::Choice::Custom, panel.hot == kAskContinue);
		askHit(panel, a, go, kAskContinue);
		at += 42;
	}
	at += gap;

	const std::string choose = a.choosing ? "Just yes or no" : "Choose what to send";
	const std::string sent = "See exactly what's sent";
	const float cw = 20 + textWidth(choose, 12.5f, SemiBold), sw = 20 + textWidth(sent, 12.5f, SemiBold);
	const RectF chooseR = rectF(x, at - 3, x + cw + 4, at + 19), sentR = rectF(chooseR.right + 18, at - 3, chooseR.right + 22 + sw, at + 19);
	if (cr) {
		const Color lit = colorF(0.55f, 1, 0.7f);
		glyph(cr, a.choosing ? "go-previous-symbolic" : "emblem-system-symbolic", chooseR.left, at + 1, 13, panel.hot == kAskChoose ? lit : kNeon);
		text(cr, choose, chooseR.left + 20, at, 12.5f, SemiBold, panel.hot == kAskChoose ? lit : kNeon);
		glyph(cr, "edit-find-symbolic", sentR.left, at + 1, 13, panel.hot == kAskSent ? lit : kNeon);
		text(cr, sent, sentR.left + 20, at, 12.5f, SemiBold, panel.hot == kAskSent ? lit : kNeon);
	}
	askHit(panel, a, chooseR, kAskChoose);
	askHit(panel, a, sentR, kAskSent);
	at += 18 + 10;
	at += text(cr, privacy::kLater, x, at, 11.5f, Normal, kFaint, w);
	return at - y;
}

// The re-ask after a normal update (CedarStatsAsk.h, its words): the eyebrow
// and title, the signed note, No thanks / Not now / Yes as three equal
// buttons in a row, "See exactly what's sent" and the faint line. `focus`:
// the control the keyboard's ring is on (-1 none). Returns its height; with
// no `cr`, only measures.
float paintReask(cairo_t* cr, Panel& panel, Ask& a, int focus, float x, float y, float w) {
	if (cr && a.shownAt < 0) a.shownAt = nowSeconds();
	const double t = a.shownAt < 0 ? 0 : nowSeconds() - a.shownAt;
	const float gap = 14;
	float at = y;
	std::string eyebrow = CL_STATS_ASK_EYEBROW;
	for (char& c : eyebrow) c = (char)toupper((unsigned char)c);
	at += text(cr, eyebrow, x, at, 11, Bold, kNeon, 0, TextAlign::Leading, 1.6f) + 8;
	at += text(cr, CL_STATS_ASK_TITLE, x, at, 26, Bold, kPrimary, w) + gap;
	at += noteCard(cr, t, x, at, w, 13.5f, CL_STATS_ASK_NOTE, CL_STATS_ASK_SIGNATURE) + gap;

	// Three equal buttons; the labels a little smaller if the longest wouldn't fit in one line.
	const float bgap = 12, bw = (w - 2 * bgap) / 3;
	const float size = textWidth(CL_STATS_ASK_YES, 13.5f, SemiBold) > bw - 20 ? 12.5f : 13.5f;
	struct Btn { int id; const char* label; };
	const Btn btns[] = { { kAskNo, CL_STATS_ASK_NO_THANKS }, { kAskNotNow, CL_STATS_ASK_NOT_NOW }, { kAskYes, CL_STATS_ASK_YES } };
	for (int i = 0; i < 3; i++) {
		const float left = x + i * (bw + bgap);
		const RectF r = rectF(left, at, i == 2 ? x + w : left + bw, at + 40);
		if (cr) {
			choiceButton(cr, r, btns[i].label, false, panel.hot == btns[i].id, size);
			if (focus == btns[i].id) focusRing(cr, r, 20);
		}
		askHit(panel, a, r, btns[i].id);
	}
	at += 40 + gap;

	const std::string sent = "See exactly what's sent";
	const RectF sentR = rectF(x, at - 3, x + 24 + textWidth(sent, 12.5f, SemiBold), at + 19);
	if (cr) {
		const Color lit = colorF(0.55f, 1, 0.7f);
		glyph(cr, "edit-find-symbolic", sentR.left, at + 1, 13, panel.hot == kAskSent ? lit : kNeon);
		text(cr, sent, sentR.left + 20, at, 12.5f, SemiBold, panel.hot == kAskSent ? lit : kNeon);
		if (focus == kAskSent) focusRing(cr, sentR, 6);
	}
	askHit(panel, a, sentR, kAskSent);
	at += 18 + 10;
	at += text(cr, CL_STATS_ASK_FOOT, x, at, 11.5f, Normal, kFaint, w);
	return at - y;
}

// A click on one of its controls: true when it was one.
bool askClick(Ask& a, int id, GtkWindow* owner, const std::function<void(privacy::Choice, bool, bool)>& done) {
	switch (id) {
	case kAskYes: done(privacy::Choice::Yes, true, true); return true;
	case kAskNo: done(privacy::Choice::No, privacy::crashAllowed() == 1, false); return true;
	case kAskChoose:
		a.choosing = !a.choosing;
		for (bool& d : a.drawn) d = false;
		return true;
	case kAskSent: privacy::showWhatsSent(owner); return true;
	case kAskCrash: if (!privacy::crashPolicyOff()) a.crash = !a.crash; return true;
	case kAskUsage: if (privacy::usageOffered()) a.usage = !a.usage; return true;
	case kAskContinue: done(privacy::Choice::Custom, a.crash, a.usage); return true;
	default: return false;
	}
}

}  // namespace

// ---- The welcome ------------------------------------------------------------------

namespace welcome {

namespace {

enum { kSkip = 1, kBack, kNext, kJustStart, kShowSwitch, kHoverSwitch, kTheme0 = 10, kSwatch0 = 20, kGrid0 = 40, kReady0 = 50 };
// The pages: what it is, making it yours, the Actions panel, your name, six
// keys, "A small favour" (the privacy question, Privacy.h), and what next.
enum { kPageIntro, kPageSetup, kPageActions, kPageName, kPageKeys, kPagePrivacy, kPageReady };
const int kPages = 7;
const float kWW = 780, kWH = 580;
const int kAccentOrder[] = { 6, 0, 1, 2, 3, 4, 5 };
const char* kAccentNames[] = { "Blue", "Purple", "Pink", "Orange", "Green", "Graphite", "CedarLogic" };

struct KeyCard { const char* key; guint keyval; const char* title; const char* line; };
const KeyCard kKeys[] = {
	{ "A", GDK_KEY_a, "Add a gate", "Type part of its name, press Enter, click to drop it." },
	{ "C", GDK_KEY_c, "Copy, or connect", "Copies the selection. While dragging a gate, drops it and wires it to pins nearby." },
	{ "D", GDK_KEY_d, "Duplicate", "Copies the selection and puts the copy on your mouse." },
	{ "R", GDK_KEY_r, "Rotate", "Turns the selected gates a quarter turn." },
	{ "S", GDK_KEY_s, "Straighten", "Tidies the selected wires into clean routes." },
	{ "T", GDK_KEY_t, "Truth table", "Tries every switch combination and writes down the lights." },
};

struct Welcome {
	Panel panel;
	Pager pager;
	CircuitWindow* window = nullptr;
	double opened = nowSeconds();
	int readyChoice = 0;
	double pressedAt[6] = { -10, -10, -10, -10, -10, -10 };
	GtkWidget* name = nullptr;
	RectF nameBox{};
	Ask ask;          // "A small favour"
	guint askNext = 0;   // answered: on to the next page in a moment
};
Welcome* g_welcome = nullptr;

// Closed, by any of its buttons or keys: Show Me Around follows (until it's
// been seen), then the lesson if that was the choice; a template's picker
// and the shortcut list open first, and the walk waits for them.
void finish(showme::WelcomeExit exit, const char* then = nullptr) {
	Welcome* w = g_welcome;
	if (w == nullptr) return;
	g_welcome = nullptr;
	prefs().hasSeenWelcome = true;
	whatsnew::markSeen();   // new to it all: nothing to catch up on
	prefs().save();
	CircuitWindow* window = windowAlive(w->window) ? w->window : nullptr;
	if (w->askNext) g_source_remove(w->askNext);
	w->panel.destroy();
	delete w;
	// Skipped before "A small favour": asked as a sheet, before Show Me Around.
	privacy::askWhenReady();
	if (window == nullptr) return;
	gtk_window_present(window->window());
	if (then) runAction(window, then);
	if (!showme::welcomeClosed(exit) && exit == showme::WelcomeExit::GuidedTour) startTourOn(window);
}

void go(int d) {
	Welcome* w = g_welcome;
	if (w == nullptr) return;
	int to = std::max(0, std::min(kPages - 1, w->pager.page + d));
	// Nothing to ask (a lab's policy turned both off): "A small favour" is passed by.
	if (to == kPagePrivacy && !privacy::anythingToAsk()) to += d > 0 ? 1 : -1;
	if (to == w->pager.page) return;
	// "A small favour" is answered before going on (its own two buttons).
	if (d > 0 && w->pager.page == kPagePrivacy && w->ask.answered == privacy::Choice::None) return;
	w->pager.go(to);
	gtk_widget_hide(w->name);
	gtk_widget_grab_focus(w->panel.area);
	w->panel.redraw();
}

void readyAction(int i) {
	switch (i) {
	case 0: finish(showme::WelcomeExit::GuidedTour); break;
	case 1: finish(showme::WelcomeExit::Template, "win.new-template"); break;
	case 2: finish(showme::WelcomeExit::Blank); break;
	default: finish(showme::WelcomeExit::Shortcuts, "win.shortcuts"); break;
	}
}

void setTheme(int mode) {
	Prefs& p = prefs();
	p.themeMode = mode;
	p.dark = mode == 2 ? true : mode == 1 ? false : systemPrefersDark();
	p.save();
	applyTheme();
}

void applyLook() {
	prefs().save();
	for (CircuitWindow* w : circuitWindows()) w->prefsChanged();
	applyTheme();
}

// The pages ------------------------------------------------------------------------

void pageIntro(cairo_t* cr, double t) {
	icon(cr, 56, 34, 58, 0.45f);
	text(cr, "WELCOME TO", 130, 40, 10.5f, SemiBold, kDim, 0, TextAlign::Leading, 2.2f);
	text(cr, "CedarLogic", 130, 54, 30, SemiBold, colorF(0.88f, 0.9f, 0.89f));
	hero(cr, rectF(0, 100, kWW, 260), t);
	text(cr, "Build it. Watch it think.", 56, 262, 24, Bold, kPrimary);
	text(cr, "Design logic circuits, run them live, and hand them in, in the time it takes to sketch one on paper.", 56, 296, 13.5f, Normal,
	     kSecondary, kWW - 112);
	struct P { const char* icon; const char* title; const char* line; };
	const P points[] = {
		{ "folder-symbolic", "It keeps itself", "Everything saves as you go, in Your Circuits, with versions to go back to." },
		{ "utilities-system-monitor-symbolic", "It shows its work", "Live wires, a truth table on one key, and an oscilloscope." },
		{ "input-keyboard-symbolic", "It stays out of the way", "Nearly everything has a key. You won't need the menus." },
	};
	const float cw = (kWW - 112 - 28) / 3;
	for (int i = 0; i < 3; i++) {
		const float x = 56 + i * (cw + 14), y = 334;
		const float lh = text(nullptr, points[i].line, 0, 0, 11.5f, Normal, kSecondary, cw - 28);
		card(cr, rectF(x, y, x + cw, y + std::max(88.0f, 14 + 20 + 7 + lh + 14)));
		glyph(cr, points[i].icon, x + 12, y + 12, 12);
		text(cr, points[i].title, x + 36, y + 13, 13, Bold, kPrimary, cw - 46);
		text(cr, points[i].line, x + 14, y + 41, 11.5f, Normal, kSecondary, cw - 28);
	}
}

void pageSetup(cairo_t* cr, Panel& panel) {
	float y = heading(cr, 56, 34, kWW - 112, "Make it yours", "Your canvas, your way",
	                  "It all applies as you pick it; the window behind this one is the preview. Settings (Ctrl+,) has the rest.");
	y += 22;
	label(cr, 56, y, "Appearance");
	std::vector<RectF> hits;
	segmented(cr, 56, y + 24, { "System", "Light", "Dark" }, std::min(prefs().themeMode, 2), hits);
	for (size_t i = 0; i < hits.size(); i++) panel.addHit(hits[i], kTheme0 + (int)i);
	y += 24 + 34 + 22;
	label(cr, 56, y, "The app's colour");
	y += 26;
	for (int i = 0; i < 7; i++) {
		const int a = kAccentOrder[i];
		const bool on = prefs().accent == a;
		double r, g, b;
		cl_accent_color(a, true, &r, &g, &b);
		const Color c = colorF((float)r, (float)g, (float)b);
		const float cx = 56 + 31 + i * (62 + 12), cy = y + 14;
		if (on) {
			fillCircle(cr, pointF(cx, cy), 24, alpha(c, 0.22f));
			strokeCircle(cr, pointF(cx, cy), 17, colorF(1, 1, 1, 0.9f), 2);
		}
		fillCircle(cr, pointF(cx, cy), 14, c);
		text(cr, kAccentNames[a], cx - 31, cy + 22, 10, on ? Bold : Normal, on ? kPrimary : kFaint, 62, TextAlign::Center);
		panel.addHit(rectF(cx - 31, cy - 18, cx + 31, cy + 36), kSwatch0 + i);
	}
	y += 28 + 6 + 14 + 22;
	label(cr, 56, y, "Grid");
	const int grid = !prefs().showGrid ? 2 : prefs().gridStyle == 1 ? 1 : 0;
	segmented(cr, 56, y + 24, { "Lines", "Dots", "Off" }, grid, hits);
	for (size_t i = 0; i < hits.size(); i++) panel.addHit(hits[i], kGrid0 + (int)i);
	const char* blurbs[] = { "Fine lines, every fifth one darker, like graph paper.", "A dot where the lines would cross: quieter, just as easy to line up.",
	                         "A clean canvas. Gates still snap into place." };
	text(cr, blurbs[grid], 56, y + 24 + 34 + 14, 11.5f, Normal, kSecondary);
}

void pageActions(cairo_t* cr, Panel& panel) {
	const float y = heading(cr, 56, 34, kWW - 112, "One click away", "The Actions panel",
	                        "The buttons you use most, down the right edge of every window: Check My Circuit, Tidy Up, Share Link and more. "
	                        "Show Me Around points it out in a moment.");
	panelChoice(cr, panel, 56, y + 22, kShowSwitch, kHoverSwitch);
}

void pageName(cairo_t* cr, Welcome* w) {
	const float left = 56, colW = 420;
	float y = heading(cr, left, 34, colW, "One more thing", "Who's handing this in?",
	                  "Your name goes on every circuit you export, above the line that says whether it works: the first thing a grader looks for.");
	y += 20;
	label(cr, left, y, "Your name");
	y += 24;
	w->nameBox = rectF(left, y, left + 300, y + 38);
	fillRound(cr, w->nameBox, 9, colorF(25 / 255.0f, 33 / 255.0f, 28 / 255.0f));
	strokeRound(cr, rectF(w->nameBox.left + 0.5f, w->nameBox.top + 0.5f, w->nameBox.right - 0.5f, w->nameBox.bottom - 0.5f), 9, alpha(kNeon, 0.45f));
	if (prefs().studentName.empty() && !(w->name && gtk_widget_has_focus(w->name)))
		text(cr, "First and last name", left + 13, y + 9, 15, Normal, alpha(kPrimary, 0.3f));
	text(cr, "Rather not? Leave it blank. It's in Settings whenever you want it.", left, y + 38 + 16, 11.5f, Normal, kFaint);
	// What an export's footer looks like, with the name in it.
	const RectF paper = rectF(474, 104, 724, 254);
	cairo_save(cr);
	cairo_translate(cr, (paper.left + paper.right) / 2, (paper.top + paper.bottom) / 2);
	cairo_rotate(cr, 2 * G_PI / 180);
	cairo_translate(cr, -(paper.left + paper.right) / 2, -(paper.top + paper.bottom) / 2);
	glow(cr, paper, 12, alpha(kNeon, 0.3f), 18);
	fillRound(cr, paper, 12, colorF(1, 1, 1));
	const Color faintInk = colorF(0, 0, 0, 0.4f);
	const float mx = (paper.left + paper.right) / 2;
	strokeRound(cr, rectF(mx - 15, paper.top + 22, mx + 15, paper.top + 46), 3, faintInk, 1.2f);
	fillRect(cr, rectF(mx - 0.6f, paper.top + 46, mx + 0.6f, paper.top + 54), faintInk);
	fillCircle(cr, pointF(mx, paper.top + 55), 2.6f, faintInk);
	fillRect(cr, rectF(mx - 15, paper.top + 55, mx + 15, paper.top + 56), faintInk);
	fillRect(cr, rectF(paper.left + 20, paper.top + 70, paper.right - 20, paper.top + 71), colorF(0, 0, 0, 0.15f));
	const std::string shown = prefs().studentName.empty() ? "________________" : prefs().studentName;
	text(cr, shown, paper.left + 20, paper.top + 82, 15, Bold, colorF(0, 0, 0), 210);
	text(cr, "This circuit works as specified.", paper.left + 20, paper.top + 108, 11, Normal, colorF(0, 0, 0, 0.6f));
	cairo_restore(cr);
}

void pageKeys(cairo_t* cr, Welcome* w) {
	heading(cr, 56, 34, kWW - 112, "The fast way", "Six keys worth knowing",
	        "Try them now: press any of these and watch it light up. Press ? any time for the full list.");
	const float cw = (kWW - 112 - 28) / 3, ch = 136;
	const double t = nowSeconds();
	for (int i = 0; i < 6; i++) {
		const float x = 56 + (i % 3) * (cw + 14), y = 134 + (i / 3) * (ch + 14);
		const bool lit = t - w->pressedAt[i] < 0.75;
		card(cr, rectF(x, y, x + cw, y + ch), lit);
		keycap(cr, x + 14, y + 14, kKeys[i].key, lit);
		text(cr, kKeys[i].title, x + 14, y + 62, 13, Bold, kPrimary, cw - 28);
		text(cr, kKeys[i].line, x + 14, y + 84, 11, Normal, kSecondary, cw - 28);
	}
}

void pagePrivacy(cairo_t* cr, Welcome* w) { paintAsk(cr, w->panel, w->ask, 56, 28, kWW - 112, false); }

// Answered on the welcome: marked, then on to the last page a moment later.
void answerPrivacy(privacy::Choice c, bool crash, bool usage) {
	Welcome* w = g_welcome;
	if (w == nullptr) return;
	privacy::answer(c, crash, usage);
	w->ask.answered = c;
	w->panel.redraw();
	if (w->askNext == 0)
		w->askNext = g_timeout_add(250, [](gpointer) -> gboolean {
			if (g_welcome) {
				g_welcome->askNext = 0;
				go(1);
			}
			return G_SOURCE_REMOVE;
		}, nullptr);
}

void pageReady(cairo_t* cr, Welcome* w, double t) {
	heading(cr, 56, 30, kWW - 112, "Ready", "Build your first circuit", "↑↓ and Enter work here too; ← goes back.");
	struct Tile { const char* title; const char* line; const char* icon; };
	const Tile tiles[] = {
		{ "Learn logic: the Guided Tour", "Build two switches, a gate and a light, in about five minutes. Recommended.", nullptr },
		{ "Start from a template", "A lab page with your name, a counter, a 7-segment starter, or your own.", "document-new-symbolic" },
		{ "Start with a blank canvas", "Jump straight in. A quick look around the window comes first.", "list-add-symbolic" },
		{ "See every shortcut", "The whole list, searchable.", "input-keyboard-symbolic" },
	};
	float y = 126;
	for (int i = 0; i < 4; i++) {
		const bool on = i == w->readyChoice;
		const RectF r = rectF(56, y, kWW - 56, y + 62);
		card(cr, r, on, 13);
		text(cr, tiles[i].title, r.left + 18, y + 12, 13.5f, Bold, kPrimary);
		text(cr, tiles[i].line, r.left + 18, y + 33, 11.5f, Normal, kSecondary, r.right - r.left - 220);
		if (tiles[i].icon) glyph(cr, tiles[i].icon, r.right - 52, y + 18, 16, on ? kNeon : kFaint);
		else hero(cr, rectF(r.right - 190, y + 6, r.right - 20, y + 56), t);
		w->panel.addHit(r, kReady0 + i);
		y += 72;
	}
	glyph(cr, "mail-message-new-symbolic", 56, y + 4, 12);
	text(cr, "Something odd, or an idea? The speech bubble in the toolbar (or Help ▸ Send Feedback) sends it straight to the developer.", 80,
	     y + 4, 11.5f, Normal, kFaint, kWW - 136);
}

void paint(cairo_t* cr, float w, float h) {
	Welcome* wl = g_welcome;
	if (wl == nullptr) return;
	const double t = nowSeconds() - wl->opened;
	ground(cr, w, h);
	const float footer = h - 74;
	for (bool& d : wl->ask.drawn) d = false;
	wl->pager.draw(cr, wl->panel, rectF(0, 0, w, footer - 1), [&](int pg) {
		switch (pg) {
		case kPageIntro: pageIntro(cr, t); break;
		case kPageSetup: pageSetup(cr, wl->panel); break;
		case kPageActions: pageActions(cr, wl->panel); break;
		case kPageName: pageName(cr, wl); break;
		case kPageKeys: pageKeys(cr, wl); break;
		case kPagePrivacy: pagePrivacy(cr, wl); break;
		default: pageReady(cr, wl, t); break;
		}
	});
	const int page = wl->pager.page;
	// Its controls count only once the page has landed.
	if (page != kPagePrivacy || wl->pager.sliding())
		for (bool& d : wl->ask.drawn) d = false;
	// The name's box, once its page has landed.
	if (page == kPageName && !wl->pager.sliding() && wl->name && !gtk_widget_get_visible(wl->name)) {
		gtk_widget_set_margin_start(wl->name, (int)wl->nameBox.left + 8);
		gtk_widget_set_margin_top(wl->name, (int)wl->nameBox.top + 3);
		gtk_widget_show(wl->name);
	}
	// (No Skip on "A small favour": its own two buttons go on.)
	const bool mustAnswer = page == kPagePrivacy && wl->ask.answered == privacy::Choice::None;
	if (page < kPages - 1 && page != kPagePrivacy) {
		const RectF skip = rectF(w - 26 - 44, 18, w - 26, 40);
		text(cr, "Skip", skip.left, skip.top, 12.5f, Medium, wl->panel.hot == kSkip ? alpha(kPrimary, 0.7f) : kFaint, skip.right - skip.left,
		     TextAlign::Trailing);
		wl->panel.addHit(skip, kSkip);
	}
	fillRect(cr, rectF(0, footer - 1, w, footer), colorF(1, 1, 1, 0.07f));
	dots(cr, 44, footer + 37, kPages, page);
	const float x = w - 44;
	const RectF next = page < kPages - 1 ? rectF(x - 142, footer + 19, x, footer + 55) : rectF(x - 110, footer + 19, x, footer + 55);
	if (mustAnswer) {
		// No Continue here: the page's own two buttons go on.
		text(cr, "Choose one to go on", next.left - 20, footer + 29, 12, Normal, kFaint, next.right - next.left + 20, TextAlign::Trailing);
	} else {
		button(cr, next, page == 0 ? "Get Started" : page < kPages - 1 ? "Continue" : "Just Start", page < kPages - 1,
		       wl->panel.hot == (page < kPages - 1 ? kNext : kJustStart));
		wl->panel.addHit(next, page < kPages - 1 ? kNext : kJustStart);
	}
	if (page > 0) {
		const RectF back = rectF(next.left - 8 - 96, footer + 19, next.left - 8, footer + 55);
		button(cr, back, "Back", false, wl->panel.hot == kBack);
		wl->panel.addHit(back, kBack);
	}
}

void click(int id) {
	Welcome* w = g_welcome;
	if (w == nullptr) return;
	if (w->pager.page == kPagePrivacy && !w->pager.sliding() && id >= kAskYes && id < kAskEnd) {
		askClick(w->ask, id, GTK_WINDOW(w->panel.win), answerPrivacy);
		if (g_welcome) g_welcome->panel.redraw();
		return;
	}
	if (id == kSkip) finish(showme::WelcomeExit::Skip);
	else if (id == kJustStart) finish(showme::WelcomeExit::Blank);
	else if (choiceClick(id, kShowSwitch, kHoverSwitch)) {}
	else if (id == kNext) go(1);
	else if (id == kBack) go(-1);
	else if (id >= kTheme0 && id < kTheme0 + 3) setTheme(id - kTheme0);
	else if (id >= kSwatch0 && id < kSwatch0 + 7) { prefs().accent = kAccentOrder[id - kSwatch0]; applyLook(); }
	else if (id >= kGrid0 && id < kGrid0 + 3) {
		prefs().showGrid = id != kGrid0 + 2;
		if (id != kGrid0 + 2) prefs().gridStyle = id - kGrid0;
		applyLook();
	} else if (id >= kReady0 && id < kReady0 + 4) {
		readyAction(id - kReady0);
		return;
	}
	if (g_welcome) g_welcome->panel.redraw();
}

bool key(guint k, guint state) {
	Welcome* w = g_welcome;
	if (w == nullptr) return false;
	const bool last = w->pager.page == kPages - 1;
	// Escape on "A small favour", unanswered: No thanks.
	if (k == GDK_KEY_Escape && w->pager.page == kPagePrivacy && w->ask.answered == privacy::Choice::None) {
		answerPrivacy(privacy::Choice::No, privacy::crashAllowed() == 1, false);
		return true;
	}
	switch (k) {
	case GDK_KEY_Escape: finish(showme::WelcomeExit::Skip); return true;
	case GDK_KEY_Return:
	case GDK_KEY_KP_Enter: if (last) readyAction(w->readyChoice); else go(1); return true;
	case GDK_KEY_Left: go(-1); return true;
	case GDK_KEY_Right: go(1); return true;
	case GDK_KEY_Down: if (last) { w->readyChoice = std::min(3, w->readyChoice + 1); w->panel.redraw(); } return true;
	case GDK_KEY_Up: if (last) { w->readyChoice = std::max(0, w->readyChoice - 1); w->panel.redraw(); } return true;
	case GDK_KEY_question: readyAction(3); return true;
	default: break;
	}
	if (w->pager.page == kPageKeys && !(state & (GDK_SHIFT_MASK | GDK_CONTROL_MASK))) {
		const guint lower = gdk_keyval_to_lower(k);
		for (int i = 0; i < 6; i++)
			if (lower == kKeys[i].keyval) { w->pressedAt[i] = nowSeconds(); w->panel.redraw(); return true; }
	}
	return false;
}

}  // namespace

bool offer(CircuitWindow* window) {
	if (prefs().hasSeenWelcome || window == nullptr || g_welcome) return false;
	g_welcome = new Welcome();
	Welcome* w = g_welcome;
	w->window = window;
	w->ask.reset();
	// Asked already (a check, or settings from another copy): shown as answered, and it goes on.
	if (privacy::asked()) w->ask.answered = privacy::choice() == privacy::Choice::None ? privacy::Choice::Custom : privacy::choice();
	Panel& p = w->panel;
	p.paint = paint;
	p.click = click;
	p.key = key;
	p.animating = [] {
		Welcome* wl = g_welcome;
		if (wl == nullptr) return false;
		const int pg = wl->pager.page;
		bool lit = false;
		for (double at : wl->pressedAt) lit = lit || nowSeconds() - at < 0.8;
		return wl->pager.sliding() || pg == kPageIntro || pg == kPageReady || lit || (pg == kPagePrivacy && askAnimating(wl->ask));
	};
	p.create(window->window(), (int)kWW, (int)kWH);
	// The name box: a bare entry on the drawn field.
	w->name = gtk_entry_new();
	gtk_widget_set_name(w->name, "welcome-name");
	gtk_entry_set_has_frame(GTK_ENTRY(w->name), FALSE);
	gtk_entry_set_text(GTK_ENTRY(w->name), prefs().studentName.c_str());
	gtk_widget_set_halign(w->name, GTK_ALIGN_START);
	gtk_widget_set_valign(w->name, GTK_ALIGN_START);
	gtk_widget_set_size_request(w->name, 284, 32);
	gtk_widget_set_no_show_all(w->name, TRUE);
	gtk_overlay_add_overlay(GTK_OVERLAY(p.overlay), w->name);
	g_signal_connect(w->name, "changed", CL_CALLBACK(+[](GtkEditable* e, gpointer) {
		prefs().studentName = gtk_entry_get_text(GTK_ENTRY(e));
		prefs().save();
		if (g_welcome) g_welcome->panel.redraw();
	}), nullptr);
	p.show();
	return true;
}

bool pageForScreenshot(int page) {
	if (g_welcome == nullptr) return false;
	g_welcome->pager.page = std::max(0, std::min(kPages - 1, page));
	g_welcome->pager.from = -1;
	g_welcome->panel.redraw();
	return true;
}

GtkWidget* window() { return g_welcome ? g_welcome->panel.win : nullptr; }

void closeForCheck(int choice) {
	if (g_welcome == nullptr) return;
	if (choice < 0) finish(showme::WelcomeExit::Skip);
	else readyAction(std::min(3, choice));
}

// ---- Learn Logic: Guided Tour --------------------------------------------------------------
// It builds an AND circuit with you on a circuit of its own (a new one, so
// it never touches your work). Its card sits in the corner of that circuit's
// window, over the canvas; each step moves on by itself once it's done.

namespace {

struct Step {
	const char* title;
	std::function<std::string()> body;
	std::function<std::vector<std::string>()> keys;
	std::function<bool(const CLTourStatus&)> check;   // null: press Next
};

struct Tour {
	CircuitWindow* window = nullptr;
	GtkWidget* area = nullptr;
	guint timer = 0;
	int step = 0;
	bool done = false;
	double doneAt = 0, stepStart = 0, lastCheck = 0;
	bool sawLit = false, sawSimView = false, sawTruthTable = false;
	float shownProgress = 0;
	int height = 0;
	int hot = -1;
	std::vector<Hit> hits;
	enum { kClose = 1, kNextStep };
};
Tour* g_tour = nullptr;

std::vector<Step>& steps() {
	static std::vector<Step> s;
	if (!s.empty()) return s;
	auto keys = [](std::vector<std::string> k) { return [k] { return k; }; };
	s = {
		{ "Add a switch",
		  [] { return std::string("Switches are your inputs. Press A, type toggle and press Enter; the switch follows your mouse, and a click drops it. ") +
		                (prefs().panelRight ? "(Or drag a Toggle Switch out of Input/Output in the panel on the right.)"
		                                    : "(Or drag a Toggle Switch out of Input/Output in the panel on the left.)") +
		         (prefs().paletteTourParts == 0 ? std::string()
		          : std::string(" The panel shows all parts for the tour; ") +
		                (prefs().paletteTourParts == CL_PALETTE_PARTS_NOR ? "NOR" : "NAND") + " Only comes back after."); },
		  keys({ "A" }), [](const CLTourStatus& st) { return st.switches >= 1; } },
		{ "Add a second switch",
		  [] { return std::string("An AND gate has two inputs, so it needs two switches. Put another one below the first: press A again, or select "
		                          "the first and press D to duplicate it."); },
		  keys({ "D" }), [](const CLTourStatus& st) { return st.switches >= 2; } },
		{ "Add an AND gate", [] { return std::string("Press A and type and. Drop the gate to the right of your switches."); }, keys({ "A" }),
		  [](const CLTourStatus& st) { return st.hasAnd; } },
		{ "Add a light", [] { return std::string("A light (an LED) shows an output. Press A, type led, and drop it to the right of the gate."); },
		  keys({ "A" }), [](const CLTourStatus& st) { return st.lights > 0; } },
		{ "Wire in the switches",
		  [] { return std::string("Drag from a switch's pin (the little stub on its edge) to one of the gate's inputs. Or click the pin, let go, "
		                          "and click the other one. Do it for both switches."); },
		  keys({ "drag" }), [](const CLTourStatus& st) { return st.andInputsWired >= 2; } },
		{ "Wire in the light", [] { return std::string("Now connect the gate's output, on its right-hand side, to the light."); }, keys({ "drag" }),
		  [](const CLTourStatus& st) { return st.lightWired; } },
		{ "Switch them both on",
		  [] { return std::string("Click the middle of each switch. When both are on, the light comes on: that is all AND means, this and that."); },
		  keys({ "click" }),
		  [](const CLTourStatus& st) {
			  if (st.lightOn) g_tour->sawLit = true;
			  return g_tour->sawLit;
		  } },
		{ "Now turn one off", [] { return std::string("Click either switch. The light goes out: AND needs every input on."); }, keys({ "click" }),
		  [](const CLTourStatus& st) { return !st.lightOn && st.switchesOn < 2; } },
		{ "Watch it run",
		  [] {
			  return g_tour->window->simView() || g_tour->sawSimView
			             ? std::string("Signals move along every wire carrying a 1. Flip a switch and watch them go. Press Esc when you've seen enough.")
			             : std::string("Simulation View shows the circuit working: lit wires, with the signal marching along them. Press Ctrl+R.");
		  },
		  [] {
			  return g_tour->window->simView() || g_tour->sawSimView ? std::vector<std::string>{ "Esc" } : std::vector<std::string>{ "Ctrl", "R" };
		  },
		  [](const CLTourStatus&) {
			  if (g_tour->window->simView()) g_tour->sawSimView = true;
			  return g_tour->sawSimView && !g_tour->window->simView();
		  } },
		{ "Check it with a truth table",
		  [] { return std::string("Press T. CedarLogic tries every combination of the switches and writes down what the light did: a quick way to "
		                          "check your work before you hand it in. Close it when you're done."); },
		  keys({ "T" }),
		  [](const CLTourStatus&) {
			  if (truthTableOpen()) g_tour->sawTruthTable = true;
			  return g_tour->sawTruthTable && !truthTableOpen();
		  } },
		{ "Give it a name",
		  [] { return std::string("It's already in Your Circuits (Ctrl+O) and saves itself as you go. Click “Untitled Circuit” at the top "
		                          "of the window and choose Rename… to name it. (Ctrl+S keeps a version you can go back to.)"); },
		  keys({}),
		  [](const CLTourStatus&) {
			  const std::string n = g_tour->window->titleText();
			  return !g_tour->window->filePath().empty() && n != "Untitled" && n != "Untitled Circuit";
		  } },
		{ "You built a working circuit",
		  [] { return std::string("That's the loop: add, wire, try it, check it. Press Ctrl+? whenever you want every shortcut, and Help ▸ Learn "
		                          "Logic: Guided Tour brings this back. Something odd, or an idea? The speech bubble in the toolbar sends it in."); },
		  keys({ "Ctrl", "?" }), nullptr },
	};
	return s;
}

const float kCardW = 360;

int cardHeight(Tour* t) {
	const Step& s = steps()[t->step];
	float h = 18 + 18 + 12 + 3 + 12 + 24 + 8;
	h += text(nullptr, s.body(), 0, 0, 12.5f, Normal, kSecondary, kCardW - 36);
	if (!s.keys().empty()) h += 12 + 26;
	h += 14 + 36 + 18;
	return (int)std::ceil(h);
}

// NAND only or NOR only off while the tour runs (its third step adds an
// AND gate), and back when it ends, unless another choice was made meanwhile.
void showAllPartsForTour() {
	if (prefs().paletteParts == CL_PALETTE_PARTS_ALL) return;
	// Also when the tour is started again after NAND (or NOR) only was
	// picked during it: off again, and that latest choice is what comes back.
	prefs().paletteTourParts = prefs().paletteParts;
	sidepanel::setParts(CL_PALETTE_PARTS_ALL);   // saves both
}

void restorePartsAfterTour() {
	const int before = prefs().paletteTourParts;
	if (before == 0) return;
	prefs().paletteTourParts = 0;
	if (prefs().paletteParts == CL_PALETTE_PARTS_ALL) sidepanel::setParts(before);
	else prefs().save();
}

void endTour(bool restoreParts = true) {
	Tour* t = g_tour;
	if (t == nullptr) return;
	g_tour = nullptr;
	if (t->timer) g_source_remove(t->timer);
	if (t->area) {
		g_object_remove_weak_pointer(G_OBJECT(t->area), (gpointer*)&t->area);
		g_signal_handlers_disconnect_by_data(t->area, t);
		gtk_widget_destroy(t->area);
	}
	delete t;
	if (restoreParts) restorePartsAfterTour();
}

void next() {
	Tour* t = g_tour;
	if (t == nullptr) return;
	if (t->step + 1 >= (int)steps().size()) { endTour(); return; }
	t->step++;
	t->done = false;
	t->stepStart = nowSeconds();
	t->height = cardHeight(t);
	if (t->area == nullptr) return;
	gtk_widget_set_size_request(t->area, (int)kCardW, t->height);
	gtk_widget_queue_draw(t->area);
}

void check() {
	Tour* t = g_tour;
	if (t == nullptr) return;
	if (!windowAlive(t->window)) { endTour(); return; }
	const double now = nowSeconds();
	if (now - t->lastCheck < 0.25) return;
	t->lastCheck = now;
	const Step& s = steps()[t->step];
	if (t->done) {
		if (now - t->doneAt > 1.1) next();
		return;
	}
	if (!s.check || now - t->stepStart < 0.6 || t->window->isFloating()) return;
	CLTourStatus st = {};
	cl_tour_status(t->window->document(), t->window->currentPage(), &st);
	if (s.check(st)) {
		t->done = true;
		t->doneAt = now;
		if (t->area) gtk_widget_queue_draw(t->area);
	}
}

void paintTour(cairo_t* cr, float w, float h) {
	Tour* t = g_tour;
	if (t == nullptr) return;
	t->hits.clear();
	const Step& s = steps()[t->step];
	const int count = (int)steps().size();
	const bool last = t->step == count - 1;
	cairo_save(cr);
	roundedPath(cr, rectF(0, 0, w, h), 12);
	cairo_clip(cr);
	ground(cr, w, h, 0.15f, 0, 22);
	cairo_restore(cr);
	strokeRound(cr, rectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 12, alpha(kNeon, 0.18f));
	float y = 18;
	icon(cr, 18, y, 18);
	text(cr, format("LEARN LOGIC  ·  %d OF %d", t->step + 1, count), 44, y + 1, 10.5f, Bold, kNeon, 0, TextAlign::Leading, 1.2f);
	const RectF close = rectF(w - 18 - 22, y - 2, w - 18, y + 20);
	fillCircle(cr, pointF((close.left + close.right) / 2, (close.top + close.bottom) / 2), 11, colorF(1, 1, 1, t->hot == Tour::kClose ? 0.16f : 0.08f));
	drawIcon(cr, Icon::Dismiss, close, 9, kSecondary);
	t->hits.push_back({ close, Tour::kClose });
	y += 18 + 12;
	const float target = (float)(t->step + (t->done ? 1 : 0)) / count;
	t->shownProgress += (target - t->shownProgress) * 0.18f;
	if (std::fabs(target - t->shownProgress) < 0.002f) t->shownProgress = target;
	const float bw = w - 36;
	fillRound(cr, rectF(18, y, 18 + bw, y + 3), 1.5f, colorF(1, 1, 1, 0.1f));
	const float fw = std::max(4.0f, bw * t->shownProgress);
	fillRound(cr, rectF(16, y - 2, 20 + fw, y + 5), 3.5f, alpha(kNeon, 0.2f));
	fillRound(cr, rectF(18, y, 18 + fw, y + 3), 1.5f, kNeon);
	y += 3 + 12;
	text(cr, s.title, 18, y, 17, Bold, kPrimary, w - 36);
	y += 24 + 8;
	y += text(cr, s.body(), 18, y, 12.5f, Normal, kSecondary, w - 36);
	const std::vector<std::string> keys = s.keys();
	if (!keys.empty()) {
		y += 12;
		float x = 18;
		for (const std::string& k : keys) {
			if (k == "click" || k == "drag") {
				const std::string lbl = k == "click" ? "Click" : "Drag";
				const float pw = textWidth(lbl, 11, SemiBold) + 18;
				fillRound(cr, rectF(x, y + 1, x + pw, y + 25), 12, colorF(1, 1, 1, 0.07f));
				text(cr, lbl, x, y + 5, 11, SemiBold, kSecondary, pw, TextAlign::Center);
				x += pw + 5;
			} else {
				keycap(cr, x, y, k, false, 26);
				x += keycapWidth(k, 26) + 5;
			}
		}
		y += 26;
	}
	y += 14;
	if (s.check) {
		const PointF c = pointF(27, y + 18);
		if (t->done) {
			fillCircle(cr, c, 13, alpha(kNeon, 0.18f));
			fillCircle(cr, c, 9, kNeon);
			drawLine(cr, pointF(c.x - 4, c.y), pointF(c.x - 1, c.y + 3), kInk, 2);
			drawLine(cr, pointF(c.x - 1, c.y + 3), pointF(c.x + 4.5f, c.y - 3.5f), kInk, 2);
		} else {
			for (int i = 0; i < 12; i++) {
				const double a = i * G_PI / 6;
				fillCircle(cr, pointF(c.x + 8 * (float)std::cos(a), c.y + 8 * (float)std::sin(a)), 0.9f, kFaint);
			}
		}
		text(cr, t->done ? "Nice, that's it." : "Your turn. This moves on by itself.", 44, y + 10, 12, Normal, t->done ? kPrimary : kFaint,
		     w - 44 - 110);
	}
	const RectF nb = rectF(w - 18 - 84, y, w - 18, y + 36);
	button(cr, nb, last ? "Finish" : (s.check && !t->done ? "Skip" : "Next"), last || !s.check || t->done, t->hot == Tour::kNextStep);
	t->hits.push_back({ nb, Tour::kNextStep });
}

int tourHit(Tour* t, float x, float y) {
	for (auto it = t->hits.rbegin(); it != t->hits.rend(); ++it) if (inRect(it->r, x, y)) return it->id;
	return -1;
}

}  // namespace

void startTour(CircuitWindow* window) {
	if (window == nullptr || window->overlay() == nullptr) return;
	if (g_tour) endTour(false);   // started again: the parts it turned off stay off
	showAllPartsForTour();
	g_tour = new Tour();
	Tour* t = g_tour;
	t->window = window;
	t->stepStart = nowSeconds();
	t->height = cardHeight(t);
	// A card over the canvas, in its corner. It takes clicks, never the
	// keyboard: that stays with the circuit.
	t->area = gtk_drawing_area_new();
	// Closing the window destroys the card with it: t->area goes back to
	// null then, so endTour doesn't touch a freed widget.
	g_object_add_weak_pointer(G_OBJECT(t->area), (gpointer*)&t->area);
	gtk_widget_set_halign(t->area, GTK_ALIGN_END);
	gtk_widget_set_valign(t->area, GTK_ALIGN_END);
	gtk_widget_set_margin_end(t->area, 18);
	gtk_widget_set_margin_bottom(t->area, 44);
	gtk_widget_set_size_request(t->area, (int)kCardW, t->height);
	gtk_widget_set_can_focus(t->area, FALSE);
	gtk_widget_add_events(t->area, GDK_POINTER_MOTION_MASK | GDK_LEAVE_NOTIFY_MASK | GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
	g_signal_connect(t->area, "draw", CL_CALLBACK(+[](GtkWidget* a, cairo_t* cr, gpointer) -> gboolean {
		guarded("the tour", [&] { paintTour(cr, (float)gtk_widget_get_allocated_width(a), (float)gtk_widget_get_allocated_height(a)); });
		return TRUE;
	}), t);
	g_signal_connect(t->area, "motion-notify-event", CL_CALLBACK(+[](GtkWidget* a, GdkEventMotion* e, gpointer data) -> gboolean {
		Tour* tour = static_cast<Tour*>(data);
		const int id = tourHit(tour, (float)e->x, (float)e->y);
		if (id != tour->hot) { tour->hot = id; gtk_widget_queue_draw(a); }
		return TRUE;
	}), t);
	g_signal_connect(t->area, "leave-notify-event", CL_CALLBACK(+[](GtkWidget* a, GdkEventCrossing*, gpointer data) -> gboolean {
		static_cast<Tour*>(data)->hot = -1;
		gtk_widget_queue_draw(a);
		return FALSE;
	}), t);
	g_signal_connect(t->area, "button-press-event", CL_CALLBACK(+[](GtkWidget*, GdkEventButton*, gpointer) -> gboolean { return TRUE; }), t);
	g_signal_connect(t->area, "button-release-event", CL_CALLBACK(+[](GtkWidget*, GdkEventButton* e, gpointer data) -> gboolean {
		Tour* tour = static_cast<Tour*>(data);
		const int id = e->button == 1 ? tourHit(tour, (float)e->x, (float)e->y) : -1;
		if (id == Tour::kClose) endTour();
		else if (id == Tour::kNextStep) next();
		return TRUE;
	}), t);
	gtk_overlay_add_overlay(GTK_OVERLAY(window->overlay()), t->area);
	gtk_widget_show(t->area);
	t->timer = g_timeout_add(16, [](gpointer) -> gboolean {
		if (g_tour == nullptr) return G_SOURCE_REMOVE;
		guarded("the tour", [] { check(); });
		Tour* tour = g_tour;
		if (tour == nullptr) return G_SOURCE_REMOVE;
		const float target = (float)(tour->step + (tour->done ? 1 : 0)) / steps().size();
		if (tour->area && std::fabs(target - tour->shownProgress) > 0.001f) gtk_widget_queue_draw(tour->area);
		return G_SOURCE_CONTINUE;
	}, nullptr);
	gtk_window_present(window->window());
}

void startTourOn(CircuitWindow* from) {
	// On a circuit of its own: the one in front if it's empty and new, else a new one.
	CircuitWindow* target = from;
	bool empty = target && target->filePath().empty();
	if (empty)
		for (int p = 0; p < cl_document_page_count(target->document()); p++) empty = empty && cl_document_gate_count(target->document(), p) == 0;
	if (!empty) target = from ? newCircuitWindow(from->application()) : nullptr;
	if (target == nullptr) return;
	welcome::startTour(target);
}

bool tourActive() { return g_tour != nullptr; }
void endTourNow() { endTour(); }
std::string tourStepText(int step) { return step >= 0 && step < (int)steps().size() ? steps()[(size_t)step].body() : std::string(); }

}  // namespace welcome

// ---- What's New ------------------------------------------------------------------
// One screen after an update (Welcome.h), the Mac's WhatsNew.swift: its words,
// and when it's due, are CedarWhatsNew.h's. Tab, Shift+Tab and the arrows move
// a ring round its buttons (its name given to a screen reader), Enter or Space
// presses the one it's on (Enter alone: Start Building), Escape closes.

namespace whatsnew {

const char* const kVersion = CL_WHATS_NEW_KEY;
const char* const kTourVersion = CL_WHATS_NEW_TOUR_KEY;

std::string shownVersion() {
	std::string v = CL_VERSION;
	if (std::count(v.begin(), v.end(), '.') == 2 && v.size() > 2 && v.compare(v.size() - 2, 2, ".0") == 0) v.resize(v.size() - 2);
	return v;
}

void markSeen() {
	prefs().seenWhatsNewScreen = kVersion;
	prefs().seenWhatsNew = kTourVersion;   // one What's New, whichever version it was before
}

namespace {

const float kNW = 760, kPad = 44, kFoot = 74;
enum { kNotes = 1, kDone, kTry0 = 10 };

// What a Try It opens (it only opens it: nothing is changed).
enum class Try { None, WireColours, Templates, Search, SidePanel };
enum class Sign { Palette, Gate, Nand, Find, Panel };
struct Point { Sign sign; const char* title; std::string line; Try tryIt; };

// Search Commands' keys as they're set now.
std::vector<Point> points() {
	const shortcuts::Action* a = shortcuts::find("searchCommands");
	const std::string accel = a ? shortcuts::keys(*a) : std::string();
	const std::string keys = accel.empty() ? std::string() : shortcuts::label(accel);
	return {
		{ Sign::Palette, CL_WHATS_NEW_WIRES_TITLE, CL_WHATS_NEW_WIRES, Try::WireColours },
		// (A part's right-click menu: there's nothing to open for it.)
		{ Sign::Gate, CL_WHATS_NEW_PARTS_TITLE, CL_WHATS_NEW_PARTS, Try::None },
		{ Sign::Nand, CL_WHATS_NEW_NAND_TITLE, CL_WHATS_NEW_NAND, Try::Templates },
		{ Sign::Find, CL_WHATS_NEW_SEARCH_TITLE,
		  keys.empty() ? std::string(CL_WHATS_NEW_SEARCH_NO_KEYS) : CL_WHATS_NEW_SEARCH_BEFORE + keys + CL_WHATS_NEW_SEARCH_AFTER, Try::Search },
		{ Sign::Panel, CL_WHATS_NEW_PANEL_TITLE, CL_WHATS_NEW_PANEL_LINUX, Try::SidePanel },
	};
}

struct WhatsNew {
	Panel panel;
	CircuitWindow* window = nullptr;
	std::vector<Point> points = whatsnew::points();
	int focus = kDone;        // the button Enter presses
	bool ring = false;        // drawn round it once the keyboard's used
	// Its buttons in the keyboard's order.
	std::vector<int> order() const {
		std::vector<int> o;
		for (size_t i = 0; i < points.size(); i++) if (points[i].tryIt != Try::None) o.push_back(kTry0 + (int)i);
		o.push_back(kNotes);
		o.push_back(kDone);
		return o;
	}
	std::string name(int id) const {
		return id == kDone ? std::string(CL_WHATS_NEW_DONE) : id == kNotes ? std::string(CL_WHATS_NEW_NOTES)
		                   : std::string(CL_WHATS_NEW_TRY ": ") + points[(size_t)(id - kTry0)].title;
	}
};
WhatsNew* g_new = nullptr;

void close(Try then) {
	WhatsNew* w = g_new;
	if (w == nullptr) return;
	g_new = nullptr;
	CircuitWindow* window = windowAlive(w->window) ? w->window : nullptr;
	w->panel.destroy();
	delete w;
	if (window == nullptr) return;
	gtk_window_present(window->window());
	switch (then) {
	case Try::None: break;
	case Try::WireColours:
	case Try::SidePanel:
		settings::show(window, settings::kAppearancePage);
		settings::scrollToRow(then == Try::WireColours ? "Wire colours" : "Sort gates");
		break;
	case Try::Templates: runAction(window, "win.new-template"); break;
	case Try::Search: runAction(window, "win.search-commands"); break;
	}
	// Closed: Show Me Around follows, the first time (ShowMeAround.h; it waits
	// for whatever opened), then the usage stats question, if that's due.
	showme::startWhenReady();
}

void press(int id) {
	WhatsNew* wn = g_new;
	if (wn == nullptr) return;
	// In the browser: this screen stays.
	if (id == kNotes) openExternally(GTK_WINDOW(wn->panel.win), releaseNotesUrl());
	else if (id == kDone) close(Try::None);
	else if (id >= kTry0 && id < kTry0 + (int)wn->points.size()) close(wn->points[(size_t)(id - kTry0)].tryIt);
}

// The drawing's accessible name and role follow the keyboard; the screen's
// words are its description.
void accessible(WhatsNew* wn) {
	AtkObject* acc = wn->panel.area ? gtk_widget_get_accessible(wn->panel.area) : nullptr;
	if (acc == nullptr) return;
	atk_object_set_role(acc, wn->focus == kNotes ? ATK_ROLE_LINK : ATK_ROLE_PUSH_BUTTON);
	atk_object_set_name(acc, wn->name(wn->focus).c_str());
	std::string words = CL_WHATS_NEW_TITLE ". " CL_WHATS_NEW_LINE;
	for (const Point& p : wn->points) words += std::string(" ") + p.title + ": " + p.line;
	atk_object_set_description(acc, words.c_str());
}

// The points' pictures, drawn (an icon theme may not have them), in a box 22 wide.
void sign(cairo_t* cr, Sign s, float cx, float cy) {
	if (s == Sign::Find) { drawIcon(cr, "edit-find-symbolic", rectF(cx - 11, cy - 11, cx + 11, cy + 11), 18, kNeon); return; }
	cairo_save(cr);
	cairo_set_source_rgba(cr, kNeon.r, kNeon.g, kNeon.b, 1);
	cairo_set_line_width(cr, 1.8);
	cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
	cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
	auto dot = [&](double x, double y, double r) { cairo_new_sub_path(cr); cairo_arc(cr, x, y, r, 0, 2 * G_PI); cairo_fill(cr); };
	switch (s) {
	case Sign::Palette:   // a painter's palette, its thumb notch at the lower right
		cairo_arc(cr, cx, cy, 9.5, G_PI * 0.5, G_PI * 2.05);
		cairo_curve_to(cr, cx + 8, cy + 5, cx + 1, cy + 1, cx + 1, cy + 5.5);
		cairo_curve_to(cr, cx + 1, cy + 7.5, cx + 3, cy + 9.5, cx, cy + 9.5);
		cairo_close_path(cr);
		cairo_stroke(cr);
		dot(cx - 5, cy + 0.5, 1.6);
		dot(cx - 2.6, cy - 4.6, 1.6);
		dot(cx + 3, cy - 4.6, 1.6);
		break;
	case Sign::Gate:   // an AND gate, filled in
	case Sign::Nand: { // and a NAND, in outline, with its bubble
		const double l = cx - 8, t = cy - 7.5, b = cy + 7.5, r = s == Sign::Nand ? cx - 2 : cx + 0.5;
		cairo_move_to(cr, l, t);
		cairo_line_to(cr, r, t);
		cairo_arc(cr, r, cy, 7.5, -G_PI / 2, G_PI / 2);
		cairo_line_to(cr, l, b);
		cairo_close_path(cr);
		if (s == Sign::Gate) {
			cairo_set_source_rgba(cr, kNeon.r, kNeon.g, kNeon.b, 0.45);
			cairo_fill_preserve(cr);
			cairo_set_source_rgba(cr, kNeon.r, kNeon.g, kNeon.b, 1);
		}
		cairo_stroke(cr);
		if (s == Sign::Nand) { cairo_arc(cr, cx + 8, cy, 2.3, 0, 2 * G_PI); cairo_stroke(cr); }
		break;
	}
	case Sign::Panel:   // a window with its left panel lit
		strokeRound(cr, rectF(cx - 10, cy - 8, cx + 10, cy + 8), 3, kNeon, 1.8f);
		fillRect(cr, rectF(cx - 9, cy - 7, cx - 3, cy + 7), alpha(kNeon, 0.45f));
		cairo_move_to(cr, cx - 3, cy - 8);
		cairo_line_to(cr, cx - 3, cy + 8);
		cairo_stroke(cr);
		break;
	default: break;
	}
	cairo_restore(cr);
}

// Draws it, and returns how tall it is (with no `cr`, only measures).
float paint(cairo_t* cr, WhatsNew* wn, float h) {
	Panel& panel = wn->panel;
	auto ringed = [&](int id) { return wn->ring && wn->focus == id; };
	if (cr) ground(cr, kNW, h);
	float y = 38;
	if (cr) icon(cr, kPad, y, 54, 0.35f);
	const float tx = kPad + 54 + 16;
	const float titleH = text(cr, CL_WHATS_NEW_TITLE, tx, y - 2, 27, Bold, kPrimary, kNW - tx - kPad);
	const float lineH = text(cr, CL_WHATS_NEW_LINE, tx, y + titleH + 1, 13.5f, Normal, kSecondary, kNW - tx - kPad);
	y += std::max(54.0f, titleH + 1 + lineH) + 20;
	const float tryW = textWidth(CL_WHATS_NEW_TRY, 12, SemiBold) + 30;
	for (size_t i = 0; i < wn->points.size(); i++) {
		const Point& p = wn->points[i];
		const int id = kTry0 + (int)i;
		const float left = kPad + 58, w = kNW - kPad - 16 - left - (p.tryIt == Try::None ? 0 : tryW + 16);
		const float th = text(nullptr, p.title, 0, 0, 13.5f, Bold, kPrimary, w), lh = text(nullptr, p.line, 0, 0, 12, Normal, kSecondary, w);
		const float ch = std::max(66.0f, 11 + th + 2 + lh + 11);
		if (cr) {
			card(cr, rectF(kPad, y, kNW - kPad, y + ch));
			sign(cr, p.sign, kPad + 30, y + ch / 2);
			const float top = y + (ch - th - 2 - lh) / 2;
			text(cr, p.title, left, top, 13.5f, Bold, kPrimary, w);
			text(cr, p.line, left, top + th + 2, 12, Normal, kSecondary, w);
			if (p.tryIt != Try::None) {
				const RectF r = rectF(kNW - kPad - 16 - tryW, y + ch / 2 - 14, kNW - kPad - 16, y + ch / 2 + 14);
				choiceButton(cr, r, CL_WHATS_NEW_TRY, false, panel.hot == id || ringed(id), 12);
				if (ringed(id)) focusRing(cr, r, 14);
				panel.addHit(r, id);
			}
		}
		y += ch + 9;
	}
	y += 17;
	if (cr == nullptr) return std::ceil(y + kFoot);
	const float foot = h - kFoot;
	fillRect(cr, rectF(0, foot - 1, kNW, foot), colorF(1, 1, 1, 0.07f));
	// Release Notes: a link, opening in the browser (an arrow out of it).
	const float nw = textWidth(CL_WHATS_NEW_NOTES, 13, SemiBold), nh = text(nullptr, CL_WHATS_NEW_NOTES, 0, 0, 13, SemiBold, kNeon);
	const RectF notes = rectF(kPad - 8, foot + 37 - 14, kPad + nw + 24, foot + 37 + 14);
	const Color link = panel.hot == kNotes || ringed(kNotes) ? colorF(0.55f, 1, 0.7f) : kNeon;
	text(cr, CL_WHATS_NEW_NOTES, kPad, foot + 37 - nh / 2, 13, SemiBold, link);
	cairo_save(cr);
	cairo_set_source_rgba(cr, link.r, link.g, link.b, 1);
	cairo_set_line_width(cr, 1.6);
	const double ax = kPad + nw + 8, ay = foot + 37 + 4;
	cairo_move_to(cr, ax, ay);
	cairo_line_to(cr, ax + 8, ay - 8);
	cairo_move_to(cr, ax + 2, ay - 8);
	cairo_line_to(cr, ax + 8, ay - 8);
	cairo_line_to(cr, ax + 8, ay - 2);
	cairo_stroke(cr);
	cairo_restore(cr);
	if (ringed(kNotes)) focusRing(cr, notes, 8);
	panel.addHit(notes, kNotes);
	const RectF done = rectF(kNW - kPad - 160, foot + 19, kNW - kPad, foot + 55);
	button(cr, done, CL_WHATS_NEW_DONE, true, panel.hot == kDone);
	if (ringed(kDone)) focusRing(cr, done, 18);
	panel.addHit(done, kDone);
	return h;
}

bool move(WhatsNew* wn, int step) {
	// The first press starts at an end: the first Try It, or Start Building.
	const std::vector<int> o = wn->order();
	const int n = (int)o.size(), at = (int)(std::find(o.begin(), o.end(), wn->focus) - o.begin());
	wn->focus = !wn->ring ? (step > 0 ? o.front() : o.back()) : o[(size_t)((at + step + n) % n)];
	wn->ring = true;
	accessible(wn);
	for (const Hit& hit : wn->panel.hits) if (hit.id == wn->focus) { wn->panel.reveal(inflate(hit.r, 6)); break; }
	wn->panel.redraw();
	return true;
}

bool key(guint k, guint state) {
	WhatsNew* wn = g_new;
	if (wn == nullptr) return false;
	switch (k) {
	case GDK_KEY_Escape: close(Try::None); return true;
	case GDK_KEY_Tab:
	case GDK_KEY_KP_Tab: return move(wn, (state & GDK_SHIFT_MASK) ? -1 : 1);
	case GDK_KEY_ISO_Left_Tab:
	case GDK_KEY_Left:
	case GDK_KEY_Up: return move(wn, -1);
	case GDK_KEY_Right:
	case GDK_KEY_Down: return move(wn, 1);
	case GDK_KEY_space:
	case GDK_KEY_KP_Space: if (!wn->ring) return true;   // fall through
	case GDK_KEY_Return:
	case GDK_KEY_KP_Enter:
	case GDK_KEY_ISO_Enter: press(wn->focus); return true;
	default: return false;
	}
}

}  // namespace

void show(CircuitWindow* window, int ring) {
	if (window == nullptr) return;
	if (g_new) { gtk_window_present(GTK_WINDOW(g_new->panel.win)); return; }
	markSeen();
	prefs().save();
	g_new = new WhatsNew();
	g_new->window = window;
	const std::vector<int> o = g_new->order();
	if (ring > 0) { g_new->ring = true; g_new->focus = o[(size_t)std::min((int)o.size(), ring) - 1]; }
	Panel& p = g_new->panel;
	p.paint = [](cairo_t* cr, float, float h) { if (g_new) paint(cr, g_new, h); };
	p.click = press;
	p.key = key;
	// As tall as its words need in this desktop's fonts.
	p.create(window->window(), (int)kNW, (int)paint(nullptr, g_new, 0));
	gtk_widget_set_name(p.win, "whats-new");
	gtk_window_set_title(GTK_WINDOW(p.win), CL_WHATS_NEW_TITLE);
	accessible(g_new);
	p.show();
}

bool offer(CircuitWindow* window) {
	if (window == nullptr || !cl_whats_new_due(prefs().hasSeenWelcome, prefs().seenWhatsNewScreen.c_str())) return false;
	show(window);
	return true;
}

GtkWidget* window() { return g_new ? g_new->panel.win : nullptr; }
std::string accessibleName() {
	AtkObject* acc = g_new && g_new->panel.area ? gtk_widget_get_accessible(g_new->panel.area) : nullptr;
	const char* n = acc ? atk_object_get_name(acc) : nullptr;
	return n ? n : "";
}

}  // namespace whatsnew

// ---- "A small favour", for updaters ------------------------------------------------
// The welcome's question as a sheet over the circuit window (Privacy.h), in
// the brand's look: 640 points wide and as tall as the taller of its two
// ways, measured before it goes up, so nothing in it resizes the window (on
// a screen with less room, the window takes what there is and it scrolls).
// The re-ask after a normal update (Privacy.h, CedarStatsAsk.h) is the same
// sheet with its own content (paintReask): measured the same way, Escape and
// closing it are Not now, and Tab moves a ring between its controls (Enter
// or Space presses the one ringed), its name given to a screen reader.

namespace privacy {

namespace {

struct Sheet {
	Panel panel;
	Ask ask;
	CircuitWindow* window = nullptr;
	bool reask = false;
	int focus = -1;   // the re-ask's ringed control (kAsk*), -1 none
};
Sheet* g_sheet = nullptr;
const float kSheetW = 640, kSheetPadX = 36, kSheetPadY = 30;

// Someone who'd said yes to crash reports before is told so above it.
bool crashAlreadyOn() { return crashAllowed() == 1 && crashOffered(); }

float sheetHeight(bool reask) {
	Panel measure;
	Ask a;
	a.reset();
	if (reask) return std::ceil(kSheetPadY + paintReask(nullptr, measure, a, -1, kSheetPadX, 0, kSheetW - 2 * kSheetPadX) + kSheetPadY);
	float h = 0;
	for (bool switches : { false, true }) {
		a.choosing = switches;
		h = std::max(h, paintAsk(nullptr, measure, a, kSheetPadX, 0, kSheetW - 2 * kSheetPadX, true));
	}
	return std::ceil(kSheetPadY + (crashAlreadyOn() ? 24 : 0) + h + kSheetPadY);
}

void sheetAnswered(Choice c, bool crash, bool usage) {
	answer(c, crash, usage);
	closeSheet();
	// Show Me Around follows, the first time.
	showme::startWhenReady();
}

// ---- The re-ask's answers and keyboard.

void reaskAnswered(int answer) {
	answerStatsAsk(answer);
	closeSheet();
}

// Its controls in Tab's order, and what each is called.
const int kReaskOrder[] = { kAskNo, kAskNotNow, kAskYes, kAskSent };
const char* reaskLabel(int id) {
	switch (id) {
	case kAskYes: return CL_STATS_ASK_YES;
	case kAskNotNow: return CL_STATS_ASK_NOT_NOW;
	case kAskNo: return CL_STATS_ASK_NO_THANKS;
	case kAskSent: return "See exactly what's sent";
	default: return "";
	}
}

// The drawing's accessible name and role follow the ring: the control's name as
// a button (a link for See exactly what's sent), or the sheet's title.
void reaskAccessible(Sheet* s) {
	if (s == nullptr || s->panel.area == nullptr) return;
	AtkObject* acc = gtk_widget_get_accessible(s->panel.area);
	if (acc == nullptr) return;
	if (s->focus >= 0) {
		atk_object_set_role(acc, s->focus == kAskSent ? ATK_ROLE_LINK : ATK_ROLE_PUSH_BUTTON);
		atk_object_set_name(acc, reaskLabel(s->focus));
	} else {
		atk_object_set_role(acc, ATK_ROLE_PANEL);
		atk_object_set_name(acc, CL_STATS_ASK_TITLE);
	}
	atk_object_set_description(acc, CL_STATS_ASK_NOTE);
}

void reaskMove(Sheet* s, int d) {
	const int n = (int)(sizeof kReaskOrder / sizeof kReaskOrder[0]);
	int at = -1;
	for (int i = 0; i < n; i++) if (kReaskOrder[i] == s->focus) at = i;
	at = at < 0 ? (d > 0 ? 0 : n - 1) : (at + d + n) % n;
	s->focus = kReaskOrder[at];
	reaskAccessible(s);
	s->panel.redraw();
}

void reaskClick(Sheet* s, int id) {
	switch (id) {
	case kAskYes: reaskAnswered(CL_STATS_ASK_ANSWER_YES); break;
	case kAskNotNow: reaskAnswered(CL_STATS_ASK_ANSWER_NOT_NOW); break;
	case kAskNo: reaskAnswered(CL_STATS_ASK_ANSWER_NO_THANKS); break;
	case kAskSent: showWhatsSent(GTK_WINDOW(s->panel.win)); break;
	default: break;
	}
}

bool reaskKey(Sheet* s, guint k, guint state) {
	switch (k) {
	case GDK_KEY_Escape: reaskAnswered(CL_STATS_ASK_ANSWER_NOT_NOW); return true;
	case GDK_KEY_Tab:
	case GDK_KEY_KP_Tab: reaskMove(s, (state & GDK_SHIFT_MASK) ? -1 : 1); return true;
	case GDK_KEY_ISO_Left_Tab:
	case GDK_KEY_Left:
	case GDK_KEY_Up: reaskMove(s, -1); return true;
	case GDK_KEY_Right:
	case GDK_KEY_Down: reaskMove(s, 1); return true;
	case GDK_KEY_Return:
	case GDK_KEY_KP_Enter:
	case GDK_KEY_ISO_Enter:
	case GDK_KEY_space:
	case GDK_KEY_KP_Space:
		if (s->focus >= 0) reaskClick(s, s->focus);
		return true;
	default: return false;
	}
}

}  // namespace

bool sheetOpen() { return g_sheet != nullptr; }
bool reaskOpen() { return g_sheet != nullptr && g_sheet->reask; }

void presentSheet(CircuitWindow* over, bool reask) {
	if (over == nullptr || g_sheet || !windowAlive(over)) return;
	stopWatching();
	// One privacy question a launch (CedarStatsAsk.h).
	noteAskedThisLaunch();
	g_sheet = new Sheet();
	g_sheet->window = over;
	g_sheet->reask = reask;
	g_sheet->ask.reset();
	Panel& p = g_sheet->panel;
	p.paint = [](cairo_t* cr, float w, float h) {
		Sheet* s = g_sheet;
		if (s == nullptr) return;
		ground(cr, w, h, 0.5f, 0.0f);
		float y = kSheetPadY;
		if (s->reask) {
			for (bool& d : s->ask.drawn) d = false;
			paintReask(cr, s->panel, s->ask, s->focus, kSheetPadX, y, kSheetW - 2 * kSheetPadX);
			return;
		}
		if (crashAlreadyOn()) {
			text(cr, "Crash reports are on, as you chose before. This adds usage stats, if you'd like.", kSheetPadX, y, 11.5f, Normal, kSecondary,
			     w - 2 * kSheetPadX);
			y += 24;
		}
		for (bool& d : s->ask.drawn) d = false;
		paintAsk(cr, s->panel, s->ask, kSheetPadX, y, kSheetW - 2 * kSheetPadX, true);
	};
	p.click = [](int id) {
		Sheet* s = g_sheet;
		if (s == nullptr) return;
		if (s->reask) {
			reaskClick(s, id);
			return;
		}
		askClick(s->ask, id, GTK_WINDOW(s->panel.win), sheetAnswered);
		if (g_sheet) g_sheet->panel.redraw();
	};
	// Escape (and closing it) is No thanks; on the re-ask, Not now (and its Tab, Enter, Space).
	p.key = [](guint k, guint state) {
		Sheet* s = g_sheet;
		if (s == nullptr) return false;
		if (s->reask) return reaskKey(s, k, state);
		if (k != GDK_KEY_Escape) return false;
		sheetAnswered(Choice::No, crashAllowed() == 1, false);
		return true;
	};
	p.animating = [] { return g_sheet && askAnimating(g_sheet->ask); };
	p.create(over->window(), (int)kSheetW, (int)sheetHeight(reask));
	gtk_widget_set_name(p.win, reask ? "stats-ask-sheet" : "privacy-sheet");
	gtk_window_set_title(GTK_WINDOW(p.win), reask ? CL_STATS_ASK_TITLE : "A small favour");
	if (reask) reaskAccessible(g_sheet);
	// Its circuit window going takes it with it (unanswered: asked again next time;
	// the re-ask counts it as Not now).
	gtk_window_set_destroy_with_parent(GTK_WINDOW(p.win), TRUE);
	g_signal_connect(p.win, "destroy", CL_CALLBACK(+[](GtkWidget* w, gpointer) {
		if (g_sheet && g_sheet->panel.win == w) {
			Sheet* s = g_sheet;
			g_sheet = nullptr;
			s->panel.win = s->panel.area = s->panel.overlay = s->panel.scroll = nullptr;
			if (s->reask) guarded("the usage stats question", [] { answerStatsAsk(CL_STATS_ASK_ANSWER_NOT_NOW); });
			delete s;
		}
	}), nullptr);
	p.show();
}

void closeSheet() {
	Sheet* s = g_sheet;
	if (s == nullptr) return;
	g_sheet = nullptr;
	CircuitWindow* w = windowAlive(s->window) ? s->window : nullptr;
	s->panel.destroy();
	delete s;
	if (w) gtk_window_present(w->window());
}

namespace {
// The question showing now: the sheet, or the welcome on its page (landed).
bool showing(Ask*& a, Panel*& p) {
	if (g_sheet && g_sheet->panel.win) {
		a = &g_sheet->ask;
		p = &g_sheet->panel;
		return true;
	}
	welcome::Welcome* w = welcome::g_welcome;
	if (w && w->panel.win && w->pager.page == welcome::kPagePrivacy && !w->pager.sliding()) {
		a = &w->ask;
		p = &w->panel;
		return true;
	}
	return false;
}
}  // namespace

GtkWidget* askWindow() {
	Ask* a = nullptr;
	Panel* p = nullptr;
	return showing(a, p) ? p->win : nullptr;
}

bool controlPoint(Control c, int& sx, int& sy) {
	Ask* a = nullptr;
	Panel* p = nullptr;
	if (!showing(a, p)) return false;
	const int i = (int)c;
	if (i < 0 || i >= kAskEnd - kAskYes || !a->drawn[i]) return false;
	const RectF& r = a->rects[i];
	p->reveal(r);
	// (Scrolled: the new place is drawn before the pointer goes there.)
	while (gtk_events_pending()) gtk_main_iteration();
	return p->toScreen((r.left + r.right) / 2, (r.top + r.bottom) / 2, sx, sy);
}

bool choosing() {
	Ask* a = nullptr;
	Panel* p = nullptr;
	return showing(a, p) && a->choosing;
}

bool switchState(bool crash) {
	Ask* a = nullptr;
	Panel* p = nullptr;
	if (!showing(a, p)) return false;
	return crash ? a->crash : a->usage;
}

void setChoosing(bool on) {
	Ask* a = nullptr;
	Panel* p = nullptr;
	if (!showing(a, p) || reaskOpen()) return;
	a->choosing = on;
	for (bool& d : a->drawn) d = false;
	p->redraw();
}

int reaskFocus() { return reaskOpen() && g_sheet->focus >= 0 ? g_sheet->focus - kAskYes : -1; }

std::string sheetAccessibleName() {
	if (g_sheet == nullptr || g_sheet->panel.area == nullptr) return "";
	AtkObject* acc = gtk_widget_get_accessible(g_sheet->panel.area);
	const char* n = acc ? atk_object_get_name(acc) : nullptr;
	return n ? n : "";
}

}  // namespace privacy
