// The side panel's gates, as the Mac app's (CLSidePanel): a category menu
// over tiles on the canvas's own colour, sized by Settings > Appearance >
// Gate size. Drag a tile out and the gate is on the canvas at once,
// following the pointer until you let go (it slides out from under the panel
// as it's pulled across the edge); click one and it follows the pointer
// until you click. A search finds any gate by name. My Parts are the last
// category; right-click one to rename or delete it.
//
// View > Side Panel (and a right-click on the category button, the tiles'
// background or a library tile): the library's gates sorted by name or by
// number of inputs, the categories in an order of your own, and the panel on
// the window's right. Preferences (prefs().paletteSort,
// paletteCategoryOrder, panelRight), never in a circuit; every window takes
// a change at once. My Parts keep the order you saved them in and stay last;
// a search lists what it finds in the library's order.
//
// Parts (View > Side Panel > NAND Only, NOR Only; prefs().paletteParts):
// only the 2-, 3- and 4-input NAND (or NOR), the switches, clock, pulse,
// LED and label (cl_library_palette_gates), and My Parts, for building
// the rest from one gate. Categories left empty leave the menu; a note at
// the panel's top says it's on, with Show All Parts to turn it off. The
// search and Add a Gate follow it. Circuits are never changed.

#ifndef CL_LINUX_PALETTE_H
#define CL_LINUX_PALETTE_H

#include "Anim.h"
#include "App.h"
#include <map>
#include <string>
#include <vector>

class CircuitWindow;
class Canvas;
class CategoryButton;
class TileGrid;
class PartsNote;

class GatePalette {
public:
	explicit GatePalette(CircuitWindow* window);
	~GatePalette();
	GtkWidget* widget() const { return root; }
	void showCategory(int index);
	// Whether the list has a library category at `index` (Shift+1...0 go to
	// those, as on the Mac: never My Parts, nothing past the last).
	bool hasLibraryCategory(int index) const { return index >= 0 && index < (int)categories.size() - 1; }
	void focusSearch();
	void themeChanged();
	void partsChanged();   // My Parts changed

	// For the category button and the tiles.
	struct Gate { std::string name, caption; };
	struct Category { std::string title; std::vector<Gate> gates; };
	// The sort or the categories' order changed: the same category stays shown.
	void reload();
	// The shown category one place up (-1) or down (1) in the menu: false
	// when it can't (first or last, My Parts, a search).
	bool canMoveCategory(int delta) const;
	bool moveCategory(int delta);
	// For the check: the category menu's titles in order (My Parts last), the
	// one shown, and a tile's middle in the tiles' widget.
	std::vector<std::string> menuTitles() const;
	int shownIndex() const { return category; }
	GtkWidget* tilesWidget() const;
	GtkWidget* pickerWidget() const;
	bool tileCentre(int i, double& x, double& y) const;
	void setSearch(const std::string& text);
	// The note over the panel while NAND only (or NOR only) is on: whether
	// it shows, its widget, and the middle of its Show All Parts link in it.
	bool noteShown() const;
	GtkWidget* noteWidget() const;
	bool noteLinkCentre(double& x, double& y) const;
	std::string categoryTitle() const;
	void chooseCategory(GtkWidget* from, GdkEvent* e);
	const std::vector<Gate>& shownGates() const { return shown; }
	bool showingParts() const;
	CircuitWindow* window() const { return win; }

private:
	CircuitWindow* win;
	GtkWidget* root;
	GtkWidget* search;
	CategoryButton* picker = nullptr;
	TileGrid* tiles = nullptr;
	PartsNote* note = nullptr;
	std::vector<Category> categories;   // in the panel's order, My Parts last
	std::vector<Gate> everyGate;        // for a search: the library's order, then My Parts
	int category = 0;
	std::string picked;                 // the library category last chosen, shown again once Parts lists it
	std::vector<Gate> shown;

	void loadCategories();
	void fill();
	static void searchChangedCb(GtkSearchEntry*, gpointer);
};

// The side panel's options, for every window (View > Side Panel, Settings).
namespace sidepanel {
// The library's categories that have gates, by title, in the panel's order
// (without My Parts); and in the library's own.
std::vector<std::string> titles();
std::vector<std::string> libraryTitles();
bool orderIsDefault();
void setSort(int sort);           // CL_PALETTE_SORT_*
void setRight(bool right);
void setParts(int parts);         // CL_PALETTE_PARTS_*
// Whether Parts offers a library gate (Add a Gate's list; always, with every part).
bool offered(const std::string& gate);
// A category one place up (-1) or down (1); false if it's at that end, or
// while Parts isn't every part (most categories are hidden then).
bool moveCategory(const std::string& title, int delta);
void resetOrder();
// The View > Side Panel items (win. actions), into `menu`.
void fillMenu(GMenu* menu);
// The same as a menu at the pointer (a right-click on the panel).
void popup(CircuitWindow* w, GtkWidget* from, GdkEvent* e);
// --side-panel-check (SidePanelCheck.cpp): exits with the result.
void startCheck();
// --nand-only-check (NandOnlyCheck.cpp): Parts, the same way.
void startNandOnlyCheck();
}

#endif  // CL_LINUX_PALETTE_H
