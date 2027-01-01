// Search Commands' matching for the Mac app (CedarCore.h): CommandMatch.h's
// rules, as Windows and Linux use them directly.

#include "CommandMatch.h"
#include "CedarCore.h"
#include "ApiGuard.h"

extern "C" int cl_command_rank(const CLCommandCandidate* all, int count, const char* query, int* out) try {
	if (!all || !query || !out || count <= 0) return 0;
	auto text = [](const char* s) { return std::string(s ? s : ""); };
	std::vector<cmdmatch::Candidate> c;
	c.reserve((size_t)count);
	for (int i = 0; i < count; i++) c.push_back({ text(all[i].title), text(all[i].path), text(all[i].keys), text(all[i].id), all[i].enabled });
	const std::vector<int> found = cmdmatch::rank(c, query);
	std::copy(found.begin(), found.end(), out);
	return (int)found.size();
} CL_API_CATCH
