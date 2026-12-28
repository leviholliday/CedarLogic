// CedarStatsAsk -- asking once more about usage stats after a normal update (from 4.2 on).
//
// Someone who doesn't send usage stats is asked again, once, after each normal (non-beta)
// update: a sheet over the circuit window, in the owner's words, with Yes, Not now and No thanks.
// The rules, and the words, live here so the Mac, Windows and Linux apps ask the same way; each
// app keeps two strings in its settings (the version it last asked at, and the version Not now
// was chosen at) and shows the sheet when the window's free (after the welcome, What's New, the
// lesson, Show Me Around and any other sheet).
//
// When it's due (cl_stats_ask_due): the first-run question was answered before (asked); usage
// stats are off and not turned off by a lab's policy; this copy isn't a Beta tester's (a beta
// update never asks: the apps can't tell a beta's version from a release's, since a beta is
// promoted as it is, so a Beta tester is never asked); the version is a normal one (digits and
// dots only: "4.2", "4.2.0", never "4.2-beta" or "4.2 beta"); it differs from the version last
// asked at; and no privacy question has been shown this launch. Any answer to the first-run
// question (the welcome's page, the old sheet, Settings > Privacy's switch) counts as asked at
// that version, so a first launch never asks twice.
//
// The answers (cl_stats_ask_after): Yes turns usage stats on (crash reports stay as they are)
// and No thanks says nothing more until the next normal version; both keep the version as done.
// Not now (also Escape and closing the sheet) asks once more at the next launch: the first time
// it keeps the version as "later"; a second Not now at the same version counts as No thanks.
//
// Plain C, so the Mac app sees it through CedarCore.h. Checked by stats_ask_check (mac/Tools).

#ifndef CEDARSTATSASK_H
#define CEDARSTATSASK_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// The words (the owner's: "Hey, I would really appreciate it if you would share usage statistics.").
#define CL_STATS_ASK_EYEBROW "Help improve CedarLogic"
#define CL_STATS_ASK_TITLE "Would you share usage stats?"
#define CL_STATS_ASK_NOTE                                                                                              \
	"Hey, I would really appreciate it if you would share usage statistics. They show me which parts of CedarLogic " \
	"people actually use, so I know what to work on next. They're anonymous: how often it's opened and for how "     \
	"long, and which features get used. Never your name, your circuits or your files. Thank you either way."
#define CL_STATS_ASK_SIGNATURE "Levi"
#define CL_STATS_ASK_YES "Yes, share usage stats"
#define CL_STATS_ASK_NOT_NOW "Not now"
#define CL_STATS_ASK_NO_THANKS "No thanks"
#define CL_STATS_ASK_FOOT                                                                                              \
	"Not now asks again next time CedarLogic opens. No thanks waits for the next update. You can change this any " \
	"time in Settings > Privacy."

// The answers, for cl_stats_ask_after.
#define CL_STATS_ASK_ANSWER_YES 0
#define CL_STATS_ASK_ANSWER_NOT_NOW 1
#define CL_STATS_ASK_ANSWER_NO_THANKS 2

// What cl_stats_ask_after says to keep: the version as asked at ("done"), as Not now'd ("later").
#define CL_STATS_ASK_KEEP_DONE 1
#define CL_STATS_ASK_KEEP_LATER 2

// A normal version: digits and dots only, starting and ending with a digit, no two dots together.
bool cl_stats_ask_normal_version(const char *version);

// The sheet is due now (see the top). `done`: the version last asked at (NULL or "" for never).
bool cl_stats_ask_due(bool asked, bool statsOn, bool policyOff, bool betaTester, const char *version, const char *done,
                      bool askedThisLaunch);

// What to keep after `answer` at `version`, with `later` the version Not now was last chosen at:
// CL_STATS_ASK_KEEP_DONE, CL_STATS_ASK_KEEP_LATER, or 0 for an answer it doesn't know.
int cl_stats_ask_after(int answer, const char *version, const char *later);

#ifdef __cplusplus
}
#endif

#endif
