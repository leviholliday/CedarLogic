// Search Commands' matching (Help > Search Commands…, CommandSearch.h): which
// menu commands a few typed words find, best first. Plain C++, the one copy all
// three apps use: Windows and Linux include it, the Mac calls it through
// cl_command_rank (CedarCore.h, CommandMatch.cpp).
//
// Every word typed has to start one of a command's words -- in its name, the
// menus it's in, its shortcut ("ctrl shift s", "control" for Ctrl, "command" for Cmd) or a few
// other words people use for it (synonyms(), by the action's id) -- in any
// case. A word of the name counts most, the whole query starting the name
// most of all; then the other words, the shortcut and the menus. A command
// that can't run now (greyed in its menu) comes after one that can, with the
// same score; ties keep the menus' order.

#ifndef CL_COMMAND_MATCH_H
#define CL_COMMAND_MATCH_H

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace cmdmatch {

struct Candidate {
	std::string title;   // as its menu says it ("Tidy Up", "Export as Image…")
	std::string path;    // the menus it's in ("File ▸ Export for Older CedarLogic")
	std::string keys;    // its shortcut in words ("Ctrl+Shift+S", the Mac's "Cmd+Shift+S"), or ""
	std::string id;      // the action's id (the Mac's), for synonyms(); or ""
	bool enabled = true;
};

// Other words for a command, by its id (every app uses the Mac's ids).
inline const char* synonyms(const std::string& id) {
	static const struct { const char* id; const char* words; } kWords[] = {
		{ "newCircuit", "create blank file document" },
		{ "openLibrary", "open library files browse documents" },
		{ "importFile", "open load file cdl" },
		{ "newFromTemplate", "starter template" },
		{ "save", "store keep version" },
		{ "versionHistory", "versions history revert restore older" },
		{ "exportImage", "picture png screenshot image photo jpg" },
		{ "exportReport", "pdf report lab hand in submit" },
		{ "exportFile", "save as copy cdl" },
		{ "shareLink", "url send link share copy" },
		{ "print", "printer paper" },
		{ "settings", "preferences options configure config" },
		{ "preferences", "preferences options configure config" },
		{ "undo", "back revert" },
		{ "redo", "again" },
		{ "delete", "remove erase" },
		{ "find", "search look locate" },
		{ "addGate", "insert part component gate" },
		{ "rotate", "turn spin" },
		{ "lockInPlace", "pin freeze fix" },
		{ "straighten", "route wires neaten" },
		{ "tidy", "arrange layout clean organize organise neaten" },
		{ "tidyFlow", "arrange layout clean organize organise neaten rearrange signal flow everything" },
		{ "connectNearby", "wire join pins" },
		{ "buildFormula", "expression boolean equation function" },
		{ "saveAsPart", "subcircuit component block" },
		{ "zoomFit", "fit whole page all" },
		{ "darkMode", "theme night light appearance" },
		{ "focusMode", "distraction hide toolbar" },
		{ "fullScreen", "maximize" },
		{ "palette", "gates sidebar side panel" },
		{ "gridlines", "grid lines" },
		{ "projector", "classroom presentation big large" },
		{ "draw", "pen ink annotate sketch highlighter" },
		{ "notes", "comments annotate text" },
		{ "pause", "stop play run resume" },
		{ "stepClock", "tick pulse" },
		{ "simView", "present presentation" },
		{ "lock", "read only freeze protect" },
		{ "predict", "quiz guess" },
		{ "truthTable", "kmap karnaugh map table" },
		{ "checkCircuit", "verify test grade compare" },
		{ "scope", "waveform timing diagram signals" },
		{ "splitView", "side by side two" },
		{ "paletteSortDefault", "palette gates parts library original order" },
		{ "paletteSortName", "palette gates parts alphabetical abc a z order" },
		{ "paletteSortInputs", "palette gates parts pins order" },
		{ "paletteCategoryUp", "palette categories reorder rearrange order" },
		{ "paletteCategoryDown", "palette categories reorder rearrange order" },
		{ "paletteCategoryReset", "palette categories original order" },
		{ "panelLeft", "palette sidebar gates move side swap" },
		{ "panelRight", "palette sidebar gates move side swap" },
		{ "paletteAllParts", "palette sidebar gates parts every everything nand nor normal" },
		{ "paletteNandOnly", "palette sidebar gates parts nand hardcore universal gate only challenge" },
		{ "paletteNorOnly", "palette sidebar gates parts nor hardcore universal gate only challenge" },
		{ "help", "manual docs documentation" },
		{ "shortcuts", "keys hotkeys keybindings" },
		{ "showMeAround", "tour walkthrough" },
		{ "tour", "lesson tutorial learn" },
		{ "learnOnline", "lessons website tutorial" },
		{ "releaseNotes", "changes changelog whats new version history website" },
		{ "feedback", "bug problem contact suggestion report" },
		{ "checkForUpdates", "upgrade version new" },
		{ "checkUpdates", "upgrade version new" },
	};
	for (const auto& w : kWords) if (id == w.id) return w.words;
	return "";
}

// Lower case (ASCII; other letters are left as they are), with the "…" a
// menu puts after a name that asks something first taken out.
inline std::string fold(const std::string& s) {
	std::string out;
	for (size_t i = 0; i < s.size(); i++) {
		if (s.compare(i, 3, "\xE2\x80\xA6") == 0) { out += ' '; i += 2; continue; }   // …
		const char c = s[i];
		out += c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
	}
	return out;
}

// Its words: letters and digits (and anything past ASCII), split at the rest.
inline std::vector<std::string> words(const std::string& s) {
	std::vector<std::string> out;
	std::string w;
	for (char c : fold(s) + " ") {
		const unsigned char u = (unsigned char)c;
		if ((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || u >= 0x80) w += c;
		else if (!w.empty()) { out.push_back(w); w.clear(); }
	}
	// One spelling for the menus' Colour and a typed "color" ("colo" finds either).
	for (std::string& x : out)
		if (x.compare(0, 6, "colour") == 0) x = "color" + x.substr(6);
	return out;
}

inline bool startsWith(const std::string& word, const std::string& typed) { return word.compare(0, typed.size(), typed) == 0; }

// A key's other name, as someone might type it; "" for one with none.
inline std::string otherKeyName(const std::string& key) {
	static const struct { const char* key; const char* other; } kNames[] = {
		{ "ctrl", "control" }, { "del", "delete" }, { "return", "enter" }, { "esc", "escape" },
		{ "cmd", "command" }, { "option", "alt" },   // the Mac's
	};
	for (const auto& n : kNames) if (key == n.key) return n.other;
	return "";
}

// How well `query` finds `c`: -1 not at all.
inline int score(const Candidate& c, const std::string& query) {
	const std::vector<std::string> typed = words(query);
	if (typed.empty()) return -1;
	const std::vector<std::string> title = words(c.title), path = words(c.path), other = words(synonyms(c.id));
	std::vector<std::string> keys = words(c.keys);
	for (size_t i = 0, n = keys.size(); i < n; i++) {
		const std::string named = otherKeyName(keys[i]);
		if (!named.empty()) keys.push_back(named);
	}
	int total = 0;
	for (size_t q = 0; q < typed.size(); q++) {
		const std::string& t = typed[q];
		int best = -1;
		for (size_t i = 0; i < title.size(); i++)
			if (startsWith(title[i], t)) best = std::max(best, 10 + (title[i] == t ? 4 : 0) + (i == q ? 3 : 0));
		for (const std::string& w : other)
			if (startsWith(w, t)) best = std::max(best, 6 + (w == t ? 2 : 0));
		for (const std::string& w : keys)
			if (w == t) best = std::max(best, 5);
			else if (t.size() > 1 && startsWith(w, t)) best = std::max(best, 3);
		for (const std::string& w : path)
			if (startsWith(w, t)) best = std::max(best, 4);
		if (best < 0) return -1;
		total += best;
	}
	// The name itself starting with what's typed ("truth t"), or having it
	// at the start of a later word.
	std::string joined, name;
	for (const std::string& t : typed) joined += (joined.empty() ? "" : " ") + t;
	for (const std::string& w : title) name += (name.empty() ? "" : " ") + w;
	if (startsWith(name, joined)) total += 25;
	else if (name.find(" " + joined) != std::string::npos) total += 10;
	// Its whole shortcut typed ("ctrl shift s"): that command, before any whose
	// name only starts with one of the words.
	std::vector<std::string> chord = words(c.keys);
	if (!chord.empty() && typed.size() == chord.size()) {
		bool same = true;
		for (size_t i = 0; i < chord.size() && same; i++) same = typed[i] == chord[i] || typed[i] == otherKeyName(chord[i]);
		if (same) total += 30;
	}
	if (!c.enabled) total -= 3;
	return total;
}

// The ones `query` finds, best first (indexes into `all`); none for an empty query.
inline std::vector<int> rank(const std::vector<Candidate>& all, const std::string& query) {
	std::vector<std::pair<int, int>> found;   // score, index
	for (int i = 0; i < (int)all.size(); i++) {
		const int s = score(all[i], query);
		if (s >= 0) found.push_back({ s, i });
	}
	std::stable_sort(found.begin(), found.end(), [](const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.first > b.first; });
	std::vector<int> out;
	for (const auto& f : found) out.push_back(f.second);
	return out;
}

}  // namespace cmdmatch

#endif  // CL_COMMAND_MATCH_H
