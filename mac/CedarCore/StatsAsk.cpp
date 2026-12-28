// Asking once more about usage stats after a normal update: include/CedarStatsAsk.h's rules.

#include "CedarStatsAsk.h"

#include <cstring>
#include "ApiGuard.h"

extern "C" {

bool cl_stats_ask_normal_version(const char* version) try {
	if (version == nullptr || version[0] == '\0') return false;
	bool digit = false;   // the last character was a digit
	for (const char* p = version; *p; p++) {
		if (*p >= '0' && *p <= '9') {
			digit = true;
		} else if (*p == '.') {
			if (!digit) return false;   // a leading dot, or two together
			digit = false;
		} else {
			return false;   // "beta", "-rc1", a space: not a normal version
		}
	}
	return digit;   // not ending in a dot
} CL_API_CATCH

bool cl_stats_ask_due(bool asked, bool statsOn, bool policyOff, bool betaTester, const char* version, const char* done,
                      bool askedThisLaunch) try {
	if (!asked || statsOn || policyOff || betaTester || askedThisLaunch) return false;
	if (!cl_stats_ask_normal_version(version)) return false;
	return done == nullptr || std::strcmp(version, done) != 0;
} CL_API_CATCH

int cl_stats_ask_after(int answer, const char* version, const char* later) try {
	switch (answer) {
	case CL_STATS_ASK_ANSWER_YES:
	case CL_STATS_ASK_ANSWER_NO_THANKS: return CL_STATS_ASK_KEEP_DONE;
	case CL_STATS_ASK_ANSWER_NOT_NOW:
		// Once more at the next launch; a second Not now at this version is No thanks.
		if (version != nullptr && later != nullptr && std::strcmp(version, later) == 0) return CL_STATS_ASK_KEEP_DONE;
		return CL_STATS_ASK_KEEP_LATER;
	default: return 0;
	}
} CL_API_CATCH

}  // extern "C"
