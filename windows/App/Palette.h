// The gate palette down the window's side -- a search box, the library's
// categories, each gate drawn as a tile (the engine draws it) -- and the
// minimap under it. Click a tile and the gate follows the pointer onto the
// canvas until a click drops it; or drag it there in one motion, and it's
// put down where the button comes up.

#ifndef CL_WINDOWS_PALETTE_H
#define CL_WINDOWS_PALETTE_H

#include "App.h"
#include <string>
#include <vector>

class CircuitWindow;
class MiniMap;

class CategoryButton;
class PartsNote;

class GatePalette {
public:
	GatePalette(CircuitWindow* window, HWND parent);
	~GatePalette();
	HWND widget() const { return host; }
	MiniMap* miniMap() const { return map; }
	void showCategory(int index);
	// Whether the list has a library category at `index` (Shift+1...0 go to
	// those, as on the Mac: never My Parts, nothing past the last).
	bool hasLibraryCategory(int index) const {
		return index >= 0 && index < (int)categories.size() && categories[(size_t)index].library;
	}
	void focusSearch();
	void themeChanged();
	void dpiChanged();
	// My Parts gained or lost one.
	void partsChanged();
	// The sort or the categories' order changed (View > Side Panel): the
	// categories made again, the same one shown.
	void reload();
	// The library category it shows ("" for My Parts, or while searching):
	// the one View > Side Panel's Move Category Up and Down move.
	std::string shownLibraryCategory() const;
	// View > Side Panel's items, from a right-click on the category button,
	// the gates' background or one of the library's gates.
	void sideMenu(POINT screen);
	// For --side-panel-check: the categories as the menu lists them, the
	// one shown, the gates shown (their library names, in order), and the
	// search box.
	std::vector<std::string> categoryTitles() const;
	int shownCategory() const { return category; }
	std::vector<std::string> shownGates() const;
	void setSearch(const std::string& text);
	// NAND only's note over the panel: shown, and the middle of its Show
	// All Parts link (in the note's window) for a click.
	bool noteShown() const;
	bool showAllPartsPoint(POINT& at) const;
	HWND noteWidget() const;
	// The keyboard in the panel: Tab and Shift+Tab go between the search
	// box and Show All Parts (while the note's there); Escape from Show All
	// Parts goes back to the canvas.
	void focusNext(bool fromSearch);
	void focusCanvas();

	// For the category button.
	std::string categoryTitle() const;
	void chooseCategory(POINT screen);
	// For --click-test: the gates' window, and the first gate's middle in it.
	HWND tilesWidget() const { return tiles; }
	bool firstTilePoint(POINT& at) const;

private:
	struct Gate { std::string name, caption; };
	struct Category { std::string title; std::vector<Gate> gates; bool library = true; };

	CircuitWindow* win;
	HWND host = nullptr, search = nullptr, tiles = nullptr;
	CategoryButton* picker = nullptr;
	PartsNote* note = nullptr;    // NAND only (or NOR only) is on
	int noteSpace = 0;            // pixels it takes at the top (with the gap under it)
	std::string picked;           // the category last chosen, shown again once NAND only lists it
	MiniMap* map = nullptr;
	WindowSurface surface;
	HBRUSH fieldBrush = nullptr;
	std::vector<Category> categories;
	int category = 0;
	std::vector<Gate> shown;
	float scrollY = 0;            // points
	int hover = -1, pressed = -1;
	bool dragging = false, scrollDrag = false, scrollHot = false;
	bool placed = false;          // the dragged gate is on the canvas, following the pointer
	bool refused = false;         // ... or the canvas can't be changed (said once)
	bool releasing = false;       // letting go of the pointer on the release
	float scrollGrab = 0;
	POINT pressAt{};

	void fill();
	void loadCategories();
	void layout();
	RECT searchFrame() const;     // the search field's rounded box (host pixels)
	void layoutTiles(int& columns, float& tileW, float& tileH) const;
	float contentHeight() const;
	float viewHeight() const;
	void clampScroll();
	D2D1_RECT_F scrollThumb() const;
	int tileAt(float x, float y) const;
	void paintTiles();
	void paintHost(HDC dc);
	void dragTo();
	void drop();

	static LRESULT CALLBACK searchProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
	LRESULT hostMessage(UINT msg, WPARAM wp, LPARAM lp);
	LRESULT tilesMessage(UINT msg, WPARAM wp, LPARAM lp);
	static LRESULT CALLBACK hostProc(HWND, UINT, WPARAM, LPARAM);
	static LRESULT CALLBACK tilesProc(HWND, UINT, WPARAM, LPARAM);
	friend void registerPaletteClasses();
};

// The whole page small, with the part the canvas shows outlined. Click or
// drag to go there.
class MiniMap {
public:
	MiniMap(CircuitWindow* window, HWND parent);
	~MiniMap();
	HWND widget() const { return hwnd; }
	void queueDraw();
	void themeChanged() { cacheKey.clear(); queueDraw(); }

private:
	CircuitWindow* win;
	HWND hwnd = nullptr;
	WindowSurface surface;
	ID2D1BitmapRenderTarget* cache = nullptr;
	std::string cacheKey;
	bool dragging = false;

	bool fit(double w, double h, double& left, double& bottom, double& right, double& top, double& upp) const;
	void paint();
	void goTo(double vx, double vy);
	LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
	static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
	friend void registerPaletteClasses();
};

void registerPaletteClasses();

// The side panel's options (View > Side Panel, Settings > Appearance), kept
// in the settings (Prefs' paletteSort, paletteCategories, paletteRight,
// paletteParts) and
// applied to every window at once.
namespace sidepanel {
// The library's categories (cl_library_category's indices), in the order
// the panel lists them.
std::vector<int> order();
// The titles of those the panel lists (the ones with gates; not My Parts), in that order.
std::vector<std::string> titles();
bool isDefaultOrder();
// A category moved `by` places (-1 up, 1 down) in the list: whether it can
// be, and doing it (saved).
bool canMove(const std::string& title, int by);
void move(const std::string& title, int by);
void resetOrder();
void setSort(int sort);       // CL_PALETTE_SORT_*
// Which parts the panel offers (CL_PALETTE_PARTS_*: every one, NAND only,
// NOR only), and whether a library gate is offered now (Add a Gate follows
// it). Your own parts are always offered.
void setParts(int parts);
bool offered(const std::string& libGateName);
void setRight(bool right);
// Every window's panel made again (after any of the above).
void changed();
// View > Side Panel's items, appended to `menu` (the menu bar's submenu,
// and the panel's right-click menus).
void addItems(HMENU menu);
}  // namespace sidepanel

#endif  // CL_WINDOWS_PALETTE_H
