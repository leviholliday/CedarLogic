// Pieces of a window that slide, as pictures (see Slide.h).

#include "Slide.h"

#include <algorithm>

namespace slide {

namespace {

const wchar_t* kClass = L"CedarLogicSlide";

LRESULT CALLBACK pieceProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
	switch (msg) {
	case WM_NCHITTEST: return HTTRANSPARENT;
	case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
	case WM_ERASEBKGND: return 1;
	}
	return DefWindowProcW(h, msg, wp, lp);
}

void registerClass() {
	static bool done = false;
	if (done) return;
	done = true;
	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof wc;
	wc.lpfnWndProc = pieceProc;
	wc.hInstance = appInstance();
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.lpszClassName = kClass;
	RegisterClassExW(&wc);
}

}  // namespace

Pictures::Pictures(HWND w, bool fromScreen) : owner(w) {
	if (w == nullptr || !IsWindowVisible(w)) return;
	root = GetAncestor(w, GA_ROOT);
	if (root == nullptr || IsIconic(root)) return;
	RECT client;
	GetClientRect(w, &client);
	width = client.right;
	height = client.bottom;
	if (width < 2 || height < 2) return;
	HDC screen = GetDC(nullptr);
	HDC mem = CreateCompatibleDC(screen);
	HBITMAP bmp = CreateCompatibleBitmap(screen, width, height);
	HGDIOBJ was = mem && bmp ? SelectObject(mem, bmp) : nullptr;
	bool copied = false;
	if (was) {
		// The window as it's drawn (whatever is over it on the screen left
		// out, and the parts off the screen in): the whole window, then its
		// client area out of that.
		RECT wr;
		GetWindowRect(root, &wr);
		POINT origin = { 0, 0 };
		ClientToScreen(w, &origin);
		const int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
		HDC full = fromScreen ? nullptr : CreateCompatibleDC(screen);
		HBITMAP fullBmp = fromScreen ? nullptr : CreateCompatibleBitmap(screen, std::max(1, ww), std::max(1, wh));
		if (full && fullBmp) {
			HGDIOBJ fo = SelectObject(full, fullBmp);
			if (PrintWindow(root, full, PW_RENDERFULLCONTENT))
				copied = BitBlt(mem, 0, 0, width, height, full, origin.x - wr.left, origin.y - wr.top, SRCCOPY) != FALSE;
			SelectObject(full, fo);
		}
		if (fullBmp) DeleteObject(fullBmp);
		if (full) DeleteDC(full);
		// Else from the screen, as the cross-fade's picture.
		if (!copied) copied = BitBlt(mem, 0, 0, width, height, screen, origin.x, origin.y, SRCCOPY | CAPTUREBLT) != FALSE;
	}
	ReleaseDC(nullptr, screen);
	if (!copied) {
		if (was) SelectObject(mem, was);
		if (bmp) DeleteObject(bmp);
		if (mem) DeleteDC(mem);
		return;
	}
	dc = mem;
	bitmap = bmp;
	old = was;
	registerClass();
}

Pictures::~Pictures() {
	for (Piece& p : pieces) {
		if (p.h) DestroyWindow(p.h);
		if (p.own) {
			SelectObject(p.own, p.ownOld);
			DeleteDC(p.own);
		}
		if (p.ownBitmap) DeleteObject(p.ownBitmap);
	}
	if (dc) {
		SelectObject(dc, old);
		DeleteDC(dc);
	}
	if (bitmap) DeleteObject(bitmap);
}

int Pictures::add(const RECT& src) {
	Piece p;
	p.src = src;
	if (dc) {
		p.h = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kClass, L"", WS_POPUP, 0, 0, 1, 1, root,
		                      nullptr, appInstance(), nullptr);
	}
	pieces.push_back(p);
	return (int)pieces.size() - 1;
}

int Pictures::addSolid(const RECT& at, COLORREF color) {
	const int i = add(at);
	if (dc == nullptr) return i;
	Piece& p = pieces[i];
	const RECT all = { 0, 0, std::max(1L, at.right - at.left), std::max(1L, at.bottom - at.top) };
	p.own = CreateCompatibleDC(dc);
	p.ownBitmap = CreateCompatibleBitmap(dc, all.right, all.bottom);
	p.ownOld = SelectObject(p.own, p.ownBitmap);
	HBRUSH b = CreateSolidBrush(color);
	FillRect(p.own, &all, b);
	DeleteObject(b);
	return i;
}

void Pictures::hide(int i) {
	if (i < 0 || i >= (int)pieces.size()) return;
	Piece& p = pieces[i];
	if (p.h && p.shown) ShowWindow(p.h, SW_HIDE);
	p.shown = false;
}

void Pictures::place(int i, int dx, int dy, const RECT* clip, BYTE alpha) {
	if (i < 0 || i >= (int)pieces.size() || dc == nullptr) return;
	Piece& p = pieces[i];
	if (p.h == nullptr) return;
	// Where it is now, cut to the clip, the client area and the copy.
	RECT at = p.src;
	OffsetRect(&at, dx, dy);
	RECT bounds;
	GetClientRect(owner, &bounds);
	if (clip) IntersectRect(&bounds, &bounds, clip);
	RECT shown;
	if (alpha == 0 || !IntersectRect(&shown, &at, &bounds)) { hide(i); return; }
	// The part of the copy that shows there.
	POINT from = { shown.left - dx, shown.top - dy };
	if (from.x < 0 || from.y < 0) { hide(i); return; }
	shown.right = std::min<LONG>(shown.right, shown.left + (width - from.x));
	shown.bottom = std::min<LONG>(shown.bottom, shown.top + (height - from.y));
	if (shown.right <= shown.left || shown.bottom <= shown.top) { hide(i); return; }
	if (p.own) {   // its picture is only itself
		from.x -= p.src.left;
		from.y -= p.src.top;
	}
	POINT screen = { shown.left, shown.top };
	ClientToScreen(owner, &screen);
	SIZE size = { shown.right - shown.left, shown.bottom - shown.top };
	BLENDFUNCTION blend = { AC_SRC_OVER, 0, alpha, 0 };
	UpdateLayeredWindow(p.h, nullptr, &screen, &size, p.own ? p.own : dc, &from, 0, &blend, ULW_ALPHA);
	if (!p.shown) {
		// Over the window (it belongs to it, so it stays just above it).
		SetWindowPos(p.h, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
		p.shown = true;
	}
}

}  // namespace slide
