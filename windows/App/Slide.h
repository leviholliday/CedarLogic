// Pieces of a window that slide, as pictures (focus mode's toolbar and side
// panel, the Mac's .move transitions).
//
// Laying out and drawing the whole window a frame at a time stutters, so a
// slide works by picture instead: the window is copied once, laid out once
// in its new shape underneath, and parts of the copy are moved over it in
// layered windows (as Fade.h's cross-fade lays its picture) until they're
// out of the way, or in their places. Only the pictures move; nothing under
// them is laid out again until the end.
//
// The pictures let the pointer through and never take the keyboard.

#ifndef CL_WINDOWS_SLIDE_H
#define CL_WINDOWS_SLIDE_H

#include "App.h"

#include <vector>

namespace slide {

class Pictures {
public:
	// A copy of `w`'s client area as it's drawn now (null-safe: ok() says
	// whether it worked).
	// `fromScreen`: copied off the screen (quick, and just what's seen: for
	// holding still what's there), not drawn by the window.
	explicit Pictures(HWND w, bool fromScreen = false);
	~Pictures();
	Pictures(const Pictures&) = delete;
	Pictures& operator=(const Pictures&) = delete;
	bool ok() const { return dc != nullptr; }

	// A piece: `src` of the copy (client pixels). Not on the screen until
	// it's placed.
	int add(const RECT& src);
	// A piece of one colour, its own place `at`.
	int addSolid(const RECT& at, COLORREF color);
	// Piece `i` with its top-left at its own place moved by (dx, dy), only
	// the part inside `clip` (client pixels; null: the client area) -- the
	// window's client area always. Alpha 255: opaque.
	void place(int i, int dx, int dy, const RECT* clip = nullptr, BYTE alpha = 255);
	// Off the screen (kept for placing again).
	void hide(int i);
	int count() const { return (int)pieces.size(); }

private:
	struct Piece {
		RECT src{};
		HWND h = nullptr;
		HDC own = nullptr;   // a solid piece's
		HBITMAP ownBitmap = nullptr;
		HGDIOBJ ownOld = nullptr;
		bool shown = false;
	};
	HWND owner = nullptr, root = nullptr;
	HDC dc = nullptr;
	HBITMAP bitmap = nullptr;
	HGDIOBJ old = nullptr;
	int width = 0, height = 0;
	std::vector<Piece> pieces;
};

}  // namespace slide

#endif  // CL_WINDOWS_SLIDE_H
