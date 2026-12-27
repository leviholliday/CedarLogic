// The engine's one off-main-thread path, under load, for ThreadSanitizer:
//   thread_check <cl_gatedefs.xml> <cases.json> [rounds] [workers]
//
// Check My Circuit's clock-by-clock check runs as the apps run it
// (CedarCore.h: cl_check_clocked_prepare on the main thread, _run on another,
// _cancel from the main thread while it runs): many jobs at once on worker
// threads, each opening and simulating copies of its own, while the main
// thread keeps every circuit they came from running, opens, edits, saves and
// closes other documents, and cancels some of the jobs part-way. Every job
// that wasn't cancelled must give exactly what the same check gives with
// nothing else running. Circuits and keys come from Check My Circuit's shared
// cases (tests/check-sequential/cases.json), the clocked ones.
//
// Then the Mac app's Classroom hooks (mac/App/Classroom.swift, check_circuit
// and lights_of), which the classroom engine calls on its own worker thread:
// each opens a student's circuit from text, makes its truth table and checks
// it against the key (or checks it clock by clock), steps it 40 times and
// reads its named lights, then closes it. Several at once, again with the
// main thread busy, each result as it is with nothing else running. Every
// case, the combinational ones too.
//
// Built with -DCL_TSAN=ON (mac/Tools/headless/CMakeLists.txt) it is the CI's
// ThreadSanitizer run; in a plain build it still checks the results.

#include "CedarCore.h"
#include "SyncJson.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using clsync::json::Value;

namespace {

struct Case {
	std::string id, circuit, key, names;
	int page = 0;
	std::string reference;   // the result with nothing else running
};

// Everything a result says, as one text, to compare.
std::string describe(CLCheck* c) {
	std::string out = std::to_string(cl_check_kind(c)) + "|" + std::to_string(cl_check_verdict(c)) + "|" + cl_check_error(c) +
	                  "|" + cl_check_summary(c);
	for (int i = 0; i < cl_check_note_count(c); i++) out += "|" + std::to_string(cl_check_note_kind(c, i)) + ":" + cl_check_note(c, i);
	for (int i = 0; i < cl_check_name_count(c); i++) out += "|" + std::string(cl_check_name(c, i));
	return out;
}

CLDocument* open(const std::string& text) {
	char err[256];
	return cl_document_open_text(text.data(), (long)text.size(), err, sizeof err);
}

// What the Mac's Classroom hooks do with a submission, start to finish, on
// whichever thread calls it (ClassroomCenter.check, then .lights(of:)).
std::string classroomHooks(const std::string& circuit, const std::string& key, const std::string& names) {
	CLDocument* doc = open(circuit);
	if (!doc) return "doesn't open";
	std::string out;
	char err[256] = "";
	CLTruthTable* tt = cl_truth_table(doc, 0, err, sizeof err);
	out += tt ? "table " + std::to_string(cl_tt_rows(tt)) + "x" + std::to_string(cl_tt_columns(tt)) : std::string("no table: ") + err;
	bool options = false;
	const int kind = cl_check_key_kind(key.c_str(), &options);
	CLCheck* c = nullptr;
	if (kind == CL_KEY_TABLE && !options) c = tt ? cl_check_table(tt, key.c_str(), names.c_str()) : nullptr;
	else if (kind != CL_KEY_FORMULA || options) c = cl_check_clocked(doc, 0, key.c_str(), names.c_str());
	// (A formula key is turned into the expected table by the app's Swift reader first.)
	if (c) {
		out += "|check " + describe(c);
		cl_check_free(c);
	}
	if (tt) cl_tt_free(tt);
	for (int i = 0; i < 40; i++) cl_document_step(doc);
	CLSimLight lights[256];
	const int n = std::min(cl_simview_lights(doc, 0, lights, 256), 256);
	for (int i = 0; i < n; i++) {
		if (lights[i].digits != 0) continue;
		char name[128] = "";
		cl_simview_light_name(doc, 0, lights[i].gate, name, sizeof name);
		out += "|" + std::string(name) + "=" + std::to_string(lights[i].value);
	}
	cl_document_close(doc);
	return out;
}

// The main thread meanwhile, as an app's: circuits it has open keep running,
// and others are opened, edited, saved and closed. False when a save came back empty.
bool mainThreadWork(const std::vector<CLDocument*>& live, const std::string& circuit) {
	for (CLDocument* d : live) cl_document_step(d);
	CLDocument* other = open(circuit);
	if (!other) return true;
	cl_document_clock_step(other, 0);
	cl_edit_select_all(other, 0);
	cl_edit_delete(other, 0);
	cl_edit_undo(other);
	const std::string text = cl_document_save_text(other);
	cl_document_close(other);
	return !text.empty();
}

struct Job {
	const Case* c = nullptr;
	CLCheckJob* job = nullptr;
	bool cancel = false;          // the main thread cancels this one part-way
	bool cancelSent = false;
	std::atomic<bool> started{ false }, done{ false };
	std::string result;           // written by the worker before `done`
};

}  // namespace

int main(int argc, char** argv) {
	if (argc < 3) { fprintf(stderr, "usage: thread_check <cl_gatedefs.xml> <cases.json> [rounds] [workers]\n"); return 2; }
	if (!cl_library_load(argv[1])) { fprintf(stderr, "couldn't load the gate library\n"); return 1; }
	const int rounds = argc > 3 ? std::max(1, atoi(argv[3])) : 3;
	const int workers = argc > 4 ? std::max(1, atoi(argv[4])) : 6;
	std::ifstream in(argv[2], std::ios::binary);
	std::stringstream ss;
	ss << in.rdbuf();
	Value all;
	if (!in || !clsync::json::parse(ss.str(), all)) { fprintf(stderr, "couldn't read %s\n", argv[2]); return 1; }
	cl_set_settle_on_open(true);

	// The clocked cases, each with its result on a quiet machine; and every
	// case on page 0 for the Classroom hooks, with theirs.
	std::vector<Case> cases, hookCases;
	const Value* circuits = all.get("circuits");
	if (const Value* list = all.get("cases"))
		for (const Value& v : list->a) {
			bool options = false;
			const int kind = cl_check_key_kind(v.str("key").c_str(), &options);
			const Value* text = circuits ? circuits->get(v.str("circuit")) : nullptr;
			if (!text) continue;
			Case c;
			c.id = v.str("id");
			c.circuit = text->s;
			c.key = v.str("key");
			c.page = (int)v.integer("page");
			if (const Value* n = v.get("names"))
				for (auto& m : n->o) c.names += m.first + "\t" + m.second.s + "\n";
			if (c.page == 0) {   // (a submission is page 0)
				Case h = c;
				h.reference = classroomHooks(h.circuit, h.key, h.names);
				hookCases.push_back(h);
			}
			if ((kind == CL_KEY_FORMULA || kind == CL_KEY_TABLE) && !options) continue;   // today's check: no thread
			CLDocument* doc = open(c.circuit);
			if (!doc) { printf("FAIL %s: doesn't open\n", c.id.c_str()); return 1; }
			CLCheck* r = cl_check_clocked(doc, c.page, c.key.c_str(), c.names.c_str());
			c.reference = describe(r);
			cl_check_free(r);
			cl_document_close(doc);
			cases.push_back(c);
		}
	if (cases.empty()) { fprintf(stderr, "no clocked cases in %s\n", argv[2]); return 1; }

	int bad = 0, ran = 0, cancelled = 0, mainTicks = 0, cancelledRunning = 0;
	for (int round = 0; round < rounds; round++) {
		// The documents the jobs come from, left running as a window would be.
		std::vector<CLDocument*> live;
		for (const Case& c : cases) live.push_back(open(c.circuit));
		std::vector<Job> jobs(cases.size() * 2);
		for (size_t i = 0; i < jobs.size(); i++) {
			const size_t k = i % cases.size();
			jobs[i].c = &cases[k];
			for (int s = 0; s < (int)(i % 7); s++) cl_document_step(live[k]);
			jobs[i].job = cl_check_clocked_prepare(live[k], cases[k].page, cases[k].key.c_str(), cases[k].names.c_str());
			jobs[i].cancel = (i + round) % 5 == 0;
		}

		std::atomic<size_t> next{ 0 };
		std::vector<std::thread> pool;
		for (int w = 0; w < workers; w++)
			pool.emplace_back([&] {
				for (size_t i; (i = next++) < jobs.size();) {
					jobs[i].started = true;
					CLCheck* r = cl_check_clocked_run(jobs[i].job);
					jobs[i].result = describe(r);
					cl_check_free(r);
					jobs[i].done = true;
				}
			});

		// Meanwhile, on the main thread: the live circuits run, other documents are
		// opened, edited, saved and closed, and some jobs are cancelled as they run.
		size_t finished = 0;
		for (int tick = 0; finished < jobs.size(); tick++, mainTicks++) {
			if (!mainThreadWork(live, cases[(size_t)tick % cases.size()].circuit)) {
				printf("FAIL round %d: a save on the main thread came back empty\n", round);
				bad++;
			}
			finished = 0;
			for (Job& j : jobs) {
				if (j.cancel && j.started && !j.cancelSent) {
					cl_check_job_cancel(j.job);
					j.cancelSent = true;
					if (!j.done) cancelledRunning++;
				}
				if (j.done) finished++;
			}
		}
		for (std::thread& t : pool) t.join();

		for (Job& j : jobs) {
			ran++;
			if (j.cancel) { cancelled++; }   // its result means nothing (CedarCore.h)
			else if (j.result != j.c->reference) {
				bad++;
				printf("FAIL round %d %s:\n  alone:    %s\n  threaded: %s\n", round, j.c->id.c_str(), j.c->reference.c_str(), j.result.c_str());
			}
			cl_check_job_free(j.job);
		}
		for (CLDocument* d : live) cl_document_close(d);
	}
	printf("%d jobs on %d threads (%d cancelled, %d of them while running), the main thread working %d times meanwhile; "
	       "%d differed from the check run alone\n", ran, workers, cancelled, cancelledRunning, mainTicks, bad);

	// The Classroom hooks: each case's submission handled on a worker, several at once.
	int hookBad = 0, hookRan = 0, hookTicks = 0;
	for (int round = 0; round < rounds && !hookCases.empty(); round++) {
		std::vector<CLDocument*> live;
		for (size_t k = 0; k < std::min<size_t>(hookCases.size(), 8); k++) live.push_back(open(hookCases[k].circuit));
		const size_t total = hookCases.size() * 2;
		std::vector<std::string> results(total);
		std::atomic<size_t> next{ 0 }, done{ 0 };
		std::vector<std::thread> pool;
		for (int w = 0; w < workers; w++)
			pool.emplace_back([&] {
				for (size_t i; (i = next++) < total;) {
					const Case& c = hookCases[i % hookCases.size()];
					results[i] = classroomHooks(c.circuit, c.key, c.names);
					done++;
				}
			});
		for (int tick = 0; done < total; tick++, hookTicks++)
			if (!mainThreadWork(live, hookCases[(size_t)tick % hookCases.size()].circuit)) {
				printf("FAIL hooks round %d: a save on the main thread came back empty\n", round);
				hookBad++;
			}
		for (std::thread& t : pool) t.join();
		for (size_t i = 0; i < total; i++) {
			hookRan++;
			const Case& c = hookCases[i % hookCases.size()];
			if (results[i] != c.reference) {
				hookBad++;
				printf("FAIL hooks round %d %s:\n  alone:    %s\n  threaded: %s\n", round, c.id.c_str(), c.reference.c_str(), results[i].c_str());
			}
		}
		for (CLDocument* d : live) cl_document_close(d);
	}
	printf("Classroom hooks: %d submissions on %d threads, the main thread working %d times meanwhile; %d differed from the same run alone\n",
	       hookRan, workers, hookTicks, hookBad);
	return bad || hookBad ? 1 : 0;
}
