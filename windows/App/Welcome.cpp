// The welcome, the guided tour and What's New (see Welcome.h), as the Mac
// app's Welcome.swift and WhatsNew.swift: in the brand's look (Brand.h),
// with the wx and Mac page slide -- the new page drifts in as it fades up,
// the old one away as it fades out. (The launch screen is Splash.cpp.)

#include "Welcome.h"
#include "A11y.h"
#include "Brand.h"
#include "Chrome.h"
#include "Commands.h"
#include "Actions.h"
#include "Dialogs.h"
#include "Palette.h"
#include "Privacy.h"
#include "Shortcuts.h"
#include "ShowMeAround.h"
#include "SyncApp.h"
#include "Window.h"

#include <commctrl.h>
#include <dwmapi.h>

#include "CedarStatsAsk.h"
#include "CedarWhatsNew.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

using namespace brand;

namespace {

const DWRITE_FONT_WEIGHT kBold = DWRITE_FONT_WEIGHT_BOLD, kSemi = DWRITE_FONT_WEIGHT_SEMI_BOLD, kMedium = DWRITE_FONT_WEIGHT_MEDIUM,
                         kNormal = DWRITE_FONT_WEIGHT_NORMAL;

bool windowAlive(CircuitWindow* w) {
	return w && std::find(circuitWindows().begin(), circuitWindows().end(), w) != circuitWindows().end();
}

bool reduceMotion() {
	BOOL animations = TRUE;
	SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
	return !animations;
}

// Centred on a window (or the screen it's on), w x h points.
RECT centeredOn(HWND anchor, int w, int h) {
	RECT a;
	if (anchor == nullptr || !GetWindowRect(anchor, &a)) {
		POINT p = { 0, 0 };
		MONITORINFO mi = { sizeof mi };
		GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY), &mi);
		a = mi.rcWork;
	}
	const UINT dpi = anchor ? dpiOf(anchor) : 96;
	const int pw = scaled(w, dpi), ph = scaled(h, dpi);
	int x = (a.left + a.right - pw) / 2, y = (a.top + a.bottom - ph) / 2;
	MONITORINFO mi = { sizeof mi };
	if (GetMonitorInfoW(MonitorFromRect(&a, MONITOR_DEFAULTTONEAREST), &mi)) {
		x = std::max<int>(mi.rcWork.left, std::min<int>(x, mi.rcWork.right - pw));
		y = std::max<int>(mi.rcWork.top, std::min<int>(y, mi.rcWork.bottom - ph));
	}
	return RECT{ x, y, x + pw, y + ph };
}

// ---- A brand window -----------------------------------------------------------
// A plain popup whose drawing, clicks and keys lambdas handle; it can be
// dragged by any part that isn't a control. It redraws every frame while
// `animating` says so.

struct Hit { D2D1_RECT_F r; int id; };

struct Panel {
	HWND hwnd = nullptr;
	WindowSurface surface;
	std::vector<Hit> hits;            // this frame's controls
	int hot = -1;
	std::function<void(ID2D1RenderTarget*, float, float)> paint;
	std::function<void(int id)> click;
	std::function<bool(UINT vk)> key;
	std::function<void(wchar_t c)> chr;
	std::function<bool()> animating;
	std::function<bool(UINT, WPARAM, LPARAM, LRESULT&)> message;   // anything else, first
	// Destroyed some other way than destroy(): with the window it belongs
	// to (that circuit deleted from Your Circuits in another window). The
	// card forgets it; this panel is still in its last message, so it can't
	// be deleted yet.
	std::function<void()> gone;

	void addHit(const D2D1_RECT_F& r, int id) { hits.push_back({ r, id }); }
	int hitAt(float x, float y) const {
		for (auto it = hits.rbegin(); it != hits.rend(); ++it) if (inRect(it->r, x, y)) return it->id;
		return -1;
	}
	void redraw() { if (hwnd) InvalidateRect(hwnd, nullptr, FALSE); }

	static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
		Panel* p = reinterpret_cast<Panel*>(GetWindowLongPtrW(h, GWLP_USERDATA));
		if (p == nullptr) return DefWindowProcW(h, msg, wp, lp);
		const double s = dpiOf(h) / 96.0;
		LRESULT result = 0;
		bool handled = true;
		guarded("a window", [&] {
			if (p->message && p->message(msg, wp, lp, result)) return;
			switch (msg) {
			case WM_PAINT: {
				PAINTSTRUCT ps;
				BeginPaint(h, &ps);
				if (ID2D1HwndRenderTarget* rt = p->surface.begin(h)) {
					RECT rc;
					GetClientRect(h, &rc);
					p->hits.clear();
					if (p->paint) p->paint(rt, (float)(rc.right / s), (float)(rc.bottom / s));
					p->surface.end();
				}
				EndPaint(h, &ps);
				break;
			}
			case WM_ERASEBKGND: result = 1; break;
			case WM_NCHITTEST: {
				POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
				ScreenToClient(h, &pt);
				// Dragged by its ground; the controls take clicks.
				result = p->hitAt((float)(pt.x / s), (float)(pt.y / s)) >= 0 ? HTCLIENT : HTCAPTION;
				break;
			}
			case WM_LBUTTONUP: {
				const int id = p->hitAt((float)(GET_X_LPARAM(lp) / s), (float)(GET_Y_LPARAM(lp) / s));
				if (id >= 0 && p->click) p->click(id);
				break;
			}
			case WM_MOUSEMOVE: {
				TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 };
				TrackMouseEvent(&t);
				const int id = p->hitAt((float)(GET_X_LPARAM(lp) / s), (float)(GET_Y_LPARAM(lp) / s));
				if (id != p->hot) { p->hot = id; p->redraw(); }
				SetCursor(LoadCursor(nullptr, id >= 0 ? IDC_HAND : IDC_ARROW));
				break;
			}
			case WM_MOUSELEAVE: if (p->hot != -1) { p->hot = -1; p->redraw(); } break;
			case WM_SETCURSOR:
				if (LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursor(nullptr, p->hot >= 0 ? IDC_HAND : IDC_ARROW)); result = TRUE; }
				else handled = false;
				break;
			case WM_KEYDOWN: if (!p->key || !p->key((UINT)wp)) handled = false; break;
			case WM_CHAR: if (p->chr) p->chr((wchar_t)wp); break;
			case WM_TIMER: if (p->animating && p->animating()) p->redraw(); break;
			case WM_DESTROY: {
				// Gone some other way than destroy() (which detaches first):
				// the owner it disabled takes input again.
				HWND owner = GetWindow(h, GW_OWNER);
				if (owner && !IsWindowEnabled(owner)) EnableWindow(owner, TRUE);
				p->hwnd = nullptr;
				if (p->gone) p->gone();
				handled = false;
				break;
			}
			default: handled = false; break;
			}
		});
		return handled ? result : DefWindowProcW(h, msg, wp, lp);
	}

	void create(HWND owner, int w, int h, int x, int y, DWORD ex = 0) {
		static bool registered = false;
		if (!registered) {
			registered = true;
			WNDCLASSEXW wc = {};
			wc.cbSize = sizeof wc;
			wc.style = CS_DROPSHADOW;
			wc.lpfnWndProc = proc;
			wc.hInstance = appInstance();
			wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
			wc.lpszClassName = L"CedarLogicBrandPanel";
			RegisterClassExW(&wc);
		}
		hwnd = CreateWindowExW(ex, L"CedarLogicBrandPanel", L"CedarLogic", WS_POPUP | WS_CLIPCHILDREN, x, y, w, h, owner, nullptr, appInstance(),
		                       nullptr);
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)this);
		const DWORD round = 2;   // DWMWCP_ROUND (Windows 11; ignored before)
		DwmSetWindowAttribute(hwnd, 33, &round, sizeof round);
		const BOOL dark = TRUE;
		DwmSetWindowAttribute(hwnd, 20, &dark, sizeof dark);
		SetTimer(hwnd, 1, 15, nullptr);
	}
	void destroy() {
		if (hwnd) {
			KillTimer(hwnd, 1);
			SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
			DestroyWindow(hwnd);
			hwnd = nullptr;
		}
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
	// Draws the page (and, while sliding, the one it came from) in the area.
	void draw(ID2D1RenderTarget* rt, Panel& panel, const D2D1_RECT_F& area, const std::function<void(int page)>& paintPage) {
		rt->PushAxisAlignedClip(area, D2D1_ANTIALIAS_MODE_ALIASED);
		D2D1_MATRIX_3X2_F was;
		rt->GetTransform(&was);
		const double e = slideCurve(progress());
		auto one = [&](int pg, float dx, float opacity, bool live) {
			if (opacity <= 0.003f) return;
			const size_t hitsBefore = panel.hits.size();
			rt->SetTransform(D2D1::Matrix3x2F::Translation(dx, 0) * was);
			rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), opacity),
			              nullptr);
			paintPage(pg);
			rt->PopLayer();
			rt->SetTransform(was);
			// Only the page arriving takes clicks; its controls are where it's going.
			if (!live) panel.hits.resize(hitsBefore);
		};
		if (sliding()) {
			one(from, (float)((forward ? -60 : 60) * e), (float)(1 - e), false);
			one(page, (float)((forward ? 60 : -60) * (1 - e)), (float)e, true);
		} else {
			one(page, 0, 1, true);
		}
		rt->PopAxisAlignedClip();
	}
};

// The footer: the page dots (the one you're on a neon capsule).
void dots(ID2D1RenderTarget* rt, float x, float cy, int count, int current) {
	for (int i = 0; i < count; i++) {
		const bool on = i == current;
		const float w = on ? 22.0f : 8.0f;
		const D2D1_RECT_F r = D2D1::RectF(x, cy - 4, x + w, cy + 4);
		if (on) glow(rt, r, 4, alpha(kNeon, 0.6f), 5);
		fillRound(rt, r, 4, on ? kNeon : D2D1::ColorF(1, 1, 1, 0.18f));
		x += w + 6;
	}
}

// A glyph from the system's icon font, in neon.
void glyph(ID2D1RenderTarget* rt, wchar_t g, float x, float y, float size, D2D1_COLOR_F c = kNeon) {
	drawIcon(rt, g, D2D1::RectF(x, y, x + size * 1.6f, y + size * 1.6f), size, c);
}

// ---- The Actions panel's two switches ----------------------------------------------
// The welcome's page and What's New's "Show or Hide It" card (the Mac's
// ActionsPanelChoice): the switches beside a small picture of a window with
// the panel in it. They change the real setting as they're flipped.

// A neon switch: a capsule with a knob, lit when on.
void brandSwitch(ID2D1RenderTarget* rt, float x, float y, bool on, bool hot) {
	const D2D1_RECT_F r = D2D1::RectF(x, y, x + 40, y + 23);
	if (on) glow(rt, r, 11.5f, alpha(kNeon, 0.45f), 7);
	fillRound(rt, r, 11.5f, on ? kNeon : D2D1::ColorF(1, 1, 1, hot ? 0.2f : 0.14f));
	strokeRound(rt, D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 11, D2D1::ColorF(1, 1, 1, on ? 0.35f : 0.16f));
	fillCircle(rt, D2D1::Point2F(on ? r.right - 11.5f : r.left + 11.5f, y + 11.5f), 8.5f, on ? kInk : D2D1::ColorF(1, 1, 1, 0.85f));
}

// A switch on the brand ground: its name, a line under it, the switch at the
// right; returns its height. The whole row is the switch.
float switchRow(ID2D1RenderTarget* rt, Panel& panel, float x, float y, float w, const std::string& title, const std::string& line, bool on,
                bool enabled, int id) {
	const float a = enabled ? 1.0f : 0.45f;
	const float textW = w - 40 - 14;
	text(rt, title, x, y, 13.5f, kBold, alpha(kPrimary, kPrimary.a * a), textW);
	const float lh = text(rt, line, x, y + 22, 11.5f, kNormal, alpha(kSecondary, kSecondary.a * a), textW);
	rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), a), nullptr);
	brandSwitch(rt, x + w - 40, y + 1, on, enabled && panel.hot == id);
	rt->PopLayer();
	const float h = 22 + lh;
	if (enabled) panel.addHit(D2D1::RectF(x, y - 4, x + w, y + h + 4), id);
	return h;
}

// A small CedarLogic window, dark: the title row and toolbar, the side
// panel, a gate and a light on the canvas, and (when `on`) the Actions panel
// down the right edge, its first button named as the pointer rests on it.
// With `hover` a pointer waits at the edge. 300 x 200 points, and a line under it.
void panelPicture(ID2D1RenderTarget* rt, float x, float y, bool on, bool hover) {
	const float w = 300, h = 200;
	const D2D1_RECT_F box = D2D1::RectF(x, y, x + w, y + h);
	const Chrome c{ true };
	glow(rt, D2D1::RectF(box.left, box.top + 8, box.right, box.bottom + 8), 10, D2D1::ColorF(0, 0, 0, 0.5f), 16);
	if (on) glow(rt, box, 10, alpha(kNeon, 0.12f), 20);
	ID2D1RoundedRectangleGeometry* shape = nullptr;
	if (SUCCEEDED(d2dFactory()->CreateRoundedRectangleGeometry(D2D1::RoundedRect(box, 10, 10), &shape)))
		rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), shape), nullptr);
	fillRect(rt, box, c.canvas());
	// The title row and toolbar: tools at the left, the window's buttons and Run at the right.
	const float barH = 22;
	fillRect(rt, D2D1::RectF(x, y, x + w, y + barH), c.bar());
	for (int i = 0; i < 4; i++) fillRound(rt, D2D1::RectF(x + 10 + i * 18, y + 7, x + 22 + i * 18, y + 15), 2, withAlpha(c.barInk(), 0.35f));
	drawIcon(rt, Icon::Play, D2D1::RectF(x + w - 70, y, x + w - 56, y + barH), 7, alpha(kNeon, 0.85f));
	fillRect(rt, D2D1::RectF(x + w - 46, y + 11, x + w - 38, y + 12), withAlpha(c.barInk(), 0.6f));
	strokeRound(rt, D2D1::RectF(x + w - 30, y + 7.5f, x + w - 22, y + 15.5f), 1, withAlpha(c.barInk(), 0.6f));
	drawIcon(rt, Icon::Close, D2D1::RectF(x + w - 16, y, x + w - 4, y + barH), 7, withAlpha(c.barInk(), 0.6f));
	// The side panel.
	const float palW = 54, top = y + barH;
	fillRect(rt, D2D1::RectF(x, top, x + palW, y + h), c.tabBar());
	fillRect(rt, D2D1::RectF(x + palW - 1, top, x + palW, y + h), c.sash());
	for (int r = 0; r < 5; r++)
		for (int k = 0; k < 2; k++)
			strokeRound(rt, D2D1::RectF(x + 7.5f + k * 23, top + 8.5f + r * 21, x + 25.5f + k * 23, top + 24.5f + r * 21), 3, withAlpha(c.barInk(), 0.3f));
	// The canvas: dots, two switches, a gate and a light.
	const float railW = on ? 30.0f : 0.0f;
	const float cl = x + palW, cr = x + w - railW;
	for (float gx = cl + 8; gx < cr; gx += 12)
		for (float gy = top + 8; gy < y + h; gy += 12) fillRect(rt, D2D1::RectF(gx, gy, gx + 1, gy + 1), D2D1::ColorF(1, 1, 1, 0.12f));
	const float cy = (top + y + h) / 2, gx = (cl + cr) / 2 - 26;
	ID2D1SolidColorBrush* b = nullptr;
	if (SUCCEEDED(rt->CreateSolidColorBrush(kNeon, &b))) {
		rt->DrawLine(D2D1::Point2F(cl + 18, cy - 10), D2D1::Point2F(gx, cy - 10), b, 1.6f);
		rt->DrawLine(D2D1::Point2F(cl + 18, cy + 10), D2D1::Point2F(gx, cy + 10), b, 1.6f);
		rt->DrawLine(D2D1::Point2F(gx + 40, cy), D2D1::Point2F(gx + 70, cy), b, 1.6f);
		ID2D1PathGeometry* gate = nullptr;
		ID2D1GeometrySink* sink = nullptr;
		if (SUCCEEDED(d2dFactory()->CreatePathGeometry(&gate)) && SUCCEEDED(gate->Open(&sink))) {
			sink->BeginFigure(D2D1::Point2F(gx, cy - 18), D2D1_FIGURE_BEGIN_FILLED);
			sink->AddLine(D2D1::Point2F(gx + 18, cy - 18));
			sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(gx + 42, cy - 18), D2D1::Point2F(gx + 42, cy + 18), D2D1::Point2F(gx + 18, cy + 18)));
			sink->AddLine(D2D1::Point2F(gx, cy + 18));
			sink->EndFigure(D2D1_FIGURE_END_CLOSED);
			sink->Close();
			b->SetColor(alpha(kNeon, 0.12f));
			rt->FillGeometry(gate, b);
			b->SetColor(kNeon);
			rt->DrawGeometry(gate, b, 1.6f);
		}
		if (sink) sink->Release();
		if (gate) gate->Release();
		for (float sy : { cy - 10, cy + 10 }) strokeRound(rt, D2D1::RectF(cl + 6, sy - 6, cl + 18, sy + 6), 3, kNeon, 1.3f);
		b->Release();
	}
	const D2D1_COLOR_F lamp = D2D1::ColorF(1, 0.77f, 0.25f);
	fillCircle(rt, D2D1::Point2F(gx + 78, cy), 13, alpha(lamp, 0.18f));
	fillCircle(rt, D2D1::Point2F(gx + 78, cy), 8, lamp);
	// The panel: the default six, the first named.
	if (on) {
		fillRect(rt, D2D1::RectF(cr, top, x + w, y + h), c.canvas());
		fillRect(rt, D2D1::RectF(cr, top, cr + 1, y + h), hover ? alpha(kNeon, 0.5f) : c.sash());
		const std::vector<std::string>& ids = actions::defaults();
		for (size_t i = 0; i < ids.size(); i++) {
			const D2D1_RECT_F r = D2D1::RectF(cr + 4, top + 6 + i * 25, cr + 26, top + 27 + i * 25);
			if (i == 0) {
				fillRound(rt, r, 4, alpha(kNeon, 0.14f));
				strokeRound(rt, r, 4, alpha(kNeon, 0.9f));
			}
			if (const actions::Def* d = actions::find(ids[i]))
				if (d->glyph) drawIcon(rt, d->glyph, r, 10, withAlpha(c.barInk(), 0.9f));
		}
		const std::string name = "Check My Circuit";
		const float tw = textWidth(name, 8.5f, kMedium) + 10;
		const D2D1_RECT_F tag = D2D1::RectF(cr - 4 - tw, top + 9, cr - 4, top + 24);
		fillRound(rt, tag, 4, c.tabCard());
		strokeRound(rt, tag, 4, D2D1::ColorF(1, 1, 1, 0.12f));
		text(rt, name, tag.left, tag.top + 2, 8.5f, kMedium, c.tabInk(), tw, DWRITE_TEXT_ALIGNMENT_CENTER);
		if (hover) {
			// A pointer resting at the edge.
			const float px = cr - 14, py = y + h - 34;
			ID2D1PathGeometry* arrow = nullptr;
			ID2D1GeometrySink* sink = nullptr;
			ID2D1SolidColorBrush* ab = nullptr;
			if (SUCCEEDED(d2dFactory()->CreatePathGeometry(&arrow)) && SUCCEEDED(arrow->Open(&sink))) {
				const D2D1_POINT_2F pts[] = { { px, py }, { px, py + 15 }, { px + 3.6f, py + 11.4f }, { px + 6.3f, py + 17 }, { px + 8.6f, py + 16 },
				                              { px + 6, py + 10.6f }, { px + 11, py + 10.6f } };
				sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_FILLED);
				for (int i = 1; i < 7; i++) sink->AddLine(pts[i]);
				sink->EndFigure(D2D1_FIGURE_END_CLOSED);
				sink->Close();
				if (SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1), &ab))) {
					rt->FillGeometry(arrow, ab);
					ab->SetColor(D2D1::ColorF(0, 0, 0, 0.8f));
					rt->DrawGeometry(arrow, ab, 1);
				}
			}
			if (ab) ab->Release();
			if (sink) sink->Release();
			if (arrow) arrow->Release();
		}
	}
	if (shape) {
		rt->PopLayer();
		shape->Release();
	}
	strokeRound(rt, D2D1::RectF(box.left + 0.5f, box.top + 0.5f, box.right - 0.5f, box.bottom - 0.5f), 10, D2D1::ColorF(1, 1, 1, 0.16f));
	const std::string caption = on ? (hover ? "On, and it opens on hover when folded." : "On. Folded, a click on its edge opens it.")
	                               : "Off. Everything is still in the menus.";
	text(rt, caption, x, y + h + 10, 10.5f, kSemi, on ? kNeon : kFaint, w, DWRITE_TEXT_ALIGNMENT_CENTER, 0.4f);
}

enum { kPanelOn = 900, kPanelHover = 901 };

// The two switches and the picture, from (x, y): 290 points of switches, 30 of
// room, then the picture.
void panelChoice(ID2D1RenderTarget* rt, Panel& panel, float x, float y) {
	const Prefs& p = prefs();
	float cy = y;
	cy += switchRow(rt, panel, x, cy, 290, actions::kShowSwitch, "The commands you use most, a click each, down the window’s right edge.",
	                p.actionsOn, true, kPanelOn) + 18;
	cy += switchRow(rt, panel, x, cy, 290, actions::kHoverSwitch,
	                "Folded away, it slides out when the pointer reaches the right edge, and goes back when you move off.", p.actionsHoverOpen,
	                p.actionsOn, kPanelHover) + 18;
	text(rt, std::string("Change it any time: Settings ▸ Actions, or View ▸ ") + (p.actionsOn ? "Hide" : "Show") + " Actions" +
	             shortcuts::tipKeys(CMD_TOGGLE_ACTIONS) + ".",
	     x, cy, 11.5f, kNormal, kFaint, 290);
	panelPicture(rt, x + 320, y, p.actionsOn, p.actionsHoverOpen);
}

// A click on one of them: the setting itself, at once.
bool panelClick(int id) {
	if (id == kPanelOn) prefs().actionsOn = !prefs().actionsOn;
	else if (id == kPanelHover) prefs().actionsHoverOpen = !prefs().actionsHoverOpen;
	else return false;
	actions::changed();
	return true;
}

// ---- "A small favour": the privacy question ---------------------------------------
// The welcome's page and the updaters' sheet (Privacy.h), as the Mac's
// PrivacyAskView: the note in a quote card, the intro's lamp lit beside it
// and the card's edge lighting once as it comes up; two equal buttons, No
// thanks and Yes; under them "Choose what to send" (the two switches and
// Continue with These) and "See exactly what's sent". Drawn with a null
// target, it only measures (the sheet's height).

// (In privacy::Control's order. kAskStatsYes, kAskNotNow and kAskNoThanks
// are the usage stats question's, below.)
enum { kAskYes = 700, kAskNo, kAskChoose, kAskSent, kAskCrash, kAskUsage, kAskContinue, kAskStatsYes, kAskNotNow, kAskNoThanks, kAskEnd };

struct Ask {
	bool reask = false;    // the usage stats question after an update (paintStatsAsk)
	int focus = -1;        // its control with the keyboard (a kAsk... id), -1 none
	bool choosing = false;
	bool crash = false, usage = false;
	double shownAt = -1;   // the glow's clock (from the first frame)
	privacy::Choice answered = privacy::Choice::None;
	// Each control as last drawn, in the panel's points (for the real
	// clicks of --privacy-check).
	D2D1_RECT_F rects[kAskEnd - kAskYes] = {};
	bool drawn[kAskEnd - kAskYes] = {};
	void reset() {
		choosing = false;
		crash = privacy::crashAllowed() == 1;
		usage = privacy::usageOn();
		shownAt = -1;
		answered = privacy::Choice::None;
		focus = reask ? (int)kAskNotNow : -1;
		for (bool& d : drawn) d = false;
	}
};

// The card's one-time glow: up from 0.25 s, held, and settling from 1.6 s.
float askGlow(double t) {
	if (t < 0.25) return 0;
	if (t < 0.75) return (float)easeOut((t - 0.25) / 0.5);
	if (t < 1.6) return 1;
	if (t < 2.5) return (float)(1 - easeOut((t - 1.6) / 0.9));
	return 0;
}
bool askAnimating(const Ask& a) { return a.shownAt < 0 || nowSeconds() - a.shownAt < 2.7; }

void askHit(Panel& panel, Ask& a, const D2D1_RECT_F& r, int id) {
	panel.addHit(r, id);
	a.rects[id - kAskYes] = r;
	a.drawn[id - kAskYes] = true;
}

// No and Yes: the same size, weight and colour (the Mac's PrivacyChoiceStyle).
void choiceButton(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, const std::string& label, bool chosen, bool hot) {
	const float rad = (r.bottom - r.top) / 2;
	fillRound(rt, r, rad, D2D1::ColorF(1, 1, 1, hot ? 0.15f : 0.08f));
	strokeRound(rt, D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), rad, alpha(kNeon, hot ? 0.75f : 0.45f));
	const std::string shown = chosen ? "✓  " + label : label;
	text(rt, shown, r.left, (r.top + r.bottom - 13.5f * 1.34f) / 2, 13.5f, kSemi, kPrimary, r.right - r.left, DWRITE_TEXT_ALIGNMENT_CENTER);
}

// The eyebrow, the title and the note in its quote card (the lamp lit
// beside it), from (x, y), `w` wide; returns the height used, the gap after
// the card included.
float askHeader(ID2D1RenderTarget* rt, Ask& a, float x, float y, float w, bool compact, const char* eyebrowText, const char* title,
                const char* note, const char* signature) {
	if (rt && a.shownAt < 0) a.shownAt = nowSeconds();
	const double t = a.shownAt < 0 ? 0 : nowSeconds() - a.shownAt;
	const float gap = compact ? 14.0f : 18.0f;
	float at = y;
	std::string eyebrow = eyebrowText;
	for (char& c : eyebrow) c = (char)toupper((unsigned char)c);
	at += text(rt, eyebrow, x, at, 11, kBold, kNeon, 0, DWRITE_TEXT_ALIGNMENT_LEADING, 1.6f) + 8;
	at += text(rt, title, x, at, 28, kBold, kPrimary, w) + gap;

	// The note, in a quote card, the lamp lit beside it.
	const float noteSize = compact ? 13.5f : 14.5f;
	const float textX = x + 18 + 34 + 16, textW = x + w - 18 - textX;
	const std::string quote = std::string("“") + note + "”";
	const std::string signed_ = std::string("— ") + signature;
	const float nh = text(nullptr, quote, 0, 0, noteSize, kNormal, kPrimary, textW);
	const float sh = text(nullptr, signed_, 0, 0, 12, kNormal, kSecondary);
	const float cardH = 18 + nh + 10 + sh + 18;
	const D2D1_RECT_F card = D2D1::RectF(x, at, x + w, at + cardH);
	if (rt) {
		const float g = askGlow(t);
		if (g > 0.01f) glow(rt, card, 14, alpha(kNeon, 0.3f * g), 14);
		fillRound(rt, card, 14, alpha(kNeon, 0.05f + 0.05f * g));
		strokeRound(rt, D2D1::RectF(card.left + 0.5f, card.top + 0.5f, card.right - 0.5f, card.bottom - 0.5f), 14, alpha(kNeon, 0.22f + 0.48f * g),
		            1 + 0.4f * g);
		fillRound(rt, D2D1::RectF(x, at + 14, x + 3, at + cardH - 14), 1.5f, alpha(kNeon, 0.8f));
		const D2D1_COLOR_F lamp = D2D1::ColorF(1, 196 / 255.0f, 64 / 255.0f), rim = D2D1::ColorF(230 / 255.0f, 160 / 255.0f, 20 / 255.0f);
		const D2D1_POINT_2F lc = D2D1::Point2F(x + 18 + 17, at + 20 + 17);
		fillCircle(rt, lc, 17, alpha(lamp, 0.18f));
		glow(rt, D2D1::RectF(lc.x - 9, lc.y - 9, lc.x + 9, lc.y + 9), 9, alpha(lamp, 0.8f), 8);
		fillCircle(rt, lc, 9, lamp);
		ID2D1SolidColorBrush* b = nullptr;
		if (SUCCEEDED(rt->CreateSolidColorBrush(rim, &b))) {
			rt->DrawEllipse(D2D1::Ellipse(lc, 8, 8), b, 2);
			b->Release();
		}
		text(rt, quote, textX, at + 18, noteSize, kNormal, kPrimary, textW);
		text(rt, signed_, textX, at + 18 + nh + 10, 12, kNormal, kSecondary);
	}
	at += cardH + gap;
	return at - y;
}

// The question from (x, y), `w` wide; returns its height.
float paintAsk(ID2D1RenderTarget* rt, Panel& panel, Ask& a, float x, float y, float w, bool compact) {
	const float gap = compact ? 14.0f : 18.0f;
	float at = y + askHeader(rt, a, x, y, w, compact, privacy::kEyebrow, privacy::kTitle, privacy::kNote, privacy::kSignature);

	if (!a.choosing) {
		const float bw = (w - 14) / 2;
		const D2D1_RECT_F no = D2D1::RectF(x, at, x + bw, at + 40), yes = D2D1::RectF(x + bw + 14, at, x + w, at + 40);
		if (rt) {
			choiceButton(rt, no, privacy::kNo, a.answered == privacy::Choice::No, panel.hot == kAskNo);
			choiceButton(rt, yes, privacy::kYes, a.answered == privacy::Choice::Yes, panel.hot == kAskYes);
		}
		askHit(panel, a, no, kAskNo);
		askHit(panel, a, yes, kAskYes);
		at += 40;
	} else {
		// The two switches, then Continue with These.
		const bool crashOk = privacy::crashOffered(), usageOk = privacy::usageOffered();
		const std::string crashLine = crashOk ? "Where it went wrong, if CedarLogic crashes."
		                            : privacy::crashPolicyOff() ? "Turned off on this PC by its administrator." : "Not in this build.";
		const std::string usageLine = usageOk ? "How often it's open and for how long, and which features are used."
		                                      : "Turned off on this PC by its administrator.";
		const float rowW = std::min(w, 520.0f);
		struct Row { const char* title; const std::string* line; bool on, ok; int id; };
		const Row rows[] = { { "Send crash reports", &crashLine, a.crash && crashOk, crashOk, kAskCrash },
		                     { "Send anonymous usage stats", &usageLine, a.usage && usageOk, usageOk, kAskUsage } };
		for (const Row& r : rows) {
			float h;
			if (rt) h = switchRow(rt, panel, x, at, rowW, r.title, *r.line, r.on, r.ok, r.id);
			else h = 22 + text(nullptr, *r.line, 0, 0, 11.5f, kNormal, kSecondary, rowW - 54);
			if (r.ok) {
				a.rects[r.id - kAskYes] = D2D1::RectF(x, at - 4, x + rowW, at + h + 4);
				a.drawn[r.id - kAskYes] = true;
			}
			at += h + 10;
		}
		const D2D1_RECT_F go = D2D1::RectF(x, at + 2, x + 260, at + 42);
		if (rt) choiceButton(rt, go, "Continue with these", a.answered == privacy::Choice::Custom, panel.hot == kAskContinue);
		askHit(panel, a, go, kAskContinue);
		at += 42;
	}
	at += gap;

	// "Choose what to send" (or back to "Just yes or no") and "See exactly
	// what's sent", each with its icon (MDL2: an equalizer, a chevron, a magnifier).
	const std::string choose = a.choosing ? "Just yes or no" : "Choose what to send";
	const std::string sent = "See exactly what's sent";
	const float cw = 20 + textWidth(choose, 12.5f, kSemi), sw = 20 + textWidth(sent, 12.5f, kSemi);
	const D2D1_RECT_F chooseR = D2D1::RectF(x, at - 3, x + cw + 4, at + 19), sentR = D2D1::RectF(chooseR.right + 18, at - 3, chooseR.right + 22 + sw, at + 19);
	if (rt) {
		const D2D1_COLOR_F lit = D2D1::ColorF(0.55f, 1, 0.7f);
		drawIcon(rt, a.choosing ? (wchar_t)0xE70E : (wchar_t)0xE9E9, D2D1::RectF(chooseR.left, at - 1, chooseR.left + 16, at + 17), 11,
		         panel.hot == kAskChoose ? lit : kNeon);
		text(rt, choose, chooseR.left + 20, at, 12.5f, kSemi, panel.hot == kAskChoose ? lit : kNeon);
		drawIcon(rt, (wchar_t)0xE721, D2D1::RectF(sentR.left, at - 1, sentR.left + 16, at + 17), 11, panel.hot == kAskSent ? lit : kNeon);
		text(rt, sent, sentR.left + 20, at, 12.5f, kSemi, panel.hot == kAskSent ? lit : kNeon);
	}
	askHit(panel, a, chooseR, kAskChoose);
	askHit(panel, a, sentR, kAskSent);
	at += 18 + 10;
	at += text(rt, privacy::kLater, x, at, 11.5f, kNormal, kFaint, w);
	return at - y;
}

// A click on the question: true when it was one of its controls. An answer
// goes to `done` (choice, crash reports, usage stats).
bool askClick(Ask& a, int id, HWND owner, const std::function<void(privacy::Choice, bool, bool)>& done) {
	switch (id) {
	case kAskYes: done(privacy::Choice::Yes, true, true); return true;
	case kAskNo: done(privacy::Choice::No, privacy::crashAllowed() == 1, false); return true;
	case kAskChoose:
		a.choosing = !a.choosing;
		for (bool& d : a.drawn) d = false;
		return true;
	case kAskSent: privacy::showWhatsSent(owner); return true;
	case kAskCrash: if (privacy::crashOffered()) a.crash = !a.crash; return true;
	case kAskUsage: if (privacy::usageOffered()) a.usage = !a.usage; return true;
	case kAskContinue: done(privacy::Choice::Custom, a.crash, a.usage); return true;
	default: return false;
	}
}

// ---- The usage stats question, after a normal update ----------------------------------
// The sheet's other content (Privacy.h, CedarStatsAsk.h): the same eyebrow,
// title and quote card in its own words; three equal buttons in a row (No
// thanks, Not now, Yes); "See exactly what's sent"; and the line saying what
// each does. No switches: it's only about usage stats. The control with the
// keyboard has a ring round it.

// Its controls in the keyboard's order, and their names.
const int kStatsOrder[] = { kAskNoThanks, kAskNotNow, kAskStatsYes, kAskSent };
const char* statsControlName(int id) {
	switch (id) {
	case kAskStatsYes: return CL_STATS_ASK_YES;
	case kAskNotNow: return CL_STATS_ASK_NOT_NOW;
	case kAskNoThanks: return CL_STATS_ASK_NO_THANKS;
	case kAskSent: return "See exactly what's sent";
	default: return "";
	}
}

void focusRing(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, float radius) {
	strokeRound(rt, D2D1::RectF(r.left - 3.5f, r.top - 3.5f, r.right + 3.5f, r.bottom + 3.5f), radius + 3.5f, D2D1::ColorF(0.55f, 1, 0.7f, 0.95f), 2);
}

float paintStatsAsk(ID2D1RenderTarget* rt, Panel& panel, Ask& a, float x, float y, float w) {
	const float gap = 14.0f;
	float at = y + askHeader(rt, a, x, y, w, true, CL_STATS_ASK_EYEBROW, CL_STATS_ASK_TITLE, CL_STATS_ASK_NOTE, CL_STATS_ASK_SIGNATURE);

	// No thanks, Not now, Yes: the same size, weight and colour.
	const float bw = (w - 2 * 14) / 3;
	const int ids[] = { kAskNoThanks, kAskNotNow, kAskStatsYes };
	for (int i = 0; i < 3; i++) {
		const float left = x + i * (bw + 14);
		const D2D1_RECT_F r = D2D1::RectF(left, at, left + bw, at + 40);
		if (rt) {
			choiceButton(rt, r, statsControlName(ids[i]), false, panel.hot == ids[i] || a.focus == ids[i]);
			if (a.focus == ids[i]) focusRing(rt, r, 20);
		}
		askHit(panel, a, r, ids[i]);
	}
	at += 40 + gap;

	// "See exactly what's sent", with its magnifier (MDL2).
	const std::string sent = statsControlName(kAskSent);
	const float sw = 20 + textWidth(sent, 12.5f, kSemi);
	const D2D1_RECT_F sentR = D2D1::RectF(x, at - 3, x + sw + 4, at + 19);
	if (rt) {
		const D2D1_COLOR_F lit = D2D1::ColorF(0.55f, 1, 0.7f);
		const bool hot = panel.hot == kAskSent || a.focus == kAskSent;
		drawIcon(rt, (wchar_t)0xE721, D2D1::RectF(sentR.left, at - 1, sentR.left + 16, at + 17), 11, hot ? lit : kNeon);
		text(rt, sent, sentR.left + 20, at, 12.5f, kSemi, hot ? lit : kNeon);
		if (a.focus == kAskSent) focusRing(rt, sentR, 6);
	}
	askHit(panel, a, sentR, kAskSent);
	at += 18 + 10;
	at += text(rt, CL_STATS_ASK_FOOT, x, at, 11.5f, kNormal, kFaint, w);
	return at - y;
}

// A click (or Enter or Space) on one of its controls: true when it was one.
// An answer goes to `done` (CL_STATS_ASK_ANSWER_...).
bool statsAskClick(int id, HWND owner, const std::function<void(int)>& done) {
	switch (id) {
	case kAskStatsYes: done(CL_STATS_ASK_ANSWER_YES); return true;
	case kAskNotNow: done(CL_STATS_ASK_ANSWER_NOT_NOW); return true;
	case kAskNoThanks: done(CL_STATS_ASK_ANSWER_NO_THANKS); return true;
	case kAskSent: privacy::showWhatsSent(owner); return true;
	default: return false;
	}
}


}  // namespace

// ---- The welcome ------------------------------------------------------------------

namespace welcome {

namespace {

enum { kSkip = 1, kBack, kNext, kJustStart, kTheme0 = 10, kSwatch0 = 20, kGrid0 = 40, kReady0 = 50 };
const int kPages = 7;
const float kWW = 780, kWH = 580;
// The pages: what it is, making it yours, the Actions panel, your name, six
// keys, "A small favour" (crash reports and usage stats, asked once:
// Privacy.h; a choice has to be made to go on), and what next.
enum { kPageIntro, kPageSetup, kPageActions, kPageName, kPageKeys, kPagePrivacy, kPageReady };
const int kAccentOrder[] = { 6, 0, 1, 2, 3, 4, 5 };
const char* kAccentNames[] = { "Blue", "Purple", "Pink", "Orange", "Green", "Graphite", "CedarLogic" };

struct KeyCard { const char* key; const char* title; const char* line; };
const KeyCard kKeys[] = {
	{ "A", "Add a gate", "Type part of its name, press Enter, click to drop it." },
	{ "C", "Copy, or connect", "Copies the selection. While dragging a gate, drops it and wires it to pins nearby." },
	{ "D", "Duplicate", "Copies the selection and puts the copy on your mouse." },
	{ "R", "Rotate", "Turns the selected gates a quarter turn." },
	{ "S", "Straighten", "Tidies the selected wires into clean routes." },
	{ "T", "Truth table", "Tries every switch combination and writes down the lights." },
};

struct Welcome {
	Panel panel;
	Pager pager;
	CircuitWindow* window = nullptr;
	double opened = nowSeconds();
	int readyChoice = 0;
	double pressedAt[6] = { -10, -10, -10, -10, -10, -10 };
	HWND name = nullptr;
	HFONT nameFont = nullptr;
	HBRUSH nameBrush = nullptr;
	D2D1_RECT_F nameBox{};
	Ask ask;   // "A small favour"
};
Welcome* g_welcome = nullptr;

void startTourFrom(CircuitWindow* w);

// Closed, by any of its buttons or keys: Show Me Around follows (until it's
// been seen), then the lesson if that was the choice.
void finish(int then = 0, showme::WelcomeExit exit = showme::WelcomeExit::Skip) {
	Welcome* w = g_welcome;
	if (w == nullptr) return;
	g_welcome = nullptr;
	prefs().hasSeenWelcome = true;
	whatsnew::markSeen();   // new to it all: nothing to catch up on
	prefs().save();
	CircuitWindow* window = windowAlive(w->window) ? w->window : nullptr;
	if (window) EnableWindow(window->window(), TRUE);
	w->panel.destroy();
	if (w->nameFont) DeleteObject(w->nameFont);
	if (w->nameBrush) DeleteObject(w->nameBrush);
	delete w;
	if (window == nullptr) return;
	SetForegroundWindow(window->window());
	if (then == CMD_TOUR) exit = showme::WelcomeExit::GuidedTour;
	else if (then == CMD_NEW_TEMPLATE) exit = showme::WelcomeExit::Template;
	else if (then == CMD_SHORTCUTS) exit = showme::WelcomeExit::Shortcuts;
	// The walk first (the template's circuit or the shortcut list put away
	// first: it waits for them); the lesson after it.
	const bool walk = showme::welcomeClosed(exit);
	if (then == CMD_TOUR) { if (!walk) startTourFrom(window); }
	else if (then) PostMessageW(window->window(), WM_COMMAND, then, 0);
	// Skipped before "A small favour": asked once more, over the circuit.
	privacy::askWhenReady();
}

void go(int d) {
	Welcome* w = g_welcome;
	if (w == nullptr) return;
	// Past "A small favour" only with an answer.
	if (d > 0 && w->pager.page == kPagePrivacy && w->ask.answered == privacy::Choice::None) return;
	const int to = std::max(0, std::min(kPages - 1, w->pager.page + d));
	if (to == w->pager.page) return;
	w->pager.go(to);
	ShowWindow(w->name, SW_HIDE);
	SetFocus(w->panel.hwnd);
	w->panel.redraw();
}

void readyAction(int i) {
	switch (i) {
	case 0: finish(CMD_TOUR); break;
	case 1: finish(CMD_NEW_TEMPLATE); break;
	case 2: finish(0, showme::WelcomeExit::Blank); break;
	default: finish(CMD_SHORTCUTS); break;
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

void pageIntro(ID2D1RenderTarget* rt, double t) {
	icon(rt, 56, 34, 58, 0.45f);
	text(rt, "WELCOME TO", 130, 40, 10.5f, kSemi, kDim, 0, DWRITE_TEXT_ALIGNMENT_LEADING, 2.2f);
	text(rt, "CedarLogic", 130, 54, 30, kSemi, D2D1::ColorF(0.88f, 0.9f, 0.89f));
	hero(rt, D2D1::RectF(0, 100, kWW, 260), t);
	text(rt, "Build it. Watch it think.", 56, 262, 24, kBold, kPrimary);
	text(rt, "Design logic circuits, run them live, and hand them in, in the time it takes to sketch one on paper.", 56, 296, 13.5f, kNormal,
	     kSecondary, kWW - 112);
	struct P { wchar_t icon; const char* title; const char* line; };
	const P points[] = {
		{ 0xE8F1, "It keeps itself", "Everything saves as you go, in Your Circuits, with versions to go back to." },
		{ 0xE9D9, "It shows its work", "Live wires, a truth table on one key, and an oscilloscope." },
		{ 0xE765, "It stays out of the way", "Nearly everything has a key. You won't need the menus." },
	};
	const float cw = (kWW - 112 - 28) / 3;
	for (int i = 0; i < 3; i++) {
		const float x = 56 + i * (cw + 14), y = 334;
		const float lh = text(nullptr, points[i].line, 0, 0, 11.5f, kNormal, kSecondary, cw - 28);
		card(rt, D2D1::RectF(x, y, x + cw, y + std::max(88.0f, 14 + 20 + 7 + lh + 14)));
		glyph(rt, points[i].icon, x + 12, y + 12, 12);
		text(rt, points[i].title, x + 36, y + 13, 13, kBold, kPrimary, cw - 46);
		text(rt, points[i].line, x + 14, y + 41, 11.5f, kNormal, kSecondary, cw - 28);
	}
}

void pageSetup(ID2D1RenderTarget* rt, Panel& panel) {
	float y = heading(rt, 56, 34, kWW - 112, "Make it yours", "Your canvas, your way",
	                  "It all applies as you pick it; the window behind this one is the preview. Settings (Ctrl+,) has the rest.");
	y += 22;
	label(rt, 56, y, "Appearance");
	std::vector<D2D1_RECT_F> hits;
	segmented(rt, 56, y + 24, { "System", "Light", "Dark" }, std::min(prefs().themeMode, 2), hits);
	for (size_t i = 0; i < hits.size(); i++) panel.addHit(hits[i], kTheme0 + (int)i);
	y += 24 + 34 + 22;
	label(rt, 56, y, "The app's colour");
	y += 26;
	for (int i = 0; i < 7; i++) {
		const int a = kAccentOrder[i];
		const bool on = prefs().accent == a;
		double r, g, b;
		cl_accent_color(a, true, &r, &g, &b);
		const D2D1_COLOR_F c = D2D1::ColorF((float)r, (float)g, (float)b);
		const float cx = 56 + 31 + i * (62 + 12), cy = y + 14;
		if (on) {
			fillCircle(rt, D2D1::Point2F(cx, cy), 24, alpha(c, 0.22f));
			ID2D1SolidColorBrush* ring = nullptr;
			if (SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.9f), &ring))) {
				rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 17, 17), ring, 2);
				ring->Release();
			}
		}
		fillCircle(rt, D2D1::Point2F(cx, cy), 14, c);
		text(rt, kAccentNames[a], cx - 31, cy + 22, 10, on ? kBold : kNormal, on ? kPrimary : kFaint, 62, DWRITE_TEXT_ALIGNMENT_CENTER);
		panel.addHit(D2D1::RectF(cx - 31, cy - 18, cx + 31, cy + 36), kSwatch0 + i);
	}
	y += 28 + 6 + 14 + 22;
	label(rt, 56, y, "Grid");
	const int grid = !prefs().showGrid ? 2 : prefs().gridStyle == 1 ? 1 : 0;
	segmented(rt, 56, y + 24, { "Lines", "Dots", "Off" }, grid, hits);
	for (size_t i = 0; i < hits.size(); i++) panel.addHit(hits[i], kGrid0 + (int)i);
	const char* blurbs[] = { "Fine lines, every fifth one darker, like graph paper.", "A dot where the lines would cross: quieter, just as easy to line up.",
	                         "A clean canvas. Gates still snap into place." };
	text(rt, blurbs[grid], 56, y + 24 + 34 + 14, 11.5f, kNormal, kSecondary);
}

void pageActions(ID2D1RenderTarget* rt, Panel& panel) {
	const float y = heading(rt, 56, 34, kWW - 112, "One click away", "The Actions panel",
	                        "The buttons you use most, down the right edge of every window: Check My Circuit, Tidy Up, Share Link and more. "
	                        "Show Me Around points it out in a moment.");
	panelChoice(rt, panel, 56, y + 22);
}

void pageName(ID2D1RenderTarget* rt, Welcome* w) {
	const float left = 56, colW = 420;
	float y = heading(rt, left, 34, colW, "One more thing", "Who's handing this in?",
	                  "Your name goes on every circuit you export, above the line that says whether it works: the first thing a grader looks for.");
	y += 20;
	label(rt, left, y, "Your name");
	y += 24;
	w->nameBox = D2D1::RectF(left, y, left + 300, y + 38);
	// Opaque, the colour of the box typed in on it.
	fillRound(rt, w->nameBox, 9, D2D1::ColorF(25 / 255.0f, 33 / 255.0f, 28 / 255.0f));
	strokeRound(rt, D2D1::RectF(w->nameBox.left + 0.5f, w->nameBox.top + 0.5f, w->nameBox.right - 0.5f, w->nameBox.bottom - 0.5f), 9,
	            alpha(kNeon, 0.45f));
	if (prefs().studentName.empty() && GetFocus() != w->name)
		text(rt, "First and last name", left + 13, y + 9, 15, kNormal, alpha(kPrimary, 0.3f));
	text(rt, "Rather not? Leave it blank. It's in Settings whenever you want it.", left, y + 38 + 16, 11.5f, kNormal, kFaint);
	// What an export's footer looks like, with the name in it.
	D2D1_MATRIX_3X2_F was;
	rt->GetTransform(&was);
	const D2D1_RECT_F paper = D2D1::RectF(474, 104, 724, 254);
	rt->SetTransform(D2D1::Matrix3x2F::Rotation(2, D2D1::Point2F((paper.left + paper.right) / 2, (paper.top + paper.bottom) / 2)) * was);
	glow(rt, paper, 12, alpha(kNeon, 0.3f), 18);
	fillRound(rt, paper, 12, D2D1::ColorF(1, 1, 1));
	const D2D1_COLOR_F faintInk = D2D1::ColorF(0, 0, 0, 0.4f);
	const float mx = (paper.left + paper.right) / 2;
	strokeRound(rt, D2D1::RectF(mx - 15, paper.top + 22, mx + 15, paper.top + 46), 3, faintInk, 1.2f);
	fillRect(rt, D2D1::RectF(mx - 0.6f, paper.top + 46, mx + 0.6f, paper.top + 54), faintInk);
	fillCircle(rt, D2D1::Point2F(mx, paper.top + 55), 2.6f, faintInk);
	fillRect(rt, D2D1::RectF(mx - 15, paper.top + 55, mx + 15, paper.top + 56), faintInk);
	fillRect(rt, D2D1::RectF(paper.left + 20, paper.top + 70, paper.right - 20, paper.top + 71), D2D1::ColorF(0, 0, 0, 0.15f));
	const std::string shown = prefs().studentName.empty() ? "________________" : prefs().studentName;
	text(rt, shown, paper.left + 20, paper.top + 82, 15, kBold, D2D1::ColorF(0, 0, 0), 210);
	text(rt, "This circuit works as specified.", paper.left + 20, paper.top + 108, 11, kNormal, D2D1::ColorF(0, 0, 0, 0.6f));
	rt->SetTransform(was);
}

void pageKeys(ID2D1RenderTarget* rt, Welcome* w) {
	heading(rt, 56, 34, kWW - 112, "The fast way", "Six keys worth knowing",
	        "Try them now: press any of these and watch it light up. Press ? any time for the full list.");
	const float cw = (kWW - 112 - 28) / 3, ch = 136;
	const double now = nowSeconds();
	for (int i = 0; i < 6; i++) {
		const float x = 56 + (i % 3) * (cw + 14), y = 134 + (i / 3) * (ch + 14);
		// Lit for a moment after its key, then easing off.
		const double since = now - w->pressedAt[i];
		const bool lit = since < 0.45 + 0.3;
		card(rt, D2D1::RectF(x, y, x + cw, y + ch), lit);
		keycap(rt, x + 14, y + 14, kKeys[i].key, lit);
		text(rt, kKeys[i].title, x + 14, y + 62, 13, kBold, kPrimary, cw - 28);
		text(rt, kKeys[i].line, x + 14, y + 84, 11, kNormal, kSecondary, cw - 28);
	}
}

void pageReady(ID2D1RenderTarget* rt, Welcome* w, double t) {
	heading(rt, 56, 30, kWW - 112, "Ready", "Build your first circuit", "↑↓ and Enter work here too; ← goes back.");
	struct Tile { const char* title; const char* line; wchar_t icon; };
	const Tile tiles[] = {
		{ "Learn logic: the Guided Tour", "Build two switches, a gate and a light, in about five minutes. Recommended.", 0 },
		{ "Start from a template", "A lab page with your name, a counter, a 7-segment starter, or your own.", 0xE8C8 },
		{ "Start with a blank canvas", "Jump straight in. A quick look around the window comes first.", 0xE710 },
		{ "See every shortcut", "The whole list, searchable.", 0xE765 },
	};
	float y = 126;
	for (int i = 0; i < 4; i++) {
		const bool on = i == w->readyChoice;
		const D2D1_RECT_F r = D2D1::RectF(56, y, kWW - 56, y + 62);
		card(rt, r, on, 13);
		text(rt, tiles[i].title, r.left + 18, y + 12, 13.5f, kBold, kPrimary);
		text(rt, tiles[i].line, r.left + 18, y + 33, 11.5f, kNormal, kSecondary, r.right - r.left - 220);
		if (tiles[i].icon) glyph(rt, tiles[i].icon, r.right - 52, y + 18, 16, on ? kNeon : kFaint);
		else hero(rt, D2D1::RectF(r.right - 190, y + 6, r.right - 20, y + 56), t);
		w->panel.addHit(r, kReady0 + i);
		y += 72;
	}
	glyph(rt, 0xED15, 56, y + 4, 12);
	text(rt, "Something odd, or an idea? The speech bubble in the toolbar (or Help ▸ Send Feedback) sends it straight to the developer.", 80,
	     y + 4, 11.5f, kNormal, kFaint, kWW - 136);
}

// "A small favour": the question; going on takes an answer.
void pagePrivacy(ID2D1RenderTarget* rt, Welcome* w) { paintAsk(rt, w->panel, w->ask, 56, 28, kWW - 112, false); }

// The answer: kept, the button ticked, and on to the last page.
void answerPrivacy(privacy::Choice c, bool crash, bool usage) {
	Welcome* w = g_welcome;
	if (w == nullptr) return;
	privacy::answer(c, crash, usage);
	w->ask.answered = c;
	w->panel.redraw();
	SetTimer(w->panel.hwnd, 2, 250, nullptr);
}

void paint(ID2D1RenderTarget* rt, float w, float h) {
	Welcome* wl = g_welcome;
	if (wl == nullptr) return;
	const double t = nowSeconds() - wl->opened;
	ground(rt, w, h);
	const float footer = h - 74;
	for (bool& d : wl->ask.drawn) d = false;
	wl->pager.draw(rt, wl->panel, D2D1::RectF(0, 0, w, footer - 1), [&](int pg) {
		switch (pg) {
		case kPageIntro: pageIntro(rt, t); break;
		case kPageSetup: pageSetup(rt, wl->panel); break;
		case kPageActions: pageActions(rt, wl->panel); break;
		case kPageName: pageName(rt, wl); break;
		case kPageKeys: pageKeys(rt, wl); break;
		case kPagePrivacy: pagePrivacy(rt, wl); break;
		default: pageReady(rt, wl, t); break;
		}
	});
	if (wl->pager.page != kPagePrivacy || wl->pager.sliding())
		for (bool& d : wl->ask.drawn) d = false;
	const int page = wl->pager.page;
	// The name's box, once its page has landed.
	if (page == kPageName && !wl->pager.sliding() && wl->name) {
		const UINT dpi = dpiOf(wl->panel.hwnd);
		const int x = scaled((int)wl->nameBox.left + 13, dpi), y = scaled((int)wl->nameBox.top + 9, dpi);
		SetWindowPos(wl->name, HWND_TOP, x, y, scaled(274, dpi), scaled(22, dpi), SWP_NOACTIVATE | SWP_SHOWWINDOW);
	}
	// (No Skip on "A small favour": its own two buttons go on.)
	const bool mustAnswer = page == kPagePrivacy && wl->ask.answered == privacy::Choice::None;
	if (page < kPages - 1 && page != kPagePrivacy) {
		const D2D1_RECT_F skip = D2D1::RectF(w - 26 - 44, 18, w - 26, 40);
		text(rt, "Skip", skip.left, skip.top, 12.5f, kMedium, wl->panel.hot == kSkip ? alpha(kPrimary, 0.7f) : kFaint, skip.right - skip.left,
		     DWRITE_TEXT_ALIGNMENT_TRAILING);
		wl->panel.addHit(skip, kSkip);
	}
	fillRect(rt, D2D1::RectF(0, footer - 1, w, footer), D2D1::ColorF(1, 1, 1, 0.07f));
	dots(rt, 44, footer + 37, kPages, page);
	float x = w - 44;
	const D2D1_RECT_F next = page < kPages - 1 ? D2D1::RectF(x - 142, footer + 19, x, footer + 55) : D2D1::RectF(x - 110, footer + 19, x, footer + 55);
	if (mustAnswer) {
		// No Continue here: the page's own two buttons go on.
		text(rt, "Choose one to go on", next.left - 20, footer + 29, 12, kNormal, kFaint, next.right - next.left + 20, DWRITE_TEXT_ALIGNMENT_TRAILING);
	} else {
		button(rt, next, page == 0 ? "Get Started" : page < kPages - 1 ? "Continue" : "Just Start", page < kPages - 1,
		       wl->panel.hot == (page < kPages - 1 ? kNext : kJustStart));
		wl->panel.addHit(next, page < kPages - 1 ? kNext : kJustStart);
	}
	if (page > 0) {
		const D2D1_RECT_F back = D2D1::RectF(next.left - 8 - 96, footer + 19, next.left - 8, footer + 55);
		button(rt, back, "Back", false, wl->panel.hot == kBack);
		wl->panel.addHit(back, kBack);
	}
}

void click(int id) {
	Welcome* w = g_welcome;
	if (w == nullptr) return;
	if (w->pager.page == kPagePrivacy && !w->pager.sliding() && askClick(w->ask, id, w->panel.hwnd, answerPrivacy)) {
		if (g_welcome) g_welcome->panel.redraw();
		return;
	}
	if (id == kSkip) finish();
	else if (id == kJustStart) finish(0, showme::WelcomeExit::Blank);
	else if (panelClick(id)) {}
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

bool key(UINT vk) {
	Welcome* w = g_welcome;
	if (w == nullptr) return false;
	const bool last = w->pager.page == kPages - 1;
	// Escape on "A small favour", unanswered: No thanks.
	if (vk == VK_ESCAPE && w->pager.page == kPagePrivacy && w->ask.answered == privacy::Choice::None) {
		answerPrivacy(privacy::Choice::No, privacy::crashAllowed() == 1, false);
		return true;
	}
	switch (vk) {
	case VK_ESCAPE: finish(); return true;
	case VK_RETURN: if (last) readyAction(w->readyChoice); else go(1); return true;
	case VK_LEFT: go(-1); return true;
	case VK_RIGHT: go(1); return true;
	case VK_DOWN: if (last) { w->readyChoice = std::min(3, w->readyChoice + 1); w->panel.redraw(); } return true;
	case VK_UP: if (last) { w->readyChoice = std::max(0, w->readyChoice - 1); w->panel.redraw(); } return true;
	default: break;
	}
	if (w->pager.page == kPageKeys) {
		for (int i = 0; i < 6; i++)
			if (vk == (UINT)kKeys[i].key[0] && !(GetKeyState(VK_SHIFT) & 0x8000)) { w->pressedAt[i] = nowSeconds(); w->panel.redraw(); return true; }
	}
	return false;
}

// The name box: Enter goes on, Escape closes, Tab leaves it.
LRESULT CALLBACK nameProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
	if (msg == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE)) { key((UINT)wp); return 0; }
	if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) return 0;
	if (msg == WM_KEYDOWN && wp == VK_TAB && g_welcome) { SetFocus(g_welcome->panel.hwnd); g_welcome->panel.redraw(); return 0; }
	return DefSubclassProc(h, msg, wp, lp);
}

}  // namespace

bool offer(CircuitWindow* window) {
	if (prefs().hasSeenWelcome) return false;
	return show(window);
}

bool show(CircuitWindow* window) {
	if (window == nullptr || g_welcome) return false;
	g_welcome = new Welcome();
	Welcome* w = g_welcome;
	w->window = window;
	w->ask.reset();
	if (privacy::asked()) w->ask.answered = privacy::choice() == privacy::Choice::None ? privacy::Choice::Custom : privacy::choice();
	Panel& p = w->panel;
	p.paint = paint;
	p.click = click;
	p.key = key;
	p.chr = [](wchar_t c) {
		if (c == L'?' && g_welcome) readyAction(3);
	};
	p.animating = [] {
		Welcome* wl = g_welcome;
		if (wl == nullptr) return false;
		const int pg = wl->pager.page;
		bool lit = false;
		for (double at : wl->pressedAt) lit = lit || nowSeconds() - at < 0.8;
		return wl->pager.sliding() || pg == kPageIntro || pg == kPageReady || lit || (pg == kPagePrivacy && askAnimating(wl->ask));
	};
	p.message = [](UINT msg, WPARAM wp, LPARAM lp, LRESULT& r) {
		Welcome* wl = g_welcome;
		if (wl == nullptr) return false;
		// "A small favour" answered: a moment, then on.
		if (msg == WM_TIMER && wp == 2) {
			KillTimer(wl->panel.hwnd, 2);
			go(1);
			r = 0;
			return true;
		}
		// Alt+F4 is Skip: the circuit window comes back.
		if (msg == WM_CLOSE) { finish(); r = 0; return true; }
		if (msg == WM_CTLCOLOREDIT && (HWND)lp == wl->name) {
			SetTextColor((HDC)wp, RGB(242, 242, 242));
			SetBkColor((HDC)wp, RGB(25, 33, 28));
			r = (LRESULT)wl->nameBrush;
			return true;
		}
		if (msg == WM_COMMAND && (HWND)lp == wl->name && HIWORD(wp) == EN_CHANGE) {
			prefs().studentName = windowText(wl->name);
			prefs().save();
			wl->panel.redraw();
			r = 0;
			return true;
		}
		return false;
	};
	const RECT r = centeredOn(window->window(), (int)kWW, (int)kWH);
	p.create(window->window(), r.right - r.left, r.bottom - r.top, r.left, r.top);
	// The name box: a plain edit on the drawn field.
	const UINT dpi = dpiOf(p.hwnd);
	LOGFONTW lf = {};
	lf.lfHeight = -MulDiv(15, (int)dpi, 96);
	lf.lfWeight = FW_NORMAL;
	lf.lfQuality = CLEARTYPE_QUALITY;
	wcscpy(lf.lfFaceName, L"Segoe UI");
	w->nameFont = CreateFontIndirectW(&lf);
	w->nameBrush = CreateSolidBrush(RGB(25, 33, 28));
	w->name = CreateWindowExW(0, L"EDIT", W(prefs().studentName).c_str(), WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, p.hwnd, nullptr, appInstance(),
	                          nullptr);
	SendMessageW(w->name, WM_SETFONT, (WPARAM)w->nameFont, TRUE);
	SetWindowSubclass(w->name, nameProc, 1, 0);
	EnableWindow(window->window(), FALSE);
	ShowWindow(p.hwnd, SW_SHOWNORMAL);
	SetForegroundWindow(p.hwnd);
	SetFocus(p.hwnd);
	return true;
}

bool pageForScreenshot(int page) {
	if (g_welcome == nullptr) return false;
	g_welcome->pager.page = std::max(0, std::min(kPages - 1, page));
	g_welcome->pager.from = -1;
	g_welcome->panel.redraw();
	return true;
}

// ---- The guided tour --------------------------------------------------------------
// It builds an AND circuit with you on a circuit of its own (a new one, so
// it never touches your work). Its card sits in the corner of that circuit's
// window; each step moves on by itself once it's done.

namespace {

struct Step {
	const char* title;
	std::function<std::string()> body;
	std::function<std::vector<std::string>()> keys;
	// Null: press Next.
	std::function<bool(const CLTourStatus&)> check;
};

struct Tour {
	Panel panel;
	CircuitWindow* window = nullptr;
	int step = 0;
	bool done = false;
	double doneAt = 0, stepStart = 0, lastCheck = 0;
	bool sawLit = false, sawSimView = false, sawTruthTable = false;
	float shownProgress = 0;
	int height = 0;
	enum { kClose = 1, kNextStep };
};
Tour* g_tour = nullptr;

std::vector<Step>& steps() {
	static std::vector<Step> s;
	if (!s.empty()) return s;
	auto keys = [](std::vector<std::string> k) { return [k] { return k; }; };
	s = {
		{ "Add a switch",
		  [] { return std::string("Switches are your inputs. Press A, type toggle and press Enter; the switch follows your mouse, and a click drops it. "
		                          "(Or drag a Toggle Switch out of Input/Output in the panel on the ") +
		              (prefs().paletteRight ? "right" : "left") + ".)" +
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
		  [] { return std::string("That's the loop: add, wire, try it, check it. Press ? whenever you want every shortcut, and Help ▸ Learn Logic: "
		                          "Guided Tour brings this back. Something odd, or an idea? The speech bubble in the toolbar sends it in."); },
		  keys({ "?" }), nullptr },
	};
	return s;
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
	if (g_tour == nullptr) return;
	Tour* t = g_tour;
	g_tour = nullptr;
	t->panel.destroy();
	delete t;
	if (restoreParts) restorePartsAfterTour();
}

const float kCardW = 360;

// The card's height for this step.
int cardHeight(Tour* t) {
	const Step& s = steps()[t->step];
	float h = 18 + 18 + 12 + 3 + 12 + 24 + 8;
	h += text(nullptr, s.body(), 0, 0, 12.5f, kNormal, kSecondary, kCardW - 36);
	if (!s.keys().empty()) h += 12 + 26;
	h += 14 + 36 + 18;
	return (int)std::ceil(h);
}

// In the corner of its circuit's window, over the canvas.
void place() {
	Tour* t = g_tour;
	if (t == nullptr) return;
	if (!windowAlive(t->window)) { endTour(); return; }
	HWND owner = t->window->window();
	if (IsIconic(owner)) { ShowWindow(t->panel.hwnd, SW_HIDE); return; }
	RECT rc;
	GetClientRect(owner, &rc);
	POINT br = { rc.right, rc.bottom };
	ClientToScreen(owner, &br);
	const UINT dpi = dpiOf(owner);
	const int w = scaled((int)kCardW, dpi), h = scaled(cardHeight(t), dpi);
	SetWindowPos(t->panel.hwnd, HWND_TOP, br.x - scaled(18, dpi) - w, br.y - scaled(44, dpi) - h, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void next() {
	Tour* t = g_tour;
	if (t == nullptr) return;
	if (t->step + 1 >= (int)steps().size()) { endTour(); return; }
	t->step++;
	t->done = false;
	t->stepStart = nowSeconds();
	place();
	t->panel.redraw();
}

// Four times a second: is this step done? (Moves on a moment after.)
void check() {
	Tour* t = g_tour;
	if (t == nullptr || !windowAlive(t->window)) { endTour(); return; }
	const double now = nowSeconds();
	if (now - t->lastCheck < 0.25) return;
	t->lastCheck = now;
	place();
	const Step& s = steps()[t->step];
	if (t->done) {
		if (now - t->doneAt > 1.1) next();
		return;
	}
	// A gate still following the pointer isn't placed yet.
	if (!s.check || now - t->stepStart < 0.6 || t->window->isFloating()) return;
	CLTourStatus st = {};
	cl_tour_status(t->window->document(), t->window->currentPage(), &st);
	if (s.check(st)) {
		t->done = true;
		t->doneAt = now;
		t->panel.redraw();
	}
}

void paintTour(ID2D1RenderTarget* rt, float w, float h) {
	Tour* t = g_tour;
	if (t == nullptr) return;
	const Step& s = steps()[t->step];
	const int count = (int)steps().size();
	const bool last = t->step == count - 1;
	ground(rt, w, h, 0.15f, 0, 22);
	strokeRound(rt, D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 8, alpha(kNeon, 0.18f));
	float y = 18;
	icon(rt, 18, y, 18);
	text(rt, strf("LEARN LOGIC  ·  %d OF %d", t->step + 1, count), 44, y + 1, 10.5f, kBold, kNeon, 0, DWRITE_TEXT_ALIGNMENT_LEADING, 1.2f);
	const D2D1_RECT_F close = D2D1::RectF(w - 18 - 22, y - 2, w - 18, y + 20);
	fillCircle(rt, D2D1::Point2F((close.left + close.right) / 2, (close.top + close.bottom) / 2), 11,
	           D2D1::ColorF(1, 1, 1, t->panel.hot == Tour::kClose ? 0.16f : 0.08f));
	drawIcon(rt, Icon::Dismiss, close, 9, kSecondary);
	t->panel.addHit(close, Tour::kClose);
	y += 18 + 12;
	// How far along: eases to where it's going.
	const float target = (float)(t->step + (t->done ? 1 : 0)) / count;
	t->shownProgress += (target - t->shownProgress) * 0.18f;
	if (std::fabs(target - t->shownProgress) < 0.002f) t->shownProgress = target;
	const float bw = w - 36;
	fillRound(rt, D2D1::RectF(18, y, 18 + bw, y + 3), 1.5f, D2D1::ColorF(1, 1, 1, 0.1f));
	const float fw = std::max(4.0f, bw * t->shownProgress);
	fillRound(rt, D2D1::RectF(16, y - 2, 20 + fw, y + 5), 3.5f, alpha(kNeon, 0.2f));
	fillRound(rt, D2D1::RectF(18, y, 18 + fw, y + 3), 1.5f, kNeon);
	y += 3 + 12;
	text(rt, s.title, 18, y, 17, kBold, kPrimary, w - 36);
	y += 24 + 8;
	y += text(rt, s.body(), 18, y, 12.5f, kNormal, kSecondary, w - 36);
	const std::vector<std::string> keys = s.keys();
	if (!keys.empty()) {
		y += 12;
		float x = 18;
		for (const std::string& k : keys) {
			if (k == "click" || k == "drag") {
				const std::string label = k == "click" ? "Click" : "Drag";
				const float pw = textWidth(label, 11, kSemi) + 18;
				fillRound(rt, D2D1::RectF(x, y + 1, x + pw, y + 25), 12, D2D1::ColorF(1, 1, 1, 0.07f));
				text(rt, label, x, y + 5, 11, kSemi, kSecondary, pw, DWRITE_TEXT_ALIGNMENT_CENTER);
				x += pw + 5;
			} else {
				keycap(rt, x, y, k, false, 26);
				x += keycapWidth(k, 26) + 5;
			}
		}
		y += 26;
	}
	y += 14;
	// Done, or your turn; and Next / Skip / Finish.
	if (s.check) {
		const D2D1_POINT_2F c = D2D1::Point2F(27, y + 18);
		ID2D1SolidColorBrush* b = nullptr;
		if (SUCCEEDED(rt->CreateSolidColorBrush(t->done ? kNeon : kFaint, &b))) {
			if (t->done) {
				fillCircle(rt, c, 13, alpha(kNeon, 0.18f));
				rt->FillEllipse(D2D1::Ellipse(c, 9, 9), b);
				b->SetColor(kInk);
				rt->DrawLine(D2D1::Point2F(c.x - 4, c.y), D2D1::Point2F(c.x - 1, c.y + 3), b, 2);
				rt->DrawLine(D2D1::Point2F(c.x - 1, c.y + 3), D2D1::Point2F(c.x + 4.5f, c.y - 3.5f), b, 2);
			} else {
				for (int i = 0; i < 12; i++) {
					const double a = i * 3.14159265 / 6;
					fillCircle(rt, D2D1::Point2F(c.x + 8 * (float)std::cos(a), c.y + 8 * (float)std::sin(a)), 0.9f, kFaint);
				}
			}
			b->Release();
		}
		text(rt, t->done ? "Nice, that's it." : "Your turn. This moves on by itself.", 44, y + 10, 12, kNormal, t->done ? kPrimary : kFaint,
		     w - 44 - 110);
	}
	const D2D1_RECT_F nb = D2D1::RectF(w - 18 - 84, y, w - 18, y + 36);
	button(rt, nb, last ? "Finish" : (s.check && !t->done ? "Skip" : "Next"), last || !s.check || t->done, t->panel.hot == Tour::kNextStep);
	t->panel.addHit(nb, Tour::kNextStep);
	const int needed = cardHeight(t);
	if (needed != t->height) { t->height = needed; PostMessageW(t->panel.hwnd, WM_NULL, 0, 0); place(); }
}

void startTourFrom(CircuitWindow* from) {
	// On a circuit of its own: the one in front if it's empty and new,
	// else a new one.
	CircuitWindow* target = from;
	bool empty = target && target->filePath().empty();
	if (empty)
		for (int p = 0; p < cl_document_page_count(target->document()); p++) empty = empty && cl_document_gate_count(target->document(), p) == 0;
	if (!empty) target = newCircuitWindow();
	if (target == nullptr) return;
	startTour(target);
}

}  // namespace

void startTour(CircuitWindow* window) {
	if (window == nullptr) return;
	if (g_tour) endTour(false);   // started again: the parts it turned off stay off
	showAllPartsForTour();
	g_tour = new Tour();
	Tour* t = g_tour;
	t->window = window;
	t->stepStart = nowSeconds();
	Panel& p = t->panel;
	p.paint = paintTour;
	p.click = [](int id) {
		if (g_tour == nullptr) return;
		if (id == Tour::kClose) endTour();
		else if (id == Tour::kNextStep) next();
	};
	p.animating = [] {
		check();
		if (g_tour == nullptr) return false;
		const float target = (float)(g_tour->step + (g_tour->done ? 1 : 0)) / steps().size();
		return std::fabs(target - g_tour->shownProgress) > 0.001f;
	};
	// Clicks, but never the keyboard: that stays with the circuit.
	p.message = [](UINT msg, WPARAM, LPARAM, LRESULT& r) {
		if (msg == WM_MOUSEACTIVATE) { r = MA_NOACTIVATE; return true; }
		if (msg == WM_CLOSE) { endTour(); r = 0; return true; }
		return false;
	};
	p.create(window->window(), 10, 10, 0, 0, WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
	t->height = cardHeight(t);
	place();
	ShowWindow(p.hwnd, SW_SHOWNOACTIVATE);
	SetForegroundWindow(window->window());
}

void startTourOn(CircuitWindow* window) { startTourFrom(window); }

HWND tourWindow() { return g_tour ? g_tour->panel.hwnd : nullptr; }

bool isOpen() { return g_welcome != nullptr; }

void stopTour() { endTour(); }

std::string tourStepText(int step) { return step >= 0 && step < (int)steps().size() ? steps()[(size_t)step].body() : std::string(); }

void finishForTest(showme::WelcomeExit exit) { finish(exit == showme::WelcomeExit::GuidedTour ? CMD_TOUR : 0, exit); }

}  // namespace welcome

// ---- What's New ------------------------------------------------------------------
// One screen after an update (Welcome.h), the Mac's WhatsNew.swift: its words,
// and when it's due, are CedarWhatsNew.h's. Tab, Shift+Tab and the arrows move
// a ring round its buttons, Enter or Space presses the one it's on (Enter
// alone: Start Building), Escape closes.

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
struct Point { wchar_t icon; const char* title; std::string line; Try tryIt; };

// Search Commands' keys as they're set now.
std::vector<Point> points() {
	const std::string keys = shortcuts::keysFor(CMD_SEARCH_COMMANDS, "");
	return {
		{ 0xE790, CL_WHATS_NEW_WIRES_TITLE, CL_WHATS_NEW_WIRES, Try::WireColours },
		// (A part's right-click menu: there's nothing to open for it.)
		{ 0xE771, CL_WHATS_NEW_PARTS_TITLE, CL_WHATS_NEW_PARTS, Try::None },
		{ 0xEA86, CL_WHATS_NEW_NAND_TITLE, CL_WHATS_NEW_NAND, Try::Templates },
		{ 0xE721, CL_WHATS_NEW_SEARCH_TITLE,
		  keys.empty() ? std::string(CL_WHATS_NEW_SEARCH_NO_KEYS) : CL_WHATS_NEW_SEARCH_BEFORE + keys + CL_WHATS_NEW_SEARCH_AFTER, Try::Search },
		{ 0xE90C, CL_WHATS_NEW_PANEL_TITLE, CL_WHATS_NEW_PANEL, Try::SidePanel },
	};
}

struct WhatsNew {
	Panel panel;
	CircuitWindow* window = nullptr;
	std::vector<Point> points = whatsnew::points();
	int focus = kDone;        // the button Enter presses
	bool ring = false;        // drawn round it once the keyboard's used
	std::function<void()> after;   // run once it's closed with nothing opened (offer)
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
WhatsNew* g_newGone = nullptr;   // destroyed with its window: freed at the next show()

void close(Try then) {
	WhatsNew* w = g_new;
	if (w == nullptr) return;
	g_new = nullptr;
	CircuitWindow* window = windowAlive(w->window) ? w->window : nullptr;
	const std::function<void()> after = w->after;
	if (window) EnableWindow(window->window(), TRUE);
	w->panel.destroy();
	delete w;
	if (window == nullptr) return;
	SetForegroundWindow(window->window());
	switch (then) {
	case Try::None: if (after) after(); break;
	case Try::WireColours:
	case Try::SidePanel:
		setPreferencesPage(1);   // Appearance
		setPreferencesScroll(then == Try::WireColours ? SettingsRow::WireColours : SettingsRow::SidePanel);
		PostMessageW(window->window(), WM_COMMAND, CMD_PREFERENCES, 0);
		break;
	case Try::Templates: PostMessageW(window->window(), WM_COMMAND, CMD_NEW_TEMPLATE, 0); break;
	case Try::Search: PostMessageW(window->window(), WM_COMMAND, CMD_SEARCH_COMMANDS, 0); break;
	}
	// Closed: Show Me Around follows, the first time (it waits for whatever
	// opened), then the usage stats question, if that's due.
	showme::startWhenReady();
}

void press(int id) {
	WhatsNew* wn = g_new;
	if (wn == nullptr) return;
	// In the browser: this screen stays.
	if (id == kNotes) openExternally(wn->panel.hwnd, releaseNotesUrl());
	else if (id == kDone) close(Try::None);
	else if (id >= kTry0 && id < kTry0 + (int)wn->points.size()) close(wn->points[(size_t)(id - kTry0)].tryIt);
}

// What a screen reader is told: the button with the keyboard, as the window's
// name; the screen's words are its description.
void say(WhatsNew* wn, bool aloud) {
	const HWND h = wn->panel.hwnd;
	if (h == nullptr) return;
	a11y::setRole(h, wn->focus == kNotes ? ROLE_SYSTEM_LINK : ROLE_SYSTEM_PUSHBUTTON);
	a11y::setName(h, wn->name(wn->focus));
	a11y::setState(h, STATE_SYSTEM_FOCUSABLE | STATE_SYSTEM_FOCUSED);
	a11y::changed(h);
	if (!aloud) return;
	const std::vector<int> o = wn->order();
	const int at = (int)(std::find(o.begin(), o.end(), wn->focus) - o.begin());
	a11y::announce(h, strf("%s, %s, %d of %d", wn->name(wn->focus).c_str(), wn->focus == kNotes ? "link" : "button", at + 1, (int)o.size()));
}

// Draws it, and returns how tall it is (a null target only measures).
float paint(ID2D1RenderTarget* rt, WhatsNew* wn, float h) {
	Panel& panel = wn->panel;
	auto ringed = [&](int id) { return wn->ring && wn->focus == id; };
	if (rt) ground(rt, kNW, h);
	float y = 38;
	if (rt) icon(rt, kPad, y, 54, 0.35f);
	const float tx = kPad + 54 + 16;
	const float titleH = text(rt, CL_WHATS_NEW_TITLE, tx, y - 2, 27, kBold, kPrimary, kNW - tx - kPad);
	const float lineH = text(rt, CL_WHATS_NEW_LINE, tx, y + titleH + 1, 13.5f, kNormal, kSecondary, kNW - tx - kPad);
	y += std::max(54.0f, titleH + 1 + lineH) + 20;
	const float tryW = textWidth(CL_WHATS_NEW_TRY, 12, kSemi) + 30;
	for (size_t i = 0; i < wn->points.size(); i++) {
		const Point& p = wn->points[i];
		const int id = kTry0 + (int)i;
		const float left = kPad + 58, w = kNW - kPad - 16 - left - (p.tryIt == Try::None ? 0 : tryW + 16);
		const float th = text(nullptr, p.title, 0, 0, 13.5f, kBold, kPrimary, w), lh = text(nullptr, p.line, 0, 0, 12, kNormal, kSecondary, w);
		const float ch = std::max(66.0f, 11 + th + 2 + lh + 11);
		if (rt) {
			card(rt, D2D1::RectF(kPad, y, kNW - kPad, y + ch));
			drawIcon(rt, p.icon, D2D1::RectF(kPad + 14, y, kPad + 44, y + ch), 17, kNeon);
			const float top = y + (ch - th - 2 - lh) / 2;
			text(rt, p.title, left, top, 13.5f, kBold, kPrimary, w);
			text(rt, p.line, left, top + th + 2, 12, kNormal, kSecondary, w);
			if (p.tryIt != Try::None) {
				const D2D1_RECT_F r = D2D1::RectF(kNW - kPad - 16 - tryW, y + ch / 2 - 14, kNW - kPad - 16, y + ch / 2 + 14);
				const bool hot = panel.hot == id || ringed(id);
				fillRound(rt, r, 14, D2D1::ColorF(1, 1, 1, hot ? 0.15f : 0.08f));
				strokeRound(rt, D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 14, alpha(kNeon, hot ? 0.75f : 0.45f));
				const float h1 = text(nullptr, CL_WHATS_NEW_TRY, 0, 0, 12, kSemi, kPrimary);
				text(rt, CL_WHATS_NEW_TRY, r.left, (r.top + r.bottom - h1) / 2, 12, kSemi, kPrimary, tryW, DWRITE_TEXT_ALIGNMENT_CENTER);
				if (ringed(id)) focusRing(rt, r, 14);
				panel.addHit(r, id);
			}
		}
		y += ch + 9;
	}
	y += 17;
	if (rt == nullptr) return std::ceil(y + kFoot);
	const float foot = h - kFoot;
	fillRect(rt, D2D1::RectF(0, foot - 1, kNW, foot), D2D1::ColorF(1, 1, 1, 0.07f));
	// Release Notes: a link, opening in the browser.
	const float nw = textWidth(CL_WHATS_NEW_NOTES, 13, kSemi), nh = text(nullptr, CL_WHATS_NEW_NOTES, 0, 0, 13, kSemi, kNeon);
	const D2D1_RECT_F notes = D2D1::RectF(kPad - 8, foot + 37 - 14, kPad + nw + 30, foot + 37 + 14);
	const D2D1_COLOR_F link = panel.hot == kNotes || ringed(kNotes) ? D2D1::ColorF(0.55f, 1, 0.7f) : kNeon;
	text(rt, CL_WHATS_NEW_NOTES, kPad, foot + 37 - nh / 2, 13, kSemi, link);
	drawIcon(rt, 0xE8A7, D2D1::RectF(kPad + nw + 6, notes.top, kPad + nw + 24, notes.bottom), 11, link);
	if (ringed(kNotes)) focusRing(rt, notes, 8);
	panel.addHit(notes, kNotes);
	const D2D1_RECT_F done = D2D1::RectF(kNW - kPad - 160, foot + 19, kNW - kPad, foot + 55);
	button(rt, done, CL_WHATS_NEW_DONE, true, panel.hot == kDone);
	if (ringed(kDone)) focusRing(rt, done, 18);
	panel.addHit(done, kDone);
	return h;
}

bool key(UINT vk) {
	WhatsNew* wn = g_new;
	if (wn == nullptr) return false;
	if (vk == VK_ESCAPE) { close(Try::None); return true; }
	if (vk == VK_RETURN || (vk == VK_SPACE && wn->ring)) { press(wn->focus); return true; }
	int step = 0;
	if (vk == VK_TAB) step = (GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1;
	else if (vk == VK_RIGHT || vk == VK_DOWN) step = 1;
	else if (vk == VK_LEFT || vk == VK_UP) step = -1;
	if (step == 0) return false;
	// The first press starts at an end: the first Try It, or Start Building.
	const std::vector<int> o = wn->order();
	const int n = (int)o.size(), at = (int)(std::find(o.begin(), o.end(), wn->focus) - o.begin());
	wn->focus = !wn->ring ? (step > 0 ? o.front() : o.back()) : o[(size_t)((at + step + n) % n)];
	wn->ring = true;
	say(wn, true);
	wn->panel.redraw();
	return true;
}

}  // namespace

void show(CircuitWindow* window, int ring) {
	if (window == nullptr) return;
	delete g_newGone;
	g_newGone = nullptr;
	if (g_new) { SetForegroundWindow(g_new->panel.hwnd); return; }
	markSeen();
	prefs().save();
	g_new = new WhatsNew();
	g_new->window = window;
	const std::vector<int> o = g_new->order();
	if (ring > 0) { g_new->ring = true; g_new->focus = o[(size_t)std::min((int)o.size(), ring) - 1]; }
	Panel& p = g_new->panel;
	p.paint = [](ID2D1RenderTarget* rt, float, float h) { if (g_new) paint(rt, g_new, h); };
	p.click = press;
	p.key = key;
	p.message = [](UINT msg, WPARAM, LPARAM, LRESULT& r) {
		if (g_new == nullptr) return false;
		// Tab reaches the key handler as itself, never as a dialog's.
		if (msg == WM_GETDLGCODE) { r = DLGC_WANTALLKEYS; return true; }
		// Alt+F4 closes it: the circuit window comes back.
		if (msg != WM_CLOSE) return false;
		close(Try::None);
		r = 0;
		return true;
	};
	p.gone = [] {
		g_newGone = g_new;
		g_new = nullptr;
	};
	// As tall as its words need in this PC's fonts.
	const RECT r = centeredOn(window->window(), (int)kNW, (int)paint(nullptr, g_new, 0));
	p.create(window->window(), r.right - r.left, r.bottom - r.top, r.left, r.top);
	SetWindowTextW(p.hwnd, W(CL_WHATS_NEW_TITLE).c_str());
	std::string words = CL_WHATS_NEW_TITLE ". " CL_WHATS_NEW_LINE;
	for (const Point& pt : g_new->points) words += std::string(" ") + pt.title + ": " + pt.line;
	a11y::setDescription(p.hwnd, words + " Tab or the arrow keys move between the buttons; Enter chooses; Escape closes.");
	say(g_new, false);
	EnableWindow(window->window(), FALSE);
	ShowWindow(p.hwnd, SW_SHOWNORMAL);
	SetForegroundWindow(p.hwnd);
	SetFocus(p.hwnd);
}

bool offer(CircuitWindow* window, std::function<void()> after) {
	if (window == nullptr || !cl_whats_new_due(prefs().hasSeenWelcome, prefs().seenWhatsNewScreen.c_str())) return false;
	show(window);
	if (g_new) g_new->after = after;
	return true;
}

bool isOpen() { return g_new != nullptr; }
HWND window() { return g_new ? g_new->panel.hwnd : nullptr; }
void closeForTest() { close(Try::None); }

}  // namespace whatsnew

// ---- About ------------------------------------------------------------------------
// A card in the brand's look (the launch screen's colours), as the Linux
// app's: the icon rising into place, the version, a line about the app,
// "Questions? cedarlogic@proton.me" (a link that starts a new mail, as the
// Mac's About has it), and Website, What's New and Close.

namespace about {

namespace {

enum { kSite = 1, kNews, kClose, kMail };
const float kAW = 460, kAH = 420;
// The project's address, for questions (Send Feedback stays the way to report a problem).
const char* const kContactEmail = "cedarlogic@proton.me";

struct About {
	Panel panel;
	CircuitWindow* window = nullptr;
	double opened = nowSeconds();
	bool calm = reduceMotion();
};
About* g_about = nullptr;
About* g_aboutGone = nullptr;   // destroyed with its window: freed at the next show()
bool g_mailDrawn = false;       // the address's link was drawn (--rail-check)

void close(int then) {
	About* a = g_about;
	if (a == nullptr) return;
	g_about = nullptr;
	CircuitWindow* window = windowAlive(a->window) ? a->window : nullptr;
	if (window) EnableWindow(window->window(), TRUE);
	a->panel.destroy();
	delete a;
	if (window == nullptr) return;
	SetForegroundWindow(window->window());
	if (then == kSite) openExternally(window->window(), "https://cedarlogic.netlify.app");
	else if (then == kMail) openExternally(window->window(), std::string("mailto:") + kContactEmail);
	else if (then == kNews) whatsnew::show(window);
}

void paint(ID2D1RenderTarget* rt, float w, float h) {
	About* a = g_about;
	if (a == nullptr) return;
	const double t = a->calm ? 1 : nowSeconds() - a->opened;
	ground(rt, w, h, 0.5f, 0.22f, 26);
	const float k = (float)easeOut(t / 0.5);
	icon(rt, w / 2 - 48, 40 + 8 * (1 - k), 96, 0.55f * k);
	text(rt, "CedarLogic", 0, 152, 28, kBold, kPrimary, w, DWRITE_TEXT_ALIGNMENT_CENTER);
	text(rt, "Version " CL_VERSION "  ·  native Windows  ·  " + std::string(CL_GIT_COMMIT).substr(0, 7), 0, 192, 12,
	     kMedium, kNeon, w, DWRITE_TEXT_ALIGNMENT_CENTER);
	text(rt,
	     "A digital logic simulator, based on the original CedarLogic from Cedarville University. Rebuilt natively for Windows: plain Windows controls and Direct2D on "
	     "the shared CedarLogic engine, with nothing else to install.",
	     40, 222, 13, kNormal, kSecondary, w - 80, DWRITE_TEXT_ALIGNMENT_CENTER);
	// A quiet line with the project's address: a link that starts a new mail.
	{
		const std::string ask = "Questions? ";
		const float aw = textWidth(ask, 12, kNormal), mw = textWidth(kContactEmail, 12, kMedium);
		const float lx = (w - aw - mw) / 2, ly = h - 106;
		text(rt, ask, lx, ly, 12, kNormal, kFaint);
		const bool hot = a->panel.hot == kMail;
		const D2D1_COLOR_F c = hot ? D2D1::ColorF(0.55f, 1, 0.68f) : kNeon;
		text(rt, kContactEmail, lx + aw, ly, 12, kMedium, c);
		fillRect(rt, D2D1::RectF(lx + aw, ly + 16.5f, lx + aw + mw, ly + 17.5f), alpha(c, hot ? 0.9f : 0.45f));
		a->panel.addHit(D2D1::RectF(lx + aw - 2, ly - 3, lx + aw + mw + 2, ly + 20), kMail);
		g_mailDrawn = true;
	}
	const D2D1_RECT_F site = D2D1::RectF(w / 2 - 170, h - 70, w / 2 - 60, h - 34);
	const D2D1_RECT_F news = D2D1::RectF(w / 2 - 50, h - 70, w / 2 + 60, h - 34);
	const D2D1_RECT_F done = D2D1::RectF(w / 2 + 70, h - 70, w / 2 + 170, h - 34);
	button(rt, site, "Website", false, a->panel.hot == kSite);
	a->panel.addHit(site, kSite);
	button(rt, news, "What's New", false, a->panel.hot == kNews);
	a->panel.addHit(news, kNews);
	button(rt, done, "Close", true, a->panel.hot == kClose);
	a->panel.addHit(done, kClose);
}

}  // namespace

void show(CircuitWindow* window) {
	if (window == nullptr) return;
	delete g_aboutGone;
	g_aboutGone = nullptr;
	if (g_about) { SetForegroundWindow(g_about->panel.hwnd); return; }
	g_about = new About();
	g_about->window = window;
	Panel& p = g_about->panel;
	p.paint = paint;
	p.animating = [] { return g_about && !g_about->calm && nowSeconds() - g_about->opened < 0.6; };
	p.click = [](int id) {
		// The address opens a new mail and leaves About up, as the Mac's link does.
		if (id == kMail) {
			if (g_about && windowAlive(g_about->window)) openExternally(g_about->panel.hwnd, std::string("mailto:") + kContactEmail);
			return;
		}
		close(id == kClose ? 0 : id);
	};
	// Alt+F4 closes it.
	p.message = [](UINT msg, WPARAM, LPARAM, LRESULT& r) {
		if (msg != WM_CLOSE || g_about == nullptr) return false;
		close(0);
		r = 0;
		return true;
	};
	p.gone = [] {
		g_aboutGone = g_about;
		g_about = nullptr;
	};
	p.key = [](UINT vk) {
		if (vk != VK_ESCAPE && vk != VK_RETURN) return false;
		close(0);
		return true;
	};
	const RECT r = centeredOn(window->window(), (int)kAW, (int)kAH);
	p.create(window->window(), r.right - r.left, r.bottom - r.top, r.left, r.top);
	EnableWindow(window->window(), FALSE);
	ShowWindow(p.hwnd, SW_SHOWNORMAL);
	SetForegroundWindow(p.hwnd);
	SetFocus(p.hwnd);
}

std::string mailLink() { return std::string("mailto:") + kContactEmail; }
bool mailLinkDrawn() { return g_mailDrawn; }
bool isOpen() { return g_about != nullptr; }
void closeNow() { close(0); }

}  // namespace about

// ---- "A small favour", for updaters ------------------------------------------------
// The welcome's question as a sheet over the circuit window (Privacy.h), in
// the brand's look: 640 points wide and as tall as the taller of its two
// ways, measured before it goes up, so nothing in it resizes the window.
// The usage stats question after an update is the same sheet with its own
// content (paintStatsAsk), its height measured the same way.

namespace privacy {

namespace {

struct Sheet {
	Panel panel;
	Ask ask;
	CircuitWindow* window = nullptr;
};
Sheet* g_sheet = nullptr;
Sheet* g_sheetGone = nullptr;   // destroyed with its window: freed at the next presentSheet()
const float kSheetW = 640, kSheetPadX = 36, kSheetPadY = 30;

// Someone who'd said yes to crash reports before is told so above it.
bool crashAlreadyOn() { return crashAllowed() == 1 && crashOffered(); }

float sheetHeight(bool reask) {
	Panel measure;
	Ask a;
	a.reask = reask;
	a.reset();
	if (reask) return std::ceil(kSheetPadY + paintStatsAsk(nullptr, measure, a, kSheetPadX, 0, kSheetW - 2 * kSheetPadX) + kSheetPadY);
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

void statsAnswered(int answer) {
	answerStatsAsk(answer);
	closeSheet();
}

// What a screen reader is told about the usage stats question: the control
// with the keyboard as the window's name (a button, or the link), the
// question and what the keys do as its description.
void statsAskSay(Sheet* s, bool aloud) {
	const HWND h = s->panel.hwnd;
	if (h == nullptr) return;
	const int f = s->ask.focus;
	a11y::setRole(h, f == kAskSent ? ROLE_SYSTEM_LINK : ROLE_SYSTEM_PUSHBUTTON);
	a11y::setName(h, statsControlName(f));
	a11y::setState(h, STATE_SYSTEM_FOCUSABLE | STATE_SYSTEM_FOCUSED);
	a11y::changed(h);
	if (aloud) {
		int at = 0;
		for (int i = 0; i < 4; i++) if (kStatsOrder[i] == f) at = i;
		a11y::announce(h, strf("%s, %s, %d of 4", statsControlName(f), f == kAskSent ? "link" : "button", at + 1));
	}
}

// Tab, Shift+Tab and the arrows move round its controls; Enter or Space
// presses the one with the keyboard; Escape is Not now.
bool statsAskKey(UINT vk) {
	Sheet* s = g_sheet;
	if (s == nullptr) return false;
	if (vk == VK_ESCAPE) { statsAnswered(CL_STATS_ASK_ANSWER_NOT_NOW); return true; }
	if (vk == VK_RETURN || vk == VK_SPACE) {
		statsAskClick(s->ask.focus, s->panel.hwnd, statsAnswered);
		if (g_sheet) g_sheet->panel.redraw();
		return true;
	}
	int step = 0;
	if (vk == VK_TAB) step = (GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1;
	else if (vk == VK_RIGHT || vk == VK_DOWN) step = 1;
	else if (vk == VK_LEFT || vk == VK_UP) step = -1;
	if (step == 0) return false;
	int at = 0;
	for (int i = 0; i < 4; i++) if (kStatsOrder[i] == s->ask.focus) at = i;
	s->ask.focus = kStatsOrder[(at + step + 4) % 4];
	statsAskSay(s, true);
	s->panel.redraw();
	return true;
}

void openSheet(CircuitWindow* over, bool reask) {
	if (over == nullptr || g_sheet || !windowAlive(over)) return;
	delete g_sheetGone;
	g_sheetGone = nullptr;
	markAskedThisLaunch();
	g_sheet = new Sheet();
	g_sheet->window = over;
	g_sheet->ask.reask = reask;
	g_sheet->ask.reset();
	Panel& p = g_sheet->panel;
	p.paint = [](ID2D1RenderTarget* rt, float w, float h) {
		Sheet* s = g_sheet;
		if (s == nullptr) return;
		ground(rt, w, h, 0.5f, 0.0f);
		float y = kSheetPadY;
		if (!s->ask.reask && crashAlreadyOn()) {
			glyph(rt, 0xE73E, kSheetPadX - 2, y - 1, 9, kSecondary);
			text(rt, "Crash reports are on, as you chose before. This adds usage stats, if you'd like.", kSheetPadX + 18, y, 11.5f, kNormal,
			     kSecondary, w - 2 * kSheetPadX - 18);
			y += 24;
		}
		for (bool& d : s->ask.drawn) d = false;
		if (s->ask.reask) paintStatsAsk(rt, s->panel, s->ask, kSheetPadX, y, w - 2 * kSheetPadX);
		else paintAsk(rt, s->panel, s->ask, kSheetPadX, y, w - 2 * kSheetPadX, true);
	};
	p.click = [](int id) {
		Sheet* s = g_sheet;
		if (s == nullptr) return;
		if (s->ask.reask) {
			// The keyboard goes where the click was (as a button's would).
			for (int k : kStatsOrder) if (k == id && s->ask.focus != id) { s->ask.focus = id; statsAskSay(s, false); }
			statsAskClick(id, s->panel.hwnd, statsAnswered);
		} else {
			askClick(s->ask, id, s->panel.hwnd, sheetAnswered);
		}
		if (g_sheet) g_sheet->panel.redraw();
	};
	// Escape (and Alt+F4) is No thanks; on the usage stats question, Not now.
	p.key = [](UINT vk) {
		if (g_sheet == nullptr) return false;
		if (g_sheet->ask.reask) return statsAskKey(vk);
		if (vk != VK_ESCAPE) return false;
		sheetAnswered(Choice::No, crashAllowed() == 1, false);
		return true;
	};
	p.message = [](UINT msg, WPARAM, LPARAM, LRESULT& r) {
		if (g_sheet == nullptr) return false;
		// Tab reaches the key handler as itself, never as a dialog's.
		if (msg == WM_GETDLGCODE && g_sheet->ask.reask) { r = DLGC_WANTALLKEYS; return true; }
		if (msg != WM_CLOSE) return false;
		if (g_sheet->ask.reask) statsAnswered(CL_STATS_ASK_ANSWER_NOT_NOW);
		else sheetAnswered(Choice::No, crashAllowed() == 1, false);
		r = 0;
		return true;
	};
	p.animating = [] { return g_sheet && askAnimating(g_sheet->ask); };
	p.gone = [] {
		// Its circuit window went (and took this with it).
		g_sheetGone = g_sheet;
		g_sheet = nullptr;
	};
	const RECT r = centeredOn(over->window(), (int)kSheetW, (int)sheetHeight(reask));
	p.create(over->window(), r.right - r.left, r.bottom - r.top, r.left, r.top);
	if (reask) {
		SetWindowTextW(p.hwnd, W(CL_STATS_ASK_TITLE).c_str());
		a11y::setDescription(p.hwnd, std::string(CL_STATS_ASK_TITLE) + " " + CL_STATS_ASK_NOTE + " " + CL_STATS_ASK_FOOT +
		                                 " Tab or the arrow keys move between No thanks, Not now, Yes and See exactly what's sent; Enter or "
		                                 "Space chooses; Escape is Not now.");
		statsAskSay(g_sheet, false);
	}
	EnableWindow(over->window(), FALSE);
	ShowWindow(p.hwnd, SW_SHOWNORMAL);
	SetForegroundWindow(p.hwnd);
	SetFocus(p.hwnd);
}

}  // namespace

bool sheetOpen() { return g_sheet != nullptr; }
bool statsAskOpen() { return g_sheet != nullptr && g_sheet->ask.reask; }

void presentSheet(CircuitWindow* over) { openSheet(over, false); }
void presentStatsAsk(CircuitWindow* over) { openSheet(over, true); }

void closeSheet() {
	Sheet* s = g_sheet;
	if (s == nullptr) return;
	g_sheet = nullptr;
	CircuitWindow* w = windowAlive(s->window) ? s->window : nullptr;
	if (w) EnableWindow(w->window(), TRUE);
	s->panel.destroy();
	delete s;
	if (w) SetForegroundWindow(w->window());
}

namespace {
// The question showing now: the sheet, or the welcome on its page (landed).
bool showing(Ask*& a, Panel*& p) {
	if (g_sheet && g_sheet->panel.hwnd) {
		a = &g_sheet->ask;
		p = &g_sheet->panel;
		return true;
	}
	welcome::Welcome* w = welcome::g_welcome;
	if (w && w->panel.hwnd && w->pager.page == welcome::kPagePrivacy && !w->pager.sliding()) {
		a = &w->ask;
		p = &w->panel;
		return true;
	}
	return false;
}
}  // namespace

HWND askWindow() {
	Ask* a = nullptr;
	Panel* p = nullptr;
	return showing(a, p) ? p->hwnd : nullptr;
}

bool controlRect(Control c, RECT& screen) {
	Ask* a = nullptr;
	Panel* p = nullptr;
	if (!showing(a, p)) return false;
	const int i = (int)c;
	if (i < 0 || i >= kAskEnd - kAskYes || !a->drawn[i]) return false;
	const double s = dpiOf(p->hwnd) / 96.0;
	const D2D1_RECT_F& r = a->rects[i];
	POINT tl = { (LONG)std::lround(r.left * s), (LONG)std::lround(r.top * s) }, br = { (LONG)std::lround(r.right * s), (LONG)std::lround(r.bottom * s) };
	ClientToScreen(p->hwnd, &tl);
	ClientToScreen(p->hwnd, &br);
	screen = RECT{ tl.x, tl.y, br.x, br.y };
	return true;
}

int focusedControl() {
	Ask* a = nullptr;
	Panel* p = nullptr;
	if (!showing(a, p) || !a->reask || a->focus < kAskYes) return -1;
	return a->focus - kAskYes;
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
	if (!showing(a, p)) return;
	a->choosing = on;
	p->redraw();
}

}  // namespace privacy
