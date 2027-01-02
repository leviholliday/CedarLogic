// Settings, resources, colours and small helpers (see App.h).

#include "App.h"
#include "Actions.h"
#include "Alert.h"
#include "Intro.h"
#include "Library.h"
#include "Settings.h"
#include "Window.h"
#include "ReleaseNotes.h"

#include <cmath>
#include <cstdarg>
#include <cstring>
#include <unistd.h>
#include <algorithm>

// ---- Settings ------------------------------------------------------------------

Prefs& prefs() {
	static Prefs p;
	return p;
}

double Prefs::wireScale() const {
	static const double scales[] = { 0.7, 1.0, 1.6 };
	return scales[std::min(std::max(wireThickness, 0), 2)];
}

static std::string prefsPath() {
	gchar* dir = g_build_filename(g_get_user_config_dir(), "CedarLogic", nullptr);
	g_mkdir_with_parents(dir, 0700);
	gchar* file = g_build_filename(dir, "native.ini", nullptr);
	std::string s = file;
	g_free(file);
	g_free(dir);
	return s;
}

namespace {
const char* kGroup = "CedarLogic";

int readInt(GKeyFile* k, const char* key, int fallback, int lo, int hi) {
	GError* e = nullptr;
	const int v = g_key_file_get_integer(k, kGroup, key, &e);
	if (e) { g_error_free(e); return fallback; }
	return std::min(std::max(v, lo), hi);
}

bool readBool(GKeyFile* k, const char* key, bool fallback) {
	GError* e = nullptr;
	const gboolean v = g_key_file_get_boolean(k, kGroup, key, &e);
	if (e) { g_error_free(e); return fallback; }
	return v;
}

double readDouble(GKeyFile* k, const char* key, double fallback, double lo, double hi) {
	GError* e = nullptr;
	const double v = g_key_file_get_double(k, kGroup, key, &e);
	if (e) { g_error_free(e); return fallback; }
	return std::isfinite(v) ? std::min(std::max(v, lo), hi) : fallback;
}

std::string readString(GKeyFile* k, const char* key, const std::string& fallback) {
	gchar* v = g_key_file_get_string(k, kGroup, key, nullptr);
	if (!v) return fallback;
	std::string s = v;
	g_free(v);
	return s;
}
}  // namespace

ChannelStart startingChannel(bool prefsExisted, bool hasChannel, int storedChannel, bool storedNotice, const std::string& marker) {
	// A group chosen (or decided) before: as it is.
	if (hasChannel) return { storedChannel == 1 ? 1 : 0, storedNotice };
	// Installed by linux/install.sh, which says where from: that.
	if (marker == "beta") return { 1, false };
	if (marker == "normal") return { 0, false };
	// Settings from before there was a choice: every Linux build until now
	// came from the rolling test build (linux-native-testing), so it stays a
	// Beta tester and keeps getting them, and says so once.
	if (prefsExisted) return { 1, true };
	// A new install: Normal, as on the Mac.
	return { 0, false };
}

ActionsStart actionsStart(bool existed, bool migrated, bool storedOn, bool opened, bool storedCollapsed) {
	ActionsStart a{ true, false };
	if (existed && migrated) a.on = storedOn;
	if (existed && opened) a.collapsed = storedCollapsed;
	return a;
}

// What linux/install.sh wrote for the group this install starts in ("beta"
// or "normal"), or "".
static std::string installChannelMarker() {
	gchar* file = g_build_filename(g_get_user_config_dir(), "CedarLogic", "install-channel", nullptr);
	gchar* text = nullptr;
	std::string s;
	if (g_file_get_contents(file, &text, nullptr, nullptr)) s = g_strstrip(text);
	g_free(text);
	g_free(file);
	return s;
}

void Prefs::load() {
	GKeyFile* k = g_key_file_new();
	const bool existed = g_key_file_load_from_file(k, prefsPath().c_str(), G_KEY_FILE_NONE, nullptr);
	std::string oneSet;   // wire colours from when both themes shared them
	{
		const bool hasChannel = existed && g_key_file_has_key(k, kGroup, "updateChannel", nullptr);
		const ChannelStart c = startingChannel(existed, hasChannel, hasChannel ? readInt(k, "updateChannel", 0, 0, 1) : 0,
		                                       existed && readBool(k, "channelNotice", false), installChannelMarker());
		updateChannel = c.channel;
		channelNotice = c.notice;
	}
	{
		// 0.4's one-time steps (actionsStart): the old actionsMode and
		// actionsHint are read no more, and go with the next save.
		const ActionsStart a = actionsStart(existed, existed && readBool(k, "actionsOn04", false), existed && readBool(k, "actionsOn", true),
		                                    existed && readBool(k, "actionsOpen04", false), existed && readBool(k, "actionsCollapsed", false));
		actionsOn = a.on;
		actionsCollapsed = a.collapsed;
		showMeAroundSeen = existed && readBool(k, "showMeAroundSeen", false);
		crashReports = existed ? readInt(k, "crashReports", -1, -1, 1) : -1;
		usageStats = existed && readBool(k, "usageStats", false);
		privacyAsked = existed && readBool(k, "privacyAsked", false);
		privacyChoice = existed ? readString(k, "privacyChoice", "") : std::string();
		if (privacyChoice != "yes" && privacyChoice != "no" && privacyChoice != "custom") privacyChoice.clear();
		statsAskDone = existed ? readString(k, "statsAskDone", "") : std::string();
		statsAskLater = existed ? readString(k, "statsAskLater", "") : std::string();
		auto list = [&](const char* key, std::vector<std::string>& out) {
			gsize n = 0;
			gchar** v = existed ? g_key_file_get_string_list(k, kGroup, key, &n, nullptr) : nullptr;
			if (!v) return false;
			out.clear();
			for (gsize i = 0; i < n; i++) if (v[i][0]) out.push_back(v[i]);
			g_strfreev(v);
			return true;
		};
		list("actionsOrder", actionsOrder);
		paletteCategoryOrder.clear();
		list("paletteCategoryOrder", paletteCategoryOrder);
		if (!list("actionsShown", actionsShown)) actionsShown = actions::defaults();
		actionsHoverOpen = !existed || readBool(k, "actionsHoverOpen", true);
	}
	if (existed) {
		themeMode = readInt(k, "themeMode", themeMode, 0, 3);
		dark = readBool(k, "lastDark", dark);
		accent = readInt(k, "accent", accent, 0, 6);
		// The icon's green became the default (and everyone's accent, once), as on the Mac.
		if (!readBool(k, "brandAccentSet", false)) accent = 6;
		showGrid = readBool(k, "showGrid", showGrid);
		gridStyle = readInt(k, "gridStyle", gridStyle, 0, 1);
		majorGrid = readBool(k, "majorGrid", majorGrid);
		wireThickness = readInt(k, "wireThickness", wireThickness, 0, 2);
		wireDots = readBool(k, "wireDots", wireDots);
		wireDotSize = readDouble(k, "wireDotSize", wireDotSize, 0.05, 0.5);
		lowWire = readInt(k, "lowWire", lowWire, 0, 3);
		wireColorsLight = readString(k, "wireColorsLight", "");
		wireColorsDark = readString(k, "wireColorsDark", "");
		// One set for both themes, before each had its own (moved below, once
		// it's known which theme is on), once (wireColorsMoved, as the Mac's
		// cl.wireColorsMoved).
		if (!readBool(k, "wireColorsMoved", false) && !g_key_file_has_key(k, kGroup, "wireColorsLight", nullptr) &&
		    !g_key_file_has_key(k, kGroup, "wireColorsDark", nullptr))
			oneSet = readString(k, "wireColors", "");
		mouseWheel = readInt(k, "mouseWheel", mouseWheel, 0, 1);
		touchpadScroll = readInt(k, "touchpadScroll", touchpadScroll, 0, 1);
		reverseWheel = readBool(k, "reverseWheel", reverseWheel);
		reverseTouchpad = readBool(k, "reverseTouchpad", reverseTouchpad);
		rightClickRotate = readBool(k, "rightClickRotate", rightClickRotate);
		duplicateUsesClipboard = readBool(k, "duplicateClipboard", duplicateUsesClipboard);
		showPalette = readBool(k, "showPalette", showPalette);
		showStatus = readBool(k, "showStatus", showStatus);
		showGateNames = readBool(k, "showGateNames", showGateNames);
		showCategoryKeys = readBool(k, "showCategoryKeys", showCategoryKeys);
		gateSize = readInt(k, "gateSize", gateSize, 36, 96);
		paletteSort = readInt(k, "paletteSort", 0, 0, 1000);
		if (paletteSort > CL_PALETTE_SORT_INPUTS) paletteSort = CL_PALETTE_SORT_DEFAULT;   // one this version doesn't know
		panelRight = readBool(k, "panelRight", panelRight);
		paletteParts = readInt(k, "paletteParts", 0, 0, 1000);
		if (paletteParts > CL_PALETTE_PARTS_NOR) paletteParts = CL_PALETTE_PARTS_ALL;   // one this version doesn't know
		paletteTourParts = readInt(k, "paletteTourParts", 0, 0, CL_PALETTE_PARTS_NOR);
		if (paletteTourParts != 0) {   // the app quit during the Guided Tour: NAND/NOR only back
			if (paletteParts == CL_PALETTE_PARTS_ALL) paletteParts = paletteTourParts;
			paletteTourParts = 0;
		}
		toolbarStyle = readInt(k, "toolbarStyle", toolbarStyle, 0, 3);
		if (toolbarStyle == 1) toolbarStyle = 0;
		toolbarHidden = readInt(k, "toolbarHidden", toolbarHidden, 0, 1 << 12);
		showTitle = readBool(k, "showTitle", showTitle);
		showThemeToggle = readBool(k, "showThemeToggle", showThemeToggle);
		showStepClock = readBool(k, "showStepClock", showStepClock);
		classicTabs = readBool(k, "classicTabs", classicTabs);
		wireValueTag = readBool(k, "wireValueTag", wireValueTag);
		confirmQuit = readBool(k, "confirmQuit", confirmQuit);
		// Replacing the circuit you're in is the default, as on the Mac and
		// Windows. Builds before this one wrote "false" whether or not anyone
		// chose it, so those files take the default once; a choice made in
		// Settings since (openReplacesSet) sticks.
		openReplacesSet = readBool(k, "openReplacesSet", false);
		openReplaces = openReplacesSet ? readBool(k, "openReplaces", openReplaces) : true;
		newTemplate = readString(k, "newTemplate", newTemplate);
		shortcuts = readString(k, "shortcuts", shortcuts);
		checkUpdates = readBool(k, "checkUpdates", checkUpdates);
		installedRelease = readString(k, "installedRelease", installedRelease);
		shownMessages = readString(k, "shownMessages", shownMessages);
		// The second round of the Mac's look: its status bar is on.
		if (readInt(k, "prefsVersion", 1, 0, 100) < 2) showStatus = true;
		tidyMode = readInt(k, "tidyMode", tidyMode, 0, 1);
		hasSeenWelcome = readBool(k, "hasSeenWelcome", hasSeenWelcome);
		windowWidth = readInt(k, "windowWidth", windowWidth, 400, 20000);
		windowHeight = readInt(k, "windowHeight", windowHeight, 300, 20000);
		windowMaximized = readBool(k, "windowMaximized", windowMaximized);
		sidePanelWidth = readInt(k, "sidePanelWidth", sidePanelWidth, 0, 800);
		if (sidePanelWidth > 0 && sidePanelWidth < 160) sidePanelWidth = 160;
		lastFolder = readString(k, "lastFolder", lastFolder);
		lastCircuit = readString(k, "lastCircuit", lastCircuit);
		studentName = readString(k, "studentName", studentName);
		feedbackInstallId = readString(k, "feedbackInstallId", feedbackInstallId);
		templateClock = readInt(k, "templateClock", templateClock, 0, 2);
		inkTool = readInt(k, "inkTool", inkTool, 0, 2);
		inkPenColor = readString(k, "inkPenColor", inkPenColor);
		inkHighlighterColor = readString(k, "inkHighlighterColor", inkHighlighterColor);
		inkPenWidth = readDouble(k, "inkPenWidth", inkPenWidth, 0.05, 3);
		inkHighlighterWidth = readDouble(k, "inkHighlighterWidth", inkHighlighterWidth, 0.05, 5);
		exportInk = readBool(k, "exportInk", exportInk);
		projector = readBool(k, "projector", projector);
		newPagesShareLinks = readBool(k, "newPagesShareLinks", newPagesShareLinks);
		lastFormula = readString(k, "lastFormula", lastFormula);
		buildShape = readInt(k, "buildShape", buildShape, 0, 2);
		buildStyle = readInt(k, "buildStyle", buildStyle, 0, 2);
		buildTwoInput = readBool(k, "buildTwoInput", buildTwoInput);
		buildNewPage = readBool(k, "buildNewPage", buildNewPage);
		feedbackName = readString(k, "feedbackName", feedbackName);
		feedbackEmail = readString(k, "feedbackEmail", feedbackEmail);
		feedbackTitle = readString(k, "feedbackTitle", feedbackTitle);
		feedbackDetails = readString(k, "feedbackDetails", feedbackDetails);
		feedbackTags = readString(k, "feedbackTags", feedbackTags);
		feedbackPriority = readInt(k, "feedbackPriority", feedbackPriority, 0, 3);
		feedbackContact = readBool(k, "feedbackContact", feedbackContact);
		lastSeenVersion = readString(k, "lastSeenVersion", lastSeenVersion);
		playLaunchSound = readBool(k, "playLaunchSound", playLaunchSound);
		firstLaunchPlayed = readBool(k, "firstLaunchPlayed", firstLaunchPlayed);
		introFirstLaunchPlayed = readBool(k, "introFirstLaunchPlayed", introFirstLaunchPlayed);
		introUpdatePlayed = readString(k, "introUpdatePlayed", introUpdatePlayed);
		{
			// "When CedarLogic opens"; before there was the choice, settled once from the old checkbox.
			const int saved = intro::atLaunchFrom(readString(k, "introAtLaunch", ""));
			const bool hadOld = g_key_file_has_key(k, kGroup, "introEveryLaunch", nullptr);
			introAtLaunch = saved >= 0 ? saved : intro::settleAtLaunch(hadOld, hadOld && readBool(k, "introEveryLaunch", false));
		}
		seenWhatsNew = readString(k, "seenWhatsNew", seenWhatsNew);
		seenWhatsNewScreen = readString(k, "seenWhatsNewScreen", seenWhatsNewScreen);
		exportGrid = readBool(k, "exportGrid", exportGrid);
		exportInfo = readBool(k, "exportInfo", exportInfo);
		exportWorks = readBool(k, "exportWorks", exportWorks);
		exportColor = readBool(k, "exportColor", exportColor);
		exportLook = readInt(k, "exportLook", exportLook, -1, 2);
		exportProblem = readString(k, "exportProblem", exportProblem);
		exportScale = readInt(k, "exportScale", exportScale, 2, 6);
		reportCircuit = readBool(k, "reportCircuit", reportCircuit);
		reportTable = readBool(k, "reportTable", reportTable);
		reportFormulas = readBool(k, "reportFormulas", reportFormulas);
		reportTiming = readBool(k, "reportTiming", reportTiming);
		reportColor = readBool(k, "reportColor", reportColor);
		timingWhole = readBool(k, "timingWhole", timingWhole);
		timingInColor = readBool(k, "timingInColor", timingInColor);
		gsize n = 0;
		if (gchar** list = g_key_file_get_string_list(k, kGroup, "recent", &n, nullptr)) {
			recent.clear();
			for (gsize i = 0; i < n && recent.size() < 10; i++) if (list[i][0]) recent.push_back(list[i]);
			g_strfreev(list);
		}
	}
	g_key_file_free(k);
	// The file dialogs start where a file was last chosen, never in Your
	// Circuits' own folders (where older builds pointed them): else Documents.
	if (lastFolder.empty() || library::contains(lastFolder + "/") || !g_file_test(lastFolder.c_str(), G_FILE_TEST_IS_DIR)) {
		const char* docs = g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS);
		lastFolder = docs && g_file_test(docs, G_FILE_TEST_IS_DIR) ? docs : g_get_home_dir();
	}
	switch (themeMode) {
	case 1: dark = false; break;
	case 2: dark = true; break;
	case 3: break;   // as last time
	default: dark = systemPrefersDark(); break;
	}
	if (!oneSet.empty()) {
		wireColorsLight = cl_signal_colors_migrated(oneSet.c_str(), false, dark);
		wireColorsDark = cl_signal_colors_migrated(oneSet.c_str(), true, dark);
	}
}

void Prefs::save() const { saveTo(prefsPath()); }

// Keys this copy once wrote or read and has since replaced: a save drops
// them, rather than keeping them as a newer copy's.
static const char* const kRetiredKeys[] = {
	"paletteWidth",       // sidePanelWidth
	"actionsMode",        // actionsOn (0.4)
	"actionsHint",
	"introEveryLaunch",   // introAtLaunch
	"wireColors",         // wireColorsLight and wireColorsDark (wireColorsMoved)
};

void Prefs::saveTo(const std::string& path) const {
	// What's there to begin with: keys (and groups) this copy doesn't know,
	// a newer CedarLogic's, stay, so running an older copy after a newer one
	// doesn't lose the newer one's settings. Every key this copy knows is
	// set below, or removed. (g_key_file_save_to_file writes a temporary and
	// moves it over, so a crash can't leave the file half written.)
	GKeyFile* k = g_key_file_new();
	if (!g_key_file_load_from_file(k, path.c_str(), G_KEY_FILE_NONE, nullptr)) {
		g_key_file_free(k);
		k = g_key_file_new();
	}
	for (const char* gone : kRetiredKeys) g_key_file_remove_key(k, kGroup, gone, nullptr);
	g_key_file_set_integer(k, kGroup, "themeMode", themeMode);
	g_key_file_set_boolean(k, kGroup, "lastDark", dark);
	g_key_file_set_integer(k, kGroup, "accent", accent);
	g_key_file_set_boolean(k, kGroup, "brandAccentSet", TRUE);
	g_key_file_set_boolean(k, kGroup, "showGrid", showGrid);
	g_key_file_set_integer(k, kGroup, "gridStyle", gridStyle);
	g_key_file_set_boolean(k, kGroup, "majorGrid", majorGrid);
	g_key_file_set_integer(k, kGroup, "wireThickness", wireThickness);
	g_key_file_set_boolean(k, kGroup, "wireDots", wireDots);
	g_key_file_set_double(k, kGroup, "wireDotSize", wireDotSize);
	g_key_file_set_integer(k, kGroup, "lowWire", lowWire);
	g_key_file_set_string(k, kGroup, "wireColorsLight", wireColorsLight.c_str());
	g_key_file_set_string(k, kGroup, "wireColorsDark", wireColorsDark.c_str());
	g_key_file_set_boolean(k, kGroup, "wireColorsMoved", TRUE);
	g_key_file_set_integer(k, kGroup, "mouseWheel", mouseWheel);
	g_key_file_set_integer(k, kGroup, "touchpadScroll", touchpadScroll);
	g_key_file_set_boolean(k, kGroup, "reverseWheel", reverseWheel);
	g_key_file_set_boolean(k, kGroup, "reverseTouchpad", reverseTouchpad);
	g_key_file_set_boolean(k, kGroup, "rightClickRotate", rightClickRotate);
	g_key_file_set_boolean(k, kGroup, "duplicateClipboard", duplicateUsesClipboard);
	g_key_file_set_boolean(k, kGroup, "showPalette", showPalette);
	g_key_file_set_boolean(k, kGroup, "showStatus", showStatus);
	g_key_file_set_boolean(k, kGroup, "showGateNames", showGateNames);
	g_key_file_set_integer(k, kGroup, "tidyMode", tidyMode);
	g_key_file_set_boolean(k, kGroup, "hasSeenWelcome", hasSeenWelcome);
	g_key_file_set_integer(k, kGroup, "prefsVersion", 2);
	g_key_file_set_boolean(k, kGroup, "showCategoryKeys", showCategoryKeys);
	g_key_file_set_integer(k, kGroup, "gateSize", gateSize);
	g_key_file_set_integer(k, kGroup, "paletteSort", paletteSort);
	g_key_file_set_boolean(k, kGroup, "panelRight", panelRight);
	g_key_file_set_integer(k, kGroup, "paletteParts", paletteParts);
	if (paletteTourParts != 0) g_key_file_set_integer(k, kGroup, "paletteTourParts", paletteTourParts);
	else g_key_file_remove_key(k, kGroup, "paletteTourParts", nullptr);
	if (!paletteCategoryOrder.empty()) {
		std::vector<const char*> titles;
		for (const std::string& t : paletteCategoryOrder) titles.push_back(t.c_str());
		g_key_file_set_string_list(k, kGroup, "paletteCategoryOrder", titles.data(), titles.size());
	} else g_key_file_remove_key(k, kGroup, "paletteCategoryOrder", nullptr);
	g_key_file_set_integer(k, kGroup, "toolbarStyle", toolbarStyle);
	g_key_file_set_integer(k, kGroup, "toolbarHidden", toolbarHidden);
	g_key_file_set_boolean(k, kGroup, "showTitle", showTitle);
	g_key_file_set_boolean(k, kGroup, "showThemeToggle", showThemeToggle);
	g_key_file_set_boolean(k, kGroup, "showStepClock", showStepClock);
	g_key_file_set_boolean(k, kGroup, "classicTabs", classicTabs);
	g_key_file_set_boolean(k, kGroup, "wireValueTag", wireValueTag);
	g_key_file_set_boolean(k, kGroup, "confirmQuit", confirmQuit);
	g_key_file_set_boolean(k, kGroup, "openReplaces", openReplaces);
	g_key_file_set_boolean(k, kGroup, "openReplacesSet", openReplacesSet);
	g_key_file_set_string(k, kGroup, "newTemplate", newTemplate.c_str());
	g_key_file_set_string(k, kGroup, "shortcuts", shortcuts.c_str());
	g_key_file_set_boolean(k, kGroup, "checkUpdates", checkUpdates);
	g_key_file_set_integer(k, kGroup, "updateChannel", updateChannel);
	g_key_file_set_boolean(k, kGroup, "channelNotice", channelNotice);
	g_key_file_set_string(k, kGroup, "installedRelease", installedRelease.c_str());
	g_key_file_set_string(k, kGroup, "shownMessages", shownMessages.c_str());
	g_key_file_set_integer(k, kGroup, "windowWidth", windowWidth);
	g_key_file_set_integer(k, kGroup, "windowHeight", windowHeight);
	g_key_file_set_boolean(k, kGroup, "windowMaximized", windowMaximized);
	g_key_file_set_integer(k, kGroup, "sidePanelWidth", sidePanelWidth);
	g_key_file_set_string(k, kGroup, "lastFolder", lastFolder.c_str());
	g_key_file_set_string(k, kGroup, "lastCircuit", lastCircuit.c_str());
	g_key_file_set_string(k, kGroup, "studentName", studentName.c_str());
	if (!feedbackInstallId.empty()) g_key_file_set_string(k, kGroup, "feedbackInstallId", feedbackInstallId.c_str());
	else g_key_file_remove_key(k, kGroup, "feedbackInstallId", nullptr);
	g_key_file_set_integer(k, kGroup, "templateClock", templateClock);
	g_key_file_set_integer(k, kGroup, "inkTool", inkTool);
	g_key_file_set_string(k, kGroup, "inkPenColor", inkPenColor.c_str());
	g_key_file_set_string(k, kGroup, "inkHighlighterColor", inkHighlighterColor.c_str());
	g_key_file_set_double(k, kGroup, "inkPenWidth", inkPenWidth);
	g_key_file_set_double(k, kGroup, "inkHighlighterWidth", inkHighlighterWidth);
	g_key_file_set_boolean(k, kGroup, "exportInk", exportInk);
	g_key_file_set_boolean(k, kGroup, "projector", projector);
	g_key_file_set_boolean(k, kGroup, "newPagesShareLinks", newPagesShareLinks);
	g_key_file_set_string(k, kGroup, "lastFormula", lastFormula.c_str());
	g_key_file_set_integer(k, kGroup, "buildShape", buildShape);
	g_key_file_set_integer(k, kGroup, "buildStyle", buildStyle);
	g_key_file_set_boolean(k, kGroup, "buildTwoInput", buildTwoInput);
	g_key_file_set_boolean(k, kGroup, "buildNewPage", buildNewPage);
	g_key_file_set_string(k, kGroup, "feedbackName", feedbackName.c_str());
	g_key_file_set_string(k, kGroup, "feedbackEmail", feedbackEmail.c_str());
	g_key_file_set_string(k, kGroup, "feedbackTitle", feedbackTitle.c_str());
	g_key_file_set_string(k, kGroup, "feedbackDetails", feedbackDetails.c_str());
	g_key_file_set_string(k, kGroup, "feedbackTags", feedbackTags.c_str());
	g_key_file_set_integer(k, kGroup, "feedbackPriority", feedbackPriority);
	g_key_file_set_boolean(k, kGroup, "feedbackContact", feedbackContact);
	g_key_file_set_string(k, kGroup, "lastSeenVersion", lastSeenVersion.c_str());
	g_key_file_set_boolean(k, kGroup, "playLaunchSound", playLaunchSound);
	g_key_file_set_boolean(k, kGroup, "firstLaunchPlayed", firstLaunchPlayed);
	g_key_file_set_boolean(k, kGroup, "introFirstLaunchPlayed", introFirstLaunchPlayed);
	g_key_file_set_string(k, kGroup, "introUpdatePlayed", introUpdatePlayed.c_str());
	g_key_file_set_string(k, kGroup, "introAtLaunch", intro::atLaunchKey(introAtLaunch));
	g_key_file_set_string(k, kGroup, "seenWhatsNew", seenWhatsNew.c_str());
	g_key_file_set_string(k, kGroup, "seenWhatsNewScreen", seenWhatsNewScreen.c_str());
	g_key_file_set_boolean(k, kGroup, "exportGrid", exportGrid);
	g_key_file_set_boolean(k, kGroup, "exportInfo", exportInfo);
	g_key_file_set_boolean(k, kGroup, "exportWorks", exportWorks);
	g_key_file_set_boolean(k, kGroup, "exportColor", exportColor);
	g_key_file_set_integer(k, kGroup, "exportLook", exportLook);
	g_key_file_set_string(k, kGroup, "exportProblem", exportProblem.c_str());
	g_key_file_set_integer(k, kGroup, "exportScale", exportScale);
	g_key_file_set_boolean(k, kGroup, "reportCircuit", reportCircuit);
	g_key_file_set_boolean(k, kGroup, "reportTable", reportTable);
	g_key_file_set_boolean(k, kGroup, "reportFormulas", reportFormulas);
	g_key_file_set_boolean(k, kGroup, "reportTiming", reportTiming);
	g_key_file_set_boolean(k, kGroup, "reportColor", reportColor);
	g_key_file_set_boolean(k, kGroup, "timingWhole", timingWhole);
	g_key_file_set_boolean(k, kGroup, "timingInColor", timingInColor);
	g_key_file_set_boolean(k, kGroup, "actionsOn", actionsOn);
	g_key_file_set_boolean(k, kGroup, "actionsCollapsed", actionsCollapsed);
	g_key_file_set_boolean(k, kGroup, "actionsHoverOpen", actionsHoverOpen);
	// 0.4's steps are done (actionsStart): from here on the choice stays.
	g_key_file_set_boolean(k, kGroup, "actionsOn04", TRUE);
	g_key_file_set_boolean(k, kGroup, "actionsOpen04", TRUE);
	g_key_file_set_boolean(k, kGroup, "showMeAroundSeen", showMeAroundSeen);
	g_key_file_set_integer(k, kGroup, "crashReports", crashReports);
	g_key_file_set_boolean(k, kGroup, "usageStats", usageStats);
	g_key_file_set_boolean(k, kGroup, "privacyAsked", privacyAsked);
	g_key_file_set_string(k, kGroup, "privacyChoice", privacyChoice.c_str());
	g_key_file_set_string(k, kGroup, "statsAskDone", statsAskDone.c_str());
	g_key_file_set_string(k, kGroup, "statsAskLater", statsAskLater.c_str());
	{
		std::vector<const gchar*> order, shown;
		for (const std::string& a : actionsOrder) order.push_back(a.c_str());
		for (const std::string& a : actionsShown) shown.push_back(a.c_str());
		g_key_file_set_string_list(k, kGroup, "actionsOrder", order.data(), order.size());
		g_key_file_set_string_list(k, kGroup, "actionsShown", shown.data(), shown.size());
	}
	std::vector<const gchar*> list;
	for (const std::string& r : recent) list.push_back(r.c_str());
	g_key_file_set_string_list(k, kGroup, "recent", list.data(), list.size());
	g_key_file_save_to_file(k, path.c_str(), nullptr);
	g_key_file_free(k);
}

void Prefs::applyWireDots() const {
	cl_set_new_pages_share_links(newPagesShareLinks);
	cl_set_wire_dots(wireDots, wireDotSize);
	static const double colors[][3] = { { 0.62, 0.67, 0.76 }, { 0.47, 0.58, 0.84 }, { 0.86, 0.87, 0.90 } };
	if (lowWire >= 0 && lowWire < 3) cl_set_low_wire_color(true, colors[lowWire][0], colors[lowWire][1], colors[lowWire][2]);
	else cl_set_low_wire_color(false, 0, 0, 0);
	cl_set_signal_colors(false, wireColorsLight.c_str());
	cl_set_signal_colors(true, wireColorsDark.c_str());
}

// The desktop's own recent list, so the file manager and file choosers know it.
void noteDesktopRecent(const std::string& path) {
	if (gchar* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr)) {
		gtk_recent_manager_add_item(gtk_recent_manager_get_default(), uri);
		g_free(uri);
	}
}

void Prefs::noteRecent(const std::string& path) {
	if (path.empty()) return;
	recent.erase(std::remove(recent.begin(), recent.end(), path), recent.end());
	recent.insert(recent.begin(), path);
	if (recent.size() > 10) recent.resize(10);
	// Your Circuits' own files (circuit.cdl, in a folder of their own) are
	// the app's business: the file dialogs and the desktop's recent list only
	// hear of files people chose.
	if (!library::contains(path)) {
		gchar* dir = g_path_get_dirname(path.c_str());
		lastFolder = dir;
		g_free(dir);
		noteDesktopRecent(path);
	}
	save();
	rebuildRecentMenus();
}

// ---- The theme -----------------------------------------------------------------

bool systemPrefersDark() {
	// GNOME 42+ (and others that follow it) keep the choice in color-scheme.
	// Look the schema up first: g_settings_new on a missing one aborts.
	if (GSettingsSchemaSource* src = g_settings_schema_source_get_default()) {
		if (GSettingsSchema* schema = g_settings_schema_source_lookup(src, "org.gnome.desktop.interface", TRUE)) {
			const bool has = g_settings_schema_has_key(schema, "color-scheme");
			g_settings_schema_unref(schema);
			if (has) {
				GSettings* s = g_settings_new("org.gnome.desktop.interface");
				gchar* scheme = g_settings_get_string(s, "color-scheme");
				const bool dark = scheme && strcmp(scheme, "prefer-dark") == 0;
				g_free(scheme);
				g_object_unref(s);
				if (dark) return true;
			}
		}
	}
	// Otherwise a dark GTK theme says so by name ("Adwaita-dark", "PiXnoir"...).
	gchar* theme = nullptr;
	g_object_get(gtk_settings_get_default(), "gtk-theme-name", &theme, nullptr);
	bool dark = false;
	if (theme) {
		gchar* lower = g_ascii_strdown(theme, -1);
		dark = strstr(lower, "dark") != nullptr || strstr(lower, "noir") != nullptr;
		g_free(lower);
		g_free(theme);
	}
	return dark;
}

// Whether the theme GTK is using now has a dark background.
static bool themeLooksDark() {
	GtkWidget* probe = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	GtkStyleContext* sc = gtk_widget_get_style_context(probe);
	GdkRGBA bg;
	bool dark;
	if (gtk_style_context_lookup_color(sc, "theme_bg_color", &bg)) {
		dark = 0.2126 * bg.red + 0.7152 * bg.green + 0.0722 * bg.blue < 0.5;
	} else {
		GdkRGBA fg;
		gtk_style_context_get_color(sc, GTK_STATE_FLAG_NORMAL, &fg);
		dark = 0.2126 * fg.red + 0.7152 * fg.green + 0.0722 * fg.blue > 0.5;   // light text
	}
	gtk_widget_destroy(probe);
	return dark;
}

void applyTheme() {
	// The desktop's own theme first, asked for its dark or light side. Not
	// every theme has both (and a theme that isn't installed falls back to a
	// light one): then GTK's built-in Adwaita, which always has both, so the
	// window matches the canvas.
	static std::string desktopTheme;
	GtkSettings* settings = gtk_settings_get_default();
	if (desktopTheme.empty()) {
		gchar* t = nullptr;
		g_object_get(settings, "gtk-theme-name", &t, nullptr);
		desktopTheme = t && *t ? t : "Adwaita";
		g_free(t);
	}
	const bool dark = prefs().dark;
	g_object_set(settings, "gtk-theme-name", desktopTheme.c_str(),
	             "gtk-application-prefer-dark-theme", dark ? TRUE : FALSE, nullptr);
	if (themeLooksDark() != dark) g_object_set(settings, "gtk-theme-name", "Adwaita", nullptr);
	applyStyle();
	for (CircuitWindow* w : circuitWindows()) w->themeChanged();
	settings::themeChanged();
}

// ---- Files ---------------------------------------------------------------------

static bool hasLibrary(const std::string& dir) {
	const std::string f = dir + "/cl_gatedefs.xml";
	return access(f.c_str(), R_OK) == 0;
}

const std::string& resourcesDir() {
	static std::string dir = []() -> std::string {
		std::vector<std::string> candidates;
		if (const char* env = g_getenv("CEDARLOGIC_RESOURCES")) candidates.push_back(env);
		char exe[4096];
		const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
		if (n > 0) {
			exe[n] = 0;
			gchar* bin = g_path_get_dirname(exe);
			const std::string b = bin;
			g_free(bin);
			candidates.push_back(b + "/../share/CedarLogic");   // installed, or in the AppImage
			candidates.push_back(b + "/res");
			candidates.push_back(b + "/../../res");              // linux/build in the source tree
			candidates.push_back(b + "/../../../res");
		}
		candidates.push_back("/usr/share/CedarLogic");
		candidates.push_back("res");
		for (const std::string& c : candidates) {
			if (!hasLibrary(c)) continue;
			if (char* real = realpath(c.c_str(), nullptr)) {
				std::string s = real;
				free(real);
				return s;
			}
			return c;
		}
		return std::string();
	}();
	return dir;
}

// ---- Colours ---------------------------------------------------------------------

RGBA Palette::canvas() const {
	if (simView) return { 0.030, 0.038, 0.050, 1 };
	return dark ? RGBA{ 0.075, 0.082, 0.098, 1 } : RGBA{ 1, 1, 1, 1 };
}

RGBA Palette::grid(double intensity) const {
	if (simView) return { 0.25, 0.80, 1.0, intensity * 0.55 };
	return dark ? RGBA{ 1, 1, 1, intensity } : RGBA{ 0, 0, intensity, intensity };
}

RGBA accentColor(bool dark) {
	RGBA c{ 0, 0, 0, 1 };
	cl_accent_color(prefs().accent, dark, &c.r, &c.g, &c.b);
	return c;
}

// ---- Helpers ---------------------------------------------------------------------

std::string baseName(const std::string& path) {
	gchar* b = g_path_get_basename(path.c_str());
	std::string s = b;
	g_free(b);
	if (s.size() > 4 && g_ascii_strcasecmp(s.c_str() + s.size() - 4, ".cdl") == 0) s.resize(s.size() - 4);
	return s;
}

std::string format(const char* fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	gchar* s = g_strdup_vprintf(fmt, ap);
	va_end(ap);
	std::string out = s ? s : "";
	g_free(s);
	return out;
}

// Both as the app's alert card (Alert.cpp).
void showMessage(GtkWindow* parent, GtkMessageType type, const std::string& title, const std::string& text) {
	Alert a;
	a.heading = title;
	a.text = text;
	a.badge = type == GTK_MESSAGE_INFO ? 1 : type == GTK_MESSAGE_WARNING ? 2 : type == GTK_MESSAGE_ERROR ? 3 : 0;
	a.buttons = { { "OK", 1, 1 } };
	a.escape = a.enter = 1;
	runAlert(parent, a);
}

bool askYesNo(GtkWindow* parent, const std::string& title, const std::string& text) {
	return askConfirm(parent, title, text, "Yes", "No");
}

void reportException(const char* where, const char* what) {
	g_critical("CedarLogic: %s failed: %s", where, what);
	// Tell the user once a minute at most, in every window's status bar.
	static gint64 lastTold = 0;
	const gint64 now = g_get_monotonic_time();
	if (lastTold && now - lastTold < 60 * G_USEC_PER_SEC) return;
	lastTold = now;
	for (CircuitWindow* w : circuitWindows())
		w->note(format("Something went wrong (%s). CedarLogic kept going; saving a copy is a good idea.", where));
}

std::string releaseNotesUrl() { return clnotes::versionNotesLink(CL_VERSION); }

void openExternally(GtkWindow* parent, const std::string& uri) {
	GError* e = nullptr;
	if (!gtk_show_uri_on_window(parent, uri.c_str(), GDK_CURRENT_TIME, &e)) {
		showMessage(parent, GTK_MESSAGE_WARNING, "Couldn't open it", e ? e->message : uri);
		if (e) g_error_free(e);
	}
}
