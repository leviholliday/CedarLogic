// The side panel's gates (see Palette.h).

#include "Palette.h"
#include "Canvas.h"
#include "Chrome.h"
#include "Collections.h"
#include "Drawn.h"
#include "Settings.h"
#include "Window.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

std::string lower(const std::string& s) {
	gchar* l = g_utf8_strdown(s.c_str(), -1);
	std::string out = l ? l : "";
	g_free(l);
	return out;
}

// Gate pictures, drawn once per size, theme and scale (the Mac's TileCache).
std::map<std::string, cairo_surface_t*>& tileCache() {
	static std::map<std::string, cairo_surface_t*> m;
	return m;
}

cairo_surface_t* tileImage(const std::string& name, float w, float h, int scale, bool dark) {
	const std::string key = name + format("|%d|%d|%d|%d", (int)w, (int)h, scale, dark ? 1 : 0);
	auto it = tileCache().find(key);
	if (it != tileCache().end()) return it->second;
	cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, (int)std::ceil(w * scale), (int)std::ceil(h * scale));
	cairo_surface_set_device_scale(s, scale, scale);
	cairo_t* cr = cairo_create(s);
	if (parts::isPart(name)) parts::draw(name, cr, w, h, scale, dark);
	else cl_library_draw_gate(name.c_str(), cr, w, h, scale, dark);
	cairo_destroy(cr);
	tileCache()[key] = s;
	return s;
}

void forgetTiles() {
	for (auto& kv : tileCache()) cairo_surface_destroy(kv.second);
	tileCache().clear();
}

}  // namespace

// ---- The category menu ---------------------------------------------------------------

// The category's name in a soft rounded box, with a chevron; a click lists them all.
class CategoryButton : public Drawn {
public:
	explicit CategoryButton(GatePalette* p) : palette(p) {
		create();
		gtk_widget_set_size_request(area, -1, 30);
	}

protected:
	void paint(cairo_t* cr, float w, float h) override {
		const Chrome c = chrome();
		fillRect(cr, rectF(0, 0, w, h), c.canvas());
		const RectF r = rectF(0.5f, 0.5f, w - 0.5f, h - 0.5f);
		const float hot = (float)fade.value();
		fillRound(cr, r, 7, c.dark ? colorF(1, 1, 1, 0.06f + 0.04f * hot) : colorF(0, 0, 0, 0.045f + 0.025f * hot));
		strokeRound(cr, r, 7, c.hairline());
		const Color ink = c.barInk();
		drawTextMid(cr, palette->categoryTitle(), rectF(10, 0, w - 26, h), 12, ink, TextAlign::Center, true);
		drawIcon(cr, Icon::ChevronDown, rectF(w - 24, 0, w - 8, h), 9, withAlpha(ink, 0.6f));
	}
	void mouseMove(float, float) override { fade.go(1, 0.12); animate(); }
	void mouseLeave() override { fade.go(0, 0.18); animate(); }
	void mouseDown(int button, float, float, bool, GdkEventButton* e) override {
		if (button == 1) palette->chooseCategory(area, (GdkEvent*)e);
		else if (button == 3) sidepanel::popup(palette->window(), area, (GdkEvent*)e);
	}
	bool animating() override { return fade.active(); }

private:
	GatePalette* palette;
	anim::Tween fade;
};

// ---- The tiles ------------------------------------------------------------------------

class TileGrid : public Drawn {
public:
	explicit TileGrid(GatePalette* p) : palette(p) {
		create();
		gtk_widget_set_vexpand(area, TRUE);
		hover.in = 0.12;
		hover.out = 0.2;
	}
	~TileGrid() override { if (fadeTimer) g_source_remove(fadeTimer); }
	// A new list (another family, a search): the old tiles fade out as the
	// new ones fade in, as the Mac's side panel cross-fades. The fade starts
	// once the new tiles' pictures are made (the first frame), so making
	// them doesn't eat into it and it doesn't jump.
	void reset() {
		if (appear.value() > 0.5) { leaving = drawn; leavingScroll = (float)scroll.x; }
		scroll.snap(0);
		appear.set(0);
		appearPending = true;
		hover.setHot(-1);
		animate();
	}
	bool centreOf(int i, double& x, double& y) const {
		if (i < 0 || i >= (int)palette->shownGates().size()) return false;
		const RectF r = tileRect(i, width());
		x = (r.left + r.right) / 2;
		y = (r.top + r.bottom) / 2;
		return true;
	}

protected:
	void paint(cairo_t* cr, float w, float h) override;
	void mouseMove(float x, float y) override;
	void mouseLeave() override { if (pressed < 0) { hover.setHot(-1); animate(); } }
	void mouseDown(int button, float x, float y, bool doubleClick, GdkEventButton* e) override;
	void mouseUp(int button, float x, float y) override;
	void wheel(double dy, float, float) override;
	bool animating() override { return hover.active() || appear.active() || appearPending || scroll.step() || barFade.active(); }

private:
	GatePalette* palette;
	anim::HoverFade hover;
	anim::Tween appear, barFade;
	bool appearPending = false;
	std::vector<GatePalette::Gate> drawn, leaving;   // the tiles last drawn; the ones fading out
	float leavingScroll = 0;
	void paintTiles(cairo_t* cr, const std::vector<GatePalette::Gate>& gates, float w, float h, float top, std::vector<Tip>* tips);
	anim::Spring scroll;          // points down the list
	int pressed = -1;
	bool dragging = false, placed = false;
	float pressX = 0, pressY = 0;
	Canvas* target = nullptr;
	double lastWheel = 0;
	guint fadeTimer = 0;          // the scroll bar fading once the wheel stops

	float tileW() const { return (float)prefs().gateSize; }
	float tileH() const { return tileW() * 0.8f + (palette->showingParts() || prefs().showGateNames ? 14 : 0) + 4; }
	int columns(float w) const { return std::max(1, (int)((w - 12 + 2) / (tileW() + 4 + 2))); }
	RectF tileRect(int i, float w) const { return tileRectAt(i, w, (float)scroll.x); }
	RectF tileRectAt(int i, float w, float top) const {
		const int cols = columns(w);
		const float cellW = (w - 12 - (cols - 1) * 2) / cols;
		const float x = 6 + (i % cols) * (cellW + 2), y = 2 + (i / cols) * (tileH() + 2) - top;
		return rectF(x, y, x + cellW, y + tileH());
	}
	float contentHeight(float w) const {
		const int n = (int)palette->shownGates().size();
		const int rows = (n + columns(w) - 1) / columns(w);
		return 2 + rows * (tileH() + 2) + 8;
	}
	void clampScroll() {
		const float maxS = std::max(0.0f, contentHeight(width()) - height());
		scroll.target = std::max(0.0, std::min<double>(scroll.target, maxS));
	}
	int tileAt(float x, float y) const {
		const int n = (int)palette->shownGates().size();
		for (int i = 0; i < n; i++) if (inRect(tileRect(i, width()), x, y)) return i;
		return -1;
	}
	void dragTo(float x, float y);
	void drop(float x, float y);
};

void TileGrid::paint(cairo_t* cr, float w, float h) {
	const Chrome c = chrome();
	const bool dark = c.dark;
	fillRect(cr, rectF(0, 0, w, h), c.canvas());
	const std::vector<GatePalette::Gate>& gates = palette->shownGates();
	if (gates.empty()) {
		const Color dim = withAlpha(c.barInk(), 0.55f);
		const std::string text = palette->showingParts()
		                             ? "Select some gates, then choose Edit ▸ Save as Part… to keep them here."
		                             : "No gates match.";
		if (palette->showingParts()) drawIcon(cr, "package-x-generic-symbolic", rectF(0, 24, w, 52), 22, dim);
		drawWrapped(cr, text, rectF(16, palette->showingParts() ? 60 : 24, w - 16, h), 11.5f, dim, false, TextAlign::Center);
		appearPending = false;
		appear.set(1);
		drawn.clear();
		leaving.clear();
		return;
	}
	if (appearPending) {
		// The new tiles' pictures, made now (they're kept): the fade is
		// timed from here. Without animations, or when frames are slow, no fade.
		const int scale = std::max(1, gtk_widget_get_scale_factor(area));
		for (int i = 0; i < (int)gates.size(); i++) {
			const RectF r = tileRect(i, w);
			if (r.bottom >= 0 && r.top <= h) tileImage(gates[i].name, tileW(), tileW() * 0.8f, scale, dark);
		}
		appearPending = false;
		const bool slow = palette->window() && palette->window()->slowFrames();
		appear.go(1, slow ? 0 : 0.15);
		if (!appear.active()) leaving.clear();
	}
	const float a = (float)appear.value();
	std::vector<Tip> tips;
	if (a < 1 && !leaving.empty()) {
		cairo_push_group(cr);
		paintTiles(cr, leaving, w, h, leavingScroll, nullptr);
		cairo_pop_group_to_source(cr);
		cairo_paint_with_alpha(cr, 1 - a);
	} else {
		leaving.clear();
	}
	cairo_save(cr);
	if (a < 1) cairo_push_group(cr);
	paintTiles(cr, gates, w, h, (float)scroll.x, &tips);
	if (a < 1) {
		cairo_pop_group_to_source(cr);
		cairo_paint_with_alpha(cr, a);
	}
	cairo_restore(cr);
	drawn = gates;
	// A slim scroller while the list moves.
	const float total = contentHeight(w);
	const float bar = (float)barFade.value();
	if (total > h && bar > 0.01f) {
		const float th = std::max(24.0f, h * h / total), ty = (float)scroll.x / (total - h) * (h - th);
		fillRound(cr, rectF(w - 6, ty + 2, w - 2, ty + th - 2), 2, withAlpha(c.barInk(), 0.35f * bar));
	}
	setTips(tips);
}

void TileGrid::paintTiles(cairo_t* cr, const std::vector<GatePalette::Gate>& gates, float w, float h, float top, std::vector<Tip>* tips) {
	const Chrome c = chrome();
	const bool dark = c.dark;
	const Color accent = c.accent();
	const int scale = std::max(1, gtk_widget_get_scale_factor(area));
	const bool names = palette->showingParts() || prefs().showGateNames;
	const float artW = tileW(), artH = tileW() * 0.8f;
	for (int i = 0; i < (int)gates.size(); i++) {
		const RectF r = tileRectAt(i, w, top);
		if (r.bottom < 0 || r.top > h) continue;
		const float hot = tips ? (float)hover.amount(i) : 0;
		if (hot > 0.01f) {
			fillRound(cr, r, 6, withAlpha(accent, 0.10f * hot));
			strokeRound(cr, r, 6, withAlpha(accent, 0.9f * hot), 1.5f);
		}
		cairo_surface_t* img = tileImage(gates[i].name, artW, artH, scale, dark);
		const float ix = std::floor((r.left + r.right - artW) / 2), iy = r.top + 2;
		cairo_set_source_surface(cr, img, ix, iy);
		cairo_paint(cr);
		if (names)
			drawText(cr, gates[i].caption, rectF(r.left + 1, iy + artH, r.right - 1, iy + artH + 14), 9.5f, withAlpha(c.barInk(), 0.72f),
			         TextAlign::Center);
		if (tips) tips->push_back({ r, parts::isPart(gates[i].name) ? gates[i].caption + " — right-click to rename or delete" : gates[i].caption });
	}
}

void TileGrid::wheel(double dy, float, float) {
	scroll.target += dy * (std::fabs(dy) < 1 ? 30 : 48);
	clampScroll();
	barFade.go(1, 0.1);
	lastWheel = anim::now();
	// One timer, looking often enough that the bar still fades about 0.9 s
	// after the wheel stops (and removed with the grid, should its window
	// close first).
	if (fadeTimer == 0) fadeTimer = g_timeout_add(100, [](gpointer self) -> gboolean {
		TileGrid* t = static_cast<TileGrid*>(self);
		if (anim::now() - t->lastWheel <= 0.8) return G_SOURCE_CONTINUE;
		t->fadeTimer = 0;
		t->barFade.go(0, 0.4);
		t->animate();
		return G_SOURCE_REMOVE;
	}, this);
	animate();
}

void TileGrid::mouseMove(float x, float y) {
	if (pressed >= 0) {
		if (!dragging && (std::fabs(x - pressX) > 3 || std::fabs(y - pressY) > 3)) dragging = true;
		if (dragging) dragTo(x, y);
		return;
	}
	hover.setHot(tileAt(x, y));
	animate();
}

void TileGrid::mouseDown(int button, float x, float y, bool, GdkEventButton* e) {
	const int i = tileAt(x, y);
	if (button == 3) {
		// A part of your own: its Rename and Delete. Anywhere else: the side panel's options.
		if (i >= 0 && parts::isPart(palette->shownGates()[i].name))
			parts::tileMenu(palette->window()->window(), palette->shownGates()[i].name, (GdkEvent*)e);
		else
			sidepanel::popup(palette->window(), area, (GdkEvent*)e);
		return;
	}
	if (i < 0 || button != 1) return;
	if (!palette->window()->canEdit()) { palette->window()->lockNudge(); return; }
	pressed = i;
	pressX = x;
	pressY = y;
	dragging = placed = false;
	target = nullptr;
}

// The side under the pointer takes the gate (on the way to the right side
// it crosses the left, and moves over with you); over the panel, the side
// next to it. It's placed at once, even while the pointer is still over the
// panel: the canvas only draws inside itself, so the gate slides out from
// under the panel as it's pulled across its edge.
void TileGrid::dragTo(float x, float y) {
	CircuitWindow* w = palette->window();
	double cx = 0, cy = 0;
	Canvas* c = w->canvasUnder(area, x, y, cx, cy);
	if (c == nullptr || pressed < 0) return;
	setCursorName("grabbing");
	if (c != target) {
		if (target && placed) w->cancelFloating();
		placed = false;
		target = c;
	}
	double wx, wy;
	c->worldPoint(cx, cy, wx, wy);
	w->pointerMoved(wx, wy);
	if (!placed) {
		placed = w->addGateFloatingOn(c, palette->shownGates()[pressed].name, wx, wy);
	} else if (w->isFloating()) {
		const int p = c->page();
		if (p >= 0 && cl_edit_hover(w->document(), p, wx, wy, c->unitsPerPoint())) c->redraw();
	}
}

void TileGrid::mouseUp(int button, float x, float y) {
	if (button != 1 || pressed < 0) return;
	const int i = pressed;
	pressed = -1;
	setCursorName(nullptr);
	CircuitWindow* w = palette->window();
	if (!dragging) {
		// A click: the gate follows the pointer until the next click.
		w->addGateOnNextMove(palette->shownGates()[i].name);
		return;
	}
	dragging = false;
	drop(x, y);
	hover.setHot(tileAt(x, y));
	animate();
}

void TileGrid::drop(float x, float y) {
	CircuitWindow* w = palette->window();
	Canvas* c = target;
	target = nullptr;
	if (!placed || c == nullptr || !w->isFloating()) return;   // C already put it down (and connected it)
	placed = false;
	double cx = 0, cy = 0;
	Canvas* under = w->canvasUnder(area, x, y, cx, cy);
	const int p = c->page();
	if (under == c && cx >= 0 && cy >= 0 && cx < c->width() && cy < c->height() && p >= 0) {
		double wx, wy;
		c->worldPoint(cx, cy, wx, wy);
		cl_edit_press(w->document(), p, wx, wy, 0, c->unitsPerPoint());
		cl_edit_release(w->document(), wx, wy);
		w->edited();
		gtk_widget_grab_focus(c->widget());
	} else {
		w->cancelFloating();   // let go off the canvas: never mind
	}
}

// ---- The Parts note ------------------------------------------------------------------

// Over the panel while NAND only (or NOR only) is on, as the Mac's PartsNote:
// what it means in a soft accent box, and Show All Parts to turn it off.
class PartsNote : public Drawn {
public:
	explicit PartsNote(GatePalette* p) : palette(p) {
		create();
		gtk_widget_set_no_show_all(area, TRUE);
		// From the keyboard too: Tab reaches it, Enter or Space is Show All Parts; a
		// screen reader has it as that button, the note its description.
		gtk_widget_set_can_focus(area, TRUE);
		gtk_widget_set_focus_on_click(area, FALSE);
		g_object_set_data(G_OBJECT(area), "cl-keys-first", GINT_TO_POINTER(1));   // Enter here before the menus' Return (Reveal)
		gtk_widget_add_events(area, GDK_KEY_PRESS_MASK | GDK_FOCUS_CHANGE_MASK);
		g_signal_connect(area, "key-press-event", CL_CALLBACK(+[](GtkWidget*, GdkEventKey* e, gpointer self) -> gboolean {
			switch (e->keyval) {
			case GDK_KEY_Return: case GDK_KEY_KP_Enter: case GDK_KEY_ISO_Enter: case GDK_KEY_space: case GDK_KEY_KP_Space:
				static_cast<PartsNote*>(self)->showAll(true);
				return TRUE;
			default: return FALSE;
			}
		}), this);
		// Focus events want a gboolean back (TRUE stops them): gtk_widget_queue_draw
		// returns nothing, so connected straight it left whatever was in the
		// register as the answer.
		auto redrawFocus = +[](GtkWidget* w, GdkEvent*, gpointer) -> gboolean { gtk_widget_queue_draw(w); return FALSE; };
		g_signal_connect(area, "focus-in-event", G_CALLBACK(redrawFocus), nullptr);
		g_signal_connect(area, "focus-out-event", G_CALLBACK(redrawFocus), nullptr);
		if (AtkObject* a = gtk_widget_get_accessible(area)) {
			atk_object_set_role(a, ATK_ROLE_PUSH_BUTTON);
			atk_object_set_name(a, kLink);
		}
		update();
	}
	~PartsNote() override { if (sizeIdle) g_source_remove(sizeIdle); }
	// Shown or hidden, and sized, for the setting now.
	void update() {
		const bool on = prefs().paletteParts != CL_PALETTE_PARTS_ALL;
		if (on) relayout(width() > 1 ? width() : estimatedWidth());
		if (AtkObject* a = gtk_widget_get_accessible(area)) atk_object_set_description(a, (title() + ". " + body()).c_str());
		gtk_widget_set_visible(area, on);
		redraw();
	}
	bool shown() const { return gtk_widget_get_visible(area); }
	bool linkCentre(double& x, double& y) const {
		if (!shown()) return false;
		const RectF r = linkRect(width());
		x = (r.left + r.right) / 2;
		y = (r.top + r.bottom) / 2;
		return true;
	}

protected:
	void paint(cairo_t* cr, float w, float h) override {
		const Chrome c = chrome();
		fillRect(cr, rectF(0, 0, w, h), c.canvas());
		// The accent, faint over the panel's own colour (opaque, so the link's contrast can be measured on it).
		const Color box = mixColor(c.canvas(), withAlpha(c.accent(), 1), c.dark ? 0.16f : 0.09f);
		fillRound(cr, rectF(0, 0, w, h), 8, box);
		const Color ink = readableOn(c.barInk(), box, 7);
		const Color dim = readableOn(withAlpha(mixColor(c.barInk(), box, 0.25f), 1), box, 4.5);
		const Color link = readableOn(c.accent(), box, 4.5);
		const float textW = w - 2 * kPadX;
		float y = kPadY;
		y += drawWrapped(cr, title(), rectF(kPadX, y, kPadX + textW, h), kTitle, ink, true) + 3;
		drawWrapped(cr, body(), rectF(kPadX, y, kPadX + textW, h), kBody, dim);
		const RectF lr = linkRect(w);
		drawText(cr, kLink, lr, kLinkSize, link);
		if (hot) drawLine(cr, pointF(lr.left, lr.bottom - 1), pointF(lr.right, lr.bottom - 1), link, 1);
		if (gtk_widget_has_visible_focus(area)) strokeRound(cr, rectF(lr.left - 4, lr.top - 2, lr.right + 4, lr.bottom + 2), 4, link, 1.5f);
	}
	void sizeChanged() override {
		// After this allocation, not during it.
		if (sizeIdle == 0 && shown()) sizeIdle = g_idle_add([](gpointer self) -> gboolean {
			PartsNote* n = static_cast<PartsNote*>(self);
			n->sizeIdle = 0;
			n->relayout(n->width());
			return G_SOURCE_REMOVE;
		}, this);
	}
	void mouseMove(float x, float y) override {
		const bool now = inRect(linkRect(width()), x, y);
		if (now != hot) { hot = now; setCursorName(hot ? "pointer" : nullptr); redraw(); }
	}
	void mouseLeave() override {
		if (hot) { hot = false; setCursorName(nullptr); redraw(); }
	}
	void mouseDown(int button, float x, float y, bool, GdkEventButton*) override {
		if (button == 1 && inRect(linkRect(width()), x, y)) showAll(false);
	}
	void showAll(bool fromKeyboard) {
		hot = false;
		setCursorName(nullptr);
		sidepanel::setParts(CL_PALETTE_PARTS_ALL);
		// The note's gone: the keyboard goes on to the panel's search, not nowhere.
		if (fromKeyboard) palette->focusSearch();
	}

private:
	static constexpr float kPadX = 10, kPadY = 8, kTitle = 11.5f, kBody = 10.5f, kLinkSize = 11;
	static constexpr const char* kLink = "Show All Parts";
	GatePalette* palette;
	bool hot = false;
	guint sizeIdle = 0;
	float laidFor = -1;

	std::string gate() const { return prefs().paletteParts == CL_PALETTE_PARTS_NOR ? "NOR" : "NAND"; }
	std::string title() const { return gate() + " only is on"; }
	std::string body() const { return "Build other gates from " + gate() + " gates. Save each as a part to use it again."; }
	// Before it has a size: the panel's width (CircuitWindow::paletteWidth) less its margins.
	float estimatedWidth() const {
		const int dragged = prefs().sidePanelWidth;
		return (float)(dragged > 0 ? std::max(CircuitWindow::kPanelMin, dragged) : CircuitWindow::gateSizePanelWidth()) - 16;
	}
	// Where the link goes, under the words, for a width.
	RectF linkRect(float w) const {
		const float textW = std::max(20.0f, w - 2 * kPadX);
		float y = kPadY + drawWrapped(nullptr, title(), rectF(0, 0, textW, 1000), kTitle, Color{}, true) + 3;
		y += drawWrapped(nullptr, body(), rectF(0, 0, textW, 1000), kBody, Color{}) + 5;
		const float lh = drawWrapped(nullptr, kLink, rectF(0, 0, 1000, 1000), kLinkSize, Color{});
		return rectF(kPadX, y, kPadX + std::min(textW, textWidth(kLink, kLinkSize)), y + lh);
	}
	void relayout(float w) {
		if (w <= 1) return;
		const int h = (int)std::ceil(linkRect(w).bottom + kPadY);
		int asked = -1;
		gtk_widget_get_size_request(area, nullptr, &asked);
		if (std::fabs(w - laidFor) < 0.5f && asked == h) return;
		laidFor = w;
		gtk_widget_set_size_request(area, -1, h);
	}
};

// ---- The panel ------------------------------------------------------------------------

GatePalette::GatePalette(CircuitWindow* window) : win(window) {
	root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_widget_set_name(root, "palette");
	gtk_container_set_border_width(GTK_CONTAINER(root), 0);
	picker = new CategoryButton(this);
	GtkWidget* top = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(top), 8);
	note = new PartsNote(this);
	gtk_box_pack_start(GTK_BOX(top), note->widget(), FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(top), picker->widget(), FALSE, FALSE, 0);
	search = gtk_search_entry_new();
	gtk_entry_set_placeholder_text(GTK_ENTRY(search), "Find a gate");
	gtk_box_pack_start(GTK_BOX(top), search, FALSE, FALSE, 0);
	g_signal_connect(search, "search-changed", G_CALLBACK(searchChangedCb), this);
	gtk_box_pack_start(GTK_BOX(root), top, FALSE, FALSE, 0);
	tiles = new TileGrid(this);
	gtk_box_pack_start(GTK_BOX(root), tiles->widget(), TRUE, TRUE, 0);
	loadCategories();
	category = 0;
	fill();
}

GatePalette::~GatePalette() {
	g_signal_handlers_disconnect_by_data(search, this);
	delete picker;
	delete tiles;
	delete note;
}

namespace {

std::string joinedLines(const std::vector<std::string>& lines) {
	std::string out;
	for (const std::string& l : lines) out += (out.empty() ? "" : "\n") + l;
	return out;
}

// The library's categories in the order `saved` (titles) gives, as the core has it.
std::vector<int> libraryOrder(const std::vector<std::string>& saved) {
	const int n = cl_library_category_count();
	std::vector<int> order((size_t)std::max(0, n), -1);
	if (n <= 0) return {};
	const std::string lines = joinedLines(saved);
	order.resize((size_t)std::max(0, std::min(n, cl_library_category_order(lines.c_str(), order.data(), n))));
	return order;
}

GatePalette::Gate libraryGate(int category, int index) {
	GatePalette::Gate g;
	g.name = cl_library_gate(category, index);
	g.caption = cl_library_gate_caption(g.name.c_str());
	if (g.caption.empty()) g.caption = g.name;
	return g;
}

}  // namespace

void GatePalette::loadCategories() {
	categories.clear();
	everyGate.clear();
	const int sort = prefs().paletteSort;
	// NAND only (or NOR only) leaves some gates out, and categories with none leave the menu.
	const int offer = prefs().paletteParts;
	for (int c : libraryOrder(prefs().paletteCategoryOrder)) {
		Category cat;
		cat.title = cl_library_category_title(c);
		const int n = cl_library_gate_count(c);
		std::vector<int> order((size_t)std::max(0, n), -1);
		const int got = n > 0 ? cl_library_palette_gates(c, sort, offer, order.data(), n) : 0;
		for (int i = 0; i < got && i < n; i++)
			if (order[i] >= 0 && order[i] < n) cat.gates.push_back(libraryGate(c, order[i]));
		if (!cat.gates.empty()) categories.push_back(cat);
	}
	// A search lists what it finds as it always has: the library's order.
	for (int c = 0; c < cl_library_category_count(); c++)
		for (int i = 0; i < cl_library_gate_count(c); i++)
			if (cl_library_gate_offered(cl_library_gate(c, i), offer)) everyGate.push_back(libraryGate(c, i));
	// Your own parts, last (Save as Part), always offered, in the order you saved them.
	Category mine;
	mine.title = "My Parts";
	for (const parts::Part& p : parts::all()) mine.gates.push_back({ p.gate(), p.name });
	for (const Gate& g : mine.gates) everyGate.push_back(g);
	categories.push_back(mine);
}

void GatePalette::reload() {
	const bool wasParts = category == (int)categories.size() - 1;
	const std::string was = category >= 0 && category < (int)categories.size() ? categories[category].title : std::string();
	loadCategories();
	category = (int)categories.size() - 1;
	if (!wasParts) {
		// The category you last chose, if it's listed (NAND only may have hidden
		// it, and every part brings it back); else the one shown; else the first.
		int at = -1;
		for (const std::string& want : { picked, was })
			for (int i = 0; at < 0 && !want.empty() && i + 1 < (int)categories.size(); i++)
				if (categories[i].title == want) at = i;
		category = at >= 0 ? at : 0;
	}
	fill();
}

bool GatePalette::canMoveCategory(int delta) const {
	if (gtk_entry_get_text_length(GTK_ENTRY(search)) > 0 || showingParts()) return false;
	if (prefs().paletteParts != CL_PALETTE_PARTS_ALL) return false;   // most categories are hidden
	const int to = category + delta;
	return category >= 0 && to >= 0 && to < (int)categories.size() - 1;   // never past My Parts
}

bool GatePalette::moveCategory(int delta) {
	if (!canMoveCategory(delta)) return false;
	return sidepanel::moveCategory(categories[category].title, delta);
}

std::vector<std::string> GatePalette::menuTitles() const {
	std::vector<std::string> out;
	for (const Category& c : categories) out.push_back(c.title);
	return out;
}

GtkWidget* GatePalette::tilesWidget() const { return tiles ? tiles->widget() : nullptr; }
GtkWidget* GatePalette::pickerWidget() const { return picker ? picker->widget() : nullptr; }
bool GatePalette::tileCentre(int i, double& x, double& y) const { return tiles && tiles->centreOf(i, x, y); }
bool GatePalette::noteShown() const { return note && note->shown(); }
GtkWidget* GatePalette::noteWidget() const { return note ? note->widget() : nullptr; }
bool GatePalette::noteLinkCentre(double& x, double& y) const { return note && note->linkCentre(x, y); }
// Now, rather than after the search box's pause.
void GatePalette::setSearch(const std::string& text) {
	g_signal_handlers_block_by_func(search, (gpointer)searchChangedCb, this);
	gtk_entry_set_text(GTK_ENTRY(search), text.c_str());
	g_signal_handlers_unblock_by_func(search, (gpointer)searchChangedCb, this);
	fill();
}

bool GatePalette::showingParts() const {
	return gtk_entry_get_text_length(GTK_ENTRY(search)) == 0 && category == (int)categories.size() - 1;
}

std::string GatePalette::categoryTitle() const {
	if (gtk_entry_get_text_length(GTK_ENTRY(search)) > 0) return "Search";
	return category >= 0 && category < (int)categories.size() ? categories[category].title : std::string();
}

void GatePalette::fill() {
	shown.clear();
	const std::string query = lower(gtk_entry_get_text(GTK_ENTRY(search)));
	if (!query.empty()) {
		// Searching looks through every category.
		for (const Gate& g : everyGate)
			if (lower(g.caption).find(query) != std::string::npos || lower(g.name).find(query) != std::string::npos) shown.push_back(g);
	} else if (category >= 0 && category < (int)categories.size()) {
		shown = categories[category].gates;
	}
	if (tiles) tiles->reset();
	if (picker) picker->redraw();
	if (note) note->update();
	if (win) win->updateSidePanelActions();
}

struct CategoryChoice { GatePalette* palette; int index; };

void GatePalette::chooseCategory(GtkWidget* from, GdkEvent* e) {
	GtkWidget* menu = gtk_menu_new();
	for (int i = 0; i < (int)categories.size(); i++) {
		if (i == (int)categories.size() - 1) gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
		std::string label = categories[i].title;
		GtkWidget* item = gtk_check_menu_item_new();
		gtk_check_menu_item_set_draw_as_radio(GTK_CHECK_MENU_ITEM(item), TRUE);
		gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(item), i == category && gtk_entry_get_text_length(GTK_ENTRY(search)) == 0);
		GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 18);
		GtkWidget* l = gtk_label_new(label.c_str());
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		gtk_box_pack_start(GTK_BOX(row), l, TRUE, TRUE, 0);
		if (prefs().showCategoryKeys && i < 10 && i < (int)categories.size() - 1) {
			GtkWidget* k = gtk_label_new(format("⇧%d", (i + 1) % 10).c_str());
			gtk_style_context_add_class(gtk_widget_get_style_context(k), "dim-label");
			gtk_box_pack_end(GTK_BOX(row), k, FALSE, FALSE, 0);
		}
		gtk_container_add(GTK_CONTAINER(item), row);
		CategoryChoice* choice = new CategoryChoice{ this, i };
		g_object_set_data_full(G_OBJECT(item), "cl-choice", choice, [](gpointer p) { delete static_cast<CategoryChoice*>(p); });
		g_signal_connect(item, "activate", CL_CALLBACK(+[](GtkMenuItem* it, gpointer) {
			CategoryChoice* c = static_cast<CategoryChoice*>(g_object_get_data(G_OBJECT(it), "cl-choice"));
			if (!gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(it))) return;
			const CategoryChoice copy = *c;
			copy.palette->showCategory(copy.index);
		}), nullptr);
		gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
	}
	gtk_widget_show_all(menu);
	gtk_menu_attach_to_widget(GTK_MENU(menu), from, nullptr);
	g_signal_connect(menu, "deactivate", CL_CALLBACK(+[](GtkMenuShell* m, gpointer) {
		g_idle_add([](gpointer m) -> gboolean { gtk_widget_destroy(GTK_WIDGET(m)); return G_SOURCE_REMOVE; }, m);
	}), nullptr);
	gtk_menu_popup_at_widget(GTK_MENU(menu), from, GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, e);
}

void GatePalette::showCategory(int index) {
	if (index < 0 || index >= (int)categories.size()) return;
	category = index;
	if (index + 1 < (int)categories.size()) picked = categories[index].title;
	g_signal_handlers_block_by_func(search, (gpointer)searchChangedCb, this);
	gtk_entry_set_text(GTK_ENTRY(search), "");
	g_signal_handlers_unblock_by_func(search, (gpointer)searchChangedCb, this);
	fill();
}

void GatePalette::focusSearch() { gtk_widget_grab_focus(search); }

void GatePalette::themeChanged() {
	forgetTiles();
	if (tiles) tiles->redraw();
	if (picker) picker->redraw();
	if (note) note->redraw();
}

void GatePalette::partsChanged() {
	forgetTiles();
	const bool wasParts = category == (int)categories.size() - 1;
	loadCategories();
	if (wasParts) category = (int)categories.size() - 1;
	category = std::min(category, (int)categories.size() - 1);
	fill();
}

void GatePalette::searchChangedCb(GtkSearchEntry*, gpointer self) { static_cast<GatePalette*>(self)->fill(); }

// ---- The options (View > Side Panel) ----------------------------------------------

namespace sidepanel {

namespace {

std::vector<std::string> titlesOf(const std::vector<std::string>& saved) {
	std::vector<std::string> out;
	for (int c : libraryOrder(saved))
		if (cl_library_gate_count(c) > 0) out.push_back(cl_library_category_title(c));
	return out;
}

// Saved, and every window (and Settings) takes it.
void changed() {
	prefs().save();
	for (CircuitWindow* w : circuitWindows()) w->sidePanelChanged();
	settings::sidePanelChanged();
}

}  // namespace

std::vector<std::string> titles() { return titlesOf(prefs().paletteCategoryOrder); }
std::vector<std::string> libraryTitles() { return titlesOf({}); }
bool orderIsDefault() { return titles() == libraryTitles(); }

void setSort(int sort) {
	if (sort < CL_PALETTE_SORT_DEFAULT || sort > CL_PALETTE_SORT_INPUTS) sort = CL_PALETTE_SORT_DEFAULT;
	if (prefs().paletteSort == sort) return;
	prefs().paletteSort = sort;
	changed();
}

void setRight(bool right) {
	if (prefs().panelRight == right) return;
	prefs().panelRight = right;
	changed();
}

void setParts(int parts) {
	if (parts < CL_PALETTE_PARTS_ALL || parts > CL_PALETTE_PARTS_NOR) parts = CL_PALETTE_PARTS_ALL;
	if (prefs().paletteParts == parts) return;
	prefs().paletteParts = parts;
	changed();
}

bool offered(const std::string& gate) {
	return parts::isPart(gate) || cl_library_gate_offered(gate.c_str(), prefs().paletteParts);
}

bool moveCategory(const std::string& title, int delta) {
	if (prefs().paletteParts != CL_PALETTE_PARTS_ALL) return false;   // most categories are hidden
	std::vector<std::string> t = titles();
	const auto at = std::find(t.begin(), t.end(), title);
	if (at == t.end()) return false;
	const int i = (int)(at - t.begin()), to = i + delta;
	if (to < 0 || to >= (int)t.size()) return false;
	std::swap(t[i], t[to]);
	// Back in the library's order: nothing to keep.
	if (t == libraryTitles()) t.clear();
	prefs().paletteCategoryOrder = t;
	changed();
	return true;
}

void resetOrder() {
	if (prefs().paletteCategoryOrder.empty()) return;
	prefs().paletteCategoryOrder.clear();
	changed();
}

void fillMenu(GMenu* menu) {
	auto item = [](GMenu* m, const char* label, const char* action) {
		GMenuItem* it = g_menu_item_new(label, action);
		g_menu_append_item(m, it);
		g_object_unref(it);
	};
	GMenu* sorts = g_menu_new();
	item(sorts, "Sort by Default _Order", "win.palette-sort-default");
	item(sorts, "Sort by _Name", "win.palette-sort-name");
	item(sorts, "Sort by Number of _Inputs", "win.palette-sort-inputs");
	g_menu_append_section(menu, nullptr, G_MENU_MODEL(sorts));
	g_object_unref(sorts);
	// Every part, or one gate to build the rest from.
	GMenu* offer = g_menu_new();
	item(offer, "_All Parts", "win.palette-parts-all");
	item(offer, "NAN_D Only", "win.palette-parts-nand");
	item(offer, "NOR Onl_y", "win.palette-parts-nor");
	g_menu_append_section(menu, nullptr, G_MENU_MODEL(offer));
	g_object_unref(offer);
	GMenu* order = g_menu_new();
	item(order, "Move Category _Up", "win.palette-category-up");
	item(order, "Move Category Do_wn", "win.palette-category-down");
	item(order, "_Reset Category Order", "win.palette-category-reset");
	g_menu_append_section(menu, nullptr, G_MENU_MODEL(order));
	g_object_unref(order);
	GMenu* side = g_menu_new();
	item(side, "Panel on the _Left", "win.panel-left");
	item(side, "Panel on the Ri_ght", "win.panel-right");
	g_menu_append_section(menu, nullptr, G_MENU_MODEL(side));
	g_object_unref(side);
}

void popup(CircuitWindow* w, GtkWidget* from, GdkEvent* e) {
	if (w == nullptr || from == nullptr) return;
	w->updateSidePanelActions();
	GMenu* model = g_menu_new();
	fillMenu(model);
	GtkWidget* menu = gtk_menu_new_from_model(G_MENU_MODEL(model));
	g_object_unref(model);
	// Attached to the panel, so its items find the window's actions.
	gtk_menu_attach_to_widget(GTK_MENU(menu), from, nullptr);
	g_signal_connect(menu, "deactivate", CL_CALLBACK(+[](GtkMenuShell* m, gpointer) {
		g_idle_add([](gpointer m) -> gboolean { gtk_widget_destroy(GTK_WIDGET(m)); return G_SOURCE_REMOVE; }, m);
	}), nullptr);
	gtk_widget_show_all(menu);
	gtk_menu_popup_at_pointer(GTK_MENU(menu), e);
}

}  // namespace sidepanel
