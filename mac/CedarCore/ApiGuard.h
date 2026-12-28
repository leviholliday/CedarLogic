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
// Two kinds of call need more than that, and api-guard.py checks they have it:
//
//   - One whose "nothing" or failure is another value (-1 for "none" or "not
//     done", a field's fallback) returns that instead, not a 0 that would mean
//     something (the first step, a gate, success):
//       int cl_edit_build(...) try { ... } CL_API_CATCH_RETURN(-1)
//   - One that hands on a done callback (Classroom, Sync). Stopped before it
//     was handed on, nothing would ever call it, and a window waiting for it
//     would wait for ever; so the catch calls it, as failed (on the calling
//     thread, the UI's, as those calls are made):
//       void cl_sync_link(..., CLSyncDone done, void* ctx) try { ... }
//       CL_API_CATCH_DONE(if (done) done(ctx, false, cl::kApiFailedMessage))
//     Each of those calls hands its callback on as its last step, so a call
//     that stopped never has it called twice.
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

// What a done callback is told when its call stopped.
inline const char* const kApiFailedMessage = "Something went wrong. Try again.";

// For a call that reports why in an error buffer: says so there, and is -1.
inline int apiFailedWithError(char* error, int errorLen) noexcept {
	if (error && errorLen > 0) {
		std::snprintf(error, (size_t)errorLen, "%s", kApiFailedMessage);
	}
	return -1;
}

}  // namespace cl

#define CL_API_CATCH catch (...) { cl::apiException(__func__); return cl::ApiFailed(); }
#define CL_API_CATCH_VOID catch (...) { cl::apiException(__func__); }
#define CL_API_CATCH_RETURN(value) catch (...) { cl::apiException(__func__); return value; }
// (A callback that throws back is ignored: nothing may leave the call.)
#define CL_API_CATCH_DONE(...) catch (...) { cl::apiException(__func__); try { __VA_ARGS__; } catch (...) { } }

#endif
