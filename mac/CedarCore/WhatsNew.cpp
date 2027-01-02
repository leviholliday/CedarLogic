// "What's New in CedarLogic 4.2", when it's due: include/CedarWhatsNew.h's rules.

#include "CedarWhatsNew.h"

#include <cstring>
#include "ApiGuard.h"

extern "C" {

bool cl_whats_new_due(bool seenWelcome, const char* seen) try {
	return seenWelcome && (seen == nullptr || std::strcmp(seen, CL_WHATS_NEW_KEY) != 0);
} CL_API_CATCH

}  // extern "C"
