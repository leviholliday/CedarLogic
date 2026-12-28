// Asking once more about usage stats after a normal update (mac/CedarCore/include/CedarStatsAsk.h):
// when it's due, and what each answer keeps. Headless, in CI under the sanitizers with the rest of
// mac/Tools/headless.
//   stats_ask_check
#include "CedarStatsAsk.h"
#include <cstdio>
#include <cstring>
#include <string>

static int fails = 0;
#define CHECK(c, what) do { if (c) printf("  ok   %s\n", what); else { printf("  FAIL %s\n", what); fails++; } } while (0)

// Due for someone asked before, stats off, no policy, a normal tester, nothing asked this launch.
static bool due(const char* version, const char* done, bool asked = true, bool statsOn = false, bool policyOff = false,
                bool beta = false, bool thisLaunch = false) {
	return cl_stats_ask_due(asked, statsOn, policyOff, beta, version, done, thisLaunch);
}

// One launch: due -> the answer -> what's kept (as the apps keep it).
struct Store { std::string done, later; };
static bool launch(Store& s, const char* version, int answer) {
	if (!due(version, s.done.c_str())) return false;
	const int keep = cl_stats_ask_after(answer, version, s.later.c_str());
	if (keep == CL_STATS_ASK_KEEP_DONE) s.done = version;
	if (keep == CL_STATS_ASK_KEEP_LATER) s.later = version;
	return true;
}

int main() {
	printf("normal versions\n");
	CHECK(cl_stats_ask_normal_version("4.2") && cl_stats_ask_normal_version("4.2.0") && cl_stats_ask_normal_version("10.0.1.2"),
	      "4.2, 4.2.0, 10.0.1.2 are normal");
	CHECK(!cl_stats_ask_normal_version("4.2-beta") && !cl_stats_ask_normal_version("4.2 beta") && !cl_stats_ask_normal_version("4.2beta1")
	          && !cl_stats_ask_normal_version("4.2.0-rc1") && !cl_stats_ask_normal_version("Beta 4.2"),
	      "anything with beta, rc or a dash isn't");
	CHECK(!cl_stats_ask_normal_version("") && !cl_stats_ask_normal_version(nullptr) && !cl_stats_ask_normal_version(".4")
	          && !cl_stats_ask_normal_version("4.") && !cl_stats_ask_normal_version("4..2") && !cl_stats_ask_normal_version("?"),
	      "empty, missing, stray dots and \"?\" aren't");

	printf("when it's due\n");
	CHECK(due("4.2", "") && due("4.2", nullptr), "never asked again, stats off: due");
	CHECK(due("4.2", "4.1.1"), "asked at 4.1.1, now 4.2: due");
	CHECK(!due("4.2", "4.2"), "asked at this version: not again");
	CHECK(!due("4.2", "", false), "the first-run question not answered yet: not this one (the first-run sheet asks)");
	CHECK(!due("4.2", "", true, true), "stats on: never");
	CHECK(!due("4.2", "", true, false, true), "turned off by policy: never");
	CHECK(!due("4.2", "", true, false, false, true), "a Beta tester: never");
	CHECK(!due("4.2-beta", "") && !due("4.2 beta", ""), "a beta version: never");
	CHECK(!due("4.2", "", true, false, false, false, true), "a privacy question already shown this launch: not as well");

	printf("the answers\n");
	CHECK(cl_stats_ask_after(CL_STATS_ASK_ANSWER_YES, "4.2", "") == CL_STATS_ASK_KEEP_DONE, "Yes: done at this version");
	CHECK(cl_stats_ask_after(CL_STATS_ASK_ANSWER_NO_THANKS, "4.2", "") == CL_STATS_ASK_KEEP_DONE, "No thanks: done at this version");
	CHECK(cl_stats_ask_after(CL_STATS_ASK_ANSWER_NOT_NOW, "4.2", "") == CL_STATS_ASK_KEEP_LATER, "Not now: later");
	CHECK(cl_stats_ask_after(CL_STATS_ASK_ANSWER_NOT_NOW, "4.2", "4.1.1") == CL_STATS_ASK_KEEP_LATER, "Not now after an older Not now: later");
	CHECK(cl_stats_ask_after(CL_STATS_ASK_ANSWER_NOT_NOW, "4.2", "4.2") == CL_STATS_ASK_KEEP_DONE, "a second Not now at this version: done");
	CHECK(cl_stats_ask_after(CL_STATS_ASK_ANSWER_NOT_NOW, "4.2", nullptr) == CL_STATS_ASK_KEEP_LATER, "Not now with nothing kept: later");
	CHECK(cl_stats_ask_after(7, "4.2", "") == 0, "an unknown answer keeps nothing");

	printf("launches, one after another\n");
	{
		Store s;
		CHECK(launch(s, "4.2", CL_STATS_ASK_ANSWER_NO_THANKS), "4.2: asked; No thanks");
		CHECK(!launch(s, "4.2", CL_STATS_ASK_ANSWER_NO_THANKS), "4.2 again: not asked");
		CHECK(launch(s, "4.2.1", CL_STATS_ASK_ANSWER_NO_THANKS), "4.2.1 (the next normal update): asked again");
		CHECK(!due("4.2.1", s.done.c_str()), "...and then not at 4.2.1");
	}
	{
		Store s;
		CHECK(launch(s, "4.2", CL_STATS_ASK_ANSWER_NOT_NOW), "4.2: asked; Not now");
		CHECK(launch(s, "4.2", CL_STATS_ASK_ANSWER_NOT_NOW), "the next launch: asked once more; Not now again");
		CHECK(!launch(s, "4.2", CL_STATS_ASK_ANSWER_NOT_NOW), "the launch after: not again at 4.2");
		CHECK(launch(s, "4.3", CL_STATS_ASK_ANSWER_YES), "4.3: asked; Yes");
	}
	{
		Store s;
		s.done = "4.2";   // the welcome's question answered on 4.2's first launch
		CHECK(!launch(s, "4.2", CL_STATS_ASK_ANSWER_NO_THANKS), "a first launch that answered the welcome: not asked at 4.2");
	}

	printf("%s\n", fails ? "stats_ask_check: FAILED" : "stats_ask_check: all passed");
	return fails ? 1 : 0;
}
