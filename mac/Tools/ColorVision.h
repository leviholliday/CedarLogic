// How colours look to people who can't tell some of them apart, and how far
// apart two colours then are: for signal_colors_check, which holds the
// colour-blind-friendly wire colours to numbers instead of to someone's eye.

#ifndef CL_TOOLS_COLORVISION_H
#define CL_TOOLS_COLORVISION_H

#include <algorithm>
#include <cmath>

namespace vision {

struct Rgb { double r, g, b; };   // sRGB, 0..1
struct Lab { double L, a, b; };

enum Kind { Normal, Protanopia, Deuteranopia, Tritanopia, KindCount };
inline const char* kindName(int k) {
	static const char* names[] = { "normal vision", "protanopia", "deuteranopia", "tritanopia" };
	return names[k];
}

inline double linear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }

// WCAG 2 relative luminance and contrast.
inline double luminance(const Rgb& c) { return 0.2126 * linear(c.r) + 0.7152 * linear(c.g) + 0.0722 * linear(c.b); }
inline double contrast(const Rgb& a, const Rgb& b) {
	const double x = luminance(a), y = luminance(b);
	return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

// The colour as that kind of vision sees it, in CIE Lab (D65). The matrices
// are Machado, Oliveira and Fernandes (2009), severity 1, on linear RGB.
inline Lab seen(const Rgb& c, int kind) {
	static const double M[KindCount][3][3] = {
		{ { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } },
		{ { 0.152286, 1.052583, -0.204868 }, { 0.114503, 0.786281, 0.099216 }, { -0.003882, -0.048116, 1.051998 } },
		{ { 0.367322, 0.860646, -0.227968 }, { 0.280085, 0.672501, 0.047413 }, { -0.011820, 0.042940, 0.968881 } },
		{ { 1.255528, -0.076749, -0.178779 }, { -0.078411, 0.930809, 0.147602 }, { 0.004733, 0.691367, 0.303900 } } };
	const double in[3] = { linear(c.r), linear(c.g), linear(c.b) };
	double l[3];
	for (int i = 0; i < 3; i++)
		l[i] = std::min(1.0, std::max(0.0, M[kind][i][0] * in[0] + M[kind][i][1] * in[1] + M[kind][i][2] * in[2]));
	auto f = [](double t) { return t > 216.0 / 24389 ? std::cbrt(t) : (24389.0 / 27 * t + 16) / 116; };
	const double x = f((0.4124564 * l[0] + 0.3575761 * l[1] + 0.1804375 * l[2]) / 0.95047);
	const double y = f(0.2126729 * l[0] + 0.7151522 * l[1] + 0.0721750 * l[2]);
	const double z = f((0.0193339 * l[0] + 0.1191920 * l[1] + 0.9503041 * l[2]) / 1.08883);
	return { 116 * y - 16, 500 * (x - y), 200 * (y - z) };
}

// CIEDE2000: about 1 is just noticeable side by side, 10 plain at a glance.
inline double difference(const Lab& p, const Lab& q) {
	const double rad = 3.14159265358979323846 / 180;
	const double Cb7 = std::pow((std::hypot(p.a, p.b) + std::hypot(q.a, q.b)) / 2, 7);
	const double G = 0.5 * (1 - std::sqrt(Cb7 / (Cb7 + 6103515625.0)));
	const double a1 = p.a * (1 + G), a2 = q.a * (1 + G);
	const double C1 = std::hypot(a1, p.b), C2 = std::hypot(a2, q.b);
	auto hue = [&](double a, double b) { const double h = std::atan2(b, a) / rad; return h < 0 ? h + 360 : h; };
	const double h1 = C1 == 0 ? 0 : hue(a1, p.b), h2 = C2 == 0 ? 0 : hue(a2, q.b);
	double dh = h2 - h1, hm = h1 + h2;
	if (C1 * C2 == 0) dh = 0;
	else {
		if (std::fabs(h1 - h2) > 180) hm += hm < 360 ? 360 : -360;
		hm /= 2;
		if (dh > 180) dh -= 360; else if (dh < -180) dh += 360;
	}
	const double dL = q.L - p.L, dC = C2 - C1, dH = 2 * std::sqrt(C1 * C2) * std::sin(dh / 2 * rad);
	const double Lm = (p.L + q.L) / 2, Cm = (C1 + C2) / 2, Cm7 = std::pow(Cm, 7);
	const double T = 1 - 0.17 * std::cos((hm - 30) * rad) + 0.24 * std::cos(2 * hm * rad) + 0.32 * std::cos((3 * hm + 6) * rad)
		- 0.20 * std::cos((4 * hm - 63) * rad);
	const double SL = 1 + 0.015 * (Lm - 50) * (Lm - 50) / std::sqrt(20 + (Lm - 50) * (Lm - 50));
	const double SC = 1 + 0.045 * Cm, SH = 1 + 0.015 * Cm * T;
	const double RT = -2 * std::sqrt(Cm7 / (Cm7 + 6103515625.0)) * std::sin(60 * std::exp(-std::pow((hm - 275) / 25, 2)) * rad);
	const double l = dL / SL, c = dC / SC, h = dH / SH;
	return std::sqrt(l * l + c * c + h * h + RT * c * h);
}

// The least of the differences over every kind of vision.
inline double leastDifference(const Rgb& a, const Rgb& b) {
	double least = 1e9;
	for (int k = 0; k < KindCount; k++) least = std::min(least, difference(seen(a, k), seen(b, k)));
	return least;
}

}  // namespace vision

#endif
