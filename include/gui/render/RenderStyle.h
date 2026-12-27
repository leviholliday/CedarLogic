// RenderStyle -- how a target paints the semantic scene (Workstream G).
//
// The Scene stores *what a thing is* (a wire and its logic state, a gate of a
// kind, a label), never a baked color. RenderStyle turns that semantics into
// paint, per output. Two styles, one scene:
//
//   screen(): color-by-state, live -- net colors, LED/7-seg hues, selection and
//             hover overlays, the grid. Built for a backlit display.
//   print():  white ground, solid black strokes at legible weight; no grid, no
//             selection; hierarchy by line weight (buses heavier than nets), not
//             hue; live signal state never reaches paper -- a printout is the
//             static schematic (topology), not a snapshot of the running sim.
//             A KiCad-style title block frames the page.
//
// This split is why unifying screen and export is not a recolored screenshot:
// export has historically printed poorly in black-and-white because meaning was
// encoded in color, which collapses to indistinguishable grey on paper. Here the
// print style is a first-class rendering intent.
//
// Header-only C++11; zero impact on the default build until draw sites consult a
// style (phase G1/G4).

#ifndef CL_RENDER_RENDERSTYLE_H
#define CL_RENDER_RENDERSTYLE_H

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Scene.h"

namespace cl {
namespace render {

// Logic value, carried semantically so the *style* -- not the draw site --
// picks the paint.
enum class WireState { Low, High, HiZ, Unknown, Conflict };

enum class GateKind { Generic, Input, Output, Junction, Label };

// KiCad-style page frame: title, sheet, revision, date, author, sheet N of M.
struct TitleBlock {
	bool enabled;
	std::string title;
	std::string sheet;
	std::string revision;
	std::string date;
	std::string author;
	int sheetNumber;
	int sheetCount;
	TitleBlock()
		: enabled(false), sheetNumber(1), sheetCount(1) {}
};

// A signal's state, for the colours it's drawn in.
enum class Signal { High, Low, HiZ, Unknown, Conflict };
const int kSignalCount = 5;

// The viewer's own colours for signals, over the classic ones: a preference of
// theirs, never part of a circuit. A state left alone is drawn as it always
// was. There are two sets: one for the light canvas, and one for the dark
// canvas and Simulation View (which is always dark).
struct SignalColors {
	bool own[kSignalCount] = { false, false, false, false, false };
	Color color[kSignalCount];
	// The Low wires choice: on the dark canvas, wires at 0 in this colour in
	// place of the classic grey, which sits close to the grid. Only while Low
	// isn't one of their own.
	bool lowOnDark = false;
	Color lowDark;
};

// The ones live styles draw with, light or dark. Nobody sets them in the wx
// app, the tests or a file render, so those are always classic.
inline SignalColors& signalColors(bool dark) { static SignalColors c[2]; return c[dark ? 1 : 0]; }

struct RenderStyle {
	bool showGrid;        // print: false
	bool showSelection;   // print: false (no hover/selection overlays)
	bool showLiveState;   // print: false (no signal colors on paper)
	bool colorOutput;     // print: false (black on white)
	bool darkMode;         // screen only; print/export never sets this (stays false)
	// 0..1 multiplier on the selection halo's alpha (see guiGate/guiWire
	// drawToScene) -- 1 once settled, ramping up from 0 right after a
	// selection change so the halo fades in instead of snapping to full
	// opacity. Screen only; print/export have no selection to begin with.
	// Set by GUICanvas::renderSkiaLive from its selectionChangedAt timestamp.
	float selectionFade;
	// User appearance choices, screen only (print/export keep the defaults):
	// which accent() color, and a multiplier on live wire widths.
	int accentIndex;
	float wireScale;
	// Simulation View palette (see RenderMode::simView): near-black canvas,
	// steel gate outlines, dim wires that are off, neon cyan wires that are on.
	bool simView;
	// Classroom options for Simulation View (set by the native apps through
	// cl_simview_draw_page; the wx app leaves them off). `projector` draws for
	// the back of a lecture hall: much thicker wires and outlines, bigger
	// labels and lights, brighter colours. `coverOutputs` is Predict, then
	// reveal: lights and displays show nothing and every wire draws in its
	// "off" colour, since a wire carries a light's answer all the way to it.
	bool projector;
	bool coverOutputs;
	// With coverOutputs: only these gates' lights are covered (a live class's
	// question names its lights); null covers every light. Not owned.
	const std::vector<unsigned long>* coverOnly = nullptr;
	bool covers(unsigned long gateID) const {
		if (!simView || !coverOutputs) return false;
		if (!coverOnly) return true;
		for (unsigned long g : *coverOnly) if (g == gateID) return true;
		return false;
	}
	TitleBlock titleBlock;
	// The viewer's signal colours (screen() sets them); null, the classic ones.
	const SignalColors* signals = nullptr;
	// Line widths are in device pixels, right for a window. A picture drawn at
	// several pixels a point needs them that many times wider, or its wires get
	// finer the sharper it is, and vanish at the size it's pasted at.
	float strokeScale = 1.0f;

	RenderStyle()
		: showGrid(true), showSelection(true),
		  showLiveState(true), colorOutput(true), darkMode(false), selectionFade(1.0f),
		  accentIndex(0), wireScale(1.0f), simView(false), projector(false), coverOutputs(false) {}

	// Projector mode's multipliers: wire widths, gate outlines, label text and
	// the lit part of a light.
	float projectorWire() const    { return projector ? 3.5f : 1.0f; }
	float projectorOutline() const { return projector ? 2.6f : 1.0f; }
	float projectorLabel() const   { return projector ? 1.3f : 1.0f; }
	float projectorLight() const   { return projector ? 1.3f : 1.0f; }

	// The viewer's own colour for a state, or null.
	const Color* ownSignal(Signal s) const {
		return signals && signals->own[(int)s] ? &signals->color[(int)s] : nullptr;
	}

	// A wire in this state, and a light (but for Low, below) on the canvas.
	Color signal(Signal s) const {
		if (const Color* c = ownSignal(s)) return *c;
		switch (s) {
			case Signal::High:     return Color(1.0f, 0.0f, 0.0f);
			case Signal::HiZ:      return Color(0.0f, 0.78f, 0.0f);
			case Signal::Unknown:  return Color(0.3f, 0.3f, 1.0f);
			case Signal::Conflict: return Color(0.0f, 1.0f, 1.0f);
			case Signal::Low:      break;
		}
		if (darkMode && signals && signals->lowOnDark) return signals->lowDark;
		return lowFloor();
	}
	// A wire with no problems: `high` is how much of a bus is 1 (a plain wire
	// is 0 or 1), from Low's colour to High's.
	Color wireLevel(float high) const {
		const bool ownLow = ownSignal(Signal::Low) != nullptr;
		// Black at 0 vanishes against a dark canvas, so the classic Low is a
		// grey there that fades out as the bus climbs to High; the Low wires
		// choice is for 0 (and a level too close to the grey to tell).
		if (high <= 0.0f || (!ownLow && darkMode && signals && signals->lowOnDark && high * 0.65f < 0.004f))
			return signal(Signal::Low);
		const Color lo = ownLow ? signal(Signal::Low) : lowFloor(), hi = signal(Signal::High);
		auto mix = [high](float a, float b) { return a * (1.0f - high) + b * high; };
		return Color(mix(lo.r, hi.r), mix(lo.g, hi.g), mix(lo.b, hi.b));
	}
	// A light's square (and the same states for a display's digits): off is
	// the theme's own dim foreground.
	Color lightSignal(Signal s) const {
		if (s == Signal::Low && !ownSignal(s)) return darkMode ? Color(0.32f, 0.32f, 0.34f, 1) : Color(0.0f, 0.0f, 0.0f);
		return signal(s);
	}
	// A switch's button: High's colour when it's on, and black when it's off
	// (as it is on every canvas) unless Low has a colour of its own.
	Color switchFill(float on) const {
		const Color* c = ownSignal(on > 0 ? Signal::High : Signal::Low);
		return c ? *c : Color(on, 0.0f, 0.0f, 1.0f);
	}
	Color lowFloor() const { return darkMode ? Color(0.35f, 0.35f, 0.35f) : Color(0.0f, 0.0f, 0.0f); }

	Color simOn() const {
		const Color* c = ownSignal(Signal::High);
		return c ? *c : Color(0.28f, 0.93f, 1.00f, 1);
	}
	// A lit light, near-white (its bloom is an overlay), and one that's off.
	Color simLightOn() const {
		const Color* c = ownSignal(Signal::High);
		return c ? *c : Color(0.80f, 0.98f, 1.0f);
	}
	Color simLightOff() const {
		const Color* c = ownSignal(Signal::Low);
		return c ? *c : Color(0.08f, 0.11f, 0.14f);
	}
	// The bright middle of the dashes that march along a lit wire.
	Color simFlow(float alpha) const {
		const Color* c = ownSignal(Signal::High);
		if (!c) return Color(0.88f, 1.0f, 1.0f, alpha);
		auto lift = [](float v) { return v + (1.0f - v) * 0.83f; };
		return Color(lift(c->r), lift(c->g), lift(c->b), alpha);
	}
	// Projector mode lifts the off colour: a projector washes dark slate out
	// to nothing.
	Color simOff() const {
		if (const Color* c = ownSignal(Signal::Low)) return *c;
		return projector ? Color(0.42f, 0.50f, 0.58f, 1) : Color(0.20f, 0.26f, 0.32f, 1);
	}
	Color simWarn(Signal s) const {   // Unknown or HiZ
		const Color* c = ownSignal(s);
		return c ? *c : Color(1.00f, 0.70f, 0.22f, 1);
	}
	Color simError() const {   // conflict
		const Color* c = ownSignal(Signal::Conflict);
		return c ? *c : Color(1.00f, 0.25f, 0.75f, 1);
	}

	// Paint for a wire of the given state. On screen, color by state and widen
	// buses; on paper, always solid black with weight carrying the bus/net
	// hierarchy and state ignored (topology only).
	Stroke wire(WireState state, bool isBus) const {
		const float netWidth = (isBus ? 3.0f : 1.0f) * wireScale;
		if (!colorOutput || !showLiveState) {
			// Print/thumbnail: topology only, hierarchy by weight. True paper
			// print (colorOutput false) is always black; a themed thumbnail
			// (colorOutput true, e.g. RenderStyle::thumbnail()) follows dark
			// mode the same way gateStroke() does.
			const Color c = !colorOutput ? Color(0, 0, 0, 1)
			              : darkMode     ? Color(0.90f, 0.90f, 0.92f, 1)
			                             : Color(0.05f, 0.05f, 0.05f, 1);
			return Stroke(c, isBus ? 2.4f : 1.4f);
		}
		Color c;
		switch (state) {
			case WireState::High:     c = Color(0.0f, 0.9f, 0.0f); break;  // active
			// Idle green: on a dark background the print-legible dark green
			// (0.35) all but disappears, so brighten it for screen+dark only.
			case WireState::Low:      c = darkMode ? Color(0.0f, 0.6f, 0.0f)
			                                       : Color(0.0f, 0.35f, 0.0f); break;
			// Hi-Z blue: same brightening as Low -- a saturated pure blue reads
			// dim against a near-black background.
			case WireState::HiZ:      c = darkMode ? Color(0.25f, 0.35f, 1.0f)
			                                       : Color(0.0f, 0.0f, 0.9f); break;
			case WireState::Conflict: c = Color(0.9f, 0.0f, 0.0f); break;  // conflict
			case WireState::Unknown:
			default:                  c = darkMode ? Color(0.65f, 0.65f, 0.65f)
			                                       : Color(0.5f, 0.5f, 0.5f); break;
		}
		return Stroke(c, netWidth);
	}

	// Stroke color for a gate body. Black on paper; near-black on a light
	// screen, near-white on a dark screen.
	Color gateStroke(GateKind /*kind*/) const {
		if (!colorOutput) return Color(0, 0, 0, 1);
		if (simView) return projector ? Color(0.86f, 0.92f, 0.98f, 1) : Color(0.52f, 0.62f, 0.72f, 1);
		return darkMode ? Color(0.90f, 0.90f, 0.92f, 1) : Color(0.05f, 0.05f, 0.05f, 1);
	}

	// A part's own colour (its COLOR: a gate's body, a label's text), as this
	// style draws it. Paper (Black & White, printing) is always black. Else
	// the colour as chosen, unless it's too close to the background to see
	// (black on the dark canvas or Simulation View, white or yellow on the
	// light one): then it's moved toward the theme's own ink, just far enough
	// to stand out (3:1, the contrast asked of lines and shapes), keeping its
	// hue. The colours the apps offer all pass on every canvas, so they draw
	// exactly as chosen.
	Color partColor(const Color& own) const {
		if (!colorOutput) return Color(0, 0, 0, 1);
		const Color bg = background();
		const float target = luminance(bg) > 0.5f ? 0.0f : 1.0f;   // black on light, white on dark
		Color c(own.r, own.g, own.b, 1);
		for (int i = 0; i < 60 && contrast(c, bg) < 3.0f; i++) {
			const float t = 0.05f;
			c = Color(c.r + (target - c.r) * t, c.g + (target - c.g) * t, c.b + (target - c.b) * t, 1);
		}
		return c;
	}
	// WCAG relative luminance (sRGB) and contrast ratio.
	static float luminance(const Color& c) {
		auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
		return 0.2126f * lin(c.r) + 0.7152f * lin(c.g) + 0.0722f * lin(c.b);
	}
	static float contrast(const Color& a, const Color& b) {
		const float la = luminance(a), lb = luminance(b);
		return ((std::max)(la, lb) + 0.05f) / ((std::min)(la, lb) + 0.05f);
	}

	// Page/canvas background. Print/export always white; the live screen
	// follows the theme. A cool, slightly-blue near-black rather than a flat
	// neutral grey -- the same family of dark as Linear/Figma/VS Code's dark
	// themes, which reads as designed rather than just "inverted white."
	Color background() const {
		if (!colorOutput) return Color(1, 1, 1, 1);
		if (simView) return Color(0.030f, 0.038f, 0.050f, 1);
		return darkMode ? Color(0.075f, 0.082f, 0.098f, 1) : Color(1, 1, 1, 1);
	}

	// The one accent color for interactive UI chrome that isn't semantic state
	// (selection/drag-select box, hover fills) -- NOT the wire/LED state colors
	// above, which carry meaning and stay put. A single shared azure instead of
	// each call site inventing its own blue keeps that chrome visually
	// coherent across the canvas.
	// accentIndex picks one of the Preferences choices, each with a lighter
	// variant for dark backgrounds: Blue, Purple, Pink, Orange, Green,
	// Graphite, and CedarLogic (the icon's neon green; the Mac app's default).
	Color accent() const {
		static const float light[7][3] = {
			{0.20f, 0.48f, 0.98f}, {0.55f, 0.32f, 0.93f}, {0.93f, 0.25f, 0.55f},
			{0.96f, 0.50f, 0.10f}, {0.16f, 0.66f, 0.33f}, {0.42f, 0.45f, 0.50f},
			{0.02f, 0.62f, 0.24f}};
		static const float dark[7][3] = {
			{0.42f, 0.62f, 1.00f}, {0.70f, 0.55f, 1.00f}, {1.00f, 0.48f, 0.70f},
			{1.00f, 0.66f, 0.32f}, {0.36f, 0.82f, 0.50f}, {0.66f, 0.69f, 0.74f},
			{0.22f, 0.96f, 0.44f}};
		const int i = (accentIndex >= 0 && accentIndex < 7) ? accentIndex : 0;
		const float* c = darkMode ? dark[i] : light[i];
		return Color(c[0], c[1], c[2], 1);
	}

	// Grid line color -- a faint tint of the theme's foreground against its
	// background, so it stays equally subtle in both themes instead of nearly
	// vanishing on dark (a fixed dark-blue-on-white value reads as near-black
	// on dark).
	Color gridColor(float intensity) const {
		if (simView) return Color(0.25f, 0.80f, 1.0f, intensity * 0.55f);
		return darkMode ? Color(1.0f, 1.0f, 1.0f, intensity)
		                : Color(0.0f, 0.0f, intensity, intensity);
	}

	// The live, color-by-state screen style. `dark` selects the theme for the
	// live canvas only -- print()/export ignore it entirely.
	static RenderStyle screen(bool dark = false) {
		RenderStyle s;  // other defaults are the screen style
		s.darkMode = dark;
		s.signals = &signalColors(dark);
		return s;
	}

	// The static, black-and-white, print-legible schematic style. Always
	// light, regardless of the app's on-screen theme -- printouts stay cheap
	// to print and legible in black-and-white.
	static RenderStyle print() {
		RenderStyle s;
		s.showGrid = false;
		s.showSelection = false;
		s.showLiveState = false;
		s.colorOutput = false;
		s.titleBlock.enabled = true;
		return s;
	}

	// Gate-library thumbnails (the palette panel): topology only, like print()
	// -- no live signal colors, so an LED or state-dependent gate always draws
	// the same neutral symbol regardless of whatever state a scratch circuit
	// gave it -- but UNLIKE print(), themed: colorOutput stays on so
	// background()/gateStroke() follow `dark` instead of pinning to
	// black-on-white paper. This is what lets the palette panel go dark with
	// the rest of the app instead of staying a fixed white surface.
	static RenderStyle thumbnail(bool dark) {
		RenderStyle s = print();
		s.colorOutput = true;
		s.darkMode = dark;
		return s;
	}
};

}  // namespace render
}  // namespace cl

#endif  // CL_RENDER_RENDERSTYLE_H
