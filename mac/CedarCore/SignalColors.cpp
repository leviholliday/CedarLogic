// Wire colours (CedarCore.h): the preference's string, and the colours signals
// are drawn in (RenderStyle's SignalColors).

#include "CedarCore.h"
#include "render/RenderStyle.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include "ApiGuard.h"

using cl::render::Color;
using cl::render::RenderStyle;
using cl::render::Signal;
using cl::render::SignalColors;

static_assert(CL_SIGNAL_COUNT == cl::render::kSignalCount && CL_SIGNAL_HIGH == (int)Signal::High && CL_SIGNAL_LOW == (int)Signal::Low &&
              CL_SIGNAL_HIZ == (int)Signal::HiZ && CL_SIGNAL_UNKNOWN == (int)Signal::Unknown && CL_SIGNAL_CONFLICT == (int)Signal::Conflict,
              "CL_SIGNAL_ is render::Signal");

namespace {

// Five colours as 0xRRGGBB, -1 for a default.
struct Spec { long at[CL_SIGNAL_COUNT] = { -1, -1, -1, -1, -1 }; };

Spec parse(const char* s) {
	Spec out;
	for (int i = 0; s != nullptr && i < CL_SIGNAL_COUNT; i++) {
		const char* end = std::strchr(s, ',');
		const std::string one = end ? std::string(s, end) : std::string(s);
		if (one.size() == 6 && one.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos)
			out.at[i] = std::strtol(one.c_str(), nullptr, 16);
		s = end ? end + 1 : nullptr;
	}
	return out;
}

int byteOf(double v) { return (int)std::lround(std::min(1.0, std::max(0.0, std::isfinite(v) ? v : 0.0)) * 255); }
long packed(double r, double g, double b) { return (long)byteOf(r) << 16 | (long)byteOf(g) << 8 | (long)byteOf(b); }
long packed(const Color& c) { return packed(c.r, c.g, c.b); }

// A state's default on the light or dark canvas, with the Low wires choice.
Color defaultColor(int state, bool dark) {
	SignalColors c;
	c.lowOnDark = cl::render::signalColors(true).lowOnDark;
	c.lowDark = cl::render::signalColors(true).lowDark;
	RenderStyle s;
	s.darkMode = dark;
	s.signals = &c;
	return s.signal((Signal)state);
}

bool valid(int state) { return state >= 0 && state < CL_SIGNAL_COUNT; }

}  // namespace

extern "C" {

void cl_set_signal_colors(bool dark, const char* spec) try {
	const Spec in = parse(spec);
	SignalColors& c = cl::render::signalColors(dark);
	for (int i = 0; i < CL_SIGNAL_COUNT; i++) {
		const long v = in.at[i];
		c.own[i] = v >= 0;
		c.color[i] = v < 0 ? Color() : Color((v >> 16 & 255) / 255.0f, (v >> 8 & 255) / 255.0f, (v & 255) / 255.0f);
	}
} CL_API_CATCH_VOID

void cl_signal_colors_with(const char* spec, bool dark, int state, double r, double g, double b, char* out, int outSize) try {
	Spec s = parse(spec);
	if (valid(state)) {
		const long v = packed(r, g, b);
		s.at[state] = v == packed(defaultColor(state, dark)) ? -1 : v;
	}
	std::string t;
	bool any = false;
	for (int i = 0; i < CL_SIGNAL_COUNT; i++) {
		if (i) t += ',';
		if (s.at[i] < 0) continue;
		char one[8];
		std::snprintf(one, sizeof one, "%06lX", s.at[i]);
		t += one;
		any = true;
	}
	if (!any) t.clear();
	if (out && outSize > 0) std::snprintf(out, (size_t)outSize, "%s", t.c_str());
} CL_API_CATCH_VOID

// The colour-blind-friendly sets are Okabe and Ito's palette, their exact
// values: Masataka Okabe and Kei Ito, "Color Universal Design (CUD): How to
// make figures and presentations that are friendly to Colorblind people",
// 2002, revised 2008, https://jfly.uni-koeln.de/color/ (hex values as in
// Claus Wilke, Fundamentals of Data Visualization, table 19.1,
// https://clauswilke.com/dataviz/color-pitfalls.html). Its eight colours are
// black 000000, orange E69F00, sky blue 56B4E9, bluish green 009E73, yellow
// F0E442, blue 0072B2, vermilion D55E00 and reddish purple CC79A7.
//   On light: High vermilion, the palette's red, and Low black, as ever.
//   Orange, sky blue and yellow are too pale for thin wires on white.
//   On dark: Low is white, since black can't be seen there (the one value
//   that isn't the palette's: it's the paper its colours are printed on), and
//   High is yellow. Vermilion fading into a white Low, as a bus does, passes
//   for the reddish purple of a conflict with tritanopia.
//   On both: Floating bluish green and Unknown blue, near their usual green
//   and blue, and Conflict reddish purple, the one left that nothing passes for.
const char* cl_signal_colors_colorblind(bool dark) try {
	return dark ? "F0E442,FFFFFF,009E73,0072B2,CC79A7" : "D55E00,000000,009E73,0072B2,CC79A7";
} CL_API_CATCH

const char* cl_signal_colors_migrated(const char* oneSet, bool forDark, bool darkNow) try {
	// 4.1.2 beta 1's colour-blind-friendly set, made for both canvases.
	if (oneSet && std::strcmp(oneSet, "D55C03,64626B,14A87E,B383C1,A407CC") == 0) return cl_signal_colors_colorblind(forDark);
	return oneSet && forDark == darkNow ? oneSet : "";
} CL_API_CATCH

bool cl_signal_color(int state, bool dark, double* r, double* g, double* b) try {
	if (!valid(state)) return false;
	const RenderStyle s = RenderStyle::screen(dark);
	const Color c = s.signal((Signal)state);
	if (r) *r = c.r;
	if (g) *g = c.g;
	if (b) *b = c.b;
	return s.ownSignal((Signal)state) != nullptr;
} CL_API_CATCH

const char* cl_color_name(double r, double g, double b) try {
	const double hi = std::max({ r, g, b }), lo = std::min({ r, g, b }), c = hi - lo, light = (hi + lo) / 2;
	if (light < 0.07) return "Black";
	if (light > 0.96) return "White";
	const double sat = c / (1 - std::fabs(2 * light - 1));
	if (c < 0.08 || sat < 0.14) return light < 0.35 ? "Dark grey" : light > 0.72 ? "Light grey" : "Grey";
	double h = hi == r ? (g - b) / c : hi == g ? 2 + (b - r) / c : 4 + (r - g) / c;
	h = std::fmod(h * 60 + 360, 360);
	if ((h >= 330 || h < 15) && light > 0.7) return "Pink";
	if (h >= 15 && h < 48 && light < 0.36) return "Brown";
	if (h >= 240 && h < 300 && light > 0.6) return "Lavender";
	return h < 15 ? "Red" : h < 42 ? "Orange" : h < 68 ? "Yellow" : h < 165 ? "Green" : h < 188 ? "Cyan" : h < 255 ? "Blue"
	     : h < 300 ? "Purple" : h < 330 ? "Magenta" : "Red";
} CL_API_CATCH

const char* cl_signal_color_name(int state, bool dark) try {
	double r, g, b;
	if (cl_signal_color(state, dark, &r, &g, &b)) return cl_color_name(r, g, b);
	static const char* names[] = { "Red", "Silver", "Green", "Blue", "Cyan" };
	if (state == CL_SIGNAL_LOW && !dark) return "Black";
	return valid(state) ? names[state] : "";
} CL_API_CATCH

bool cl_signal_tag_color(char value, bool dark, double* r, double* g, double* b, bool* darkText) try {
	const char* at = value ? std::strchr("10ZX!", value) : nullptr;   // in CL_SIGNAL_ order
	double x = 0, y = 0, z = 0;
	if (at == nullptr || !cl_signal_color((int)(at - std::strchr("10ZX!", '1')), dark, &x, &y, &z)) return false;
	if (r) *r = x;
	if (g) *g = y;
	if (b) *b = z;
	auto linear = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
	if (darkText) *darkText = 0.2126 * linear(x) + 0.7152 * linear(y) + 0.0722 * linear(z) > 0.3;
	return true;
} CL_API_CATCH

}  // extern "C"
