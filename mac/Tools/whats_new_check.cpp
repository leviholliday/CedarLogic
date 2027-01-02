// What's New in CedarLogic 4.2 (mac/CedarCore/include/CedarWhatsNew.h): who's shown it, once, and
// its words. Headless, in CI under the sanitizers with the rest of mac/Tools/headless.
//   whats_new_check
#include "CedarWhatsNew.h"
#include <cstdio>
#include <cstring>
#include <string>

static int fails = 0;
#define CHECK(c, what) do { if (c) printf("  ok   %s\n", what); else { printf("  FAIL %s\n", what); fails++; } } while (0)

// What an app keeps: the welcome seen, the 0.4 tour's key and this screen's.
struct Store { bool welcome; std::string tour, screen; };
// One launch, as the apps do it: the welcome, or this screen if it's due; either marks both keys.
static const char* launch(Store& s) {
	const char* shown = !s.welcome ? "welcome" : cl_whats_new_due(s.welcome, s.screen.c_str()) ? "whats new" : "nothing";
	s.welcome = true;
	if (strcmp(shown, "nothing") != 0) { s.tour = CL_WHATS_NEW_TOUR_KEY; s.screen = CL_WHATS_NEW_KEY; }
	return shown;
}
static bool is(const char* a, const char* b) { return strcmp(a, b) == 0; }

int main() {
	printf("when it's due\n");
	CHECK(cl_whats_new_due(true, "") && cl_whats_new_due(true, nullptr), "used before, never seen: due");
	CHECK(!cl_whats_new_due(true, CL_WHATS_NEW_KEY), "seen: not again");
	CHECK(!cl_whats_new_due(false, "") && !cl_whats_new_due(false, nullptr), "a new install: never (the welcome's shown instead)");
	CHECK(strcmp(CL_WHATS_NEW_KEY, CL_WHATS_NEW_TOUR_KEY) != 0 && is(CL_WHATS_NEW_TOUR_KEY, "0.4"), "its key isn't the 0.4 tour's, which stays 0.4");

	printf("launches, one after another\n");
	{
		Store s{ true, "0.4", "" };
		CHECK(is(launch(s), "whats new"), "updating from 0.4 to 4.1.x: shown");
		CHECK(is(launch(s), "nothing") && is(launch(s), "nothing"), "...and not at the next launches, nor 4.2.1's (the key's the same)");
	}
	{
		Store s{ true, "0.3", "" };
		CHECK(is(launch(s), "whats new") && s.tour == "0.4", "updating from before 0.4: this one, and the tour's key marked too");
		CHECK(is(launch(s), "nothing"), "...so one What's New, not two");
	}
	{
		Store s{ false, "", "" };
		CHECK(is(launch(s), "welcome"), "a new install: the welcome");
		CHECK(is(launch(s), "nothing"), "...and never What's New after it");
	}

	printf("the words\n");
	const char* const lines[] = { CL_WHATS_NEW_WIRES, CL_WHATS_NEW_PARTS, CL_WHATS_NEW_NAND, CL_WHATS_NEW_SEARCH_NO_KEYS, CL_WHATS_NEW_PANEL,
		                          CL_WHATS_NEW_PANEL_LINUX };
	bool brief = true;
	for (const char* l : lines) brief = brief && strlen(l) > 20 && strlen(l) < 150 && l[strlen(l) - 1] == '.';
	CHECK(brief, "each point is a short sentence or two (two lines on the screen)");
	const std::string search = std::string(CL_WHATS_NEW_SEARCH_BEFORE) + "Ctrl+K" + CL_WHATS_NEW_SEARCH_AFTER;
	CHECK(search.rfind("Press Ctrl+K and ", 0) == 0, "Search Commands' keys go in the middle of its line");

	printf("%s\n", fails ? "whats_new_check: FAILED" : "whats_new_check: all passed");
	return fails ? 1 : 0;
}
