// Wire colours (CedarCore.h, "Wire colours"): what they change and, mostly,
// what they mustn't.
//   signal_colors_check <cl_gatedefs.xml> [file.cdl ...]
// Draws into a recorder instead of a screen, so it runs the same everywhere:
// - the classic colours are what they always were, light, dark and in
//   Simulation View, with each Low wires choice;
// - your own colours reach every wire, dot, switch, light and display, in all three,
//   and nothing else: outlines, labels and selections keep theirs, even when a
//   colour of yours is the same as one of them;
// - black and white, thumbnails and cl_document_draw_classic never use them;
// - saving, sharing and copying a circuit gives the same bytes with them on;
// - the colour-blind-friendly set stays apart in every kind of vision, and
//   clear of every canvas.
#include "CedarCore.h"
#include "ColorVision.h"
#include "DocumentImpl.h"
#include "guiWire.h"
#include "render/RenderStyle.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using cl::render::Color;
using cl::render::RenderStyle;
using cl::render::Scene;
using cl::render::Signal;
using cl::render::signalColors;
using cl::render::Stroke;
using cl::render::Transform;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
	printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	if (!ok) failures++;
}

// What was asked to be drawn, in order.
struct Recorder : Scene {
	struct Item { Color c; float size; char kind; };
	std::vector<Item> items;
	void add(const Color& c, float size, char kind) { items.push_back({ c, size, kind }); }
	void setViewport(const Transform&) override {}
	void pushTransform(const Transform&) override {}
	void popTransform() override {}
	void lines(const cl::render::Point*, std::size_t, const Stroke& s) override { add(s.color, s.width, 'l'); }
	void polyline(const cl::render::Point*, std::size_t, const Stroke& s, bool) override { add(s.color, s.width, 'p'); }
	void fillPolygon(const cl::render::Point*, std::size_t, const Color& c) override { add(c, 0, 'f'); }
	void fillCircle(cl::render::Point, float r, const Color& c) override { add(c, r, 'o'); }
	void strokeCircle(cl::render::Point, float, const Stroke& s) override { add(s.color, s.width, 'c'); }
	void arc(cl::render::Point, float, float, float, const Stroke& s) override { add(s.color, s.width, 'a'); }
	void fillRect(cl::render::Point, cl::render::Point, const Color& c) override { add(c, 0, 'r'); }
	void text(cl::render::Point, const char*, float, const Color& c) override { add(c, 0, 't'); }
};

bool same(const Color& a, const Color& b) {
	auto close = [](float x, float y) { return std::fabs(x - y) < 0.0005f; };
	return close(a.r, b.r) && close(a.g, b.g) && close(a.b, b.b) && close(a.a, b.a);
}
Color hex(const char* h) {
	const long v = std::strtol(h, nullptr, 16);
	return Color((v >> 16 & 255) / 255.0f, (v >> 8 & 255) / 255.0f, (v & 255) / 255.0f);
}
bool drewOnly(const Recorder& r, const Color& c) {
	for (const auto& i : r.items) if (!same(i.c, c)) return false;
	return !r.items.empty();
}

// A wire of the practice circuit made to carry these states (a bus of them).
Recorder drawWire(guiWire* w, const std::vector<StateType>& states, const RenderStyle& s) {
	std::vector<IDType> ids = w->getIDs();
	const std::vector<IDType> before = ids;
	while (ids.size() < states.size()) ids.push_back(900000 + ids.size());
	w->setIDs(ids);
	w->setState(states);
	Recorder r;
	w->drawToScene(r, s);
	w->setIDs(before);
	return r;
}

const char* kMine = "112233,445566,778899,AABBCC,DDEEFF";

void wires(guiWire* w) {
	struct Case { const char* name; std::vector<StateType> states; Color light, dark, sim; Signal signal; };
	const Case cases[] = {
		{ "1", { ONE }, Color(1, 0, 0), Color(1, 0, 0), Color(0.28f, 0.93f, 1.00f), Signal::High },
		{ "0", { ZERO }, Color(0, 0, 0), Color(0.35f, 0.35f, 0.35f), Color(0.20f, 0.26f, 0.32f), Signal::Low },
		{ "Z", { HI_Z }, Color(0, 0.78f, 0), Color(0, 0.78f, 0), Color(1.00f, 0.70f, 0.22f), Signal::HiZ },
		{ "X", { UNKNOWN }, Color(0.3f, 0.3f, 1), Color(0.3f, 0.3f, 1), Color(1.00f, 0.70f, 0.22f), Signal::Unknown },
		{ "!", { CONFLICT }, Color(0, 1, 1), Color(0, 1, 1), Color(1.00f, 0.25f, 0.75f), Signal::Conflict },
	};
	RenderStyle light = RenderStyle::screen(false), dark = RenderStyle::screen(true), sim = dark;
	sim.simView = true;
	cl_set_signal_colors(nullptr);
	cl_set_low_wire_color(false, 0, 0, 0);
	for (const Case& c : cases) {
		check(drewOnly(drawWire(w, c.states, light), c.light) && drewOnly(drawWire(w, c.states, dark), c.dark) &&
		      same(drawWire(w, c.states, sim).items.back().c, c.sim), std::string("default: a wire at ") + c.name + " is drawn as it always was");
	}
	// The Low wires choice: 0 on the dark canvas, and nothing else.
	cl_set_low_wire_color(true, 0.62, 0.67, 0.76);
	const Color silver(0.62f, 0.67f, 0.76f);
	check(drewOnly(drawWire(w, { ZERO }, dark), silver) && drewOnly(drawWire(w, { ZERO }, light), Color(0, 0, 0)) &&
	      same(drawWire(w, { ZERO }, sim).items.back().c, cases[1].sim), "default: Low wires is for 0 on the dark canvas");
	check(drewOnly(drawWire(w, { ZERO, ONE }, dark), Color(0.35f + 2 / 3.0f * 0.65f, 0.35f / 3, 0.35f / 3)) &&
	      drewOnly(drawWire(w, { ZERO, ONE }, light), Color(2 / 3.0f, 0, 0)), "default: a bus is redder the more of its bits are 1");

	cl_set_signal_colors(kMine);
	for (int i = 0; i < 5; i++) {
		const Color own = signalColors().color[(int)cases[i].signal];
		const Recorder s = drawWire(w, cases[i].states, sim);
		bool glow = true;   // (a lit wire's glow: the same colour, see-through)
		for (const auto& it : s.items) glow = glow && same(Color(it.c.r, it.c.g, it.c.b), own);
		check(drewOnly(drawWire(w, cases[i].states, light), own) && drewOnly(drawWire(w, cases[i].states, dark), own) && glow && !s.items.empty(),
		      std::string("yours: a wire at ") + cases[i].name + " and its dots, light, dark and in Simulation View");
	}
	const Color lo = hex("445566"), hi = hex("112233");
	check(drewOnly(drawWire(w, { ZERO, ONE }, light), Color((lo.r + 2 * hi.r) / 3, (lo.g + 2 * hi.g) / 3, (lo.b + 2 * hi.b) / 3)),
	      "yours: a bus goes from Low's colour to High's");
	// One of them only: the rest as they were.
	cl_set_signal_colors("112233,,,,");
	check(drewOnly(drawWire(w, { ZERO }, dark), silver) && drewOnly(drawWire(w, { HI_Z }, dark), cases[2].dark) &&
	      drewOnly(drawWire(w, { ONE }, dark), hex("112233")), "one of yours leaves the others, and Low wires, as they were");
	// A selected wire's halo is the accent's, also when that's a signal's colour.
	RenderStyle picked = light;
	const Color accent = picked.accent();
	char spec[64];
	cl_signal_colors_with("", CL_SIGNAL_HIGH, accent.r, accent.g, accent.b, spec, sizeof spec);
	cl_set_signal_colors(spec);
	w->select();
	const Recorder r = drawWire(w, { ZERO }, picked);
	w->unselect();
	check(r.items.size() >= 2 && same(r.items[0].c, Color(accent.r, accent.g, accent.b, 0.30f)) && same(r.items[1].c, Color(0, 0, 0)),
	      "a selection's halo is never recoloured");
	// Paper and thumbnails.
	cl_set_signal_colors(kMine);
	RenderStyle classic = light;
	classic.signals = nullptr;
	check(drewOnly(drawWire(w, { ONE }, RenderStyle::print()), Color(0, 0, 0)) &&
	      drewOnly(drawWire(w, { ONE }, RenderStyle::thumbnail(true)), Color(0.90f, 0.90f, 0.92f)) &&
	      drewOnly(drawWire(w, { ONE }, classic), Color(1, 0, 0)), "printing, black and white, the small map and classic pictures don't use yours");
}

// Every gate of a page drawn twice: only switches' buttons, lights' squares and displays' digits
// may differ with colours of yours, in every look.
void gates(CLDocument* doc, const std::string& name) {
	int changed = 0, wrong = 0;
	for (int page = 0; page < cl_document_page_count(doc); page++)
		for (auto& ge : *doc->page(page)->getGateList()) {
			const bool shows = dynamic_cast<guiGateTOGGLE*>(ge.second) || dynamic_cast<guiGateLED*>(ge.second) || dynamic_cast<guiGateREGISTER*>(ge.second);
			for (int look = 0; look < 5; look++) {
				RenderStyle s = look == 3 ? RenderStyle::print() : look == 4 ? RenderStyle::thumbnail(true) : RenderStyle::screen(look > 0);
				s.simView = look == 2;
				Recorder a, b;
				cl_set_signal_colors(nullptr);
				ge.second->drawToScene(a, s);
				// Colours that other things here are drawn in too: the outlines'.
				cl_set_signal_colors("0D0D0D,E6E6EB,0D0D0D,E6E6EB,0D0D0D");
				ge.second->drawToScene(b, s);
				bool differs = a.items.size() != b.items.size();
				for (size_t i = 0; !differs && i < a.items.size(); i++) differs = !same(a.items[i].c, b.items[i].c);
				if (!differs) continue;
				if (shows && look < 3) changed++; else wrong++;
			}
		}
	check(wrong == 0, name + ": only switches, lights and displays changed (" + std::to_string(changed) + " drawings did)");
}

void bytes(const char* file) {
	char err[512];
	std::string out[2];
	for (int own = 0; own < 2; own++) {
		cl_set_signal_colors(own ? cl_signal_colors_colorblind() : nullptr);
		CLDocument* doc = cl_document_open(file, err, sizeof err);
		if (!doc) { check(false, std::string(file) + " opens: " + err); return; }
		for (int i = 0; i < 20; i++) cl_document_step(doc);
		// What every save writes, and what a share link and the sync hold.
		const char* saved = cl_document_save_text(doc);
		out[own] = saved ? saved : "";
		// And the text a copy puts on the clipboard.
		for (int page = 0; page < cl_document_page_count(doc); page++) {
			cl_edit_select_all(doc, page);
			const char* t = cl_edit_copy(doc, page);
			out[own] += t ? t : "";
		}
		if (own) gates(doc, file);
		cl_document_close(doc);
	}
	check(!out[0].empty() && out[0] == out[1], std::string(file) + ": saved and copied byte for byte the same with your own colours on (" +
	      std::to_string(out[0].size()) + " bytes)");
}

void preference() {
	char s[64];
	cl_set_low_wire_color(true, 0.62, 0.67, 0.76);
	cl_signal_colors_with("", CL_SIGNAL_HIZ, 1, 0.5, 0, s, sizeof s);
	check(!strcmp(s, ",,FF8000,,"), "a colour goes in its place");
	cl_signal_colors_with(s, CL_SIGNAL_HIZ, 0, 0.78, 0, s, sizeof s);
	check(!strcmp(s, ""), "the default's colour puts it back to its default");
	cl_signal_colors_with("", CL_SIGNAL_LOW, 0, 0, 0, s, sizeof s);
	check(!strcmp(s, ""), "black for Low is its default (and stays seen on the dark canvas)");
	cl_signal_colors_with("", CL_SIGNAL_LOW, 0.62, 0.67, 0.76, s, sizeof s);
	check(!strcmp(s, ""), "so is the Low wires choice");
	for (const char* bad : { "zz", "FF00,,,,", "+12345,-12345, 12345,0x1234,1234567", ",,,,,,,FF0000", "\xff\xfe" }) {
		cl_set_signal_colors(bad);
		bool any = false;
		for (bool o : signalColors().own) any = any || o;
		check(!any, "a preference that isn't colours is all defaults");
	}
	cl_set_signal_colors(nullptr);
	double r, g, b;
	check(!cl_signal_color(CL_SIGNAL_LOW, true, &r, &g, &b) && std::fabs(b - 0.76) < 1e-6, "Low shows the Low wires choice");
	check(!strcmp(cl_signal_color_name(CL_SIGNAL_LOW), "Silver") && !strcmp(cl_signal_color_name(CL_SIGNAL_HIGH), "Red"), "Help's usual names");
	cl_set_signal_colors(cl_signal_colors_colorblind());
	std::string names;
	for (int i = 0; i < CL_SIGNAL_COUNT; i++) names += std::string(i ? ", " : "") + cl_signal_color_name(i);
	check(names == "Orange, Grey, Green, Lavender, Purple", "Help's names for the colour-blind-friendly set: " + names);
	bool darkText;
	check(cl_signal_tag_color('1', &r, &g, &b, &darkText) && !darkText && !cl_signal_tag_color('b', &r, &g, &b, &darkText) &&
	      !cl_signal_tag_color(0, &r, &g, &b, &darkText), "a wire's value chip has your colour for its signal");
}

void colorBlindSet() {
	using vision::Rgb;
	cl_set_signal_colors(cl_signal_colors_colorblind());
	static const char* names[] = { "High", "Low", "Floating", "Unknown", "Conflict" };
	Rgb c[5];
	for (int i = 0; i < 5; i++) { const Color& x = signalColors().color[i]; c[i] = { x.r, x.g, x.b }; }
	RenderStyle s[3] = { RenderStyle::screen(false), RenderStyle::screen(true), RenderStyle::screen(true) };
	s[2].simView = true;
	static const char* looks[] = { "light", "dark", "Simulation View" };
	for (int l = 0; l < 3; l++) {
		const Color bg = s[l].background();
		double least = 99;
		int at = 0;
		for (int i = 0; i < 5; i++) { const double k = vision::contrast(c[i], { bg.r, bg.g, bg.b }); if (k < least) { least = k; at = i; } }
		char t[160];
		snprintf(t, sizeof t, "set: on the %s canvas every colour has 3:1 contrast (least %.2f, %s)", looks[l], least, names[at]);
		check(least >= 3, t);
	}
	for (int k = 0; k < vision::KindCount; k++) {
		double least = 999, bus = 999;
		std::string pair;
		for (int i = 0; i < 5; i++)
			for (int j = i + 1; j < 5; j++) {
				const double d = vision::difference(vision::seen(c[i], k), vision::seen(c[j], k));
				if (d < least) { least = d; pair = std::string(names[i]) + " and " + names[j]; }
			}
		// And a bus part way from Low to High, from the three it must never pass for.
		for (int n = 0; n <= 20; n++) {
			const double f = n / 20.0;
			const Rgb m = { c[1].r + (c[0].r - c[1].r) * f, c[1].g + (c[0].g - c[1].g) * f, c[1].b + (c[0].b - c[1].b) * f };
			for (int i = 2; i < 5; i++) bus = std::min(bus, vision::difference(vision::seen(m, k), vision::seen(c[i], k)));
		}
		char t[200];
		snprintf(t, sizeof t, "set: in %s, at least %.1f apart (CIEDE2000; %s), a bus's in-between colours %.1f", vision::kindName(k), least, pair.c_str(), bus);
		check(least >= 20 && bus >= 12, t);
	}
}

}  // namespace

int main(int argc, char** argv) {
	if (argc < 3) { fprintf(stderr, "usage: signal_colors_check lib.xml file.cdl...\n"); return 2; }
	// The measure itself, on two of Sharma, Wu and Dalal's test pairs.
	check(std::fabs(vision::difference({ 50, 2.6772, -79.7751 }, { 50, 0, -82.7485 }) - 2.0425) < 1e-4 &&
	      std::fabs(vision::difference({ 22.7233, 20.0904, -46.6940 }, { 23.0331, 14.9730, -42.5619 }) - 2.0373) < 1e-4, "CIEDE2000 gives its published values");
	if (!cl_library_load(argv[1])) { fprintf(stderr, "library failed\n"); return 1; }
	char err[512];
	if (CLDocument* doc = cl_document_open(argv[2], err, sizeof err)) {
		guiWire* w = nullptr;
		for (auto& we : *doc->page(0)->getWireList()) if (we.second && we.second->getIDs().size() == 1) { w = we.second; break; }
		if (w) wires(w); else check(false, "a wire to draw");
		cl_document_close(doc);
	} else check(false, std::string("opens: ") + err);
	for (int i = 2; i < argc; i++) bytes(argv[i]);
	preference();
	colorBlindSet();
	printf(failures ? "signal_colors_check: %d FAILED\n" : "signal_colors_check: all passed\n", failures);
	return failures ? 1 : 0;
}
