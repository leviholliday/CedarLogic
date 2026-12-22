// Headless check of part colours (CedarCore.h, Part colours): what's saved
// and read back (six hex digits, no '#', format version 3; v2 and v1.x too),
// a circuit without colours saving byte for byte as before, undo, paste,
// Apply to All, values that aren't colours, and the colour each canvas draws.
//   part_colors_check <cl_gatedefs.xml> <circuit.cdl>...
#if !defined(CL_HEADLESS)   // (the headless suite draws nothing)
#include "Bitmap.h"   // first (see Bitmap.h)
#endif
#include "DocumentImpl.h"
#include "guiGate.h"
#include "render/RenderStyle.h"
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using cl::render::Color;
using cl::render::RenderStyle;

static int fails = 0;
#define CHECK(c, what) do { if (c) printf("  ok   %s\n", what); else { printf("  FAIL %s\n", what); fails++; } } while (0)

static std::string save(CLDocument* d) { return cl_document_save_text(d); }
static CLDocument* openText(const std::string& t) {
	char e[512] = "";
	CLDocument* d = cl_document_open_text(t.c_str(), (long)t.size(), e, 512);
	if (d == nullptr) printf("       (%s)\n", e);
	return d;
}
static std::string readFile(const std::string& path) {
	std::ifstream f(path, std::ios::binary);
	std::stringstream s;
	s << f.rdbuf();
	return s.str();
}
static int count(const std::string& t, const std::string& what) {
	int n = 0;
	for (size_t i = 0; (i = t.find(what, i)) != std::string::npos; i += what.size()) n++;
	return n;
}
static long only(CLDocument* d) { return cl_edit_single_gate(d, 0); }
static bool isColor(CLDocument* d, long gate, int want) {   // -1: none
	double r, g, b;
	if (!cl_gate_color(d, gate, &r, &g, &b)) return want < 0;
	return want == ((int)std::lround(r * 255) << 16 | (int)std::lround(g * 255) << 8 | (int)std::lround(b * 255));
}
static int colorSelection(CLDocument* d, int rgb) {
	return cl_edit_color_selection(d, 0, rgb >= 0, (rgb >> 16 & 255) / 255.0, (rgb >> 8 & 255) / 255.0, (rgb & 255) / 255.0);
}

// A circuit with no colours saves as it did, whatever has been tried on it.
static void untouched(const char* path) {
	cl_set_settle_on_open(false);
	const std::string text = readFile(path);
	CLDocument* d = openText(text);
	if (d == nullptr) { CHECK(false, (std::string("opens: ") + path).c_str()); return; }
	if (count(text, "COLOR")) { cl_document_close(d); return; }
	const std::string before = save(d);
	bool ok = count(before, "COLOR") == 0;
	for (int p = 0; p < cl_document_page_count(d); p++) {
		double r, g, b;
		cl_edit_select_all(d, p);
		cl_edit_selection_color(d, p, &r, &g, &b);
		cl_gate_color(d, only(d), &r, &g, &b);
		const int n = cl_edit_color_selection(d, p, true, 0.2, 0.4, 0.6);
		if (n) ok = ok && save(d) != before && cl_edit_undo(d) && save(d) == before && cl_edit_redo(d);
		ok = ok && cl_edit_color_selection(d, p, false, 0, 0, 0) == n && save(d) == before;
	}
	CHECK(ok, (std::string("saves the same with no colours: ") + path).c_str());
	cl_document_close(d);
	cl_set_settle_on_open(true);
}

#if !defined(CL_HEADLESS)
// How many pixels are plainly red (a thin line's edges are mixed with the canvas).
static int redPixels(CLDocument* d, bool dark, bool sim, int style) {
	const int W = 500, H = 300;
	Bitmap m(W, H);
	m.flip(1);
	if (style >= 0) cl_document_draw_fitted(d, 0, m.ctx(), W, H, 10, 1, style);
	else {
		CLDrawOptions o = { dark, 0, 1.6, sim, false, false, 1.0, CL_INK_NEVER };
		cl_document_draw_ex(d, 0, m.ctx(), 1, -8, 6, 0.04, &o);
	}
	const std::vector<unsigned char> px = m.pixels();
#if defined(__APPLE__) || defined(_WIN32)
	const int red = 0, blue = 2;
#else
	const int red = 2, blue = 0;   // Cairo's order
#endif
	int n = 0;
	for (size_t i = 0; i + 3 < px.size(); i += 4)
		if (px[i + red] > px[i + 1] + 70 && px[i + red] > px[i + blue] + 70) n++;
	return n;
}
#endif

int main(int argc, char** argv) {
	setvbuf(stdout, nullptr, _IONBF, 0);
	if (argc < 2 || !cl_library_load(argv[1])) return 2;

	// ---- One gate, one label
	CLDocument* d = cl_document_new();
	cl_edit_add_gate(d, 0, "AA_AND2", 0, 0);
	const long and1 = only(d);
	CHECK(cl_edit_color_selection(d, 0, false, 0, 0, 0) == 0 && cl_edit_undo_count(d) == 1, "Default on an uncoloured part is no step");
	const std::string plain = save(d);
	CHECK(count(plain, "COLOR") == 0, "no colour, no COLOR");
	CHECK(cl_edit_selection_color(d, 0, nullptr, nullptr, nullptr) == CL_COLOR_DEFAULT, "the selection is Default");
	CHECK(colorSelection(d, 0xCC3300) == 1 && isColor(d, and1, 0xCC3300), "a colour");
	CHECK(colorSelection(d, 0xCC3300) == 0 && cl_edit_undo_count(d) == 2, "the same again is no step");
	CHECK(cl_document_is_edited(d), "the circuit is edited");
	const std::string one = save(d);
	CHECK(count(one, "(gparam \"COLOR\" \"CC3300\")") == 1 && count(one, "#") == count(plain, "#"), "saved as six hex digits, with no '#'");
	CHECK(count(one, "(version 3)") == 1, "still format version 3");
	CHECK(cl_edit_undo(d) && isColor(d, and1, -1) && save(d) == plain, "undo: exactly as before");
	CHECK(cl_edit_redo(d) && save(d) == one, "redo");
	cl_edit_add_gate(d, 0, "AA_LABEL", 3, 5);
	const long label = only(d);
	colorSelection(d, 0x1F77B4);
	cl_edit_select_all(d, 0);
	CHECK(cl_edit_selection_color(d, 0, nullptr, nullptr, nullptr) == CL_COLOR_MIXED, "two colours are Mixed");
	const std::string two = save(d);
	CLDocument* r = openText(two);
	CHECK(r && save(r) == two && isColor(r, and1, 0xCC3300) && isColor(r, label, 0x1F77B4), "opened again: the same colours and text");
	cl_document_close(r);

	// ---- Paste, delete and undo
	cl_edit_select_gate(d, 0, and1);
	const std::string clip = cl_edit_copy(d, 0);
	const char* out = nullptr;
	CHECK(cl_edit_paste(d, 0, clip.c_str(), 10, 0, false, &out) && only(d) != and1 && isColor(d, only(d), 0xCC3300), "a pasted copy keeps it");
	cl_edit_undo(d);
	CHECK(save(d) == two, "undoing the paste");
	cl_edit_select_all(d, 0);
	cl_edit_delete(d, 0);
	cl_edit_undo(d);
	CHECK(count(save(d), "COLOR") == 2, "delete and undo bring the colours back");

	// ---- Several at once, and every part of a type
	cl_edit_add_gate(d, 0, "AA_AND2", 0, -6);
	const long and2 = only(d);
	cl_edit_add_gate(d, 0, "AA_AND3", 6, -6);
	const long and3 = only(d);
	int steps = cl_edit_undo_count(d);
	CHECK(cl_document_count_same_type(d, 0, and1) == 2, "two AND 2-inputs");
	CHECK(cl_edit_color_same_type(d, 0, and1, true, 0, 0.5, 0) == 2 && isColor(d, and1, 0x008000) && isColor(d, and2, 0x008000) &&
	      isColor(d, and3, -1) && isColor(d, label, 0x1F77B4), "Apply to All: that type only");
	CHECK(cl_edit_undo_count(d) == steps + 1, "in one step");
	cl_edit_undo(d);
	CHECK(isColor(d, and1, 0xCC3300) && isColor(d, and2, -1), "undone in one, each back to its own");
	cl_edit_select_all(d, 0);
	steps = cl_edit_undo_count(d);
	CHECK(colorSelection(d, 0x112233) == 4 && cl_edit_undo_count(d) == steps + 1 &&
	      cl_edit_selection_color(d, 0, nullptr, nullptr, nullptr) == CL_COLOR_OWN, "a whole selection in one step");
	long ids[2] = { -1, -1 };
	CHECK(cl_edit_selected_gates(d, 0, ids, 2) == 4 && ids[0] == and1, "the selected parts' ids");
	CHECK(colorSelection(d, -1) == 4 && count(save(d), "COLOR") == 0, "Default takes them off");
	cl_document_close(d);

	// ---- The older formats, as files (never a '#', which 2.3.8 can't read)
	d = openText(two);
	for (int format = 1; format <= 2; format++) {
		const std::string path = "part-colors-check.tmp.cdl";
		char e[512] = "";
		// First one with a '#' in it (a file from elsewhere): left out.
		std::string hash = two;
		hash.replace(hash.find("\"CC3300\""), 8, "\"#CC3300\"");
		CLDocument* h = openText(hash);
		CHECK(h && cl_document_export_legacy(h, path.c_str(), format, e, 512) >= 0 && count(readFile(path), "COLOR") == 1, "an older format leaves out a colour with a '#'");
		cl_document_close(h);
		const bool wrote = cl_document_export_legacy(d, path.c_str(), format, e, 512) >= 0;
		const std::string xml = readFile(path);
		remove(path.c_str());
		CHECK(wrote && count(xml, "<gparam>COLOR CC3300</gparam>") == 1 && count(xml, "COLOR #") == 0, format == 1 ? "exported as v1.x: COLOR CC3300" : "exported as v2: COLOR CC3300");
		CLDocument* x = openText(xml);
		CHECK(x && count(save(x), "\"COLOR\"") == 2, "and read back");
		cl_document_close(x);
	}
	cl_document_close(d);

	// ---- Values that aren't colours: kept as they are, not drawn
	for (const char* odd : { "#CC3300", "", "red", "CC33001", "not a colour; <b>" }) {
		std::string t = one;
		t.replace(t.find("\"CC3300\""), 8, std::string("\"") + odd + "\"");
		d = openText(t);
		const std::string kept = d ? save(d) : "";
		CHECK(d && isColor(d, and1, -1) && count(kept, "\"COLOR\"") == 1, (std::string("not a colour, but kept: \"") + odd + "\"").c_str());
		if (!*odd) { cl_document_close(d); continue; }
		cl_edit_select_gate(d, 0, and1);
		CHECK(cl_edit_color_selection(d, 0, false, 0, 0, 0) == 1 && count(save(d), "COLOR") == 0 && cl_edit_undo(d) && save(d) == kept, "Default takes it off, Undo brings it back");
		cl_document_close(d);
	}

	// ---- The colour drawn
	const RenderStyle light = RenderStyle::screen(false), dark = RenderStyle::screen(true), print = RenderStyle::print();
	RenderStyle sim = dark;
	sim.simView = true;
	auto same = [](const Color& a, const Color& b) { return a.r == b.r && a.g == b.g && a.b == b.b; };
	bool clear = true, exact = true, black = true;
	for (int rr = 0; rr <= 255; rr += 51)
		for (int g = 0; g <= 255; g += 51)
			for (int b = 0; b <= 255; b += 51) {
				const Color c(rr / 255.0f, g / 255.0f, b / 255.0f);
				for (const RenderStyle* s : { &light, &dark, (const RenderStyle*)&sim })
					clear = clear && RenderStyle::contrast(s->partColor(c), s->background()) >= 3.0f;
				black = black && same(print.partColor(c), Color(0, 0, 0));
			}
	CHECK(clear, "every colour can be seen on every canvas");
	CHECK(black, "Black & White and printing: always black");
	for (int i = 0; i < cl_part_color_count(); i++) {
		double x, y, z;
		cl_part_color(i, &x, &y, &z);
		const Color c((float)x, (float)y, (float)z);
		for (const RenderStyle* s : { &light, &dark, (const RenderStyle*)&sim }) exact = exact && same(s->partColor(c), c);
	}
	CHECK(exact, "the ready-made colours are drawn as they are");
#if !defined(CL_HEADLESS)
	d = openText(one);
	CHECK(redPixels(d, false, false, -1) > 20, "drawn on the light canvas");
	CHECK(redPixels(d, true, false, -1) > 20, "on the dark one");
	CHECK(redPixels(d, true, true, -1) > 20, "in Simulation View");
	CHECK(redPixels(d, false, false, CL_STYLE_PRINT) == 0, "not on paper");
	cl_edit_select_gate(d, 0, and1);
	colorSelection(d, -1);
	CHECK(redPixels(d, false, false, -1) == 0, "and gone with Default");
	cl_document_close(d);
#endif

	for (int i = 2; i < argc; i++) untouched(argv[i]);
	printf(fails ? "%d FAILED\n" : "PASS\n", fails);
	return fails ? 1 : 0;
}
