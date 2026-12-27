// The gate library for the native palette: categories and gates in the order
// the wx palette shows them (the library maps, which sort by name), and a gate
// type drawn into a tile, the way gateImage renders the wx palette's tiles.

#include "CedarCore.h"
#include "NativeScene.h"
#include "GUICircuit.h"
#include "GateLibrary.h"
#include "guiGate.h"
#include "render/RenderStyle.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "ApiGuard.h"

namespace {

const std::map<std::string, LibraryGate>* category(int index) {
	auto& libs = gateLibrary().libraries;
	if (index < 0 || index >= (int)libs.size()) return nullptr;
	auto it = libs.begin();
	std::advance(it, index);
	return &it->second;
}

// One scratch circuit to build sample gates in; each type is made once.
guiGate* sample(const std::string& name) {
	static GUICircuit scratch;
	static std::map<std::string, unsigned long> made;
	auto it = made.find(name);
	if (it != made.end()) return scratch.getGate(it->second);
	guiGate* g = scratch.createGate(name, -1, true);
	if (g == nullptr) return nullptr;
	g->setGLcoords(0, 0);
	made[name] = g->getID();
	return g;
}

std::string scratchText;

std::string categoryTitle(const std::string& name) {
	const size_t dash = name.find(" - ");
	return dash == std::string::npos ? name : name.substr(dash + 3);
}

int inputPins(const LibraryGate& g) {
	int n = 0;
	for (const lgHotspot& h : g.hotspots)
		if (h.isInput) n++;
	return n;
}

// Case is ignored, and a run of digits is one number.
int naturalCompare(const char* a, const char* b) {
	while (*a && *b) {
		const unsigned char ca = (unsigned char)*a, cb = (unsigned char)*b;
		if (ca >= '0' && ca <= '9' && cb >= '0' && cb <= '9') {
			while (*a == '0' && a[1] >= '0' && a[1] <= '9') a++;
			while (*b == '0' && b[1] >= '0' && b[1] <= '9') b++;
			const char *ea = a, *eb = b;
			while (*ea >= '0' && *ea <= '9') ea++;
			while (*eb >= '0' && *eb <= '9') eb++;
			if (ea - a != eb - b) return (ea - a) < (eb - b) ? -1 : 1;
			for (; a < ea; a++, b++)
				if (*a != *b) return *a < *b ? -1 : 1;
			continue;
		}
		const int la = std::tolower(ca), lb = std::tolower(cb);
		if (la != lb) return la < lb ? -1 : 1;
		a++;
		b++;
	}
	if (*a) return 1;
	if (*b) return -1;
	return 0;
}

}  // namespace

extern "C" {

int cl_library_category_count(void) try { return (int)gateLibrary().libraries.size(); } CL_API_CATCH

const char* cl_library_category(int index) try {
	auto& libs = gateLibrary().libraries;
	if (index < 0 || index >= (int)libs.size()) return "";
	auto it = libs.begin();
	std::advance(it, index);
	return it->first.c_str();
} CL_API_CATCH

int cl_library_gate_count(int index) try {
	const auto* c = category(index);
	return c ? (int)c->size() : 0;
} CL_API_CATCH

const char* cl_library_gate(int index, int gate) try {
	const auto* c = category(index);
	if (c == nullptr || gate < 0 || gate >= (int)c->size()) return "";
	auto it = c->begin();
	std::advance(it, gate);
	return it->first.c_str();
} CL_API_CATCH

const char* cl_library_gate_caption(const char* name) try {
	scratchText.clear();
	if (name == nullptr) return "";
	LibraryGate lg;
	if (gateLibrary().libParser.getGate(name, lg)) scratchText = lg.caption.empty() ? lg.gateName : lg.caption;
	return scratchText.c_str();
} CL_API_CATCH

const char* cl_library_category_title(int index) try {
	scratchText = categoryTitle(cl_library_category(index));
	return scratchText.c_str();
} CL_API_CATCH

int cl_library_gate_inputs(const char* name) try {
	if (name == nullptr) return 0;
	LibraryGate lg;
	return gateLibrary().libParser.getGate(name, lg) ? inputPins(lg) : 0;
} CL_API_CATCH

int cl_library_compare_names(const char* a, const char* b) try {
	return naturalCompare(a ? a : "", b ? b : "");
} CL_API_CATCH

int cl_library_gate_order(int index, int sort, int* out, int capacity) try {
	const auto* c = category(index);
	if (c == nullptr) return 0;
	struct Item { int index; std::string caption; int inputs; };
	std::vector<Item> items;
	int i = 0;
	for (const auto& kv : *c) {
		const LibraryGate& g = kv.second;
		items.push_back({ i++, g.caption.empty() ? g.gateName : g.caption, inputPins(g) });
	}
	if (sort == CL_PALETTE_SORT_NAME)
		std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
			return naturalCompare(a.caption.c_str(), b.caption.c_str()) < 0;
		});
	else if (sort == CL_PALETTE_SORT_INPUTS)
		std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.inputs < b.inputs; });
	const int n = (int)items.size();
	for (int k = 0; k < n && out != nullptr && k < capacity; k++) out[k] = items[k].index;
	return n;
} CL_API_CATCH

int cl_library_category_order(const char* saved, int* out, int capacity) try {
	const int n = cl_library_category_count();
	std::vector<std::string> titles;
	for (int c = 0; c < n; c++) titles.push_back(categoryTitle(cl_library_category(c)));
	std::vector<int> order;
	std::vector<bool> used(n, false);
	std::istringstream lines(saved ? saved : "");
	std::string line;
	while (std::getline(lines, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		for (int c = 0; c < n; c++)
			if (!used[c] && titles[c] == line) {
				used[c] = true;
				order.push_back(c);
				break;
			}
	}
	for (int c = 0; c < n; c++)
		if (!used[c]) order.push_back(c);
	for (int k = 0; k < n && out != nullptr && k < capacity; k++) out[k] = order[k];
	return n;
} CL_API_CATCH

bool cl_library_gate_offered(const char* name, int parts) try {
	if (parts != CL_PALETTE_PARTS_NAND && parts != CL_PALETTE_PARTS_NOR) return true;
	if (name == nullptr) return false;
	// The one gate to build from, with 2, 3 or 4 inputs (the textbook's
	// NAND-NAND and NOR-NOR forms need the wider ones)...
	static const char* const nand[] = { "BA_NAND2", "BA_NAND3", "BA_NAND4" };
	static const char* const nor[] = { "BE_NOR2", "BE_NOR3", "BE_NOR4" };
	// ...and what you test a build with.
	static const char* const tools[] = { "AA_TOGGLE", "BB_CLOCK", "CC_PULSE", "GA_LED", "AA_LABEL" };
	const std::string n = name;
	for (const char* g : (parts == CL_PALETTE_PARTS_NAND ? nand : nor))
		if (n == g) return true;
	for (const char* g : tools)
		if (n == g) return true;
	return false;
} CL_API_CATCH

int cl_library_palette_gates(int index, int sort, int parts, int* out, int capacity) try {
	const int all = cl_library_gate_order(index, sort, nullptr, 0);
	std::vector<int> order(all);
	if (all > 0) cl_library_gate_order(index, sort, order.data(), all);
	int n = 0;
	for (int g : order) {
		if (!cl_library_gate_offered(cl_library_gate(index, g), parts)) continue;
		if (out != nullptr && n < capacity) out[n] = g;
		n++;
	}
	return n;
} CL_API_CATCH

void cl_library_draw_gate(const char* name, CLContext ctx, double width, double height,
                          double backingScale, bool dark) try {
	if (name == nullptr || ctx == nullptr || width <= 0 || height <= 0) return;
	guiGate* g = sample(name);
	if (g == nullptr) return;
	klsBBox box = g->getModelDrawBBox();
	if (box.empty()) return;
	// Fit the gate with a little padding, as gateImage does.
	const double pad = 0.5;
	const double w = box.getRight() - box.getLeft() + 2 * pad, h = box.getTop() - box.getBottom() + 2 * pad;
	const double scalePts = std::min(width / w, height / h);
	const double cx = (box.getLeft() + box.getRight()) / 2, cy = (box.getBottom() + box.getTop()) / 2;
	cl::native::DevicePixels device(ctx, backingScale);
	const float s = (float)(scalePts * backingScale);
	cl::render::Transform t;
	t.a = s; t.d = -s;
	t.e = (float)(width * backingScale / 2 - cx * s);
	t.f = (float)(height * backingScale / 2 + cy * s);
	cl::native::PlatformScene scene(ctx);
	scene.setViewport(t);
	g->drawToScene(scene, cl::render::RenderStyle::thumbnail(dark));
} CL_API_CATCH_VOID

}  // extern "C"
