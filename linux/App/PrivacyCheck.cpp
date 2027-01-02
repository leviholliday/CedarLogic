// --privacy-check: the consent in real windows, clicked with the real
// pointer (see PrivacyCheck.h). The Mac's consent sheet once crashed on a
// real window on first launch, so this is never only a picture.

#include "PrivacyCheck.h"
#include "App.h"
#include "CommandSearch.h"
#include "Privacy.h"
#include "Settings.h"
#include "ShowMeAround.h"
#include "SyncJson.h"
#include "UsageReport.h"
#include "UsageStats.h"
#include "Welcome.h"
#include "Window.h"

#include "CedarCore.h"
#include "CedarStatsAsk.h"

#include <glib/gstdio.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

namespace privacycheck {

namespace json = clsync::json;

namespace {

int gFailed = 0, gPassed = 0;

void check(bool ok, const std::string& what) {
	printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	fflush(stdout);
	(ok ? gPassed : gFailed)++;
}

double nowMs() { return g_get_monotonic_time() / 1000.0; }

// The main loop, for a while: drawing, timers, the X server's events.
void pump(double ms) {
	const double end = nowMs() + ms;
	do {
		while (g_main_context_iteration(nullptr, FALSE)) {}
		if (nowMs() >= end) break;
		g_usleep(2000);
	} while (true);
}

bool waitFor(const std::function<bool()>& f, double ms) {
	const double end = nowMs() + ms;
	while (nowMs() < end) {
		if (f()) return true;
		pump(50);
	}
	return f();
}

bool xdo(const std::vector<std::string>& args) {
	std::vector<gchar*> argv;
	argv.push_back((gchar*)"xdotool");
	for (const std::string& a : args) argv.push_back(const_cast<gchar*>(a.c_str()));
	argv.push_back(nullptr);
	gint status = 1;
	const bool ran = g_spawn_sync(nullptr, argv.data(), nullptr, (GSpawnFlags)(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL),
	                              nullptr, nullptr, nullptr, nullptr, &status, nullptr);
	return ran && g_spawn_check_exit_status(status, nullptr);
}

// A control of the question clicked with the real pointer: moved there, pressed and let go.
bool clickControl(privacy::Control c, std::string& why) {
	int x = 0, y = 0;
	if (!privacy::controlPoint(c, x, y)) {
		why = "(not drawn)";
		return false;
	}
	why = format("(at %d, %d)", x, y);
	const bool ok = xdo({ "mousemove", "--sync", format("%d", x), format("%d", y) });
	pump(120);
	return ok && xdo({ "click", "1" });
}

// A key as the keyboard sends it, to a window (as the session check's).
void pressKey(GtkWidget* toplevel, guint keyval) {
	if (toplevel == nullptr) return;
	g_object_ref(toplevel);
	for (bool press : { true, false }) {
		GdkWindow* gw = gtk_widget_in_destruction(toplevel) ? nullptr : gtk_widget_get_window(toplevel);
		if (gw == nullptr) break;
		GdkEvent* e = gdk_event_new(press ? GDK_KEY_PRESS : GDK_KEY_RELEASE);
		e->key.window = GDK_WINDOW(g_object_ref(gw));
		e->key.time = GDK_CURRENT_TIME;
		e->key.keyval = keyval;
		GdkKeymapKey* keys = nullptr;
		gint n = 0;
		if (gdk_keymap_get_entries_for_keyval(gdk_keymap_get_for_display(gdk_window_get_display(gw)), keyval, &keys, &n) && n > 0) {
			e->key.hardware_keycode = (guint16)keys[0].keycode;
			e->key.group = (guint8)keys[0].group;
		}
		g_free(keys);
		e->key.string = g_strdup("");
		if (GdkSeat* seat = gdk_display_get_default_seat(gdk_window_get_display(gw)))
			if (GdkDevice* k = gdk_seat_get_keyboard(seat)) gdk_event_set_device(e, k);
		gtk_main_do_event(e);
		gdk_event_free(e);
		pump(30);
	}
	g_object_unref(toplevel);
}

std::string ini() {
	gchar* path = g_build_filename(g_get_user_config_dir(), "CedarLogic", "native.ini", nullptr);
	gchar* t = nullptr;
	std::string s;
	if (g_file_get_contents(path, &t, nullptr, nullptr)) s = t;
	g_free(t);
	g_free(path);
	return s;
}
// The first line that isn't the same in both, "" when they're the same.
std::string firstChange(const std::string& a, const std::string& b) {
	if (a == b) return "";
	size_t at = 0;
	while (at < a.size() && at < b.size() && a[at] == b[at]) at++;
	const size_t from = at == 0 ? std::string::npos : a.rfind('\n', at - 1);
	const size_t start = from == std::string::npos ? 0 : from + 1;
	auto line = [start](const std::string& s) { return s.substr(start, std::min<size_t>(s.find('\n', start) - start, 120)); };
	return " (\"" + line(a) + "\" became \"" + line(b) + "\")";
}
bool iniHas(const std::string& line) { return ("\n" + ini()).find("\n" + line + "\n") != std::string::npos; }

void notAsked() {
	prefs().privacyAsked = false;
	prefs().privacyChoice.clear();
	prefs().save();
}

void walk(GtkWidget* w, const std::function<void(GtkWidget*)>& f) {
	f(w);
	if (GTK_IS_CONTAINER(w)) {
		GList* kids = gtk_container_get_children(GTK_CONTAINER(w));
		for (GList* l = kids; l; l = l->next) walk(GTK_WIDGET(l->data), f);
		g_list_free(kids);
	}
}

// The window fits the screen it's on.
bool onScreen(GtkWidget* win, std::string& why) {
	GdkWindow* gw = win ? gtk_widget_get_window(win) : nullptr;
	if (gw == nullptr) return false;
	GdkMonitor* mon = gdk_display_get_monitor_at_window(gdk_window_get_display(gw), gw);
	GdkRectangle m{};
	if (mon) gdk_monitor_get_geometry(mon, &m);
	int x = 0, y = 0;
	gdk_window_get_origin(gw, &x, &y);
	const int w = gdk_window_get_width(gw), h = gdk_window_get_height(gw);
	why = format("%dx%d at %d,%d on a %dx%d screen", w, h, x, y, m.width, m.height);
	return mon && x >= m.x && y >= m.y && x + w <= m.x + m.width && y + h <= m.y + m.height;
}

void policyChecks(CircuitWindow* w) {
	check(privacy::crashPolicyOff() && privacy::usagePolicyOff(),
	      "policy: DisableCrashReporting and DisableUsageStats are read from " + usage::policyFile());
	check(!privacy::crashOffered() && !privacy::usageOffered() && !privacy::anythingToAsk(), "policy: neither is offered");
	prefs().hasSeenWelcome = true;
	notAsked();
	privacy::askWhenReady();
	pump(1500);
	check(!privacy::owed() && !privacy::sheetOpen() && !privacy::watching(), "policy: nobody is asked (no sheet)");
	prefs().privacyAsked = true;
	prefs().statsAskDone = "1.0";
	prefs().updateChannel = 0;
	privacy::forgetAskedThisLaunch();
	privacy::askWhenReady();
	pump(1000);
	check(!privacy::statsAskDue() && !privacy::sheetOpen() && !privacy::watching(), "policy: nor asked again about usage stats after an update");
	notAsked();
	gchar* tmp = g_dir_make_tmp("cl-policy-XXXXXX", nullptr);
	{
		usage::Engine e(tmp ? tmp : "/tmp");
		e.policyOff = [] { return usagestats::policyOff(); };
		e.set(true);
		e.count("save");
		e.noteSession();
		check(!e.enabled() && e.counters().isZero(), "policy: even with the switch on, nothing is counted");
	}
	if (tmp) {
		gchar* f = g_build_filename(tmp, "usage.json", nullptr);
		g_remove(f);
		g_free(f);
		g_rmdir(tmp);
		g_free(tmp);
	}
	// The welcome passes "A small favour" by.
	prefs().hasSeenWelcome = false;
	welcome::offer(w);
	welcome::pageForScreenshot(4);
	pump(400);
	pressKey(welcome::window(), GDK_KEY_Right);
	pump(600);
	check(welcome::window() && privacy::askWindow() == nullptr, "policy: the welcome goes past \"A small favour\"");
	welcome::closeForCheck(2);
	pump(300);
	// Settings > Privacy: both switches greyed out.
	settings::show(w, settings::kPrivacyPage);
	pump(800);
	int switches = 0, enabled = 0;
	if (GtkWidget* page = settings::currentPage())
		walk(page, [&](GtkWidget* x) {
			if (!GTK_IS_SWITCH(x)) return;
			switches++;
			if (gtk_widget_is_sensitive(x)) enabled++;
		});
	check(switches == 2 && enabled == 0, format("policy: Settings > Privacy has both switches greyed out (%d of %d enabled)", enabled, switches));
	if (GtkWidget* s = settings::window()) gtk_widget_destroy(s);
	pump(200);
}

// ---- Asked once more about usage stats after a normal update (CedarStatsAsk.h).

// Someone who answered the first-run question, as given: usage stats on or off, the update
// channel (1 Beta tester), the version last asked at; nothing Not now'd; a new launch.
void reaskState(bool statsOn, int channel, const std::string& done) {
	privacy::stopWatching();
	prefs().hasSeenWelcome = true;
	prefs().privacyAsked = true;
	prefs().privacyChoice = "no";
	if (usagestats::on() != statsOn) usagestats::set(statsOn);
	prefs().updateChannel = channel;
	prefs().statsAskDone = done;
	prefs().statsAskLater.clear();
	prefs().save();
	privacy::forgetAskedThisLaunch();
}

// The re-ask up by itself, a new launch's way (Show Me Around seen, nothing pending).
bool reaskUp(CircuitWindow* w) {
	showme::stopWatching();
	privacy::presentSheet(w, true);
	const bool up = waitFor([] { return privacy::reaskOpen() && privacy::askWindow() && gtk_widget_get_mapped(privacy::askWindow()); }, 3000);
	pump(700);   // (drawn, so its controls are where they are)
	return up;
}

void reaskChecks(CircuitWindow* w) {
	std::string why;
	const std::string version = CL_VERSION;
	check(cl_stats_ask_normal_version(CL_VERSION), "re-ask: this build's version is a normal one (" + version + ")");

	// ---- When it's due.
	reaskState(false, 0, "1.0");
	check(privacy::statsAskDue(), "re-ask due: asked before, usage stats off, not a Beta tester, last asked at an older version");
	reaskState(true, 0, "1.0");
	check(!privacy::statsAskDue(), "re-ask due: not with usage stats on");
	reaskState(false, 1, "1.0");
	check(!privacy::statsAskDue(), "re-ask due: never for a Beta tester");
	reaskState(false, 0, version);
	check(!privacy::statsAskDue(), "re-ask due: not when last asked at this version");
	reaskState(false, 0, "");
	check(privacy::statsAskDue(), "re-ask due: never asked at any version (an update from before 4.2) counts as older");

	// Never asked: the first-run sheet, not this one; and its answer counts as asked.
	reaskState(false, 0, "1.0");
	notAsked();
	prefs().showMeAroundSeen = true;
	prefs().save();
	check(privacy::owed() && !privacy::statsAskDue(), "re-ask due: not when the first-run question is owed");
	privacy::askWhenReady();
	const bool firstUp = waitFor([] { return privacy::sheetOpen(); }, 5000);
	check(firstUp && !privacy::reaskOpen(), "re-ask: never asked -- the first-run sheet comes up, not the re-ask");
	pressKey(privacy::askWindow(), GDK_KEY_Escape);
	pump(600);
	check(!privacy::sheetOpen() && prefs().privacyAsked && prefs().statsAskDone == version,
	      "re-ask: the first-run sheet's answer (record) keeps this version as asked at (statsAskDone)");
	check(!privacy::statsAskDue(), "re-ask: so it isn't due on that launch too");

	// ---- What's New in CedarLogic 4.2: once, and the re-ask after it, never both.
	auto news = [](bool used, const char* tour, const char* screen) {
		prefs().hasSeenWelcome = used;
		prefs().seenWhatsNew = tour;
		prefs().seenWhatsNewScreen = screen;
		prefs().save();
	};
	prefs().showMeAroundSeen = true;
	news(false, "", "");
	check(!whatsnew::offer(w) && whatsnew::window() == nullptr, "what's new: never on a new install (the welcome's shown)");
	reaskState(false, 0, "1.0");
	news(true, "0.3", "");
	check(whatsnew::offer(w) && whatsnew::window() != nullptr, "what's new: shown after an update from before 0.4");
	check(iniHas(std::string("seenWhatsNewScreen=") + whatsnew::kVersion) && iniHas(std::string("seenWhatsNew=") + whatsnew::kTourVersion),
	      "what's new: saved as seen, the 0.4 tour's key with it");
	privacy::askWhenReady();
	pump(1600);
	check(whatsnew::window() != nullptr && privacy::statsAskDue() && privacy::watching() && !privacy::sheetOpen(), "what's new: the re-ask is due, and waits for it");
	check(onScreen(whatsnew::window(), why), "what's new: it fits the screen (" + why + ")");
	check(whatsnew::accessibleName() == "Start Building", "what's new: a screen reader hears \"" + whatsnew::accessibleName() + "\"");
	pressKey(whatsnew::window(), GDK_KEY_Tab);
	check(whatsnew::accessibleName() == "Try It: Your own wire colours", "what's new: Tab goes to the first Try It (" + whatsnew::accessibleName() + ")");
	pressKey(whatsnew::window(), GDK_KEY_ISO_Left_Tab);
	check(whatsnew::accessibleName() == "Start Building", "what's new: and Shift+Tab back round to Start Building");
	pressKey(whatsnew::window(), GDK_KEY_Return);
	check(whatsnew::window() == nullptr, "what's new: Enter there closes it");
	check(waitFor([] { return privacy::reaskOpen(); }, 5000), "what's new: and then the re-ask comes up");
	pressKey(privacy::askWindow(), GDK_KEY_Escape);
	pump(600);
	check(!whatsnew::offer(w) && whatsnew::window() == nullptr, "what's new: not shown twice, nor an older one after it");
	news(true, whatsnew::kTourVersion, "");
	const bool again = whatsnew::offer(w);
	pressKey(whatsnew::window(), GDK_KEY_Escape);
	check(again && whatsnew::window() == nullptr && !whatsnew::offer(w), "what's new: shown once after an update from 0.4 or later, Escape closes it");
	// What each Try It opens (Tab to it, Enter), then put away; the circuit and the settings as they were.
	const struct { int tabs; const char* opens; const char* row; } tries[] = {
		{ 1, "Appearance", "Wire colours:" }, { 2, "New from Template", "" }, { 3, "Search Commands", "" }, { 4, "Appearance", "Sort gates:" } };
	// (Paused: a counter on a clock saves the count it's at.)
	const bool wasRunning = w->running();
	w->setRunning(false);
	for (const auto& t : tries) {
		whatsnew::show(w);
		pump(300);
		const std::string circuit = cl_document_save_text_ex(w->document(), 0), settingsWere = ini();
		for (int i = 0; i < t.tabs; i++) pressKey(whatsnew::window(), GDK_KEY_Tab);
		// (The template chooser runs a loop of its own: looked at, and closed, from a timer.)
		static std::string opened;
		static bool inView;
		static std::string row;
		opened.clear();
		inView = false;
		row = t.row;
		g_timeout_add(1200, [](gpointer) -> gboolean {
			if (GtkWidget* box = cmdsearch::window()) { opened = "Search Commands"; pressKey(box, GDK_KEY_Escape); return G_SOURCE_REMOVE; }
			if (GtkWidget* s = settings::window()) {
				opened = settings::pageTitle(settings::kAppearancePage);
				walk(settings::currentPage(), [](GtkWidget* l) {
					int x = 0, y = 0;
					if (GTK_IS_LABEL(l) && row == gtk_label_get_text(GTK_LABEL(l)) && gtk_widget_translate_coordinates(l, settings::pageScroller(), 0, 0, &x, &y))
						inView = y >= 0 && y + gtk_widget_get_allocated_height(l) <= gtk_widget_get_allocated_height(settings::pageScroller());
				});
				gtk_widget_destroy(s);
				return G_SOURCE_REMOVE;
			}
			GList* all = gtk_window_list_toplevels();
			for (GList* l = all; l; l = l->next) {
				const gchar* title = gtk_window_get_title(GTK_WINDOW(l->data));
				if (gtk_widget_get_visible(GTK_WIDGET(l->data)) && title && strcmp(title, "New from Template") == 0) {
					opened = title;
					pressKey(GTK_WIDGET(l->data), GDK_KEY_Escape);
					break;
				}
			}
			g_list_free(all);
			return G_SOURCE_REMOVE;
		}, nullptr);
		pressKey(whatsnew::window(), GDK_KEY_Return);
		pump(1800);
		check(opened == t.opens && whatsnew::window() == nullptr, format("what's new: Try It %d closes it and opens %s (%s)", t.tabs, t.opens, opened.c_str()));
		if (*t.row) check(inView, format("what's new: ...with %s on screen", t.row));
		const std::string circuitChanged = firstChange(circuit, cl_document_save_text_ex(w->document(), 0)), settingsChanged = firstChange(settingsWere, ini());
		check(circuitChanged.empty(), "what's new: ...the circuit as it was" + circuitChanged);
		check(settingsChanged.empty(), "what's new: ...and the settings" + settingsChanged);
	}
	w->setRunning(wasRunning);

	// ---- In a real launch's order: after Show Me Around, never holding it back.
	reaskState(false, 0, "1.0");
	prefs().showMeAroundSeen = false;
	prefs().save();
	showme::setQuiet(false);
	privacy::askWhenReady();
	showme::startWhenReady();
	pump(400);
	check(privacy::watching() && !privacy::holdsShowMeAround(), "re-ask: watching, and not holding Show Me Around back");
	const bool walkFirst = waitFor([] { return showme::active(); }, 5000);
	check(walkFirst && !privacy::sheetOpen(), "re-ask: Show Me Around starts first (the sheet waits while it's to start)");
	pump(1500);
	check(showme::active() && !privacy::sheetOpen(), "re-ask: never over Show Me Around");
	showme::end();
	pump(300);
	showme::setQuiet(true);
	const bool up = waitFor([] { return privacy::reaskOpen() && privacy::askWindow() != nullptr; }, 5000);
	check(up && !showme::active(), "re-ask: comes up over the circuit window once Show Me Around is done");
	pump(700);
	GtkWidget* sheet = privacy::askWindow();
	int w1 = 0, h1 = 0, w2 = 0, h2 = 0;
	if (sheet) gtk_window_get_size(GTK_WINDOW(sheet), &w1, &h1);
	const GdkRectangle room = usableArea(sheet);
	check(sheet && gtk_widget_get_mapped(sheet) && strcmp(gtk_widget_get_name(sheet), "stats-ask-sheet") == 0 &&
	          w1 == std::min(640, room.width) && gtk_window_get_transient_for(GTK_WINDOW(sheet)) == w->window() &&
	          gtk_window_get_modal(GTK_WINDOW(sheet)),
	      format("re-ask: a real window, %dx%d (640 wide, or the screen's room), modal over the circuit window", w1, h1));
	check(sheet && onScreen(sheet, why), "re-ask: it fits the screen (" + why + ")");
	int tx, ty;
	check(privacy::controlPoint(privacy::CtlYes, tx, ty) && privacy::controlPoint(privacy::CtlNotNow, tx, ty) &&
	          privacy::controlPoint(privacy::CtlNo, tx, ty) && privacy::controlPoint(privacy::CtlSeeSent, tx, ty),
	      "re-ask: No thanks, Not now, Yes and See exactly what's sent are drawn");
	check(!privacy::controlPoint(privacy::CtlChoose, tx, ty) && !privacy::controlPoint(privacy::CtlCrashSwitch, tx, ty),
	      "re-ask: no Choose what to send, no crash reports switch (usage stats only)");
	int yx = 0, yy = 0, nx = 0, ny = 0, ox = 0, oy = 0;
	privacy::controlPoint(privacy::CtlYes, yx, yy);
	privacy::controlPoint(privacy::CtlNotNow, nx, ny);
	privacy::controlPoint(privacy::CtlNo, ox, oy);
	check(yy == ny && ny == oy && ox < nx && nx < yx && std::abs((nx - ox) - (yx - nx)) <= 2,
	      format("re-ask: the three buttons in one row, evenly spaced (%d, %d, %d at y %d)", ox, nx, yx, yy));
	check(privacy::sheetAccessibleName() == CL_STATS_ASK_TITLE, "re-ask: its accessible name is its title (\"" + privacy::sheetAccessibleName() + "\")");
	pump(2800);   // (the card's glow, all the way through)
	if (sheet && privacy::askWindow() == sheet) gtk_window_get_size(GTK_WINDOW(sheet), &w2, &h2);
	check(w1 == w2 && h1 == h2, "re-ask: its size holds as it settles");

	// The keyboard: Tab rings No thanks, then Not now; Shift+Tab back; the accessible name follows.
	pressKey(sheet, GDK_KEY_Tab);
	const bool ringNo = privacy::reaskFocus() == privacy::CtlNo && privacy::sheetAccessibleName() == CL_STATS_ASK_NO_THANKS;
	pressKey(sheet, GDK_KEY_Tab);
	const bool ringNotNow = privacy::reaskFocus() == privacy::CtlNotNow && privacy::sheetAccessibleName() == CL_STATS_ASK_NOT_NOW;
	pressKey(sheet, GDK_KEY_Tab);
	const bool ringYes = privacy::reaskFocus() == privacy::CtlYes && privacy::sheetAccessibleName() == CL_STATS_ASK_YES;
	pressKey(sheet, GDK_KEY_ISO_Left_Tab);
	const bool ringBack = privacy::reaskFocus() == privacy::CtlNotNow;
	check(ringNo && ringNotNow && ringYes && ringBack && privacy::reaskOpen(),
	      "re-ask: Tab rings No thanks, Not now, Yes in turn, Shift+Tab goes back; the accessible name follows the ring");

	// ---- No thanks (the real pointer).
	const bool noClick = clickControl(privacy::CtlNo, why);
	pump(700);
	check(noClick, "re-ask: No thanks clicked with the real pointer " + why);
	check(!privacy::sheetOpen() && !usagestats::on() && prefs().statsAskDone == version && prefs().statsAskLater.empty(),
	      "re-ask: No thanks -- closed, usage stats still off, kept as asked at this version");
	check(iniHas("statsAskDone=" + version) && iniHas("usageStats=false"), "re-ask: ...saved in native.ini");
	privacy::forgetAskedThisLaunch();
	check(!privacy::statsAskDue(), "re-ask: not due again until the next normal version");

	// ---- Not now (the real pointer), then Not now again at the next launch (the keyboard).
	reaskState(false, 0, "1.0");
	check(reaskUp(w), "re-ask: up again (Not now)");
	const bool laterClick = clickControl(privacy::CtlNotNow, why);
	pump(700);
	check(laterClick && !privacy::sheetOpen() && prefs().statsAskLater == version && prefs().statsAskDone == "1.0" && !usagestats::on(),
	      "re-ask: Not now -- closed, kept as later at this version, done unchanged " + why);
	check(iniHas("statsAskLater=" + version) && iniHas("statsAskDone=1.0"), "re-ask: ...saved in native.ini");
	check(!privacy::statsAskDue(), "re-ask: once a launch (not again this launch)");
	privacy::forgetAskedThisLaunch();
	check(privacy::statsAskDue(), "re-ask: due again at the next launch after Not now");
	check(reaskUp(w), "re-ask: up at the next launch");
	pressKey(privacy::askWindow(), GDK_KEY_Tab);
	pressKey(privacy::askWindow(), GDK_KEY_Tab);
	const bool ringed = privacy::reaskFocus() == privacy::CtlNotNow;
	pressKey(privacy::askWindow(), GDK_KEY_Return);
	pump(600);
	check(ringed && !privacy::sheetOpen() && prefs().statsAskDone == version,
	      "re-ask: a second Not now (Tab to it, Enter) counts as No thanks -- asked at this version");

	// ---- Escape is Not now.
	reaskState(false, 0, "1.0");
	check(reaskUp(w), "re-ask: up again (Escape)");
	pressKey(privacy::askWindow(), GDK_KEY_Escape);
	pump(600);
	check(!privacy::sheetOpen() && prefs().statsAskLater == version && prefs().statsAskDone == "1.0" && !usagestats::on(),
	      "re-ask: Escape is Not now");

	// ---- Closing its window is Not now too.
	reaskState(false, 0, "1.0");
	check(reaskUp(w), "re-ask: up again (closing it)");
	if (GtkWidget* aw = privacy::askWindow()) gtk_window_close(GTK_WINDOW(aw));
	pump(600);
	check(!privacy::sheetOpen() && prefs().statsAskLater == version && prefs().statsAskDone == "1.0", "re-ask: closing its window is Not now");

	// ---- Yes (the real pointer): usage stats on, crash reports as they were.
	reaskState(false, 0, "1.0");
	const int crashBefore = prefs().crashReports;
	check(reaskUp(w), "re-ask: up again (Yes)");
	const bool yesClick = clickControl(privacy::CtlYes, why);
	pump(800);
	check(yesClick, "re-ask: Yes clicked with the real pointer " + why);
	check(!privacy::sheetOpen() && usagestats::on() && prefs().usageStats && prefs().crashReports == crashBefore && prefs().statsAskDone == version,
	      format("re-ask: Yes -- closed, usage stats on, crash reports untouched (%d), kept as asked at this version", crashBefore));
	check(iniHas("usageStats=true") && iniHas("statsAskDone=" + version), "re-ask: ...saved in native.ini");

	// ---- Once a launch: due again by its settings, but not this launch.
	prefs().statsAskDone = "1.0";
	usagestats::set(false);
	prefs().save();
	privacy::askWhenReady();
	pump(1500);
	check(!privacy::sheetOpen() && !privacy::watching(), "re-ask: at most once a launch");
	privacy::stopWatching();
}

}  // namespace

int consentCheck(CircuitWindow* w) {
	if (w == nullptr) {
		check(false, "a circuit window");
		return 1;
	}
	const bool x11 = strcmp(G_OBJECT_TYPE_NAME(gdk_display_get_default()), "GdkX11Display") == 0;
	gchar* tool = g_find_program_in_path("xdotool");
	check(x11 && tool, "an X display and xdotool, for the real pointer");
	g_free(tool);
	if (gFailed) return 1;
	gtk_window_present(w->window());
	pump(800);
	// The question asks by itself here, as in a real launch (on this window).
	privacy::quiet = false;
	showme::setAssumeKeys(true);
	if (g_getenv("CL_EXPECT_POLICY")) {
		guarded("the privacy check", [&] { policyChecks(w); });
		privacy::quiet = true;
		printf("privacy check (policy): %d passed, %d failed\n", gPassed, gFailed);
		return gFailed ? 1 : 0;
	}
	printf("     (crash reports %s)\n", privacy::crashInBuild() ? "in this build" : "not in this build: the answer is kept, nothing sent");
	std::string why;
	guarded("the privacy check", [&] {
		// ---- The welcome's "A small favour" page.
		prefs().hasSeenWelcome = false;
		notAsked();
		welcome::offer(w);
		welcome::pageForScreenshot(5);
		pump(900);
		GtkWidget* page = privacy::askWindow();
		check(page != nullptr && gtk_widget_get_mapped(page), "welcome: \"A small favour\" is up, page 6 of 7, in a real window");
		check(page && onScreen(page, why), "welcome: it fits the screen (" + why + ")");
		int tx, ty;
		check(privacy::controlPoint(privacy::CtlYes, tx, ty) && privacy::controlPoint(privacy::CtlNo, tx, ty) &&
		          privacy::controlPoint(privacy::CtlChoose, tx, ty) && privacy::controlPoint(privacy::CtlSeeSent, tx, ty),
		      "welcome: Yes, No thanks, Choose what to send and See exactly what's sent are drawn");
		pressKey(page, GDK_KEY_Right);
		pressKey(page, GDK_KEY_Return);
		pump(600);
		check(privacy::askWindow() == page && !prefs().privacyAsked, "welcome: no Continue -- Right and Enter don't go on without an answer");
		const bool clicked = clickControl(privacy::CtlNo, why);
		pump(1000);
		check(clicked, "welcome: No thanks clicked with the real pointer " + why);
		check(prefs().privacyAsked && prefs().privacyChoice == "no" && !prefs().usageStats && !usagestats::on() && prefs().crashReports == 0,
		      "welcome: No thanks -- asked, \"no\", usage stats off, crash reports off");
		check(iniHas("privacyAsked=true") && iniHas("privacyChoice=no") && iniHas("usageStats=false") && iniHas("crashReports=0"),
		      "welcome: ...saved in native.ini");
		check(prefs().statsAskDone == CL_VERSION && iniHas(std::string("statsAskDone=") + CL_VERSION),
		      std::string("welcome: the answer counts as asked at this version for the re-ask (statsAskDone=") + CL_VERSION + ")");
		check(welcome::window() != nullptr && privacy::askWindow() == nullptr, "welcome: and on to the last page by itself, no crash");
		welcome::closeForCheck(2);
		pump(400);
		privacy::askWhenReady();
		pump(1200);
		check(!privacy::sheetOpen(), "asked once: no sheet after the welcome answered it");
		showme::stop();
		showme::stopWatching();

		// ---- The updaters' sheet, in a real launch's order.
		prefs().hasSeenWelcome = true;
		prefs().showMeAroundSeen = false;
		prefs().seenWhatsNew = "an older version";
		notAsked();
		showme::setQuiet(false);
		whatsnew::show(w);
		privacy::askWhenReady();
		showme::startWhenReady();
		pump(1600);
		check(whatsnew::window() != nullptr && !privacy::sheetOpen() && !showme::active(), "sheet: never over What's New (nor Show Me Around)");
		pressKey(whatsnew::window(), GDK_KEY_Escape);
		const bool up = waitFor([] { return privacy::sheetOpen() && privacy::askWindow() != nullptr; }, 5000);
		check(up && !showme::active(), "sheet: after What's New closes it comes up over the circuit window, before Show Me Around");
		GtkWidget* sheet = privacy::askWindow();
		int w1 = 0, h1 = 0, w2 = 0, h2 = 0;
		if (sheet) gtk_window_get_size(GTK_WINDOW(sheet), &w1, &h1);
		const GdkRectangle room = usableArea(sheet);
		check(sheet && gtk_widget_get_mapped(sheet) && w1 == std::min(640, room.width) &&
		          gtk_window_get_transient_for(GTK_WINDOW(sheet)) == w->window() && gtk_window_get_modal(GTK_WINDOW(sheet)),
		      format("sheet: a real window, %dx%d (640 wide, or the screen's room), modal over the circuit window", w1, h1));
		check(sheet && onScreen(sheet, why), "sheet: it fits the screen (" + why + ")");
		pump(2800);   // (the card's glow, all the way through)
		if (sheet && privacy::askWindow() == sheet) gtk_window_get_size(GTK_WINDOW(sheet), &w2, &h2);
		check(w1 == w2 && h1 == h2, "sheet: its size holds as it settles");
		const bool yes = clickControl(privacy::CtlYes, why);
		pump(900);
		check(yes, "sheet: Yes clicked with the real pointer " + why);
		check(!privacy::sheetOpen() && prefs().privacyAsked && prefs().privacyChoice == "yes" && prefs().usageStats && usagestats::on() &&
		          prefs().crashReports == 1,
		      "sheet: Yes -- closed, \"yes\", usage stats on with a random id, crash reports' answer kept (on), no crash");
		check(iniHas("privacyAsked=true") && iniHas("privacyChoice=yes") && iniHas("usageStats=true"), "sheet: ...saved in native.ini");
		check(waitFor([] { return showme::active(); }, 5000), "sheet: Show Me Around follows it");
		showme::end();
		pump(400);
		showme::setQuiet(true);
		privacy::askWhenReady();
		pump(1200);
		check(!privacy::sheetOpen(), "asked once: no sheet again");

		// ---- Escape is No thanks (and keeps an earlier crash reports yes).
		notAsked();
		privacy::presentSheet(w);
		pump(700);
		pressKey(privacy::askWindow(), GDK_KEY_Escape);
		pump(600);
		check(!privacy::sheetOpen() && prefs().privacyChoice == "no" && !usagestats::on(), "sheet: Escape is No thanks (usage stats off again)");
		check(prefs().crashReports == 1, "sheet: No thanks leaves crash reports' yes as it was");

		// ---- Choose what to send: the switches, then Continue with these.
		notAsked();
		privacy::presentSheet(w);
		pump(700);
		const bool chose = clickControl(privacy::CtlChoose, why);
		pump(500);
		int tx2, ty2;
		check(chose && privacy::choosing() && privacy::controlPoint(privacy::CtlContinue, tx2, ty2) && !privacy::controlPoint(privacy::CtlYes, tx2, ty2),
		      "sheet: Choose what to send shows the two switches and Continue with these " + why);
		const bool usageBefore = privacy::switchState(false), crashBefore = privacy::switchState(true);
		const bool flipped = clickControl(privacy::CtlUsageSwitch, why);
		pump(300);
		check(flipped && privacy::switchState(false) != usageBefore, "sheet: the usage stats switch flips with a click " + why);
		clickControl(privacy::CtlCrashSwitch, why);
		pump(300);
		check(privacy::switchState(true) != crashBefore, "sheet: the crash reports switch flips with a click " + why);
		const bool usageWant = privacy::switchState(false), crashWant = privacy::switchState(true);
		const bool cont = clickControl(privacy::CtlContinue, why);
		pump(700);
		check(cont && !privacy::sheetOpen() && prefs().privacyChoice == "custom" && usagestats::on() == usageWant &&
		          prefs().crashReports == (crashWant ? 1 : 0),
		      format("sheet: Continue with these -- \"custom\", usage stats %s, crash reports %s", usageWant ? "on" : "off", crashWant ? "on" : "off"));
		check(iniHas("privacyChoice=custom") && iniHas(std::string("usageStats=") + (usageWant ? "true" : "false")), "sheet: ...saved in native.ini");

		// ---- See exactly what's sent: opens over the sheet, Done closes it.
		notAsked();
		privacy::presentSheet(w);
		pump(700);
		const bool sentClick = clickControl(privacy::CtlSeeSent, why);
		const bool sentUp = waitFor([] { return privacy::whatsSentWindow() && gtk_widget_get_mapped(privacy::whatsSentWindow()); }, 3000);
		std::string shown;
		if (GtkWidget* sw = privacy::whatsSentWindow())
			walk(sw, [&](GtkWidget* x) {
				if (!GTK_IS_TEXT_VIEW(x)) return;
				GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(x));
				GtkTextIter s, e;
				gtk_text_buffer_get_bounds(b, &s, &e);
				gchar* t = gtk_text_buffer_get_text(b, &s, &e, FALSE);
				shown = t ? t : "";
				g_free(t);
			});
		check(sentClick && sentUp && privacy::sheetOpen(), "sheet: See exactly what's sent opens over it " + why);
		json::Value preview;
		const bool parsed = json::parse(shown, preview);
		const json::Value* app = parsed ? preview.get("app") : nullptr;
		check(parsed && preview.integer("v") == 1 && app && app->str("platform") == "linux" && !preview.str("settingsHash").empty() &&
		          shown.find('\n') != std::string::npos,
		      "what's sent: the real report, pretty-printed JSON (v 1, platform linux, a settings hash)");
		const std::vector<std::string> leaked = usage::leaks(shown, usage::machineNeedles());
		check(leaked.empty(), "what's sent: no user name, host name or home folder in it");
		GtkWidget* done = nullptr;
		if (GtkWidget* sw = privacy::whatsSentWindow())
			walk(sw, [&](GtkWidget* x) { if (GTK_IS_BUTTON(x) && strcmp(gtk_widget_get_name(x), "whats-sent-done") == 0) done = x; });
		if (done) gtk_button_clicked(GTK_BUTTON(done));
		pump(400);
		check(privacy::whatsSentWindow() == nullptr && privacy::sheetOpen(), "what's sent: Done closes it, the sheet still up");
		pressKey(privacy::askWindow(), GDK_KEY_Escape);
		pump(600);
		check(!privacy::sheetOpen() && prefs().privacyAsked, "sheet: and Escape answers it");

		// ---- Settings > Privacy: the switch, Last sent, Delete what's been sent.
		settings::show(w, settings::kPrivacyPage);
		pump(800);
		int switches = 0, enabled = 0;
		if (GtkWidget* pg = settings::currentPage())
			walk(pg, [&](GtkWidget* x) {
				if (!GTK_IS_SWITCH(x)) return;
				switches++;
				if (gtk_widget_is_sensitive(x)) enabled++;
			});
		check(switches == 2 && enabled == 2, format("Settings > Privacy: two switches, both take a click (%d of %d)", enabled, switches));
		if (GtkWidget* s = settings::window()) gtk_widget_destroy(s);
		pump(200);

		reaskChecks(w);
	});
	privacy::quiet = true;
	if (privacy::sheetOpen()) privacy::closeSheet();
	printf("privacy check: %d passed, %d failed\n", gPassed, gFailed);
	return gFailed ? 1 : 0;
}

}  // namespace privacycheck
