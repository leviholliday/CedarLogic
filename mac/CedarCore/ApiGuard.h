// The edge of the C API (CedarCore.h): no C++ exception leaves a cl_* function.
//
// The apps call the engine from Swift, Win32 and GTK code. A C++ exception that
// unwinds into those frames is undefined behaviour, and in practice the app
// quits, losing the student's unsaved work. So every cl_* function's body is a
// function-try-block that ends in one of these:
//
//   bool cl_edit_undo(CLDocument* doc) try { ... } CL_API_CATCH
//   void cl_edit_cancel(CLDocument* doc) try { ... } CL_API_CATCH_VOID
//
// On an exception the call does nothing more and returns a harmless value:
// 0, false, NULL, an empty struct, or "" for a const char* (callers read those
// without a NULL check). The exception is written to stderr and counted
// (cl_api_errors_caught). mac/Tools/api-guard.py checks that every function has
// it, and adds it with --fix; ctest runs the check.
//
// Header-only, so the small tools that compile one CedarCore file on its own
// (message_check, notes_check) need nothing more.

#ifndef CL_CEDARCORE_API_GUARD_H
#define CL_CEDARCORE_API_GUARD_H

#include <atomic>
#include <cstdio>
#include <exception>

namespace cl {

inline std::atomic<long> apiErrorsCaught{ 0 };

// Called inside a catch: say which call stopped and why.
inline void apiException(const char* where) noexcept {
	apiErrorsCaught++;
	const char* what = "an exception that isn't a std::exception";
	try {
		throw;
	} catch (const std::exception& e) {
		what = e.what();
	} catch (...) {
	}
	std::fprintf(stderr, "CedarCore: %s stopped on an error (%s); nothing more was done.\n", where, what);
}

// What a call that stopped returns: any type's empty value, and "" for text.
struct ApiFailed {
	template <class T> operator T() const noexcept { return T(); }
	operator const char*() const noexcept { return ""; }
};

}  // namespace cl

#define CL_API_CATCH catch (...) { cl::apiException(__func__); return cl::ApiFailed(); }
#define CL_API_CATCH_VOID catch (...) { cl::apiException(__func__); }

#endif
