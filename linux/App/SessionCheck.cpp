// --session-check (see SessionCheck.h).

#include "SessionCheck.h"
#include "Actions.h"
#include "Rail.h"
#include "Canvas.h"
#include "Dialogs.h"
#include "FindBar.h"
#include "Library.h"
#include "Notes.h"
#include "Settings.h"
#include "ShowMeAround.h"
#include "Welcome.h"
#include "TabStrip.h"
#include "TabSwitcher.h"
#include "Window.h"
#include "MenuBar.h"

#include <execinfo.h>
#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

// ---- What the session is doing, for the crash report and the log ---------------

namespace {

volatile sig_atomic_t gStep = -1;
const char* volatile gWhat = "starting";
bool gActive = false;   // the session is under way (the watchdog runs)

// Warnings and criticals from GTK, GLib and the rest, with the action each came in.
int gWarnings = 0;
std::vector<std::string> gWarningLines;

void crashed(int sig) {
	char line[512];
	const char* what = gWhat ? gWhat : "?";
	const int n = snprintf(line, sizeof line, "\nFAIL no crash: signal %d at action %d (%s)\n", (int)sig, (int)gStep, what);
	if (n > 0) {
		ssize_t w = write(STDOUT_FILENO, line, (size_t)n);
		w = write(STDERR_FILENO, line, (size_t)n);
		(void)w;
	}
	void* frames[96];
	const int k = backtrace(frames, 96);
	backtrace_symbols_fd(frames, k, STDERR_FILENO);
	backtrace_symbols_fd(frames, k, STDOUT_FILENO);
	signal(sig, SIG_DFL);
	raise(sig);
}

GLogWriterOutput logWriter(GLogLevelFlags level, const GLogField* fields, gsize n, gpointer) {
	if (level & (G_LOG_LEVEL_ERROR | G_LOG_LEVEL_CRITICAL | G_LOG_LEVEL_WARNING)) {
		std::string domain, message;
		for (gsize i = 0; i < n; i++) {
			if (strcmp(fields[i].key, "GLIB_DOMAIN") == 0 && fields[i].length < 0) domain = (const char*)fields[i].value;
			if (strcmp(fields[i].key, "MESSAGE") == 0 && fields[i].length < 0) message = (const char*)fields[i].value;
		}
		gWarnings++;
		if (gWarningLines.size() < 30) {
			char where[160];
			snprintf(where, sizeof where, "action %d (%s): ", (int)gStep, gWhat ? gWhat : "?");
			gWarningLines.push_back(std::string(where) + (level & G_LOG_LEVEL_CRITICAL ? "CRITICAL " : "WARNING ") +
			                        (domain.empty() ? "" : domain + ": ") + message);
		}
	}
	return g_log_writer_default(level, fields, n, nullptr);
}

double nowMs() { return g_get_monotonic_time() / 1000.0; }

// The main loop, for a while: drawing, timers, the X server's events.
void pump(double ms) {
	const double end = nowMs() + ms;
	do {
		while (g_main_context_iteration(nullptr, FALSE)) {}
		if (nowMs() >= end) break;
		g_usleep(1000);
	} while (true);
}

struct Rng {
	unsigned long long s;
	unsigned long long next() {
		s += 0x9E3779B97F4A7C15ull;
		unsigned long long z = s;
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
		return z ^ (z >> 31);
	}
	int below(int n) { return n <= 1 ? 0 : (int)(next() % (unsigned long long)n); }
	double unit() { return (double)(next() % 1000000) / 1e6; }
	bool chance(double p) { return unit() < p; }
};

// The circuit's text less what running it changes (switches, registers,
// the app that wrote it), as the Mac's check compares them.
// A segment's connections in one order: the engine writes them in the order
// they're held, which a reopened file needn't repeat (the same circuit).
void sortConnects(std::vector<std::string>& lines) {
	for (size_t i = 0; i < lines.size();) {
		auto isConnect = [&](size_t k) { return k < lines.size() && lines[k].find("(connect ") != std::string::npos; };
		if (!isConnect(i)) { i++; continue; }
		size_t j = i;
		while (isConnect(j)) j++;
		if (j - i > 1) {
			// The last carries the closing parentheses of what it ends.
			std::string& last = lines[j - 1];
			size_t core = last.find(')') + 1;
			const std::string tail = last.substr(core);
			last = last.substr(0, core);
			std::sort(lines.begin() + (long)i, lines.begin() + (long)j);
			lines[j - 1] += tail;
		}
		i = j;
	}
}

// A wire's segments numbered in the order they're written: an undone and
// redone wire is made again with new segment numbers (the same wire).
void renumberSegments(std::vector<std::string>& lines) {
	auto quoted = [](const std::string& l, size_t from, size_t& a, size_t& b) {
		a = l.find('"', from);
		b = a == std::string::npos ? a : l.find('"', a + 1);
		return a != std::string::npos && b != std::string::npos;
	};
	for (size_t i = 0; i < lines.size(); i++) {
		if (lines[i].find("(wire") == std::string::npos) continue;
		size_t j = i + 1;
		const size_t indent = lines[i].find('(');
		while (j < lines.size() && lines[j].find('(') > indent && lines[j].find("(wire") == std::string::npos &&
		       lines[j].find("(gate") == std::string::npos && lines[j].find("(page") == std::string::npos) j++;
		std::map<std::string, std::string> ids;
		for (size_t k = i + 1; k < j; k++) {
			const size_t at = lines[k].find("(seg ");
			size_t a, b;
			if (at != std::string::npos && quoted(lines[k], at, a, b)) {
				const std::string id = lines[k].substr(a + 1, b - a - 1);
				if (!ids.count(id)) ids[id] = std::to_string(ids.size());
			}
		}
		for (size_t k = i + 1; k < j; k++) {
			for (const char* tag : { "(seg ", "(cross " }) {
				const size_t at = lines[k].find(tag);
				size_t a, b;
				if (at == std::string::npos || !quoted(lines[k], at, a, b)) continue;
				const std::string id = lines[k].substr(a + 1, b - a - 1);
				auto it = ids.find(id);
				if (it != ids.end()) lines[k] = lines[k].substr(0, a + 1) + "s" + it->second + lines[k].substr(b);
			}
		}
		i = j - 1;
	}
}

std::string shape(const std::string& text) {
	std::vector<std::string> kept;
	std::string out;
	size_t at = 0;
	while (at < text.size()) {
		size_t end = text.find('\n', at);
		if (end == std::string::npos) end = text.size();
		std::string line = text.substr(at, end - at);
		size_t k = 0;
		while (k < line.size() && (line[k] == ' ' || line[k] == '\t')) k++;
		const std::string t = line.substr(k);
		if (t.rfind("(lparam \"OUTPUT_NUM\"", 0) != 0 && t.rfind("(lparam \"CURRENT_VALUE\"", 0) != 0 && t.rfind("(generator ", 0) != 0)
			kept.push_back(line);
		at = end + 1;
	}
	renumberSegments(kept);
	sortConnects(kept);
	for (const std::string& l : kept) { out += l; out += '\n'; }
	return out;
}

std::string readFile(const std::string& path) {
	gchar* data = nullptr;
	gsize len = 0;
	if (!g_file_get_contents(path.c_str(), &data, &len, nullptr)) return std::string();
	std::string s(data, len);
	g_free(data);
	return s;
}

long residentKB() {
	FILE* f = fopen("/proc/self/statm", "r");
	if (f == nullptr) return 0;
	long pages = 0, resident = 0;
	if (fscanf(f, "%ld %ld", &pages, &resident) != 2) resident = 0;
	fclose(f);
	return resident * (sysconf(_SC_PAGESIZE) / 1024);
}

// The first line where two texts differ, for a FAIL line.
std::string firstDifference(const std::string& a, const std::string& b) {
	size_t i = 0;
	while (i < a.size() && i < b.size() && a[i] == b[i]) i++;
	auto lineAt = [](const std::string& s, size_t i) {
		size_t from = s.rfind('\n', i == 0 ? 0 : i - 1);
		from = from == std::string::npos ? 0 : from + 1;
		size_t to = s.find('\n', i);
		std::string l = s.substr(from, (to == std::string::npos ? s.size() : to) - from);
		if (l.size() > 90) l = l.substr(0, 90) + "...";
		return l;
	};
	return "\"" + lineAt(a, i) + "\" vs \"" + lineAt(b, i) + "\"";
}

// Every line that differs between two texts, for a FAIL: "- " only before,
// "+ " only after, and first whether the same lines are there in another order.
void printDifference(const std::string& before, const std::string& after) {
	auto split = [](const std::string& s) {
		std::vector<std::string> lines;
		for (size_t at = 0; at < s.size();) {
			size_t end = s.find('\n', at);
			if (end == std::string::npos) end = s.size();
			// Without the closing brackets: they move to whichever line comes last.
			std::string l = s.substr(at, end - at);
			while (!l.empty() && l.back() == ')') l.pop_back();
			lines.push_back(l);
			at = end + 1;
		}
		return lines;
	};
	std::vector<std::string> a = split(before), b = split(after);
	std::vector<std::string> sa = a, sb = b;
	std::sort(sa.begin(), sa.end());
	std::sort(sb.begin(), sb.end());
	printf("  the difference (%zu lines before, %zu after; %s):\n", a.size(), b.size(),
	       a == b ? "only in the brackets" : sa == sb ? "the same lines in another order" : "lines lost, gained or changed");
	size_t head = 0;
	while (head < a.size() && head < b.size() && a[head] == b[head]) head++;
	while (a.size() > head && b.size() > head && a.back() == b.back()) { a.pop_back(); b.pop_back(); }
	const size_t n = a.size() - head, m = b.size() - head;
	int shown = 0;
	const int most = 200;
	auto line = [&](char sign, const std::string& l) { if (shown++ < most) printf("  %c %s\n", sign, l.c_str()); };
	if (n * m > 4000000) {   // too long to match up: both, whole
		for (size_t i = head; i < a.size(); i++) line('-', a[i]);
		for (size_t j = head; j < b.size(); j++) line('+', b[j]);
	} else {
		// The longest run of lines in common, from the end.
		std::vector<std::vector<int>> common(n + 1, std::vector<int>(m + 1, 0));
		for (size_t i = n; i-- > 0;)
			for (size_t j = m; j-- > 0;)
				common[i][j] = a[head + i] == b[head + j] ? common[i + 1][j + 1] + 1 : std::max(common[i + 1][j], common[i][j + 1]);
		size_t i = 0, j = 0;
		while (i < n || j < m) {
			if (i < n && j < m && a[head + i] == b[head + j]) { i++; j++; }
			else if (j == m || (i < n && common[i + 1][j] >= common[i][j + 1])) line('-', a[head + i++]);
			else line('+', b[head + j++]);
		}
	}
	if (shown > most) printf("  (and %d more)\n", shown - most);
}

// Pins of the parts placed, from the gate library: offsets from the part's middle.
std::map<std::string, std::vector<std::pair<double, double>>> gPins;

void loadPins(const std::vector<std::string>& names) {
	const std::string lib = readFile(resourcesDir() + "/cl_gatedefs.xml");
	for (const std::string& name : names) {
		const size_t at = lib.find("<name>" + name + "</name>");
		if (at == std::string::npos) continue;
		const size_t end = lib.find("</gate>", at);
		size_t p = at;
		while (true) {
			const size_t in = lib.find("<input>", p), outp = lib.find("<output>", p);
			const size_t pin = std::min(in, outp);
			if (pin == std::string::npos || pin > end) break;
			const size_t pt = lib.find("<point>", pin);
			if (pt == std::string::npos || pt > end) break;
			double x = 0, y = 0;
			if (sscanf(lib.c_str() + pt + 7, "%lf,%lf", &x, &y) == 2) gPins[name].push_back({ x, y });
			p = pt + 7;
		}
	}
}

const char* const kParts[] = { "AA_AND2", "AE_OR2", "AA_INVERTER", "AI_XOR2", "AA_TOGGLE", "GA_LED", "BB_CLOCK", "AA_DFF", "DE_TO", "AA_LABEL" };

// Menu items a random pick may run (the rest open files, the web, or quit).
const char* const kSafeMenuActions[] = {
	"win.undo", "win.redo", "win.cut", "win.copy", "win.paste", "win.duplicate", "win.delete", "win.select-all",
	"win.rotate", "win.straighten", "win.tidy", "win.tidy-flow", "win.connect-nearby", "win.lock-in-place",
	"win.unlock-parts", "win.unlock-all", "win.zoom-in", "win.zoom-out", "win.zoom-fit", "win.zoom-actual",
	"win.split-view", "win.switch-pane", "win.close-split", "win.running", "win.step", "win.step-clock",
	"win.sim-view", "win.lock", "win.scope", "win.new-tab", "win.reopen-tab", "win.next-tab", "win.previous-tab",
	"win.draw", "win.show-drawing", "win.notes", "win.connect-all-pages", "win.disconnect-all-pages",
	"win.status-bar", "win.palette", "win.find", "win.gate-settings", "win.truth-table", "win.check-circuit",
	"win.ink-pen", "win.ink-highlighter", "win.ink-eraser", "win.clear-drawing", "win.tidy-keep", "win.tidy-revert",
	"win.tidy-switch",
};

bool safeMenuAction(const char* a) {
	if (a == nullptr) return true;   // a submenu, or the tab menu's own items
	for (const char* s : kSafeMenuActions) if (strcmp(s, a) == 0) return true;
	return false;
}

}  // namespace

// ---- Input, as the display delivers it ----------------------------------------

struct SessionDriver {
	GtkApplication* app = nullptr;
	CircuitWindow* w = nullptr;
	Rng rng{ 1 };
	int failures = 0;
	std::vector<std::string> notes;   // the first few details of each failure

	// Counters for the invariants (checked at the end).
	int editsChecked = 0, editsLost = 0, firstLost = -1;
	int pauses = 0, pausesUnsaved = 0, pausesStale = 0, firstStale = -1, reopenMismatch = 0, firstReopen = -1;
	int roundTrips = 0, roundTripBad = 0, firstRoundTrip = -1, roundTripsInterrupted = 0;
	std::string lastInterruptedIssue;
	int historyBad = 0, firstHistory = -1, maxUndo = 0;
	int pagesBad = 0, firstPages = -1;
	int stuckWindows = 0;
	int switches = 0, switchesWrong = 0, staleStamps = 0, escapes = 0, escapesBack = 0;
	std::string lastSwitchIssue;
	int prefsChecks = 0, prefsUnsaved = 0;
	bool settingsClosed = false;
	int modalsSeen = 0, menusSeen = 0, menuItemsRun = 0;
	int counts[64] = {};
	std::string lastPageIssue, lastStaleIssue, lastRoundTripIssue, lastReopenIssue, lastPrefsIssue;

	static SessionDriver* current;

	void fail(const std::string& what) {
		if (notes.size() < 40) notes.push_back(what);
	}
	bool check(bool ok, const std::string& what) {
		printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
		if (!ok) failures++;
		return ok;
	}

	CLDocument* doc() const { return w->document(); }
	bool alive() const { return std::find(circuitWindows().begin(), circuitWindows().end(), w) != circuitWindows().end(); }
	int windowCloses = 0;
	// A circuit's texts, kept for a FAIL (SESSION_DUMP names a folder for them).
	void dump(const std::string& name, const std::string& text) {
		const char* dir = g_getenv("SESSION_DUMP");
		if (dir == nullptr || *dir == 0) return;
		g_mkdir_with_parents(dir, 0755);
		const std::string file = std::string(dir) + "/" + name;
		g_file_set_contents(file.c_str(), text.data(), (gssize)text.size(), nullptr);
		printf("  (kept %s)\n", file.c_str());
	}
	Canvas* canvas() const { return w->currentCanvas(); }
	GtkWidget* top() const { return GTK_WIDGET(w->window()); }

	static GdkDevice* pointer() {
		GdkSeat* seat = gdk_display_get_default_seat(gdk_display_get_default());
		return seat ? gdk_seat_get_pointer(seat) : nullptr;
	}
	static GdkDevice* keyboard() {
		GdkSeat* seat = gdk_display_get_default_seat(gdk_display_get_default());
		return seat ? gdk_seat_get_keyboard(seat) : nullptr;
	}
	static guint32 eventTime() { return (guint32)(g_get_monotonic_time() / 1000); }

	// The real pointer goes there too (the app asks where it is: a paste lands
	// under it, a gate from the side panel appears at it).
	static void warp(GdkWindow* gw, double x, double y) {
		int ox = 0, oy = 0;
		gdk_window_get_origin(gw, &ox, &oy);
		if (GdkDevice* p = pointer()) gdk_device_warp(p, gdk_window_get_screen(gw), ox + (int)x, oy + (int)y);
	}

	static void button(GtkWidget* widget, GdkEventType type, double x, double y, guint b, guint state) {
		GdkWindow* gw = gtk_widget_get_window(widget);
		if (gw == nullptr || !gtk_widget_get_mapped(widget)) return;
		GdkEvent* e = gdk_event_new(type);
		e->button.window = GDK_WINDOW(g_object_ref(gw));
		e->button.time = eventTime();
		e->button.x = x;
		e->button.y = y;
		int ox = 0, oy = 0;
		gdk_window_get_origin(gw, &ox, &oy);
		e->button.x_root = ox + x;
		e->button.y_root = oy + y;
		e->button.state = state;
		e->button.button = b;
		if (GdkDevice* p = pointer()) { gdk_event_set_device(e, p); gdk_event_set_source_device(e, p); }
		gtk_main_do_event(e);
		gdk_event_free(e);
	}

	static void motion(GtkWidget* widget, double x, double y, guint state, bool warpToo = true) {
		GdkWindow* gw = gtk_widget_get_window(widget);
		if (gw == nullptr || !gtk_widget_get_mapped(widget)) return;
		if (warpToo) warp(gw, x, y);
		GdkEvent* e = gdk_event_new(GDK_MOTION_NOTIFY);
		e->motion.window = GDK_WINDOW(g_object_ref(gw));
		e->motion.time = eventTime();
		e->motion.x = x;
		e->motion.y = y;
		int ox = 0, oy = 0;
		gdk_window_get_origin(gw, &ox, &oy);
		e->motion.x_root = ox + x;
		e->motion.y_root = oy + y;
		e->motion.state = state;
		if (GdkDevice* p = pointer()) { gdk_event_set_device(e, p); gdk_event_set_source_device(e, p); }
		gtk_main_do_event(e);
		gdk_event_free(e);
	}

	static void scroll(GtkWidget* widget, double x, double y, double dy, guint state) {
		GdkWindow* gw = gtk_widget_get_window(widget);
		if (gw == nullptr || !gtk_widget_get_mapped(widget)) return;
		GdkEvent* e = gdk_event_new(GDK_SCROLL);
		e->scroll.window = GDK_WINDOW(g_object_ref(gw));
		e->scroll.time = eventTime();
		e->scroll.x = x;
		e->scroll.y = y;
		e->scroll.state = state;
		e->scroll.direction = dy < 0 ? GDK_SCROLL_UP : GDK_SCROLL_DOWN;
		if (GdkDevice* p = pointer()) { gdk_event_set_device(e, p); gdk_event_set_source_device(e, p); }
		gtk_main_do_event(e);
		gdk_event_free(e);
	}

	// A key to a window, as the keyboard sends it: the window's shortcuts
	// first, then the widget with the keyboard.
	static void key(GtkWidget* toplevel, guint keyval, guint state, bool press) {
		GdkWindow* gw = toplevel ? gtk_widget_get_window(toplevel) : nullptr;
		if (gw == nullptr) return;
		GdkEvent* e = gdk_event_new(press ? GDK_KEY_PRESS : GDK_KEY_RELEASE);
		e->key.window = GDK_WINDOW(g_object_ref(gw));
		e->key.time = eventTime();
		e->key.state = state;
		e->key.keyval = keyval;
		GdkKeymapKey* keys = nullptr;
		gint n = 0;
		if (gdk_keymap_get_entries_for_keyval(gdk_keymap_get_for_display(gdk_window_get_display(gw)), keyval, &keys, &n) && n > 0) {
			e->key.hardware_keycode = (guint16)keys[0].keycode;
			e->key.group = (guint8)keys[0].group;
		}
		g_free(keys);
		const gunichar c = gdk_keyval_to_unicode(keyval);
		char utf8[8] = "";
		if (c && !(state & GDK_CONTROL_MASK)) utf8[g_unichar_to_utf8(c, utf8)] = 0;
		e->key.string = g_strdup(utf8);
		e->key.length = (gint)strlen(utf8);
		if (GdkDevice* k = keyboard()) { gdk_event_set_device(e, k); gdk_event_set_source_device(e, k); }
		gtk_main_do_event(e);
		gdk_event_free(e);
	}
	static void tap(GtkWidget* toplevel, guint keyval, guint state = 0) {
		if (toplevel == nullptr) return;
		// The key may close the window (Escape): the release then goes nowhere.
		g_object_ref(toplevel);
		key(toplevel, keyval, state, true);
		if (!gtk_widget_in_destruction(toplevel)) key(toplevel, keyval, state, false);
		g_object_unref(toplevel);
	}

	// ---- The canvas, in view points --------------------------------------------

	static void toView(Canvas* c, double wx, double wy, double& vx, double& vy) {
		vx = (wx - c->originX) / c->upp;
		vy = (c->originY - wy) / c->upp;
	}
	static bool inView(Canvas* c, double vx, double vy) { return vx >= 2 && vy >= 2 && vx < c->width() - 2 && vy < c->height() - 2; }

	void click(Canvas* c, double vx, double vy, guint b = 1, guint state = 0) {
		GtkWidget* a = c->widget();
		motion(a, vx, vy, state);
		button(a, GDK_BUTTON_PRESS, vx, vy, b, state);
		pump(8);
		button(a, GDK_BUTTON_RELEASE, vx, vy, b, state | (b == 1 ? GDK_BUTTON1_MASK : b == 2 ? GDK_BUTTON2_MASK : GDK_BUTTON3_MASK));
	}

	// Press, a few moves (each drawn, as on screen), and maybe a release.
	void drag(GtkWidget* a, double x0, double y0, double x1, double y1, int steps, guint state, guint b = 1, bool release = true) {
		const guint held = b == 1 ? GDK_BUTTON1_MASK : b == 2 ? GDK_BUTTON2_MASK : GDK_BUTTON3_MASK;
		motion(a, x0, y0, state);
		button(a, GDK_BUTTON_PRESS, x0, y0, b, state);
		for (int i = 1; i <= steps; i++) {
			const double t = (double)i / steps;
			motion(a, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, state | held);
			pump(4 + rng.below(14));
		}
		if (release) button(a, GDK_BUTTON_RELEASE, x1, y1, b, state | held);
	}

	// Parts on the page in front: where, and which.
	struct Spot { long id; double x, y; std::string type; };
	std::vector<Spot> parts() {
		std::vector<Spot> out;
		std::set<long> seen;
		const int page = w->currentPage();
		static CLFindResult found[512];
		for (const char* q : { "aa_", "ae_", "ai_", "ga_", "bb_", "de_" }) {
			const int n = std::min(512, cl_find(doc(), q, found, 512));
			for (int i = 0; i < n; i++) {
				if (found[i].page != page || seen.count(found[i].gate)) continue;
				seen.insert(found[i].gate);
				const char* t = cl_gate_library_name(doc(), found[i].gate);
				out.push_back({ found[i].gate, found[i].x, found[i].y, t ? t : "" });
			}
		}
		return out;
	}
	// A pin of a part, in the world (one of four turns, as the part may have been rotated).
	bool pinOf(const Spot& s, double& x, double& y) {
		auto it = gPins.find(s.type);
		if (it == gPins.end() || it->second.empty()) return false;
		const auto& p = it->second[(size_t)rng.below((int)it->second.size())];
		const int turn = rng.chance(0.6) ? 0 : rng.below(4);
		double dx = p.first, dy = p.second;
		for (int i = 0; i < turn; i++) { const double t = dx; dx = dy; dy = -t; }
		x = s.x + dx;
		y = s.y + dy;
		return true;
	}
	// Somewhere on a wire near a part, found by the hover (false: none close).
	bool wirePoint(const Spot& s, double& x, double& y) {
		const int page = w->currentPage();
		char bits[8];
		for (int i = 0; i < 40; i++) {
			const double px = s.x + (rng.unit() - 0.5) * 14, py = s.y + (rng.unit() - 0.5) * 10;
			cl_edit_hover_wire(doc(), page, px, py, canvas()->upp);
			if (cl_edit_hover_wire_state(doc(), page, bits, sizeof bits) > 0) { x = px; y = py; return true; }
		}
		cl_edit_hover_clear(doc());
		return false;
	}
	void randomWorld(double& x, double& y) {
		Canvas* c = canvas();
		c->worldPoint(20 + rng.unit() * std::max(10.0, c->width() - 40), 20 + rng.unit() * std::max(10.0, c->height() - 40), x, y);
	}

	// ---- Invariants after every action -----------------------------------------

	std::string text() { return shape(cl_document_save_text_ex(doc(), 0)); }

	void checkPages(int at) {
		std::string issue;
		const int n = cl_document_page_count(doc());
		if ((int)w->canvases.size() != n) issue = format("%zu tabs for %d pages", w->canvases.size(), n);
		for (size_t i = 0; i < w->canvases.size() && issue.empty(); i++)
			if (w->canvases[i]->page() != (int)i) issue = format("tab %zu shows page %d", i, w->canvases[i]->page());
		const int cur = w->currentPage();
		if (issue.empty() && (cur < 0 || cur >= n)) issue = format("the page in front is %d of %d", cur, n);
		for (int pane = 0; pane < 2 && issue.empty(); pane++) {
			if (pane == 1 && !w->splitOpen()) break;
			const int s = w->shownPage(pane);
			if (s < 0 || s >= n) issue = format("side %d shows page %d of %d", pane, s, n);
			else if (w->paneOf(w->canvases[(size_t)s]) != pane) issue = format("side %d shows page %d, which is on the other side", pane, s);
			else if (w->panePages(pane).empty()) issue = format("side %d has no tabs", pane);
		}
		if (issue.empty() && w->splitOpen() && (w->panePages(0).empty() || w->panePages(1).empty())) issue = "a split with an empty side";
		for (uint64_t k : w->sideKeys)
			if (issue.empty() && cl_document_page_index(doc(), k) < 0) issue = "the second side keeps a page that's gone";
		if (issue.empty() && Canvas::liveCount < (int)w->canvases.size()) issue = "fewer canvases alive than tabs";
		if (!issue.empty()) {
			pagesBad++;
			if (firstPages < 0) { firstPages = at; lastPageIssue = issue; }
		}
		const int undo = cl_edit_undo_count(doc());
		maxUndo = std::max(maxUndo, undo);
		if (undo < 0 || undo > 500 || (undo > 0) != cl_edit_can_undo(doc())) {
			historyBad++;
			if (firstHistory < 0) firstHistory = at;
		}
	}

	void checkEdited(int at, const std::string& before) {
		// Tidy Up's preview isn't an edit until it's kept (Return, or the next edit).
		if (w->tidyActive()) return;
		const std::string after = text();
		if (after == before) return;
		editsChecked++;
		if (w->isDirty()) return;
		// Saved already (autosave ran during the action): the file has it.
		const std::string disk = w->filePath().empty() ? std::string() : shape(readFile(w->filePath()));
		if (disk == after) return;
		editsLost++;
		if (firstLost < 0) {
			firstLost = at;
			fail(format("action %d (%s): the circuit changed, the window says saved, the file is older: ", at, (const char*)gWhat) + firstDifference(before, after));
			dump(format("lost-%d-before.cdl", at), before);
			dump(format("lost-%d-after.cdl", at), after);
		}
	}

	// Nothing half-done (autosave waits for a drag, a gate on the pointer,
	// Tidy Up's preview), then a pause for autosave.
	// Something still under way, which a check of the circuit has to wait out.
	bool inHand() const {
		const Canvas* c = canvas();
		return w->pasteWaiting() || w->isFloating() || w->hasPendingGate() || w->tidyActive() || cl_edit_is_connecting(doc()) ||
		       (c && c->isDragging());
	}

	// Everything put down. What lands while it's being put down (the watchdog
	// runs a menu's Paste or Duplicate on its own timer) is put down too.
	void settle() {
		for (int i = 0; i < 10; i++) {
			settleOnce();
			if (!inHand()) return;
		}
	}

	void settleOnce() {
		pump(150);   // a paste asked for lands (the clipboard answers later)
		// ...and on a busy machine later than that: a paste landing during the
		// pause would float a part, which autosave rightly waits for (CI, seed 4).
		for (int i = 0; i < 100 && w->pasteWaiting(); i++) pump(50);
		Canvas* c = canvas();
		if (c && c->isDragging()) c->cancelDrag();
		if (w->hasPendingGate()) w->clearPendingGate();
		if (w->isFloating()) { double vx = c->width() / 2, vy = c->height() / 2; click(c, vx, vy); }
		if (w->isFloating()) w->cancelFloating();
		if (w->tidyActive()) w->endTidy(true);
		if (cl_edit_is_connecting(doc())) cl_edit_cancel(doc());
		pump(30);
	}

	void pause(int at) {
		// A window the last action opened over this one first (its keys can
		// put a part on the pointer, which autosave rightly waits for).
		waitForWindowsOver();
		settle();
		pump(2700);
		// Something landed during the pause (a paste answered late, or a key
		// to a window as it closed): dropped, as a person would, and the
		// pause given again (CI, seed 4, once the Actions rail narrowed the canvas).
		if (w->isFloating() || w->busyEditing()) {
			settle();
			pump(2700);
		}
		pauses++;
		if (w->filePath().empty() && !cl_document_has_content(doc())) return;   // an empty new circuit isn't kept
		if (w->isDirty()) {
			pausesUnsaved++;
			fail(format("pause at action %d: still unsaved (autosave %s, busy %d, floating %d, tidy %d, connecting %d)", at,
			            w->autosaveId ? "waiting" : "not asked for", w->busyEditing(), w->isFloating(), w->tidyActive(),
			            cl_edit_is_connecting(doc())));
		}
		const std::string onDisk = readFile(w->filePath());
		const std::string now = text();
		if (shape(onDisk) != now) {
			pausesStale++;
			if (firstStale < 0) {
				firstStale = at;
				lastStaleIssue = firstDifference(shape(onDisk), now);
				dump(format("stale-%d-disk.cdl", at), onDisk);
				dump(format("stale-%d-window.cdl", at), cl_document_save_text_ex(doc(), 0));
			}
		}
		// The file opens again to the same circuit.
		char err[256] = "";
		CLDocument* again = cl_document_open_text(onDisk.data(), (long)onDisk.size(), err, sizeof err);
		const std::string rereadFull = again ? std::string(cl_document_save_text_ex(again, 0)) : std::string("(didn't open: ") + err + ")";
		const std::string reread = again ? shape(rereadFull) : rereadFull;
		if (again) cl_document_close(again);
		if (reread != shape(onDisk)) {
			reopenMismatch++;
			if (firstReopen < 0) {
				firstReopen = at;
				lastReopenIssue = firstDifference(shape(onDisk), reread);
				dump(format("reopen-%d-saved.cdl", at), onDisk);
				dump(format("reopen-%d-reopened.cdl", at), rereadFull);
			}
		}
	}

	// Undo some steps, redo them: the circuit is back as it was.
	void undoRedo(int at, int k) {
		// A window the last action opened goes first, as in pause(): its keys
		// and menu items reach the circuit in the middle of this.
		waitForWindowsOver();
		settle();
		if (Canvas* c = canvas()) gtk_widget_grab_focus(c->widget());
		const std::string before = text();
		// A step made meanwhile (a late clipboard event storing an edit while
		// this undoes) clears Redo: then the round trip was interrupted, not wrong.
		const long madeBefore = cl_edit_steps_made(doc());
		// Gates on the pointer aren't placed: Undo takes them back for good, so
		// there'd be no round trip to check. settle() leaves none (a FAIL says so).
		const bool floating = w->isFloating();
		int undone = 0, missed = 0, redoMissed = 0;
		std::string steps;
		for (int i = 0; i < k; i++) {
			if (!cl_edit_can_undo(doc())) break;
			const int was = cl_edit_undo_count(doc());
			steps += std::string(steps.empty() ? "" : ", ") + cl_edit_undo_name(doc());
			tap(top(), GDK_KEY_z, GDK_CONTROL_MASK);
			// (Simulation View takes no undo: nothing to redo then either.)
			if (cl_edit_undo_count(doc()) < was) undone++;
			else missed++;
			if (i % 3 == 2) pump(5);
		}
		for (int i = 0; i < undone; i++) {
			const int was = cl_edit_undo_count(doc());
			if (rng.chance(0.5)) tap(top(), GDK_KEY_Z, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
			else tap(top(), GDK_KEY_y, GDK_CONTROL_MASK);
			if (cl_edit_undo_count(doc()) <= was) redoMissed++;
			if (i % 3 == 2) pump(5);
		}
		pump(10);
		const long madeAfter = cl_edit_steps_made(doc());
		if (madeAfter != madeBefore) {
			roundTripsInterrupted++;
			if (lastInterruptedIssue.empty())
				lastInterruptedIssue = format("first at action %d: %ld new step(s) made during %d undone and redone (the steps, last first: %s)", at,
				                              madeAfter - madeBefore, undone, steps.c_str());
			return;
		}
		roundTrips++;
		const std::string after = text();
		if (after != before) {
			roundTripBad++;
			if (firstRoundTrip < 0) {
				firstRoundTrip = at;
				lastRoundTripIssue = format("%d undone (%d presses undid nothing), %d of %d redone%s; the steps, last first: %s: ", undone, missed,
				                            undone - redoMissed, undone, floating ? ", gates still on the pointer at the start" : "", steps.c_str()) +
				                     firstDifference(before, after);
				printf("  undo then redo at action %d: %s\n", at, lastRoundTripIssue.c_str());
				printDifference(before, after);
				dump(format("undo-%d-before.cdl", at), before);
				dump(format("undo-%d-after.cdl", at), after);
			}
		}
	}

	// A paste that lands just as the check has put everything down (a menu's
	// Paste, run by the watchdog's timer) is on the pointer when Undo comes.
	// Undo then takes it back for good, as Escape does, and Redo rightly has
	// nothing to bring back: the round trip must start with it put down (CI,
	// seed 3: a pasted clock "lost" by undo and redo).
	void latePasteCheck() {
		gWhat = "a paste landing late";
		const Rng kept = rng;   // the session's own actions stay as the seed has them
		settle();
		Canvas* c = canvas();
		if (c == nullptr) return;
		gtk_widget_grab_focus(c->widget());
		const int page = w->currentPage();
		cl_edit_add_gate(doc(), page, "AA_AND2", 0, 0);
		w->edited();
		// Not by key: what's checked here is the paste, which needs something to paste.
		cl_edit_select_all(doc(), page);
		const std::string part = cl_edit_copy(doc(), page);
		gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), part.c_str(), (gint)part.size());
		pump(50);
		const int wrongBefore = roundTripBad;
		int pasted = 0, placed = 0;
		const int tries = 4;
		for (int i = 0; i < tries; i++) {
			const int gates = cl_document_gate_count(doc(), page);
			const long made = cl_edit_steps_made(doc());
			// After settle()'s first wait (150 ms), within its last (30 ms).
			g_timeout_add(158 + 5 * i, [](gpointer d) -> gboolean {
				static_cast<CircuitWindow*>(d)->runAction("win.paste");
				return G_SOURCE_REMOVE;
			}, w);
			undoRedo(0, 1);
			if (cl_edit_steps_made(doc()) > made) pasted++;
			if (cl_document_gate_count(doc(), page) > gates) placed++;
		}
		check(!part.empty() && roundTripBad == wrongBefore && pasted == tries && placed == tries,
		      format("a paste landing as a round trip starts is put down first: undo then redo keeps it (%d wrong; %d of %d pasted, %d kept)",
		             roundTripBad - wrongBefore, pasted, tries, placed));
		settle();
		while (cl_edit_can_undo(doc())) cl_edit_undo(doc());
		w->edited();
		pump(50);
		rng = kept;
	}

	// ---- Windows over the circuit window: poked at, then closed ----------------

	struct Seen { double since; int pokes, wanted, closes; bool settings; };
	std::map<GtkWidget*, Seen> seen;

	static bool isCircuitWindow(GtkWidget* t) {
		for (CircuitWindow* c : circuitWindows()) if (GTK_WIDGET(c->window()) == t) return true;
		return false;
	}

	static GtkWidget* menuIn(GtkWidget* t) {
		GtkWidget* child = GTK_IS_BIN(t) ? gtk_bin_get_child(GTK_BIN(t)) : nullptr;
		return child && GTK_IS_MENU(child) ? child : nullptr;
	}

	static void collect(GtkWidget* wdg, GType type, std::vector<GtkWidget*>& out) {
		if (G_TYPE_CHECK_INSTANCE_TYPE(wdg, type) && gtk_widget_is_sensitive(wdg) && gtk_widget_get_visible(wdg)) out.push_back(wdg);
		if (GTK_IS_CONTAINER(wdg)) {
			GList* kids = gtk_container_get_children(GTK_CONTAINER(wdg));
			for (GList* k = kids; k; k = k->next) collect(GTK_WIDGET(k->data), type, out);
			g_list_free(kids);
		}
	}

	// A menu: one of its items run (a safe one), or closed.
	void pokeMenu(GtkWidget* menu) {
		menusSeen++;
		std::vector<GtkWidget*> items;
		GList* kids = gtk_container_get_children(GTK_CONTAINER(menu));
		for (GList* k = kids; k; k = k->next) {
			GtkWidget* it = GTK_WIDGET(k->data);
			if (!GTK_IS_MENU_ITEM(it) || GTK_IS_SEPARATOR_MENU_ITEM(it) || !gtk_widget_is_sensitive(it) || !gtk_widget_get_visible(it)) continue;
			if (gtk_menu_item_get_submenu(GTK_MENU_ITEM(it))) continue;
			const char* action = GTK_IS_ACTIONABLE(it) ? gtk_actionable_get_action_name(GTK_ACTIONABLE(it)) : nullptr;
			// A menu bar's items (made from its model) don't say their action:
			// never run blind (File's would print, open or quit).
			if (action == nullptr && strcmp(G_OBJECT_TYPE_NAME(it), "GtkModelMenuItem") == 0) continue;
			if (safeMenuAction(action)) items.push_back(it);
		}
		g_list_free(kids);
		if (!items.empty() && rng.chance(0.6)) {
			GtkWidget* it = items[(size_t)rng.below((int)items.size())];
			menuItemsRun++;
			gtk_menu_shell_activate_item(GTK_MENU_SHELL(menu), it, TRUE);
		} else {
			// Closed from its top: a menu bar's menu closed on its own would
			// leave the bar holding the pointer and the keys.
			GtkWidget* top = menu;
			for (int depth = 0; depth < 8 && GTK_IS_MENU(top); depth++) {
				GtkWidget* item = gtk_menu_get_attach_widget(GTK_MENU(top));
				GtkWidget* parent = item ? gtk_widget_get_parent(item) : nullptr;
				if (!parent || !GTK_IS_MENU_SHELL(parent)) break;
				top = parent;
			}
			gtk_menu_shell_cancel(GTK_MENU_SHELL(top));
		}
	}

	// Settings: a few of its switches, boxes and lists changed (not Shortcuts
	// or Sync: those take the keys or reach the internet).
	void pokeSettings(GtkWidget* t) {
		std::vector<GtkWidget*> found;
		collect(t, GTK_TYPE_SWITCH, found);
		collect(t, GTK_TYPE_TOGGLE_BUTTON, found);
		collect(t, GTK_TYPE_COMBO_BOX, found);
		if (found.empty()) return;
		GtkWidget* c = found[(size_t)rng.below((int)found.size())];
		if (GTK_IS_SWITCH(c)) gtk_switch_set_active(GTK_SWITCH(c), !gtk_switch_get_active(GTK_SWITCH(c)));
		else if (GTK_IS_TOGGLE_BUTTON(c)) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(c)));
		else if (GTK_IS_COMBO_BOX(c)) {
			GtkTreeModel* m = gtk_combo_box_get_model(GTK_COMBO_BOX(c));
			const int n = m ? gtk_tree_model_iter_n_children(m, nullptr) : 0;
			if (n > 0) gtk_combo_box_set_active(GTK_COMBO_BOX(c), rng.below(n));
		}
	}

	// Anything else over the window (a question, a drawn sheet, a dialog):
	// clicks and keys inside it.
	void pokeWindow(GtkWidget* t) {
		GtkWidget* target = t;
		// The deepest window-owning drawing area (a sheet's), else the window.
		std::vector<GtkWidget*> areas;
		collect(t, GTK_TYPE_DRAWING_AREA, areas);
		if (!areas.empty()) target = areas[(size_t)rng.below((int)areas.size())];
		const int ww = gtk_widget_get_allocated_width(target), hh = gtk_widget_get_allocated_height(target);
		if (rng.chance(0.65) && ww > 4 && hh > 4 && !GTK_IS_FILE_CHOOSER(t)) {
			const double x = 2 + rng.unit() * (ww - 4), y = 2 + rng.unit() * (hh - 4);
			motion(target, x, y, 0);
			button(target, GDK_BUTTON_PRESS, x, y, 1, 0);
			button(target, GDK_BUTTON_RELEASE, x, y, 1, GDK_BUTTON1_MASK);
		} else {
			static const guint keys[] = { GDK_KEY_Tab, GDK_KEY_Down, GDK_KEY_Up, GDK_KEY_Left, GDK_KEY_Right, GDK_KEY_a, GDK_KEY_1, GDK_KEY_space };
			tap(t, keys[rng.below(G_N_ELEMENTS(keys))]);
		}
	}

	// Every window over the circuit window, looked at: poked a few times, then
	// asked to close (Escape, then its close button); one that won't is a FAIL.
	// Show Me Around's checks drive the welcome and What's New themselves.
	bool watchPaused = false;

	void watch() {
		if (watchPaused) return;
		const double now = nowMs();
		GList* all = gtk_window_list_toplevels();
		std::vector<GtkWidget*> tops;
		// Held while looked at: closing one can take others with it (its popups).
		for (GList* l = all; l; l = l->next) tops.push_back(GTK_WIDGET(g_object_ref(l->data)));
		g_list_free(all);
		struct Unref {
			std::vector<GtkWidget*>& v;
			~Unref() { for (GtkWidget* t : v) g_object_unref(t); }
		} unref{ tops };
		std::set<GtkWidget*> present;
		for (GtkWidget* t : tops) {
			if (gtk_widget_in_destruction(t) || !gtk_widget_get_visible(t) || isCircuitWindow(t)) continue;
			GtkWidget* menu = menuIn(t);
			const bool popup = gtk_window_get_window_type(GTK_WINDOW(t)) == GTK_WINDOW_POPUP;
			if (popup && !menu) continue;   // a tooltip
			present.insert(t);
			auto it = seen.find(t);
			if (it == seen.end()) {
				const bool settingsWin = strcmp(gtk_widget_get_name(t), "settings") == 0;
				Seen s{ now, 0, menu ? 0 : rng.below(settingsWin ? 6 : 4), 0, settingsWin };
				it = seen.emplace(t, s).first;
				if (!menu) modalsSeen++;
				continue;
			}
			Seen& s = it->second;
			if (now - s.since < 140) continue;
			s.since = now;
			if (menu) { pokeMenu(menu); continue; }
			const bool settingsWin = strcmp(gtk_widget_get_name(t), "settings") == 0;
			if (s.pokes < s.wanted) {
				s.pokes++;
				if (settingsWin) {
					if (rng.chance(0.3)) tap(t, GDK_KEY_Tab, GDK_CONTROL_MASK);   // the next page (General -> Toolbar only)
					pokeSettings(t);
				} else {
					pokeWindow(t);
				}
				continue;
			}
			// Close it as a person would: Escape (or Return on a question), then its close button.
			s.closes++;
			if (s.closes <= 3) {
				const bool plainWindow = !GTK_IS_DIALOG(t) && !settingsWin;
				tap(t, plainWindow && rng.chance(0.3) ? GDK_KEY_Return : GDK_KEY_Escape);
			} else if (s.closes <= 6) {
				gtk_window_close(GTK_WINDOW(t));
			} else {
				stuckWindows++;
				const char* title = gtk_window_get_title(GTK_WINDOW(t));
				fail(format("a window (\"%s\") didn't close on Escape or its close button", title ? title : gtk_widget_get_name(t)));
				gtk_widget_destroy(t);
			}
		}
		for (auto it = seen.begin(); it != seen.end();) {
			if (present.count(it->first)) { ++it; continue; }
			if (it->second.settings) settingsClosed = true;
			it = seen.erase(it);
		}
	}

	static gboolean watchCb(gpointer) {
		if (!gActive || current == nullptr) return G_SOURCE_REMOVE;
		// The next look first: a window opened from here (a question over a
		// question) runs its own loop, and still gets looked at.
		g_timeout_add(70, watchCb, nullptr);
		guarded("the session's watchdog", [] { current->watch(); });
		return G_SOURCE_REMOVE;
	}

	// Windows over the circuit window (a question, Settings, a menu), as the
	// watchdog sees them. A modal one or a menu has the keyboard while it's up
	// (its grab): keys sent to the circuit window go to it instead.
	static int windowsOver() {
		int n = 0;
		GList* all = gtk_window_list_toplevels();
		for (GList* l = all; l; l = l->next) {
			GtkWidget* t = GTK_WIDGET(l->data);
			if (gtk_widget_in_destruction(t) || !gtk_widget_get_visible(t) || isCircuitWindow(t)) continue;
			if (gtk_window_get_window_type(GTK_WINDOW(t)) == GTK_WINDOW_POPUP && !menuIn(t)) continue;   // a tooltip
			n++;
		}
		g_list_free(all);
		return n;
	}

	// The checks below that type into the window wait for the watchdog to
	// close what the last action opened over it (it pokes a window a few
	// times first, so a second or so). Returns how many were still open after.
	int waitForWindowsOver() {
		for (int i = 0; i < 100 && windowsOver() > 0; i++) pump(100);
		return windowsOver();
	}

	// The settings file has what's in memory (a setting changed in Settings was saved).
	void checkPrefs() {
		gchar* file = g_build_filename(g_get_user_config_dir(), "CedarLogic", "native.ini", nullptr);
		const std::string path = file;
		g_free(file);
		auto load = [](const std::string& p) {
			std::map<std::string, std::string> kv;
			GKeyFile* k = g_key_file_new();
			if (g_key_file_load_from_file(k, p.c_str(), G_KEY_FILE_NONE, nullptr)) {
				gsize n = 0;
				gchar** keys = g_key_file_get_keys(k, "CedarLogic", &n, nullptr);
				for (gsize i = 0; keys && i < n; i++) {
					gchar* v = g_key_file_get_value(k, "CedarLogic", keys[i], nullptr);
					kv[keys[i]] = v ? v : "";
					g_free(v);
				}
				g_strfreev(keys);
			}
			g_key_file_free(k);
			return kv;
		};
		const auto onDisk = load(path);
		prefs().save();
		const auto inMemory = load(path);
		prefsChecks++;
		static const std::set<std::string> geometry = { "windowWidth", "windowHeight", "windowMaximized", "recent", "lastCircuit", "lastFolder" };
		for (const auto& kv : inMemory) {
			if (geometry.count(kv.first)) continue;
			auto d = onDisk.find(kv.first);
			if (d == onDisk.end() || d->second != kv.second) {
				prefsUnsaved++;
				if (lastPrefsIssue.empty())
					lastPrefsIssue = kv.first + " is " + kv.second + " in the app, " + (d == onDisk.end() ? std::string("missing") : d->second) + " in the file";
				break;
			}
		}
	}

	// ---- The actions -----------------------------------------------------------

	void placePart() {
		Canvas* c = canvas();
		if (!w->canEdit()) { w->runAction(w->simView() ? "win.sim-view" : "win.lock"); return; }
		const char* part = kParts[rng.below(rng.chance(0.85) ? 8 : (int)G_N_ELEMENTS(kParts))];
		// As the side panel's tile does: on the pointer at the next move, dropped with a click.
		w->addGateOnNextMove(part);
		const double vx = 30 + rng.unit() * (c->width() - 60), vy = 30 + rng.unit() * (c->height() - 60);
		motion(c->widget(), vx - 5, vy - 3, 0);
		pump(10);
		motion(c->widget(), vx, vy, 0);
		pump(10);
		if (rng.chance(0.08)) {
			// Changed their mind: Escape. The gate was never placed, so Redo
			// mustn't bring it back.
			const bool floating = w->isFloating();
			const bool couldRedo = cl_edit_can_redo(doc());
			const int gatesBefore = cl_document_gate_count(doc(), w->currentPage());
			tap(top(), GDK_KEY_Escape);
			pump(10);
			if (floating && !couldRedo) {
				escapes++;
				const int gatesAfterEscape = cl_document_gate_count(doc(), w->currentPage());
				tap(top(), GDK_KEY_Z, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
				pump(10);
				if (cl_document_gate_count(doc(), w->currentPage()) > gatesAfterEscape) {
					escapesBack++;
					if (escapesBack == 1)
						fail(format("action %d: a gate on the pointer, Escape, then Redo: the gate came back (%d gates, %d before)", (int)gStep,
						            cl_document_gate_count(doc(), w->currentPage()), gatesBefore - 1));
				}
			}
			return;
		}
		click(c, vx, vy);
	}

	void wire(bool toWire) {
		Canvas* c = canvas();
		std::vector<Spot> ps = parts();
		if (ps.size() < 2) { placePart(); return; }
		const Spot& a = ps[(size_t)rng.below((int)ps.size())];
		const Spot& b = ps[(size_t)rng.below((int)ps.size())];
		double ax, ay, bx, by;
		if (!pinOf(a, ax, ay)) return;
		if (toWire) { if (!wirePoint(b, bx, by) && !pinOf(b, bx, by)) return; }
		else if (!pinOf(b, bx, by)) return;
		double vx0, vy0, vx1, vy1;
		toView(c, ax, ay, vx0, vy0);
		toView(c, bx, by, vx1, vy1);
		if (!inView(c, vx0, vy0) || !inView(c, vx1, vy1)) { w->runAction("win.zoom-fit"); pump(200); return; }
		if (rng.chance(0.2)) {
			// Click the pin, then click the target.
			click(c, vx0, vy0);
			pump(10);
			motion(c->widget(), (vx0 + vx1) / 2, (vy0 + vy1) / 2, 0);
			pump(10);
			click(c, vx1, vy1);
		} else {
			drag(c->widget(), vx0, vy0, vx1, vy1, 3 + rng.below(6), 0);
		}
	}

	void dragSomething() {
		Canvas* c = canvas();
		std::vector<Spot> ps = parts();
		double x0, y0;
		if (!ps.empty() && rng.chance(0.75)) {
			const Spot& s = ps[(size_t)rng.below((int)ps.size())];
			toView(c, s.x + (rng.unit() - 0.5), s.y + (rng.unit() - 0.5), x0, y0);
			if (!inView(c, x0, y0)) { w->runAction("win.zoom-fit"); pump(200); return; }
		} else {
			x0 = 10 + rng.unit() * (c->width() - 20);
			y0 = 10 + rng.unit() * (c->height() - 20);
		}
		const double x1 = std::min(std::max(x0 + (rng.unit() - 0.5) * 300, 4.0), c->width() - 4);
		const double y1 = std::min(std::max(y0 + (rng.unit() - 0.5) * 240, 4.0), c->height() - 4);
		const guint state = rng.chance(0.15) ? GDK_SHIFT_MASK : 0;
		const bool escape = rng.chance(0.12);
		drag(c->widget(), x0, y0, x1, y1, 3 + rng.below(12), state, 1, !escape);
		if (escape) {
			// Escape mid-drag, then the button comes up.
			tap(top(), GDK_KEY_Escape);
			pump(10);
			button(c->widget(), GDK_BUTTON_RELEASE, x1, y1, 1, GDK_BUTTON1_MASK);
		} else if (rng.chance(0.15)) {
			// C while moving: connect to what's near.
			tap(top(), GDK_KEY_c);
		}
	}

	void boxThenDrag() {
		Canvas* c = canvas();
		const double x0 = 10 + rng.unit() * (c->width() / 2), y0 = 10 + rng.unit() * (c->height() / 2);
		drag(c->widget(), x0, y0, x0 + 80 + rng.unit() * (c->width() / 2), y0 + 60 + rng.unit() * (c->height() / 2), 4, 0);
		pump(20);
		dragSomething();
	}

	void tabStrip() {
		const int pane = w->splitOpen() ? rng.below(2) : 0;
		TabStrip* s = w->strips[pane];
		GtkWidget* a = s ? s->widget() : nullptr;
		if (a == nullptr || !gtk_widget_get_mapped(a)) return;
		const double sw = gtk_widget_get_allocated_width(a);
		const double x = 6 + rng.unit() * std::min(sw - 12, 160.0 * (w->panePages(pane).size() + 1));
		const double y = TabStrip::stripHeight() / 2;
		const int roll = rng.below(10);
		if (roll < 4) {
			motion(a, x, y, 0);
			button(a, GDK_BUTTON_PRESS, x, y, 1, 0);
			button(a, GDK_BUTTON_RELEASE, x, y, 1, GDK_BUTTON1_MASK);
		} else if (roll < 6) {
			// Along the strip (reorder), or down onto the canvas (split, or move to the other side).
			const bool down = rng.chance(0.4);
			drag(a, x, y, down ? x + (rng.unit() - 0.3) * 500 : x + (rng.unit() - 0.5) * 400, down ? 200 + rng.unit() * 300 : y, 6, 0);
		} else if (roll < 8) {
			motion(a, x, y, 0);
			button(a, GDK_BUTTON_PRESS, x, y, 2, 0);   // middle-click closes
			button(a, GDK_BUTTON_RELEASE, x, y, 2, GDK_BUTTON2_MASK);
		} else {
			motion(a, x, y, 0);
			button(a, GDK_BUTTON_PRESS, x, y, 3, 0);   // its menu
			button(a, GDK_BUTTON_RELEASE, x, y, 3, GDK_BUTTON3_MASK);
		}
	}

	void drawInk() {
		Canvas* c = canvas();
		if (!w->drawing()) { tap(top(), GDK_KEY_p, GDK_CONTROL_MASK | GDK_MOD1_MASK); pump(10); }
		if (!w->drawing()) return;
		static const guint tools[] = { GDK_KEY_p, GDK_KEY_h, GDK_KEY_e, GDK_KEY_1, GDK_KEY_2, GDK_KEY_3 };
		if (rng.chance(0.4)) tap(top(), tools[rng.below(G_N_ELEMENTS(tools))]);
		const double x0 = 20 + rng.unit() * (c->width() - 40), y0 = 20 + rng.unit() * (c->height() - 40);
		drag(c->widget(), x0, y0, x0 + (rng.unit() - 0.5) * 200, y0 + (rng.unit() - 0.5) * 160, 4 + rng.below(10), 0);
		if (rng.chance(0.35)) tap(top(), GDK_KEY_Escape);   // done drawing
	}

	void typeNotes() {
		if (!w->notesShown()) { tap(top(), GDK_KEY_n, GDK_CONTROL_MASK | GDK_MOD1_MASK); pump(20); }
		NotesPane* n = w->notesPane();
		if (n == nullptr || !w->notesShown()) return;
		std::vector<GtkWidget*> views;
		collect(n->widget(), GTK_TYPE_TEXT_VIEW, views);
		if (views.empty()) return;
		gtk_widget_grab_focus(views[0]);
		static const char* words[] = { "Lab 6 ", "check the clock ", "Q goes high ", "\n", "AND then OR " };
		for (const char* p = words[rng.below(G_N_ELEMENTS(words))]; *p; p++) tap(top(), *p == '\n' ? GDK_KEY_Return : gdk_unicode_to_keyval((guint32)(unsigned char)*p));
		if (rng.chance(0.3)) tap(top(), GDK_KEY_z, GDK_CONTROL_MASK);   // the notes' own undo
		if (rng.chance(0.5)) { if (Canvas* c = canvas()) gtk_widget_grab_focus(c->widget()); }
		if (rng.chance(0.3)) tap(top(), GDK_KEY_n, GDK_CONTROL_MASK | GDK_MOD1_MASK);
	}

	void findBar() {
		tap(top(), GDK_KEY_f, GDK_CONTROL_MASK);
		pump(20);
		static const char* queries[] = { "and", "led", "to", "clock", "xyz", "a" };
		for (const char* p = queries[rng.below(G_N_ELEMENTS(queries))]; *p; p++) tap(top(), gdk_unicode_to_keyval((guint32)(unsigned char)*p));
		pump(10);
		for (int i = rng.below(4); i > 0; i--) tap(top(), GDK_KEY_Return, rng.chance(0.3) ? GDK_SHIFT_MASK : 0);
		if (rng.chance(0.3)) tap(top(), GDK_KEY_F3);
		if (rng.chance(0.7)) tap(top(), GDK_KEY_Escape);
		if (Canvas* c = canvas()) if (rng.chance(0.5)) gtk_widget_grab_focus(c->widget());
	}

	void selectOne() {
		std::vector<Spot> ps = parts();
		if (ps.empty()) return;
		const Spot& s = ps[(size_t)rng.below((int)ps.size())];
		Canvas* c = canvas();
		double vx, vy;
		toView(c, s.x, s.y, vx, vy);
		if (!inView(c, vx, vy)) { w->runAction("win.zoom-fit"); pump(200); toView(c, s.x, s.y, vx, vy); }
		if (inView(c, vx, vy)) click(c, vx, vy);
	}

	void gateSettings() {
		selectOne();
		Canvas* c = canvas();
		if (rng.chance(0.5)) {
			std::vector<Spot> ps = parts();
			if (ps.empty()) return;
			const Spot& s = ps[(size_t)rng.below((int)ps.size())];
			double vx, vy;
			toView(c, s.x, s.y, vx, vy);
			if (!inView(c, vx, vy)) return;
			// A double-click, as GTK sends one.
			motion(c->widget(), vx, vy, 0);
			button(c->widget(), GDK_BUTTON_PRESS, vx, vy, 1, 0);
			button(c->widget(), GDK_BUTTON_RELEASE, vx, vy, 1, GDK_BUTTON1_MASK);
			button(c->widget(), GDK_BUTTON_PRESS, vx, vy, 1, 0);
			button(c->widget(), GDK_2BUTTON_PRESS, vx, vy, 1, 0);
			button(c->widget(), GDK_BUTTON_RELEASE, vx, vy, 1, GDK_BUTTON1_MASK);
		} else {
			w->runAction("win.gate-settings");
		}
	}

	void rightClick() {
		Canvas* c = canvas();
		std::vector<Spot> ps = parts();
		double vx = 20 + rng.unit() * (c->width() - 40), vy = 20 + rng.unit() * (c->height() - 40);
		if (!ps.empty() && rng.chance(0.6)) {
			const Spot& s = ps[(size_t)rng.below((int)ps.size())];
			double px = s.x, py = s.y;
			if (rng.chance(0.4)) pinOf(s, px, py);
			toView(c, px, py, vx, vy);
			if (!inView(c, vx, vy)) return;
		}
		motion(c->widget(), vx, vy, 0);
		button(c->widget(), GDK_BUTTON_PRESS, vx, vy, 3, 0);
		button(c->widget(), GDK_BUTTON_RELEASE, vx, vy, 3, GDK_BUTTON3_MASK);
	}

	void zoomAround() {
		Canvas* c = canvas();
		const double vx = rng.unit() * c->width(), vy = rng.unit() * c->height();
		switch (rng.below(6)) {
		case 0: for (int i = rng.below(4) + 1; i > 0; i--) scroll(c->widget(), vx, vy, rng.chance(0.5) ? -1 : 1, 0); break;
		case 1: scroll(c->widget(), vx, vy, rng.chance(0.5) ? -1 : 1, GDK_CONTROL_MASK); break;
		case 2: drag(c->widget(), vx, vy, vx + (rng.unit() - 0.5) * 300, vy + (rng.unit() - 0.5) * 300, 5, 0, 2); break;   // middle-drag pans
		case 3: tap(top(), GDK_KEY_0, GDK_CONTROL_MASK); break;
		case 4: tap(top(), rng.chance(0.5) ? GDK_KEY_equal : GDK_KEY_minus, GDK_CONTROL_MASK); break;
		default:   // Space: a tap fits the page, held while dragging pans
			key(top(), GDK_KEY_space, 0, true);
			if (rng.chance(0.5)) drag(c->widget(), vx, vy, vx + 80, vy + 40, 3, 0);
			key(top(), GDK_KEY_space, 0, false);
			break;
		}
	}

	// Tidy Up while drawing, then Undo with its preview up (the Mac's random
	// session met both at seed 1, action 1788): Escape is the preview's Put
	// Back, not the end of Draw (it once only ended Draw and left the preview
	// up); Undo keeps the preview and takes it back, Redo brings it again,
	// one step each.
	void tidyWhileDrawing(int at) {
		settle();
		if (const int over = waitForWindowsOver()) printf("note  Tidy Up while drawing: %d window(s) still over the circuit\n", over);
		if (!w->canEdit()) { if (w->simView()) w->toggleSimView(); if (w->locked()) w->toggleLock(); }
		if (w->drawing()) w->setDrawing(false);
		Canvas* c = canvas();
		if (c == nullptr) return;
		gtk_widget_grab_focus(c->widget());
		// Parts of its own for the tidy to move (the page's may all sit tidy,
		// or locked in place, or the page be a new one): ANDs piled up in one
		// column near the middle of the view, which Keep my layout spreads
		// apart (apart in their own columns they may be tidy already).
		bool tidies = false;
		for (int i = 0; i < 5 && !tidies; i++) {
			const double vx = c->width() / 2 + 3 * i, vy = c->height() / 2 + 7 * i;
			w->addGateOnNextMove("AA_AND2");
			motion(c->widget(), vx - 5, vy - 3, 0);
			pump(10);
			motion(c->widget(), vx, vy, 0);
			pump(10);
			if (w->isFloating()) click(c, vx, vy);
			if (w->isFloating()) w->cancelFloating();
			w->selectNone();
			w->tidy();
			pump(10);
			tidies = w->tidyActive();
			if (tidies) w->endTidy(false);
			pump(10);
		}
		if (!tidies) printf("note  Tidy Up found nothing to do with %d gates on the page (mode %d)\n", cl_document_gate_count(doc(), w->currentPage()), prefs().tidyMode);
		w->setDrawing(true);
		pump(10);
		gtk_widget_grab_focus(c->widget());
		const std::string before = text();
		tap(top(), GDK_KEY_S, GDK_SHIFT_MASK);
		pump(10);
		const bool drawPreviewed = w->tidyActive();
		tap(top(), GDK_KEY_Escape);
		pump(10);
		const bool stillUp = w->tidyActive(), drawingOn = w->drawing();
		check(drawPreviewed && !stillUp && text() == before && drawingOn,
		      format("gestures: Tidy Up's preview while drawing, Put Back (Escape) leaves the circuit as it was (preview %s, %s, drawing %s; Edit > Tidy Up %s)",
		             drawPreviewed ? "up" : "never up", stillUp ? "still up" : "gone", drawingOn ? "still on" : "off",
		             tidies ? "showed one" : "found nothing to do"));
		if (w->tidyActive()) w->endTidy(false);
		w->setDrawing(false);
		pump(10);
		gtk_widget_grab_focus(c->widget());
		// Undo with the preview up: the tidy is kept (one step), then taken
		// back. (At the full 500-step history keeping it drops the oldest.)
		const std::string untidied = text();
		const int kept = std::min(cl_edit_undo_count(doc()) + 1, 500);
		tap(top(), GDK_KEY_S, GDK_SHIFT_MASK);
		pump(10);
		const bool undoPreviewed = w->tidyActive();
		const std::string tidied = text();
		tap(top(), GDK_KEY_z, GDK_CONTROL_MASK);
		pump(10);
		const int afterUndo = cl_edit_undo_count(doc());
		check(undoPreviewed && !w->tidyActive() && text() == untidied && afterUndo == kept - 1 && cl_edit_can_redo(doc()),
		      format("gestures: Undo with Tidy Up's preview up takes it back, in step (%d undo steps for %d; the preview %s)", afterUndo,
		             kept - 1, tidied == untidied ? "changed nothing in the file" : "moved things"));
		tap(top(), GDK_KEY_y, GDK_CONTROL_MASK);
		pump(10);
		const int afterRedo = cl_edit_undo_count(doc());
		check(text() == tidied && afterRedo == kept && !w->tidyActive(),
		      format("gestures: and Redo brings the tidy back as it was shown, in step (%d undo steps for %d)", afterRedo, kept));
		checkPages(at);
		pause(at);
	}

	// The engine's history, past its 500 steps: every step is still saved, and
	// undoing everything then redoing it brings the circuit back.
	// What has the keys now, for a FAIL line: the window's focus widget,
	// GTK's grab, the windows over it, and the canvas's state.
	std::string keyState() {
		Canvas* c = canvas();
		GtkWidget* focus = gtk_window_get_focus(w->window());
		GtkWidget* grab = gtk_grab_get_current();
		GtkWidget* grabTop = grab ? gtk_widget_get_toplevel(grab) : nullptr;
		const char* grabTitle = grabTop && GTK_IS_WINDOW(grabTop) ? gtk_window_get_title(GTK_WINDOW(grabTop)) : nullptr;
		return format("focus %s%s, grab %s (%s), %d window(s) over it, canvas %s, %d gates on page %d, floating %d, pending %d, tidy %d, "
		              "editable %d, drawing %d, walk %d, welcome %d, active %d",
		              focus ? G_OBJECT_TYPE_NAME(focus) : "none", focus && c && focus == c->widget() ? " (the canvas)" : "",
		              grab ? G_OBJECT_TYPE_NAME(grab) : "none", grabTitle ? grabTitle : (grabTop ? gtk_widget_get_name(grabTop) : "-"), windowsOver(),
		              c ? (gtk_widget_get_mapped(c->widget()) ? "mapped" : "not mapped") : "none", cl_document_gate_count(doc(), w->currentPage()),
		              w->currentPage(), w->isFloating(), w->hasPendingGate(), w->tidyActive(), w->canEdit(), w->drawing(), showme::active(),
		              welcome::window() != nullptr, gtk_window_is_active(w->window()));
	}

	// Ctrl+A, as a person presses it, until it has selected something: first
	// whatever had the keys is put away (a window over the circuit, a grab,
	// Show Me Around, a part on the pointer) and the keyboard is on the
	// canvas, so the nudges after it move something. False (with why) when
	// three tries selected nothing.
	bool selectAllByKey(std::string& why) {
		for (int attempt = 0; attempt < 3; attempt++) {
			waitForWindowsOver();
			if (showme::active()) showme::stop();
			settle();
			Canvas* c = canvas();
			if (c == nullptr) { why = "no canvas"; return false; }
			if (cl_document_gate_count(doc(), w->currentPage()) == 0) { placePart(); settle(); }
			// The keyboard on the canvas, and no grab elsewhere (a window going
			// away hands both back on its own time).
			for (int i = 0; i < 50; i++) {
				if (gtk_window_get_focus(w->window()) != c->widget()) gtk_widget_grab_focus(c->widget());
				if (gtk_window_get_focus(w->window()) == c->widget() && gtk_grab_get_current() == nullptr && gtk_widget_get_mapped(c->widget())) break;
				pump(40);
			}
			tap(top(), GDK_KEY_a, GDK_CONTROL_MASK);
			pump(30);
			if (w->hasSelection()) {
				if (attempt > 0) printf("  (Ctrl+A selected on try %d; before: %s)\n", attempt + 1, why.c_str());
				return true;
			}
			why += (why.empty() ? "" : "; ") + format("try %d: ", attempt + 1) + keyState();
		}
		return false;
	}

	void longHistory(int at) {
		settle();
		// The action just before may have opened a window over this one (a
		// question, a menu): while it's up it has the keys, and every nudge
		// went to it (CI, seed 4: 48 steps, the ones from before, after 520
		// nudges). Wait for the watchdog to close it, as a person would.
		const int over = waitForWindowsOver();
		if (!w->canEdit()) { if (w->simView()) w->toggleSimView(); if (w->locked()) w->toggleLock(); }
		if (w->drawing()) w->setDrawing(false);
		if (Canvas* c = canvas()) gtk_widget_grab_focus(c->widget());
		if (cl_document_gate_count(doc(), w->currentPage()) == 0) placePart();
		settle();   // a part placePart left on the pointer is dropped
		w->runAction("win.unlock-all");
		std::string why;
		const bool selected = selectAllByKey(why);
		if (!selected) printf("  (Ctrl+A: %s)\n", why.c_str());
		// Each nudge is a step of its own (the engine merges none), so 520 of
		// them always fill the history, whatever was on it before.
		const long made0 = cl_edit_steps_made(doc());
		const int nudges = 520;
		for (int i = 0; i < nudges; i++) {
			tap(top(), (i & 1) ? GDK_KEY_Left : GDK_KEY_Right);
			if (i % 20 == 19) { pump(3); checkPages(at); }
		}
		pump(20);
		const int steps = cl_edit_undo_count(doc());
		const long made = cl_edit_steps_made(doc()) - made0;
		check(steps == 500 && made == nudges,
		      format("the history holds the engine's 500 steps after %d nudges (%d; %ld nudges made a step", nudges, steps, made) +
		          (selected ? std::string() : std::string("; Ctrl+A selected nothing")) +
		          (over ? format("; %d window(s) over the circuit didn't close", over) : std::string()) + ")");
		check(w->isDirty() || shape(readFile(w->filePath())) == text(), "nudges past the 500th step leave the window unsaved");
		const std::string moved = text();
		int undone = 0;
		while (cl_edit_can_undo(doc()) && undone < 600) {
			tap(top(), GDK_KEY_z, GDK_CONTROL_MASK);
			undone++;
			if (undone % 25 == 0) pump(2);
		}
		tap(top(), GDK_KEY_z, GDK_CONTROL_MASK);   // one more: nothing left (a bell)
		int redone = 0;
		while (cl_edit_can_redo(doc()) && redone < 600) {
			tap(top(), GDK_KEY_y, GDK_CONTROL_MASK);
			redone++;
			if (redone % 25 == 0) pump(2);
		}
		pump(20);
		check(undone == redone && text() == moved,
		      format("undoing all %d steps and redoing them brings the circuit back (%d redone)", undone, redone) +
		          (text() == moved ? std::string() : ": " + firstDifference(moved, text())));
		pause(at);
		check(!w->isDirty() && shape(readFile(w->filePath())) == text(), "after the long history the file on disk is the circuit");
	}

	// The circuit reloaded from its file in place (Version History's
	// restore, another device's change): the window carries on.
	void reload() {
		settle();
		if (w->filePath().empty() || w->isDirty()) { tap(top(), GDK_KEY_s, GDK_CONTROL_MASK); pump(40); }
		if (w->filePath().empty()) return;
		const unsigned stamp = w->editStamp();
		if (rng.chance(0.5)) w->reloadForSync("Reloaded by the session check.");
		else w->reloadFromDisk("");
		// The pictures kept of the circuit (the minimap's) are keyed on the
		// edit stamp: a circuit replaced in place has to move it.
		if (w->editStamp() == stamp) {
			staleStamps++;
			if (staleStamps == 1) fail(format("action %d: the circuit was reloaded in place and the window's edit stamp didn't move (the minimap keeps the old picture)", (int)gStep));
		}
	}

	void act(int a) {
		static const char* names[] = {
			"place a part", "wire pin to pin", "wire pin to wire", "drag", "box then drag", "click", "rotate (R)",
			"delete", "cut", "copy", "paste", "duplicate", "nudge", "undo", "redo", "undo and redo", "new tab",
			"close tab", "next tab", "reopen tab", "tab strip", "split view", "switch side", "Simulation View",
			"run or pause", "step", "Step Clock", "scope", "truth table", "find", "gate settings", "Settings",
			"draw", "notes", "Straighten", "Tidy Up", "lock", "lock in place", "save", "reload", "zoom and pan",
			"right-click", "select all", "F10 (the menus)", "connect nearby", "dark mode", "focus mode", "add a gate (A)",
			"canvas drawing path", "duplicate the circuit", "Ctrl+Tab held",
		};
		static const int weights[] = {
			12, 7, 4, 10, 3, 4, 3,
			3, 1, 2, 2, 2, 3, 5, 3, 3, 2,
			2, 2, 1, 4, 2, 2, 2,
			2, 2, 1, 2, 1, 2, 2, 1,
			2, 1, 2, 2, 1, 1, 1, 1, 4,
			3, 2, 1, 1, 1, 1, 1,
			1, 1, 2,
		};
		static_assert(G_N_ELEMENTS(names) == G_N_ELEMENTS(weights), "a weight for each action");
		int total = 0;
		for (int x : weights) total += x;
		int pick = rng.below(total), which = 0;
		while (pick >= weights[which]) pick -= weights[which++];
		gWhat = names[which];
		counts[which]++;
		Canvas* c = canvas();
		if (c == nullptr) return;
		GtkWidget* t = top();
		switch (which) {
		case 0: placePart(); break;
		case 1: wire(false); break;
		case 2: wire(true); break;
		case 3: dragSomething(); break;
		case 4: boxThenDrag(); break;
		case 5: click(c, rng.unit() * c->width(), rng.unit() * c->height()); break;
		case 6: if (rng.chance(0.5)) selectOne(); tap(t, GDK_KEY_r); break;
		case 7: if (rng.chance(0.6)) selectOne(); tap(t, rng.chance(0.5) ? GDK_KEY_Delete : GDK_KEY_BackSpace); break;
		case 8: if (rng.chance(0.6)) selectOne(); tap(t, GDK_KEY_x, rng.chance(0.7) ? GDK_CONTROL_MASK : 0); break;
		case 9: if (rng.chance(0.4)) selectOne(); tap(t, GDK_KEY_c, GDK_CONTROL_MASK); break;
		case 10:
			tap(t, GDK_KEY_v, rng.chance(0.7) ? GDK_CONTROL_MASK : 0);
			pump(60);   // the clipboard answers
			if (w->isFloating()) { motion(c->widget(), c->width() / 3 + rng.unit() * 200, c->height() / 3 + rng.unit() * 200, 0); pump(10); }
			if (w->isFloating() && rng.chance(0.85)) click(c, c->width() / 3 + rng.unit() * 200, c->height() / 3 + rng.unit() * 200);
			break;
		case 11:
			if (rng.chance(0.5)) selectOne();
			tap(t, GDK_KEY_d, rng.chance(0.5) ? GDK_CONTROL_MASK : 0);
			pump(10);
			if (w->isFloating()) click(c, c->width() / 2 + (rng.unit() - 0.5) * 300, c->height() / 2 + (rng.unit() - 0.5) * 200);
			break;
		case 12: {
			if (rng.chance(0.5)) selectOne();
			static const guint arrows[] = { GDK_KEY_Left, GDK_KEY_Right, GDK_KEY_Up, GDK_KEY_Down };
			for (int i = 1 + rng.below(5); i > 0; i--) tap(t, arrows[rng.below(4)], rng.chance(0.2) ? GDK_SHIFT_MASK : 0);
			break;
		}
		case 13: for (int i = 1 + rng.below(4); i > 0; i--) tap(t, GDK_KEY_z, GDK_CONTROL_MASK); break;
		case 14: for (int i = 1 + rng.below(3); i > 0; i--) tap(t, GDK_KEY_Z, GDK_CONTROL_MASK | GDK_SHIFT_MASK); break;
		case 15: undoRedo((int)gStep, 1 + rng.below(8)); break;
		case 16: tap(t, GDK_KEY_t, GDK_CONTROL_MASK); break;
		case 17: tap(t, GDK_KEY_w, GDK_CONTROL_MASK); break;   // a tab with parts asks first
		case 18: tap(t, rng.chance(0.5) ? GDK_KEY_Page_Down : GDK_KEY_Page_Up, GDK_CONTROL_MASK); break;
		case 19: tap(t, GDK_KEY_T, GDK_CONTROL_MASK | GDK_SHIFT_MASK); break;
		case 20: tabStrip(); break;
		case 21: tap(t, GDK_KEY_s, GDK_CONTROL_MASK | GDK_MOD1_MASK); break;
		case 22: tap(t, GDK_KEY_F6); break;
		case 23:
			tap(t, GDK_KEY_r, GDK_CONTROL_MASK);
			pump(30);
			if (w->simView()) {
				// Switches still work; Space pauses; the speed slider.
				std::vector<Spot> ps = parts();
				for (int i = 0; i < 3 && !ps.empty(); i++) {
					const Spot& s = ps[(size_t)rng.below((int)ps.size())];
					double vx, vy;
					toView(c, s.x, s.y, vx, vy);
					if (inView(c, vx, vy)) click(c, vx, vy);
					pump(20);
				}
				if (rng.chance(0.3)) { key(t, GDK_KEY_space, 0, true); key(t, GDK_KEY_space, 0, false); }
				if (rng.chance(0.7)) tap(t, GDK_KEY_Escape);
			}
			break;
		case 24: w->runAction("win.running"); break;
		case 25: tap(t, GDK_KEY_R, GDK_CONTROL_MASK | GDK_SHIFT_MASK); break;
		case 26: tap(t, GDK_KEY_k); break;
		case 27: tap(t, GDK_KEY_g, GDK_CONTROL_MASK); break;
		case 28: tap(t, rng.chance(0.7) ? GDK_KEY_t : GDK_KEY_T, rng.chance(0.7) ? 0 : GDK_SHIFT_MASK); break;   // a window of its own, closed by the watchdog
		case 29: findBar(); break;
		case 30: gateSettings(); break;
		case 31: {
			tap(t, GDK_KEY_comma, GDK_CONTROL_MASK);
			pump(400 + rng.below(800));   // the watchdog changes things in it and closes it
			break;
		}
		case 32: drawInk(); break;
		case 33: typeNotes(); break;
		case 34: if (rng.chance(0.5)) selectOne(); tap(t, GDK_KEY_s); break;
		case 35: {
			tap(t, GDK_KEY_S, GDK_SHIFT_MASK);
			pump(60);
			static const guint after[] = { GDK_KEY_Return, GDK_KEY_Escape, GDK_KEY_Tab, GDK_KEY_r };
			if (rng.chance(0.85)) tap(t, after[rng.below(4)]);
			break;
		}
		case 36: w->runAction("win.lock"); break;
		case 37: if (rng.chance(0.6)) selectOne(); tap(t, GDK_KEY_l, GDK_CONTROL_MASK); break;
		case 38: tap(t, GDK_KEY_s, GDK_CONTROL_MASK); break;
		case 39: reload(); break;
		case 40: zoomAround(); break;
		case 41: rightClick(); break;
		case 42: tap(t, GDK_KEY_a, GDK_CONTROL_MASK); break;
		case 43: {
			// Every menu (the menu bar's File), or the canvas's; then dealt with
			// at once, as a person would: an open menu bar menu takes the next
			// keys typed as its items' letters (N would be New Circuit).
			tap(t, GDK_KEY_F10, rng.chance(0.3) ? GDK_SHIFT_MASK : 0);
			pump(250);
			GList* all = gtk_window_list_toplevels();
			std::vector<GtkWidget*> menus;
			for (GList* l = all; l; l = l->next)
				if (gtk_widget_get_visible(GTK_WIDGET(l->data)))
					if (GtkWidget* m = menuIn(GTK_WIDGET(l->data))) menus.push_back(m);
			g_list_free(all);
			if (!menus.empty()) pokeMenu(menus.back());
			// A bar still holding the keys with its menu not up yet: let go too.
			// (Every window's: the menu's item may have replaced this one.)
			for (CircuitWindow* c : circuitWindows())
				if (MenuRow* row = c->menuRowWidget()) gtk_menu_shell_cancel(GTK_MENU_SHELL(row->bar()));
			break;
		}
		case 44: w->runAction("win.connect-nearby"); break;
		case 45: tap(t, GDK_KEY_D, GDK_CONTROL_MASK | GDK_SHIFT_MASK); break;
		case 46: tap(t, GDK_KEY_period, GDK_CONTROL_MASK); break;
		case 47: tap(t, GDK_KEY_a); break;   // Add a Gate: a picker of its own
		case 48: {
			// The drag's two ways of drawing (SMOOTHNESS.md): through the frame
			// or straight onto the window, and the static layer or the whole page.
			for (Canvas* k : w->canvases) { k->pathOverride = rng.below(3); k->drawAll = rng.chance(0.3); k->dropBuffers(); k->redraw(); }
			break;
		}
		case 50: {
			// Ctrl held, Tab a few times (the switcher comes up), maybe Ctrl+W
			// or Ctrl+T on the way, then Ctrl let go: the card picked is the
			// tab shown.
			key(t, GDK_KEY_Control_L, 0, true);
			for (int i = 1 + rng.below(3); i > 0; i--) {
				key(t, GDK_KEY_Tab, GDK_CONTROL_MASK, true);
				key(t, GDK_KEY_Tab, GDK_CONTROL_MASK, false);
				pump(40);
			}
			pump(220);
			uint64_t want = 0;
			TabSwitcher* sw = w->switcher;
			if (sw && sw->isActive && sw->selected >= 0 && sw->selected < (int)sw->keys.size()) want = sw->keys[(size_t)sw->selected];
			if (rng.chance(0.3)) tap(t, GDK_KEY_w, GDK_CONTROL_MASK);   // with Ctrl still down
			else if (rng.chance(0.2)) tap(t, GDK_KEY_t, GDK_CONTROL_MASK);
			pump(20);
			if (!alive()) break;   // Ctrl+W on the last tab closes the window
			// Ctrl+W on a tab with work on it asks first; that card takes the
			// window's focus, which dismisses the switcher, and Cancel keeps the
			// tab you were on. Nothing was picked then.
			if (want && sw && !sw->isActive) want = 0;
			key(t, GDK_KEY_Control_L, GDK_CONTROL_MASK, false);
			pump(20);
			if (want && cl_document_page_index(doc(), want) >= 0 && canvas()) {
				switches++;
				if (canvas()->pageKey() != want) {
					switchesWrong++;
					if (lastSwitchIssue.empty())
						lastSwitchIssue = format("action %d: the card picked was page %d, the tab shown is page %d", (int)gStep,
						                         cl_document_page_index(doc(), want), w->currentPage());
				}
			}
			break;
		}
		case 49: {
			// A copy in a window of its own, closed again: windows come and go mid-session.
			const int before = CircuitWindow::liveCount;
			const std::vector<CircuitWindow*> had = circuitWindows();
			w->duplicateCircuit();
			pump(200);
			// Only the copy: a window that was already open (another action
			// opened it) stays.
			for (CircuitWindow* o : std::vector<CircuitWindow*>(circuitWindows()))
				if (std::find(had.begin(), had.end(), o) == had.end()) gtk_window_close(o->window());
			pump(100);
			if (CircuitWindow::liveCount != before) fail(format("a duplicate's window, closed, left %d windows alive (%d before)", CircuitWindow::liveCount, before));
			break;
		}
		}
	}

	// ---- The canvas at the window's right edge, with the real pointer -----------------
	// (The rest of the session hands its events to the widgets themselves;
	// here the display delivers them, as a mouse would: xdotool moves the
	// real pointer and presses its button, and GTK finds the window under
	// it. A layer over the canvas that takes presses shows only this way.)
	// In each of: the Actions panel open; folded with Open on hover; folded
	// without it; and focus mode (folded) with and without it: every point
	// of the canvas along its right edge, across the band the panel's labels
	// are drawn in, and across the canvas, is the canvas's own under the
	// pointer, even with the folded tab peeking; a box drawn from inside the
	// folded panel's 12-point hot strip (or the 12 points beside the open
	// panel) leftwards selects the part it goes round, and a part pressed
	// there is dragged left, with the panel never sliding out over the drag;
	// the wheel there reaches the canvas; and the folded tab itself still
	// opens the panel with a click.
	static bool xdo(const std::vector<std::string>& args) {
		std::vector<gchar*> argv;
		argv.push_back((gchar*)"xdotool");
		for (const std::string& a : args) argv.push_back(const_cast<gchar*>(a.c_str()));
		argv.push_back(nullptr);
		gint status = 1;
		const bool ran = g_spawn_sync(nullptr, argv.data(), nullptr, (GSpawnFlags)(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL),
		                              nullptr, nullptr, nullptr, nullptr, &status, nullptr);
		return ran && g_spawn_check_exit_status(status, nullptr);
	}
	static std::string num(double v) { return format("%d", (int)std::lround(v)); }
	// (x, y) in `widget`'s points, on the screen.
	static bool onScreen(GtkWidget* widget, double x, double y, std::string& rx, std::string& ry) {
		GdkWindow* gw = gtk_widget_get_window(widget);
		if (gw == nullptr) return false;
		int ox = 0, oy = 0;
		gdk_window_get_origin(gw, &ox, &oy);
		GtkAllocation a;
		gtk_widget_get_allocation(widget, &a);
		if (!gtk_widget_get_has_window(widget)) { ox += a.x; oy += a.y; }
		rx = num(ox + x);
		ry = num(oy + y);
		return true;
	}
	// The real pointer to (x, y) in `widget`'s points (it moves there before this returns).
	static bool pointerTo(GtkWidget* widget, double x, double y) {
		std::string rx, ry;
		return onScreen(widget, x, y, rx, ry) && xdo({ "mousemove", "--sync", rx, ry });
	}
	// There, and the button down, in one go (as a hand does: no time for the panel to slide out first).
	static bool pressAt(GtkWidget* widget, double x, double y) {
		std::string rx, ry;
		return onScreen(widget, x, y, rx, ry) && xdo({ "mousemove", "--sync", rx, ry, "mousedown", "1" });
	}
	// The widget whose window is under the real pointer now, as GTK picks it for a press.
	static GtkWidget* underPointer() {
		GdkDevice* p = pointer();
		if (p == nullptr) return nullptr;
		double wx = 0, wy = 0;
		GdkWindow* gw = gdk_device_get_window_at_position_double(p, &wx, &wy);
		gpointer owner = nullptr;
		if (gw) gdk_window_get_user_data(gw, &owner);
		return owner ? GTK_WIDGET(owner) : nullptr;
	}

	void edgeChecks() {
		gWhat = "the canvas at the window's right edge";
		Rail* r = w->rail();
		const bool x11 = strcmp(G_OBJECT_TYPE_NAME(gdk_display_get_default()), "GdkX11Display") == 0;
		gchar* tool = g_find_program_in_path("xdotool");
		const bool haveTool = tool != nullptr;
		g_free(tool);
		if (!x11) {
			// (xdotool's pointer is X's: on a Wayland desktop, run it with GDK_BACKEND=x11 under Xvfb.)
			printf("session: the canvas at the right edge not checked: not an X display (%s)\n", G_OBJECT_TYPE_NAME(gdk_display_get_default()));
			return;
		}
		if (!check(haveTool && r, "xdotool, to move the real pointer (sudo apt install xdotool)")) return;
		const int page = w->currentPage();
		struct Setup { const char* name; bool folded, hover, focus; };
		const Setup setups[] = {
			{ "the Actions panel open", false, true, false },
			{ "folded, Open on hover on", true, true, false },
			{ "folded, Open on hover off", true, false, false },
			{ "focus mode, Open on hover on", true, true, true },
			{ "focus mode, Open on hover off", true, false, true },
		};
		for (const Setup& su : setups) {
			const std::string in = std::string(" (") + su.name + ")";
			prefs().actionsOn = true;
			prefs().actionsCollapsed = su.folded;
			prefs().actionsHoverOpen = su.hover;
			actions::changed();
			if (su.focus != w->focusMode()) w->toggleFocusMode();
			pump(700);
			Canvas* c = canvas();
			if (c == nullptr) return;
			GtkWidget* cw = c->widget();
			const double W = c->width(), H = c->height();
			// A known zoom (a part about 80 points across), wherever the view is.
			{
				Canvas::View v = c->view();
				v.upp = 0.05;
				v.needsFit = false;
				c->setView(v);
			}
			auto away = [&] {
				pointerTo(cw, W / 2, H / 2);
				pump(60);
			};
			away();
			check(r->folded() == su.folded && !r->slidOut(), "the panel is " + std::string(su.folded ? "folded" : "open") + in + ": " + r->describe());
			// Every point: the canvas's, under the pointer.
			std::vector<double> xs = { W - 1, W - 2, W - 3, W - 4, W - 5, W - 6, W - 8, W - 11, W - 12, W - 20, W - 46, W - 60, W - 100, W - 160,
			                           W - 220, W - 300, W - 360, W - 380 };
			for (double x = 20; x < W - 380; x += 60) xs.push_back(x);
			int points = 0, blocked = 0;
			std::string firstBlocked;
			for (double y : { 12.0, H / 2, H - 12 }) {
				for (double x : xs) {
					if (x < 1) continue;
					if (!pointerTo(cw, x, y)) continue;
					pump(25);
					GtkWidget* got = underPointer();
					if (got != cw && r->slidOut()) {
						// Out on hover (as it should after 100 ms in the strip, if this
						// was slow to get here): back in, and that point again.
						away();
						pump(700);
						if (!pointerTo(cw, x, y)) continue;
						pump(25);
						got = r->slidOut() ? cw : underPointer();
					}
					points++;
					if (got != cw) {
						blocked++;
						if (firstBlocked.empty())
							firstBlocked = format(" (first at %.0f, %.0f of %.0f x %.0f: %s)", x, y, W, H, got ? G_OBJECT_TYPE_NAME(got) : "nothing");
					}
					// Out of the strip again before the panel would slide out.
					if (x >= W - 12) away();
				}
			}
			check(points > 0 && blocked == 0, format("every one of %d points along the canvas's right edge, across the labels' band and across the "
			                                         "canvas is the canvas's under the pointer (%d not)",
			                                         points, blocked) + firstBlocked + in);
			// A box drawn leftwards from the edge, round a part.
			double gx = 0, gy = 0;
			c->worldPoint(W - 110, H / 2, gx, gy);
			cl_edit_select_none(doc(), page);
			const bool placed = cl_edit_add_gate(doc(), page, "AA_AND2", gx, gy);
			const long gate = cl_edit_single_gate(doc(), page);
			cl_edit_select_none(doc(), page);
			c->redraw();
			pump(150);
			if (!check(placed && gate >= 0, "a part placed 110 points in from the canvas's right edge" + in)) continue;
			const double x0 = W - 3, y0 = H / 2 - 70;
			bool slid = false;
			bool ok = pressAt(cw, x0, y0);
			pump(40);
			for (int k = 1; k <= 8 && ok; k++) {
				ok = pointerTo(cw, x0 - k * 25, y0 + k * 18);
				pump(30);
				slid = slid || r->slidOut();
			}
			ok = xdo({ "mouseup", "1" }) && ok;
			pump(200);
			const int boxed = cl_edit_selected_gate_count(doc(), page);
			check(ok && boxed == 1 && !slid, format("a box drawn from 3 points inside the edge, leftwards round the part, selects it (%d selected)%s",
			                                        boxed, slid ? "; the panel slid out over the drag" : "") + in);
			away();
			// A part pressed in the strip and dragged left: one put with its
			// middle 8 points inside the edge, a point of it in the strip found
			// (the hit test a right-click uses) and pressed there.
			if (cl_edit_selected_gate_count(doc(), page) > 0) cl_edit_delete(doc(), page);
			c->worldPoint(W - 8, H / 2, gx, gy);
			cl_edit_select_none(doc(), page);
			const long edgeGate = cl_edit_add_gate(doc(), page, "AA_AND2", gx, gy) ? cl_edit_single_gate(doc(), page) : -1;
			cl_edit_select_none(doc(), page);
			c->redraw();
			pump(150);
			if (!check(edgeGate >= 0, "a part placed at the canvas's right edge" + in)) continue;
			const long gateHere = edgeGate;
			double px = 0, py = 0, nx = 0, ny = 0, vx = 0, vy = 0;
			cl_gate_position(doc(), gateHere, &px, &py);
			toView(c, px, py, vx, vy);
			double hitX = -1;
			for (double x = W - 2; x >= W - 11 && hitX < 0; x -= 1) {
				double wx = 0, wy = 0;
				c->worldPoint(x, vy, wx, wy);
				if (cl_edit_context(doc(), page, wx, wy, c->unitsPerPoint()) == CL_CONTEXT_GATE && cl_edit_single_gate(doc(), page) == gateHere) hitX = x;
				cl_edit_select_none(doc(), page);
			}
			cl_gate_position(doc(), gateHere, &px, &py);
			slid = false;
			ok = hitX > 0 && pressAt(cw, hitX, vy);
			pump(40);
			for (int k = 1; k <= 8 && ok; k++) {
				ok = pointerTo(cw, hitX - k * 20, vy);
				pump(30);
				slid = slid || r->slidOut();
			}
			ok = xdo({ "mouseup", "1" }) && ok;
			pump(200);
			cl_gate_position(doc(), gateHere, &nx, &ny);
			const double moved = (px - nx) / c->unitsPerPoint();
			check(ok && moved > 100 && !slid, format("a part pressed %.0f points inside the edge and dragged left moves with the pointer (%.0f points)%s",
			                                         hitX > 0 ? W - hitX : -1.0, moved, slid ? "; the panel slid out over the drag" : "") + in);
			away();
			// The wheel at the edge: the canvas's (it zooms or moves the view).
			const Canvas::View before = c->view();
			{
				std::string rx, ry;
				ok = onScreen(cw, W - 4, H / 2, rx, ry) && xdo({ "mousemove", "--sync", rx, ry, "click", "5" });
			}
			pump(250);
			const Canvas::View after = c->view();
			check(ok && (after.upp != before.upp || after.originX != before.originX || after.originY != before.originY),
			      "the wheel 4 points inside the edge reaches the canvas" + in);
			c->setView(before);
			away();
			// The part goes again.
			cl_edit_select_none(doc(), page);
			if (cl_edit_press(doc(), page, nx, ny, 0, c->unitsPerPoint()) == CL_PRESS_PART) cl_edit_release(doc(), nx, ny);
			if (cl_edit_single_gate(doc(), page) == gateHere) cl_edit_delete(doc(), page);
			c->redraw();
			pump(100);
			// Folded, the tab itself still takes a click (opening the panel);
			// with Open on hover, once it's slid out (100 ms there), a click on
			// its edge keeps it open, as on the Mac.
			if (su.folded && !su.focus) {
				GtkWidget* dock = r->dockWidget();
				const double ty = gtk_widget_get_allocated_height(dock) / 2.0;
				std::string rx, ry, what;
				if (!su.hover) {
					ok = dock && onScreen(dock, 3, ty, rx, ry) && xdo({ "mousemove", "--sync", rx, ry, "click", "1" });
					what = "a click on the folded tab opens the panel";
				} else {
					// (Away first, and long enough for anything out to go back; then
					// onto the tab and left there. Again if the display was slow to say so.)
					away();
					pump(800);
					r->clearTrace();
					for (int tries = 0; tries < 3 && dock && !r->slidOut(); tries++) {
						ok = pointerTo(dock, 2 + tries, ty + tries * 20);
						pump(600);
					}
					ok = ok && r->slidOut();
					GtkWidget* f = r->floaterWidget();
					ok = ok && f && onScreen(f, 2, ty, rx, ry) && xdo({ "mousemove", "--sync", rx, ry, "click", "1" });
					what = "slid out on hover, a click on its edge keeps the panel open";
				}
				pump(400);
				check(ok && !r->folded(), what + in + ": " + r->describe());
				away();
				pump(600);
			}
		}
		// As it was.
		if (w->focusMode()) w->toggleFocusMode();
		prefs().actionsCollapsed = false;
		prefs().actionsHoverOpen = true;
		actions::changed();
		pump(500);
	}

	// ---- The Actions rail, through the window's own events ---------------------------
	// (The Mac's launch-selftest `actions` state.) On screen and open; focus
	// mode folds it to its tab and gives it back; F9 folds and shows it; the
	// pointer at the window's last column of pixels peeks the tab at once
	// and slides the rail out over the canvas 100 ms later, which goes 400 ms
	// after the pointer leaves, and a pass-through doesn't open it; Escape
	// puts it back; a drag on it reorders it, the Customize list's order the
	// same; a plain click runs the action. Then back as it was.
	void railChecks() {
		gWhat = "the Actions rail";
		Rail* r = w->rail();
		if (!check(r != nullptr && r->dockWidget() != nullptr, "the window has an Actions rail")) return;
		prefs().actionsOn = true;
		prefs().actionsCollapsed = false;
		prefs().actionsHoverOpen = true;
		actions::reset();
		pump(400);
		GtkWidget* dock = r->dockWidget();
		GtkWidget* floater = r->floaterWidget();
		auto width = [&] { return gtk_widget_get_allocated_width(dock); };
		check(gtk_widget_get_mapped(dock) && width() == 46, format("the rail is on screen, 46 points wide (%d)", width()));
		check(r->itemCount() == 6, format("with the six default actions (%d)", r->itemCount()));
		w->toggleFocusMode();
		pump(600);
		check(gtk_widget_get_mapped(dock) && width() == 6 && prefs().actionsOn && !prefs().actionsCollapsed,
		      format("focus mode folds it to its 6-point tab, not away, and leaves the saved state (%d wide)", width()));
		w->toggleFocusMode();
		pump(600);
		check(width() == 46, format("leaving focus mode gives it back open (%d wide)", width()));
		GtkWidget* t = top();
		tap(t, GDK_KEY_F9);
		pump(400);
		check(prefs().actionsCollapsed && width() == 6, format("F9 (View \u25B8 Hide Actions) folds it to its tab (%d wide)", width()));
		Canvas* c = canvas();
		if (c == nullptr) return;
		const int canvasWidth = gtk_widget_get_allocated_width(c->widget());
		auto away = [&] { motion(c->widget(), c->width() / 2.0, c->height() / 2.0, 0); };
		away();
		pump(200);
		// The tab's last column is the window's (the rail is at the far right).
		motion(dock, 5, 200, 0);
		pump(40);
		check(!r->slidOut() && gtk_widget_get_visible(floater), "at the window's last column of pixels the tab peeks at once");
		pump(250);
		check(r->slidOut() && gtk_widget_get_visible(floater), "and the rail slides out over the canvas after 100 ms");
		pump(250);
		const int widthNow = gtk_widget_get_allocated_width(c->widget());
		check(widthNow == canvasWidth, format("the canvas keeps its width under it (%d, %d before)", widthNow, canvasWidth));
		away();
		pump(150);
		check(r->slidOut(), "the pointer gone, it's still out 150 ms later");
		pump(600);
		check(!r->slidOut(), "and back in after 400 ms");
		// Passing through: in and out again at once. (Events only, the
		// pointer itself left where it is, away: the display's own events
		// for a warp there and back come later and on their own schedule.)
		pump(300);
		const double passStart = nowMs();
		motion(dock, 5, 300, 0, false);
		motion(c->widget(), c->width() / 2.0, c->height() / 2.0, 0, false);
		const double passMs = nowMs() - passStart;
		pump(400);
		check(!r->slidOut(), format("a pointer passing through the edge (%.0f ms there) doesn't open it", passMs) + (r->slidOut() ? " (" + r->describe() + ")" : std::string()));
		// (Events only again, for the same reason.)
		motion(dock, 5, 200, 0, false);
		pump(350);
		const bool out = r->slidOut();
		const std::string was = r->describe();
		tap(t, GDK_KEY_Escape);
		pump(80);
		check(out && !r->slidOut(), "Escape puts back a rail slid out on hover" + (out && !r->slidOut() ? std::string() : " (" + was + "; then " + r->describe() + ")"));
		pump(400);
		check(!r->slidOut(), "and it stays back while the pointer is still at the edge");
		motion(c->widget(), c->width() / 2.0, c->height() / 2.0, 0, false);
		pump(700);
		tap(t, GDK_KEY_F9);
		pump(400);
		check(!prefs().actionsCollapsed && width() == 46, format("F9 again shows it (%d wide; ", width()) + r->describe() + ")");
		// A drag on the rail: the first item down two places.
		double x = 0, y = 0;
		r->itemCenter(0, x, y);
		motion(dock, x, y, 0);
		button(dock, GDK_BUTTON_PRESS, x, y, 1, 0);
		for (int k = 1; k <= 8; k++) {
			motion(dock, x, y + k * 10, GDK_BUTTON1_MASK);
			pump(12);
		}
		button(dock, GDK_BUTTON_RELEASE, x, y + 80, 1, GDK_BUTTON1_MASK);
		pump(300);
		std::vector<std::string> onRail, inList;
		for (const actions::Item* a : actions::rail()) onRail.push_back(a->id);
		for (const actions::Item* a : actions::order()) if (actions::shown(*a)) inList.push_back(a->id);
		const std::vector<std::string> want = { "predict", "tidy", "checkCircuit", "shareLink", "exportImage", "exportReport" };
		std::string got;
		for (const std::string& id : onRail) got += " " + id;
		check(onRail == want, "a drag on the rail moves Check My Circuit down two places (" + got + " )");
		check(inList == onRail, "and the Customize list has the same order");
		// A plain click runs it: Zoom In, put on the rail for this.
		actions::setShown(*actions::find("zoomIn"), true);
		pump(300);
		const int before = c->zoomPercent();
		r->itemCenter(r->itemCount() - 1, x, y);
		motion(dock, x, y, 0);
		button(dock, GDK_BUTTON_PRESS, x, y, 1, 0);
		button(dock, GDK_BUTTON_RELEASE, x, y, 1, GDK_BUTTON1_MASK);
		pump(700);
		check(c->zoomPercent() > before, format("a plain click on the rail runs its action (Zoom In: %d%% to %d%%)", before, c->zoomPercent()));
		// As it was.
		actions::reset();
		w->runAction("win.zoom-fit");
		away();
		pump(400);
	}

	// ---- Show Me Around, through the window's own keys ---------------------------
	// (The Mac's launch-selftest checks of ShowMeAround.swift.) Its stops and
	// keys; the panel's stop opening a folded panel and folding it back; the
	// stop left out with the panel off; Escape ending it for good. Then that
	// it starts by itself after each of the welcome's ways out (the lesson
	// after it, when that was the choice) and after What's New, never over a
	// window, and never again once seen; Help > Show Me Around plays it
	// whenever. The display here has no window manager, so a window counts
	// as having the keyboard (setAssumeKeys).
	template <class F>
	bool waitFor(F cond, int ms) {
		for (int t = 0; t < ms && !cond(); t += 50) pump(50);
		return cond();
	}

	// Every window over the circuit windows closed, as a person would: Escape,
	// then (Settings keeps Escape for its search) its close button.
	static std::vector<GtkWidget*> windowsOverList() {
		GList* all = gtk_window_list_toplevels();
		std::vector<GtkWidget*> tops;
		for (GList* l = all; l; l = l->next) {
			GtkWidget* t = GTK_WIDGET(l->data);
			if (gtk_widget_in_destruction(t) || !gtk_widget_get_visible(t) || isCircuitWindow(t) ||
			    gtk_window_get_window_type(GTK_WINDOW(t)) != GTK_WINDOW_TOPLEVEL)
				continue;
			tops.push_back(t);
		}
		g_list_free(all);
		return tops;
	}
	void closeWindowsOver() {
		for (GtkWidget* t : windowsOverList()) tap(t, GDK_KEY_Escape);
		pump(300);
		for (GtkWidget* t : windowsOverList()) gtk_window_close(GTK_WINDOW(t));
		pump(300);
	}

	// Show Me Around by the real pointer (xdotool, so the display routes the
	// clicks, as the Raspberry Pi's did): Next on the card clicked through all
	// its stops, Back once, and on the canvas's stop a click in the lit hole
	// (away from the card) reaching the canvas.
	void tourPointerChecks() {
		gWhat = "Show Me Around by the pointer";
		const bool x11 = strcmp(G_OBJECT_TYPE_NAME(gdk_display_get_default()), "GdkX11Display") == 0;
		gchar* tool = g_find_program_in_path("xdotool");
		const bool haveTool = tool != nullptr;
		g_free(tool);
		if (!x11 || !haveTool) {
			printf("session: Show Me Around by the pointer not checked (%s)\n", x11 ? "no xdotool" : "not an X display");
			return;
		}
		watchPaused = true;
		showme::setAssumeKeys(true);
		closeWindowsOver();
		gtk_window_present(w->window());
		prefs().actionsOn = true;
		prefs().actionsCollapsed = false;
		actions::changed();
		pump(300);
		GtkWidget* t = top();
		showme::start(w, 0);
		waitFor([] { return showme::active(); }, 2000);
		const int stops = (int)showme::shown().size();
		check(showme::activeOn(w) && stops >= 6, format("Show Me Around starts for the pointer's walk (%d stops)", stops));
		auto clickButton = [&](int which) {
			waitFor([] { return showme::settled(); }, 2000);
			pump(120);
			double bx = 0, by = 0;
			if (!showme::buttonCenter(which, bx, by)) return false;
			std::string rx, ry;
			return onScreen(t, bx, by, rx, ry) && xdo({ "mousemove", "--sync", rx, ry, "click", "1" });
		};
		int clicked = 0, wrong = 0;
		std::string firstWrong;
		bool backed = false, holeReached = false, holeTried = false;
		for (int i = 0; i < stops + 2 && showme::active(); i++) {
			const int at = showme::position();
			// In the canvas's lit hole, away from the card: what's there takes the click.
			if (showme::step() == showme::CanvasSpot && !holeTried) {
				holeTried = true;
				waitFor([] { return showme::settled(); }, 2000);
				RectF hole{};
				const RectF cr0 = showme::cardRect();
				const RectF card = rectF(cr0.left - 12, cr0.top - 12, cr0.right + 12, cr0.bottom + 12);
				std::string seen;
				if (showme::frame(showme::CanvasSpot, hole)) {
					for (float fy = 0.2f; fy <= 0.8f && !holeReached; fy += 0.2f)
						for (float fx = 0.15f; fx <= 0.85f && !holeReached; fx += 0.14f) {
							const double px = hole.left + rectWidth(hole) * fx, py = hole.top + rectHeight(hole) * fy;
							if (inRect(card, (float)px, (float)py)) continue;
							std::string rx, ry;
							if (!onScreen(t, px, py, rx, ry) || !xdo({ "mousemove", "--sync", rx, ry })) continue;
							pump(40);
							GtkWidget* u = underPointer();
							holeReached = u == canvas()->widget();
							if (!holeReached && seen.size() < 200)
								seen += format(" %.0f,%.0f: %s;", px, py, u ? (gtk_widget_get_name(u) && *gtk_widget_get_name(u) ? gtk_widget_get_name(u) : G_OBJECT_TYPE_NAME(u)) : "nothing");
							if (holeReached) { xdo({ "click", "1" }); pump(200); }
						}
				}
				check(holeReached && showme::active(), format("on the canvas's stop, a click in the lit hole (away from the card) reaches the canvas, and the walk goes on (the hole %.0f,%.0f-%.0f,%.0f)",
				                                              hole.left, hole.top, hole.right, hole.bottom) + seen);
			}
			if (!clickButton(0)) { wrong++; if (firstWrong.empty()) firstWrong = format(" (no Next on stop %d)", at); break; }
			clicked++;
			waitFor([&] { return !showme::active() || showme::position() != at; }, 1500);
			if (showme::active() && showme::position() != at + 1) {
				wrong++;
				if (firstWrong.empty()) firstWrong = format(" (Next on stop %d of %d left it on %d)", at, stops, showme::position());
				break;
			}
			// Back once, from the second stop, and on again.
			if (!backed && showme::active() && showme::position() == 2) {
				backed = true;
				const bool ok = clickButton(1);
				waitFor([] { return showme::position() == 1; }, 1500);
				check(ok && showme::position() == 1, format("Back, clicked on the second stop's card, goes back to the first (on %d)", showme::position()));
				if (!clickButton(0)) { wrong++; break; }
				waitFor([] { return showme::position() == 2; }, 1500);
			}
		}
		check(wrong == 0 && clicked >= stops && !showme::active(),
		      format("Next, clicked with the pointer on every stop's card, goes through all %d stops and ends it (%d clicks)", stops, clicked) + firstWrong);
		if (showme::active()) showme::stop();
		showme::setAssumeKeys(false);
		watchPaused = false;
		pump(300);
	}

	void tourChecks() {
		gWhat = "Show Me Around";
		watchPaused = true;
		showme::setAssumeKeys(true);
		GtkWidget* t = top();
		Rail* r = w->rail();
		auto stepName = [] { return std::string(showme::spotName(showme::step())); };
		// ---- Its stops, by the keys ----
		prefs().actionsOn = true;
		prefs().actionsCollapsed = true;   // folded: its stop opens it
		prefs().showMeAroundSeen = false;
		actions::changed();
		pump(300);
		w->runAction("win.show-me-around");
		waitFor([] { return showme::active(); }, 2000);
		pump(500);
		check(showme::activeOn(w) && showme::step() == showme::Palette && showme::position() == 1 && showme::shown().size() == 7,
		      format("Help ▸ Show Me Around starts on this window at its first stop, the parts (%s, %d of %zu)", stepName().c_str(),
		             showme::position(), showme::shown().size()));
		{
			RectF f{}, card = showme::cardRect();
			const bool lit = showme::frame(showme::Palette, f);
			check(lit && card.left >= f.right, format("the card sits right of the side panel (panel to %.0f, card from %.0f)", f.right, card.left));
		}
		check(showme::body(showme::Palette).find("press A and type its name") != std::string::npos &&
		          showme::title(showme::Menus) == "Help and Settings",
		      "its words are the Mac's (\"" + showme::body(showme::Palette) + "\")");
		tap(t, GDK_KEY_Right);
		pump(200);
		check(showme::step() == showme::CanvasSpot, "Right goes on to the canvas (" + stepName() + ")");
		tap(t, GDK_KEY_Left);
		pump(200);
		check(showme::step() == showme::Palette, "Left goes back (" + stepName() + ")");
		tap(t, GDK_KEY_Return);
		pump(200);
		tap(t, GDK_KEY_space);
		pump(200);
		check(showme::step() == showme::ToolbarSpot, "Enter and Space go on too: the toolbar (" + stepName() + ")");
		const int canvasGates = cl_document_gate_count(doc(), w->currentPage());
		tap(t, GDK_KEY_a);
		pump(200);
		check(showme::active() && w->hasPendingGate() == false && cl_document_gate_count(doc(), w->currentPage()) == canvasGates &&
		          (!gtk_window_get_focus(w->window()) || !GTK_IS_ENTRY(gtk_window_get_focus(w->window())) ||
		           !strlen(gtk_entry_get_text(GTK_ENTRY(gtk_window_get_focus(w->window()))))),
		      "a plain key (A) doesn't reach the canvas meanwhile");
		const int foldedWidth = r ? gtk_widget_get_allocated_width(r->dockWidget()) : -1;
		tap(t, GDK_KEY_Right);
		pump(700);
		const int heldWidth = r ? gtk_widget_get_allocated_width(r->dockWidget()) : -1;
		check(showme::step() == showme::ActionsSpot && foldedWidth == 6 && heldWidth == 46 && prefs().actionsCollapsed,
		      format("at the Actions panel's stop a folded panel opens (%d wide before, %d now; still saved folded: %d)", foldedWidth, heldWidth,
		             prefs().actionsCollapsed));
		check(showme::body(showme::ActionsSpot).find("folded to a thin strip") != std::string::npos, "and the stop says it's kept folded");
		tap(t, GDK_KEY_Right);
		pump(700);
		check(showme::step() == showme::Run && r && gtk_widget_get_allocated_width(r->dockWidget()) == 6,
		      format("at the next stop it folds back (%s, %d wide)", stepName().c_str(), r ? gtk_widget_get_allocated_width(r->dockWidget()) : -1));
		tap(t, GDK_KEY_Right);
		pump(200);
		tap(t, GDK_KEY_Right);
		pump(200);
		check(showme::step() == showme::Menus && showme::position() == 7, "the last stop is the menus, 7 of 7 (" + stepName() + ")");
		tap(t, GDK_KEY_Escape);
		pump(300);
		check(!showme::active() && prefs().showMeAroundSeen, "Escape quits, and counts as seen");
		check(r && gtk_widget_get_allocated_width(r->dockWidget()) == 6 && prefs().actionsCollapsed, "the panel is folded as it was");
		prefs().actionsCollapsed = false;
		actions::changed();
		// ---- Done at the end counts as seen too ----
		prefs().showMeAroundSeen = false;
		showme::start(w, 0);
		pump(300);
		for (int i = 0; i < 7 && showme::active(); i++) { tap(t, GDK_KEY_Right); pump(150); }
		check(!showme::active() && prefs().showMeAroundSeen, "Right past the last stop (Done) ends it, seen");
		// ---- The panel off: its stop is left out ----
		prefs().actionsOn = false;
		actions::changed();
		pump(300);
		showme::start(w, 0);
		pump(400);
		const std::vector<int> v = showme::shown();
		check(v.size() == 6 && std::find(v.begin(), v.end(), (int)showme::ActionsSpot) == v.end(),
		      format("with the panel off there are 6 stops, the panel's left out (%zu)", v.size()));
		tap(t, GDK_KEY_Escape);
		pump(200);
		prefs().actionsOn = true;
		actions::changed();
		pump(300);
		// ---- Seen: never again by itself; Help still plays it ----
		showme::setQuiet(false);
		showme::startWhenReady();
		pump(1600);
		check(!showme::active() && !showme::watching(), "once seen, it doesn't start by itself");
		w->runAction("win.show-me-around");
		waitFor([] { return showme::active(); }, 1500);
		check(showme::activeOn(w), "Help ▸ Show Me Around plays it again whenever");
		tap(t, GDK_KEY_Escape);
		pump(200);
		// ---- Not seen: it waits for a window over the circuit to go ----
		prefs().showMeAroundSeen = false;
		settings::show(w, 0);
		pump(300);
		showme::startWhenReady();
		pump(1800);
		check(!showme::active() && showme::watching(), "it never starts over a window (Settings), and waits");
		closeWindowsOver();
		check(waitFor([&] { return showme::activeOn(w); }, 3000), "it starts once that window has gone");
		tap(t, GDK_KEY_Escape);
		pump(200);
		// ---- After each of the welcome's ways out ----
		struct Exit { int choice; const char* name; };
		const Exit exits[] = { { -1, "Skip" }, { 2, "a blank canvas" }, { 1, "a template" }, { 3, "the shortcuts" }, { 0, "Learn Logic" } };
		for (const Exit& x : exits) {
			prefs().showMeAroundSeen = false;
			prefs().hasSeenWelcome = false;
			welcome::offer(w);
			pump(400);
			const bool up = welcome::window() != nullptr;
			// A template's picker and the shortcuts' list are windows over it, each
			// with a loop of its own until it closes: looked at from a timer, and
			// closed from there (no pumping in it), once it's been up a while.
			static bool s_waited = true;
			s_waited = true;
			if (x.choice == 1 || x.choice == 3)
				g_timeout_add(1500, [](gpointer) -> gboolean {
					s_waited = !showme::active();
					GList* all = gtk_window_list_toplevels();
					std::vector<GtkWidget*> over;
					for (GList* l = all; l; l = l->next) {
						GtkWidget* tw = GTK_WIDGET(l->data);
						if (gtk_widget_get_visible(tw) && !isCircuitWindow(tw) && gtk_window_get_window_type(GTK_WINDOW(tw)) == GTK_WINDOW_TOPLEVEL)
							over.push_back(tw);
					}
					g_list_free(all);
					for (GtkWidget* tw : over) tap(tw, GDK_KEY_Escape);
					return G_SOURCE_REMOVE;
				}, nullptr);
			if (x.choice < 0) tap(welcome::window(), GDK_KEY_Escape);   // Escape is Skip
			else welcome::closeForCheck(x.choice);
			pump(500);
			const bool waited = s_waited;
			closeWindowsOver();
			const bool started = waitFor([&] { return showme::activeOn(w); }, 4000);
			check(up && waited && started, std::string("after the welcome closes by ") + x.name + ", Show Me Around starts" +
			                                   (x.choice == 1 || x.choice == 3 ? " (once the window it opened has gone)" : ""));
			const int before = CircuitWindow::liveCount;
			tap(top(), GDK_KEY_Escape);
			pump(500);
			if (x.choice == 0) {
				const bool lesson = waitFor([] { return welcome::tourActive(); }, 2000);
				check(lesson, "and the lesson (Learn Logic: Guided Tour) right after it");
				welcome::endTourNow();
				pump(200);
				// The lesson's circuit of its own, closed again.
				if (CircuitWindow::liveCount > before && circuitWindows().back() != w) {
					gtk_window_close(circuitWindows().back()->window());
					pump(600);
					closeWindowsOver();
				}
				gtk_window_present(w->window());
				pump(200);
			} else {
				check(!welcome::tourActive(), std::string("and no lesson after it (") + x.name + ")");
			}
		}
		// ---- After What's New ----
		prefs().showMeAroundSeen = false;
		whatsnew::show(w);
		pump(400);
		tap(whatsnew::window(), GDK_KEY_Escape);
		check(waitFor([&] { return showme::activeOn(w); }, 3000), "after What's New closes, it starts");
		tap(top(), GDK_KEY_Escape);
		pump(200);
		// ---- Seen: the welcome closing doesn't bring it back ----
		prefs().hasSeenWelcome = false;
		welcome::offer(w);
		pump(400);
		tap(welcome::window(), GDK_KEY_Escape);
		pump(2000);
		check(!showme::active(), "once seen, the welcome closing doesn't start it");
		// As it was.
		showme::stop();
		showme::stopWatching();
		showme::setQuiet(true);
		showme::setAssumeKeys(false);
		closeWindowsOver();
		gtk_window_present(w->window());
		watchPaused = false;
		pump(300);
	}

	// ---- The session -------------------------------------------------------------

	// Sync leaves a circuit alone while a dialog is open over it (SyncApp's windowState).
	void dialogOverChecks() {
		check(!w->dialogOver(), "nothing open over the window: sync may change the circuit");
		GtkWidget* d = gtk_dialog_new();
		gtk_window_set_transient_for(GTK_WINDOW(d), w->window());
		gtk_window_set_modal(GTK_WINDOW(d), TRUE);
		gtk_widget_show(d);
		pump(100);
		check(w->dialogOver(), "a dialog open over the window: sync waits");
		gtk_widget_destroy(d);
		pump(100);
		check(!w->dialogOver(), "the dialog closed: sync may change the circuit again");
	}

	int run(int actions, unsigned long long seed) {
		setvbuf(stdout, nullptr, _IOLBF, 0);
		rng.s = seed;
		std::vector<std::string> names(std::begin(kParts), std::end(kParts));
		loadPins(names);
		check(!gPins.empty(), format("the parts' pins read from the gate library (%zu parts)", gPins.size()));
		current = this;
		gActive = true;
		g_timeout_add(70, watchCb, nullptr);
		pump(500);
		w = circuitWindows().front();
		gtk_window_present(w->window());
		// The settings file as it starts: what Settings changes later is compared with it.
		prefs().save();
		pump(300);
		guarded("a dialog over the window", [&] { dialogOverChecks(); });
		pump(200);
		guarded("the canvas at the right edge", [&] { edgeChecks(); });
		pump(200);
		guarded("Show Me Around by the pointer", [&] { tourPointerChecks(); });
		pump(200);
		guarded("the Actions rail's checks", [&] { railChecks(); });
		pump(200);
		guarded("a paste landing late", [&] { latePasteCheck(); });
		pump(200);
		// Show Me Around's checks take half a minute: in seeds 1, 5, 9... only
		// (CI's seed 1 runs, plain, fatal-criticals and frame-whole, and the
		// sanitizers' seed 5), so the build stays inside its time.
		if (seed % 4 == 1) {
			guarded("Show Me Around's checks", [&] { tourChecks(); });
			pump(200);
		}
		const int windowsAtStart = CircuitWindow::liveCount;
		long rss[3] = { residentKB(), 0, 0 };
		const double started = nowMs();
		const int pauseEvery = 50;
		for (int a = 0; a < actions; a++) {
			gStep = a;
			// A window could have been replaced (a reload makes canvases anew), never the window itself.
			if (std::find(circuitWindows().begin(), circuitWindows().end(), w) == circuitWindows().end()) {
				check(false, format("the session's window is still open at action %d", a));
				break;
			}
			const std::string before = text();
			const std::string pathBefore = w->filePath();
			guarded("a session action", [&] { act(a); });
			pump(15 + rng.below(30));
			if (!alive()) {
				// Ctrl+W on its last tab closes the window (saving it): opened
				// again from Your Circuits, as a person would, and on from there.
				windowCloses++;
				if (CircuitWindow::liveCount != windowsAtStart - 1)
					fail(format("action %d: the window closed with Ctrl+W, and %d circuit windows are still alive", a, CircuitWindow::liveCount));
				if (!pathBefore.empty() && g_file_test(pathBefore.c_str(), G_FILE_TEST_EXISTS)) openCircuit(app, pathBefore, nullptr);
				if (circuitWindows().empty()) newCircuitWindow(app);
				w = circuitWindows().back();
				pump(300);
				checkPages(a);
				continue;
			}
			checkEdited(a, before);
			checkPages(a);
			if (settingsClosed) { settingsClosed = false; checkPrefs(); }
			if (a % pauseEvery == pauseEvery - 1) { gWhat = "pause for autosave"; pause(a); }
			if (a == actions / 2) { gWhat = "the long history"; longHistory(a); }
			if (a == actions / 3) { gWhat = "Tidy Up while drawing"; tidyWhileDrawing(a); }
			if (a == actions / 4) rss[1] = residentKB();
			if (a % 50 == 0) printf("session: action %d of %d, %.0f s, %ld MB\n", a, actions, (nowMs() - started) / 1000, residentKB() / 1024);
		}
		gStep = actions;
		gWhat = "the end";
		settle();
		// Windows over it go first, as they would before quitting.
		for (int i = 0; i < 40 && !seen.empty(); i++) pump(100);
		pause(actions);
		rss[2] = residentKB();
		printf("session: %d actions in %.0f s; %d undo steps at most; %d pauses; %d windows over it, %d menus (%d items run); %d pages now; the window closed and reopened %d times\n",
		       actions, (nowMs() - started) / 1000, maxUndo, pauses, modalsSeen, menusSeen, menuItemsRun, cl_document_page_count(doc()), windowCloses);

		check(editsChecked > 0 && editsLost == 0,
		      format("every edit leaves the window unsaved until it's saved (%d of %d", editsChecked - editsLost, editsChecked) +
		          (firstLost >= 0 ? format(", first lost at action %d)", firstLost) : std::string(")")));
		check(pauses > 0 && pausesUnsaved == 0, format("autosave saved the circuit at every pause (%d of %d)", pauses - pausesUnsaved, pauses));
		check(pausesStale == 0, format("the file on disk is the circuit as it is, at every pause (%d stale", pausesStale) +
		                            (firstStale >= 0 ? format(", first at action %d: %s)", firstStale, lastStaleIssue.c_str()) : std::string(")")));
		check(reopenMismatch == 0, format("the saved file opens again to the same circuit (%d differ", reopenMismatch) +
		                               (firstReopen >= 0 ? format(", first at action %d: %s)", firstReopen, lastReopenIssue.c_str()) : std::string(")")));
		check(roundTripBad == 0, format("undo then redo brings the circuit back (%d of %d", roundTrips - roundTripBad, roundTrips) +
		                             (firstRoundTrip >= 0 ? format("; first wrong at action %d: %s)", firstRoundTrip, lastRoundTripIssue.c_str()) : std::string(")")));
		// Not a failure: a step made during the round trip (Redo is cleared then), reported only.
		if (roundTripsInterrupted > 0)
			printf("session: undo then redo interrupted %d time(s) by a new edit step, not compared (%s)\n", roundTripsInterrupted,
			       lastInterruptedIssue.c_str());
		check(historyBad == 0, format("the undo history stays within 500 steps (%d at most%s)", maxUndo,
		                              firstHistory >= 0 ? format("; wrong at action %d", firstHistory).c_str() : ""));
		check(pagesBad == 0, format("every tab is a page that exists, on its side (%d wrong", pagesBad) +
		                         (firstPages >= 0 ? format(", first at action %d: %s)", firstPages, lastPageIssue.c_str()) : std::string(")")));
		check(switchesWrong == 0, format("Ctrl+Tab shows the tab picked (%d of %d", switches - switchesWrong, switches) +
		                              (lastSwitchIssue.empty() ? std::string(")") : "; " + lastSwitchIssue + ")"));
		check(escapesBack == 0, format("Redo after Escape doesn't bring back a gate that was never placed (%d of %d)", escapes - escapesBack, escapes));
		check(stuckWindows == 0, format("every window over the circuit closed when asked (%d seen, %d stuck)", modalsSeen, stuckWindows));
		check(prefsUnsaved == 0, format("a setting changed in Settings is saved (%d checks", prefsChecks) +
		                             (lastPrefsIssue.empty() ? std::string(")") : ": " + lastPrefsIssue + ")"));
		const long growth = (rss[2] - rss[1]) / 1024;
		printf("memory: %ld MB at the start, %ld MB a quarter in, %ld MB at the end\n", rss[0] / 1024, rss[1] / 1024, rss[2] / 1024);
#if defined(__SANITIZE_ADDRESS__)
		printf("(memory growth not checked under AddressSanitizer)\n");
#else
		check(rss[1] == 0 || growth < 150, format("memory over the last three quarters grew %ld MB (under 150)", growth));
#endif

		// ---- Closing the window, as its close button does ----
		gWhat = "closing the window";
		const std::string path = w->filePath();
		const std::string last = text();
		const guint timer = w->timer;
		GObject* winObject = G_OBJECT(w->window());
		bool winFinalized = false;
		g_object_weak_ref(winObject, [](gpointer done, GObject*) { *static_cast<bool*>(done) = true; }, &winFinalized);
		std::vector<bool*> areasGone;
		for (Canvas* k : w->canvases) {
			bool* gone = new bool(false);
			g_object_weak_ref(G_OBJECT(k->widget()), [](gpointer done, GObject*) { *static_cast<bool*>(done) = true; }, gone);
			areasGone.push_back(gone);
		}
		const int canvasesBefore = Canvas::liveCount;
		const int tabs = (int)w->canvases.size();
		gtk_window_close(w->window());
		pump(1500);
		const bool closed = std::find(circuitWindows().begin(), circuitWindows().end(), w) == circuitWindows().end();
		check(closed && CircuitWindow::liveCount == windowsAtStart - 1, format("the window closed, and was freed with its circuit (%d circuit windows alive, %d before)",
		                                                                       CircuitWindow::liveCount, windowsAtStart));
		w = nullptr;
		check(Canvas::liveCount == canvasesBefore - tabs, format("its %d canvases went with it (%d alive)", tabs, Canvas::liveCount));
		check(g_main_context_find_source_by_id(nullptr, timer) == nullptr, "its 60-a-second clock stopped");
		int areasLeft = 0;
		for (bool* g : areasGone) { if (!*g) areasLeft++; }
		check(winFinalized, "the window itself was freed (nothing held on to it)");
		check(areasLeft == 0, format("every canvas's drawing area was freed (%d kept)", areasLeft));
		for (bool* g : areasGone) if (*g) delete g;   // (the kept ones' flags stay for their callbacks)
		if (!winFinalized) g_object_weak_unref(winObject, [](gpointer done, GObject*) { *static_cast<bool*>(done) = true; }, &winFinalized);

		// ---- And opened again ----
		gWhat = "opening it again";
		if (!path.empty()) {
			const int before = CircuitWindow::liveCount;
			check(openCircuit(app, path, nullptr), "the circuit opens again from Your Circuits");
			pump(800);
			CircuitWindow* again = circuitWindows().empty() ? nullptr : circuitWindows().back();
			check(again && CircuitWindow::liveCount == before + 1 && again->filePath() == path, "in a window of its own");
			if (again) {
				const std::string reopened = shape(cl_document_save_text_ex(again->document(), 0));
				check(reopened == last, "it's the circuit as it was closed" + (reopened == last ? std::string() : ": " + firstDifference(last, reopened)));
				gtk_window_close(again->window());
				pump(500);
			}
		}
		gActive = false;
		current = nullptr;
		check(gWarnings == 0, format("no GTK or GLib warnings (%d)", gWarnings));
		for (const std::string& l : gWarningLines) printf("  %s\n", l.c_str());
		for (const std::string& n : notes) printf("  note: %s\n", n.c_str());
		if (!notes.empty()) failures++;
		printf("actions:");
		for (size_t i = 0; i < G_N_ELEMENTS(counts) && i < 50; i++) if (counts[i]) printf(" %zu:%d", i, counts[i]);
		printf("\n");
		printf("%s\n", failures == 0 ? "session-check: all passed" : format("session-check: %d failed", failures).c_str());
		return failures == 0 ? 0 : 1;
	}
};

SessionDriver* SessionDriver::current = nullptr;

namespace session {

void prepare() {
	static char altStack[1 << 16];
	stack_t ss = {};
	ss.ss_sp = altStack;
	ss.ss_size = sizeof altStack;
	sigaltstack(&ss, nullptr);
	struct sigaction sa = {};
	sa.sa_handler = crashed;
	sa.sa_flags = SA_ONSTACK | SA_RESETHAND;
	sigemptyset(&sa.sa_mask);
#if defined(__SANITIZE_ADDRESS__)
	// AddressSanitizer reports bad memory itself, then aborts: the action is printed after its report.
	for (int sig : { SIGABRT }) sigaction(sig, &sa, nullptr);
#else
	for (int sig : { SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL }) sigaction(sig, &sa, nullptr);
#endif
	// G_DEBUG=fatal-criticals stops at a critical with a breakpoint trap.
	sigaction(SIGTRAP, &sa, nullptr);
	g_log_set_writer_func(logWriter, nullptr, nullptr);
}

int run(GtkApplication* app, int actions, unsigned long long seed) {
	static SessionDriver d;
	d.app = app;
	int code = 1;
	guarded("the session check", [&] { code = d.run(actions, seed); });
	gStep = -1;
	gWhat = "quitting";
	return code;
}

}  // namespace session
