// Headless check of Search Commands' matching (all three apps,
// CommandMatch.h): every typed word has to be found, the name counts most,
// menus, shortcuts and other words count too, and of two equal matches the
// one that can't run now comes second. The apps' --command-search-check runs the same
// code against their real menus.
//   command_match_check
#include "CommandMatch.h"
#include "CedarCore.h"
#include <cstdio>
#include <string>
#include <vector>

static int fails = 0;
#define CHECK(c, what) do { if (c) printf("  ok   %s\n", what); else { printf("  FAIL %s\n", what); fails++; } } while (0)

using cmdmatch::Candidate;

int main() {
	const std::vector<Candidate> all = {
		{ "Save", "File", "Ctrl+S", "save", true },                                   // 0
		{ "Save a Copy\xE2\x80\xA6", "File", "Ctrl+Shift+S", "exportFile", true },    // 1
		{ "Tidy Up", "Edit", "", "tidy", true },                                      // 2
		{ "Truth Table\xE2\x80\xA6", "Simulate", "Ctrl+T", "truthTable", true },      // 3
		{ "Wire Colours", "View \xE2\x96\xB8 Appearance", "", "", true },             // 4
		{ "Delete", "Edit", "Del", "delete", false },                                 // 5
		{ "Delete Page", "Edit", "", "", true },                                      // 6
		{ "Release Notes", "Help", "", "releaseNotes", true },                        // 7
	};
	auto found = [&](const char* q) { return cmdmatch::rank(all, q); };
	auto first = [&](const char* q) { const std::vector<int> r = found(q); return r.empty() ? -1 : r[0]; };
	auto has = [&](const char* q, int i) { for (int x : found(q)) if (x == i) return true; return false; };

	CHECK(found("").empty() && found("  \t ").empty(), "nothing typed: nothing listed");
	CHECK(found("zzzz").empty() && found("tidy zzzz").empty(), "every word has to be found");
	CHECK(first("tidy") == 2 && first("TIDY") == 2 && first("tid u") == 2, "the start of a name's words, in any case");
	CHECK(found("idy").empty(), "not the middle of a word");
	CHECK(first("truth t") == 3 && first("table truth") == 3, "words in any order");
	CHECK(first("save") == 0 && has("save", 1), "the shorter name first when both start with it");
	CHECK(first("copy") == 1, "a word later in the name");
	CHECK(first("arrange") == 2 && first("karnaugh") == 3 && first("changelog") == 7, "other words people use");
	CHECK(first("color") == 4 && first("colour") == 4 && first("wire colo") == 4, "Colour and color");
	CHECK(has("appearance", 4), "the menus a command is in");
	CHECK(first("ctrl shift s") == 1 && first("control shift s") == 1, "its whole shortcut");
	CHECK(first("ctrl t") == 3, "a shortcut before a name starting with the same letter");
	CHECK(first("delete") == 5, "a whole shortcut (Del) wins, even greyed, over a name that only starts with it");
	CHECK(first("save a copy\xE2\x80\xA6") == 1, "the menu's ellipsis is ignored");

	const std::vector<Candidate> twins = { { "Zoom In", "View", "", "", true }, { "Zoom In", "Window", "", "", true } };
	CHECK(cmdmatch::rank(twins, "zoom") == std::vector<int>({ 0, 1 }), "a tie keeps the menus' order");

	const std::vector<Candidate> greyed = { { "Zoom In", "View", "", "", false }, { "Zoom In", "Window", "", "", true } };
	CHECK(cmdmatch::rank(greyed, "zoom") == std::vector<int>({ 1, 0 }), "a command that can't run now comes after an equal one that can");

	// The Mac's keys, in words.
	const std::vector<Candidate> mac = {
		{ "Share Link\xE2\x80\xA6", "File", "", "shareLink", true },
		{ "Export as CedarLogic File\xE2\x80\xA6", "File", "Cmd+Shift+E", "exportFile", true },
		{ "Notes", "View", "Cmd+Option+N", "notes", true },
	};
	CHECK(cmdmatch::rank(mac, "cmd shift e")[0] == 1 && cmdmatch::rank(mac, "command shift e")[0] == 1, "the Mac's keys: cmd or command");
	CHECK(cmdmatch::rank(mac, "command option n")[0] == 2 && cmdmatch::rank(mac, "cmd alt n")[0] == 2, "the Mac's keys: option or alt");

	// The C interface (cl_command_rank) gives what rank() does.
	std::vector<CLCommandCandidate> c;
	for (const Candidate& a : all) c.push_back({ a.title.c_str(), a.path.c_str(), a.keys.c_str(), a.id.c_str(), a.enabled });
	bool same = true;
	for (const char* q : { "", "tidy", "save", "ctrl shift s", "delete", "colour", "karnaugh", "s", "zzzz" }) {
		std::vector<int> got(c.size(), -1);
		got.resize((size_t)cl_command_rank(c.data(), (int)c.size(), q, got.data()));
		same = same && got == cmdmatch::rank(all, q);
	}
	CHECK(same, "cl_command_rank finds the same, in the same order");
	int one = -1;
	const CLCommandCandidate none = { nullptr, nullptr, nullptr, nullptr, true };
	CHECK(cl_command_rank(&none, 1, "x", &one) == 0 && cl_command_rank(nullptr, 0, nullptr, nullptr) == 0, "nothing in, nothing found");

	printf(fails ? "command match check: %d FAILED\n" : "command match check: all passed\n", fails);
	return fails ? 1 : 0;
}
