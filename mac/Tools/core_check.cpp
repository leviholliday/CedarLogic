// Regression checks for the engine's hardening (docs/CORE-HARDENING.md): each
// bug the fuzzers found gets a case here, small enough to read. Headless: it
// builds with the rest of mac/Tools/headless and runs in CI under the sanitizers.
//   core_check <cl_gatedefs.xml> [fixtures-dir]
#include "DocumentImpl.h"
#include "guiGate.h"
#include "guiWire.h"
#include "route/WireRoute.h"
#include "Formula.h"
#include "ApiGuard.h"
#include <stdexcept>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#ifndef _WIN32
#include <pthread.h>
#endif

static int fails = 0;
#define CHECK(c, what) do { if (c) printf("  ok   %s\n", what); else { printf("  FAIL %s\n", what); fails++; } } while (0)

static std::string fixtures;

static long newest(CLDocument* doc, int page) {
	long best = -1;
	for (auto& g : *doc->page(page)->getGateList())
		if (g.second && (long)g.first > best) best = (long)g.first;
	return best;
}

static std::string setting(CLDocument* doc, long gate, const char* name) {
	for (int i = 0; i < cl_gate_setting_count(doc, gate); i++) {
		CLGateSetting s;
		if (cl_gate_setting(doc, gate, i, &s) && strcmp(s.name, name) == 0) return s.value;
	}
	return "(no such setting)";
}

static CLDocument* reopen(CLDocument* doc) {
	const std::string text = cl_document_save_text(doc);
	char err[256] = "";
	return cl_document_open_text(text.data(), (long)text.size(), err, sizeof err);
}

static std::string readFile(const std::string& path) {
	std::ifstream in(path, std::ios::binary);
	std::ostringstream s;
	s << in.rdbuf();
	return s.str();
}

// ---- Text typed into a part comes back exactly ----------------------------------

static void textRoundTrip() {
	printf("text typed into labels, links and pages saves and reopens exactly\n");
	const char* const texts[] = {
		"back\\slash", "\\", "\\\\", "ends with \\", "\\\"", "\"quoted\"", "<version>", "a < b > c",
		"&amp; & &lt;", "two\nlines", "tab\there", "caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80", "(paren)", ")(",
		"C:\\Users\\student\\lab.cdl", "trailing space ", " leading space", "",
	};
	std::string longText(20000, 'x');
	longText += "\\end";
	std::vector<std::string> all(std::begin(texts), std::end(texts));
	all.push_back(longText);
	int bad = 0;
	for (const std::string& t : all) {
		CLDocument* doc = cl_document_new();
		cl_edit_add_gate(doc, 0, "AA_LABEL", 0, 0);
		const long label = newest(doc, 0);
		cl_edit_add_gate(doc, 0, "DE_TO", 10, 0);
		const long to = newest(doc, 0);
		cl_gate_set_setting(doc, label, "LABEL_TEXT", t.c_str());
		cl_gate_set_setting(doc, to, "JUNCTION_ID", t.c_str());
		cl_document_rename_page(doc, 0, t.c_str());
		const std::string first = cl_document_save_text(doc);
		CLDocument* back = reopen(doc);
		bool ok = back != nullptr;
		if (ok) {
			ok = setting(back, label, "LABEL_TEXT") == t && setting(back, to, "JUNCTION_ID") == t &&
			     std::string(cl_document_save_text(back)) == first;
			// Copy and paste carries it too (the clipboard has a text format of its own).
			cl_edit_select_all(back, 0);
			const std::string copied = cl_edit_copy(back, 0);
			const char* why = nullptr;
			cl_edit_paste(back, 0, copied.c_str(), 30, 30, false, &why);
			const long pasted = newest(back, 0);
			ok = ok && pasted > to && (setting(back, pasted, "LABEL_TEXT") == t || setting(back, pasted, "JUNCTION_ID") == t);
			cl_document_close(back);
		}
		if (!ok) { printf("    lost: \"%.40s\"\n", t.c_str()); bad++; }
		cl_document_close(doc);
	}
	CHECK(bad == 0, "every text came back exactly, through save and through copy/paste");
}

// ---- Helpers for the cases below ------------------------------------------------

static bool consistent(CLDocument* doc, const char* when) {
	char why[512] = "";
	if (cl_document_check(doc, why, sizeof why)) return true;
	printf("    inconsistent %s: %s\n", when, why);
	return false;
}

static CLDocument* openText(const std::string& text, std::string* error = nullptr) {
	char err[512] = "";
	CLDocument* doc = cl_document_open_text(text.data(), (long)text.size(), err, sizeof err);
	if (error) *error = err;
	return doc;
}

// Saved, reopened and saved again: the same text.
static bool saveIsStable(CLDocument* doc) {
	const std::string a = cl_document_save_text(doc);
	CLDocument* back = openText(a);
	if (back == nullptr) return false;
	const std::string b = cl_document_save_text(back);
	cl_document_close(back);
	if (a != b) printf("    saves differ (%zu vs %zu bytes)\n", a.size(), b.size());
	return a == b;
}

static int noticeCount(CLDocument* doc) { return (int)doc->notices.size(); }

static std::string page0(const std::string& body) {
	return "(cedarlogic\n  (version 3)\n  (generator \"core_check\")\n  (page 0\n" + body + "))\n";
}

static std::string gate(const char* type, const char* id, const char* x, const char* y, const std::string& extra = "") {
	return std::string("    (gate \"") + type + "\" (uuid \"" + id + "\") (at " + x + " " + y + ") (angle 0)" + extra + ")\n";
}

// ---- Files that are damaged or crafted --------------------------------------------

static void hostileFiles() {
	printf("damaged and crafted files open safely or are refused\n");
	std::string err;

	CLDocument* doc = openText(page0(gate("AA_TOGGLE", "1", "nan", "0")), &err);
	CHECK(doc == nullptr && err.find("out of range") != std::string::npos, "a position of nan is refused with a message");
	if (doc) cl_document_close(doc);
	doc = openText(page0(gate("AA_TOGGLE", "1", "inf", "0")));
	CHECK(doc == nullptr, "an infinite position is refused");
	if (doc) cl_document_close(doc);

	doc = openText(page0(gate("AA_TOGGLE", "1", "1e30", "-4e12")));
	CHECK(doc != nullptr, "a part far outside the page opens");
	if (doc) {
		double x = 0, y = 0;
		cl_gate_position(doc, 1, &x, &y);
		CHECK(std::fabs(x) <= WORLD_LIMIT && std::fabs(y) <= WORLD_LIMIT && noticeCount(doc) > 0, "... brought to the edge, with a notice");
		CHECK(saveIsStable(doc), "... and saves stably");
		cl_document_close(doc);
	}

	// A memory's READ_FILE / WRITE_FILE from a file: never acted on.
	const std::string target = fixtures.empty() ? "/tmp/cl-core-check-written.cdm" : fixtures + "/../cl-core-check-written.cdm";
	remove(target.c_str());
	doc = openText(page0(gate("AE_RAM_8x8", "1", "0", "0", " (lparam \"WRITE_FILE\" \"" + target + "\") (lparam \"READ_FILE\" \"/etc/hosts\")")));
	FILE* written = fopen(target.c_str(), "r");
	CHECK(doc != nullptr && written == nullptr, "a file's WRITE_FILE setting writes nothing");
	if (written) { fclose(written); remove(target.c_str()); }
	if (doc) {
		CHECK(std::string(cl_document_save_text(doc)).find("hosts") == std::string::npos, "... and READ_FILE reads nothing");
		cl_document_close(doc);
	}

	doc = openText(page0(gate("AA_AND2", "1", "0", "0", " (lparam \"INPUT_BITS\" \"999999999\")") +
	                     gate("AA_AND2", "2", "10", "0", " (lparam \"INPUT_BITS\" \"-1\")")));
	CHECK(doc != nullptr, "a part with a width of 999999999 (and one of -1) opens");
	if (doc) {
		CHECK(doc->circuit.getGate(1)->getLogicParam("INPUT_BITS") == "32" && doc->circuit.getGate(2)->getLogicParam("INPUT_BITS") == "0",
		      "... held to 32 and 0");
		cl_document_set_running(doc, true);
		for (int i = 0; i < 5; i++) cl_document_tick(doc, 50);
		CHECK(consistent(doc, "after running") && saveIsStable(doc), "... runs, and saves stably");
		cl_document_close(doc);
	}

	doc = openText(page0(gate("AA_TOGGLE", "1", "0", "0") + gate("GA_LED", "1", "10", "0") + gate("GA_LED", "007", "20", "0") +
	                     gate("GA_LED", "99999999999999999999", "30", "0")));
	CHECK(doc != nullptr && doc->circuit.getGate(7) != nullptr && doc->page(0)->getGateList()->size() == 2 && noticeCount(doc) >= 2,
	      "a second gate with a used id, and an id too large, are left out with notices");
	if (doc) { CHECK(consistent(doc, "after open") && saveIsStable(doc), "... and the rest saves stably"); cl_document_close(doc); }

	// Wires: to a gate that isn't there, to a pin the gate doesn't have, a pin
	// claimed by two wires, a crossing with nothing, a segment far off its pin,
	// a segment id far out of range.
	const std::string parts = gate("AA_TOGGLE", "1", "0", "0") + gate("AA_INVERTER", "2", "10", "0") + gate("GA_LED", "3", "20", "0");
	const char* wires[] = {
		"    (wire (ids \"5\") (seg \"0\" h (pts 1.5 0 7 0) (connect \"1\" \"OUT_0\") (connect \"9\" \"IN_0\")))\n",
		"    (wire (ids \"5\") (seg \"0\" h (pts 1.5 0 7 0) (connect \"1\" \"OUT_0\") (connect \"2\" \"NOPE\")))\n",
		"    (wire (ids \"5\") (seg \"0\" h (pts 1.5 0 7 0) (connect \"1\" \"OUT_0\") (connect \"2\" \"IN_0\")))\n"
		"    (wire (ids \"6\") (seg \"0\" h (pts 1.5 0 7 0) (connect \"1\" \"OUT_0\") (connect \"3\" \"N_in0\")))\n",
		"    (wire (ids \"5\") (seg \"0\" h (pts 1.5 0 7 0) (connect \"1\" \"OUT_0\") (connect \"2\" \"IN_0\") (cross 3 \"44\")))\n",
		"    (wire (ids \"5\") (seg \"0\" h (pts 100 50 200 50) (connect \"1\" \"OUT_0\") (connect \"2\" \"IN_0\")))\n",
		"    (wire (ids \"5\") (seg \"9223372036854775807\" h (pts 1.5 0 7 0) (connect \"1\" \"OUT_0\") (connect \"2\" \"IN_0\")))\n",
		"    (wire (ids \"5\") (seg \"0\" h (pts 1.5 0 7 0) (connect \"1\" \"OUT_0\")) (seg \"1\" h (pts 1.5 0 7 0) (connect \"2\" \"IN_0\")))\n",
		"    (wire (ids \"5 5\") (seg \"0\" h (pts 1.5 0 7 0) (connect \"1\" \"OUT_0\") (connect \"2\" \"IN_0\")))\n",
	};
	int bad = 0;
	for (const char* w : wires) {
		doc = openText(page0(parts + w));
		if (doc == nullptr) continue;   // refused: fine
		if (!consistent(doc, "after open") || !saveIsStable(doc)) { printf("    with: %s", w); bad++; }
		cl_document_close(doc);
	}
	CHECK(bad == 0, "damaged wires open consistent (or are refused), and save stably");

	// Deep nesting, a NUL byte, angles that aren't usable, an enormous file.
	doc = openText("(cedarlogic (version 3) (generator \"x\") " + std::string(100000, '(') + std::string(100000, ')') + ")");
	CHECK(doc == nullptr, "100,000 levels of nesting are refused (no stack overflow)");
	std::string withNul = page0(gate("AA_LABEL", "1", "0", "0", " (gparam \"LABEL_TEXT\" \"ab\")"));
	withNul.insert(withNul.find("\"ab\"") + 2, 1, '\0');
	doc = openText(withNul);
	CHECK(doc != nullptr && saveIsStable(doc), "a NUL byte in a label is dropped, and the save reads back");
	if (doc) cl_document_close(doc);
	doc = openText(page0(gate("AA_TOGGLE", "1", "0", "0") +
	                     "    (gate \"AA_TOGGLE\" (uuid \"2\") (at 5 5) (angle 1e-320))\n"
	                     "    (gate \"AA_TOGGLE\" (uuid \"3\") (at 9 9) (angle -2147483647.5))\n"));
	CHECK(doc != nullptr && saveIsStable(doc), "tiny and huge angles open, and save stably");
	if (doc) cl_document_close(doc);
	std::string big;
	for (int i = 1; i <= 3000; i++) big += gate("GA_LED", std::to_string(i).c_str(), std::to_string(i % 100).c_str(), std::to_string(i / 100).c_str());
	doc = openText(page0(big));
	CHECK(doc != nullptr && doc->page(0)->getGateList()->size() == 3000, "3,000 parts open");
	if (doc) {
		cl_edit_select_all(doc, 0);
		cl_edit_delete(doc, 0);
		cl_edit_undo(doc);
		CHECK(doc->page(0)->getGateList()->size() == 3000, "... and delete all, then undo, brings them back");
		cl_document_close(doc);
	}
}

// ---- Clipboard text from anywhere ---------------------------------------------------

static void hostileClipboard() {
	printf("damaged clipboard text pastes safely\n");
	const char* texts[] = {
		"movewire 1 hsegment 0 0,0,1,0 connection\n",
		"setparams 1 4000000000,4000000000 A\n",
		"createwire connectwire 1 1 OUT_0 connectwire 1 2 IN_0\n",
		"creategate 1 AA_TOGGLE 0 0\nconnectwire 77 1 OUT_0\nsetparams 55 1,0 angle nan\t\n",
		"creategate 1 AA_TOGGLE 0 0\ncreategate 1 AA_TOGGLE 4 0\ncreategate 2 GA_LED 10 0\n"
		"createwire 5 connectwire 5 1 OUT_0 connectwire 5 2 N_in0\ncreatewire 5 connectwire 5 1 OUT_0 connectwire 5 2 N_in0\n",
		"creategate 1 AA_TOGGLE 1e30 nan\ncreategate 2 GA_LED 10 0\n"
		"createwire 5 connectwire 5 1 OUT_0 connectwire 5 2 N_in0\nmovewire 5 hsegment 9223372036854775807 0,0,1,0 connection 1 OUT_0 isect 3 44  done \n",
		"creategate 1 AE_RAM_8x8 0 0\nsetparams 1 0,3 DATA_BITS 4000000000\tREAD_FILE x\tWRITE_FILE /tmp/cl-core-check-paste.cdm\t\n",
	};
	int bad = 0;
	for (const char* t : texts) {
		CLDocument* doc = cl_document_new();
		cl_edit_add_gate(doc, 0, "AA_TOGGLE", -20, 0);
		const char* back = nullptr;
		cl_edit_paste(doc, 0, t, 5, 5, false, &back);
		bool ok = consistent(doc, "after the paste");
		while (cl_edit_can_undo(doc)) cl_edit_undo(doc);
		while (cl_edit_can_redo(doc)) cl_edit_redo(doc);
		ok = ok && consistent(doc, "after undo all, redo all") && saveIsStable(doc);
		if (!ok) { printf("    pasting: %s", t); bad++; }
		cl_document_close(doc);
	}
	FILE* written = fopen("/tmp/cl-core-check-paste.cdm", "r");
	CHECK(bad == 0 && written == nullptr, "each pastes (or not) with the circuit consistent, undoes and saves stably, and writes no file");
	if (written) fclose(written);

	// A lone pasted TO/FROM counts its name on, as text: past what an int holds too.
	CLDocument* doc = cl_document_new();
	cl_edit_add_gate(doc, 0, "DE_TO", 0, 0);
	const long to = newest(doc, 0);
	cl_gate_set_setting(doc, to, "JUNCTION_ID", "bus99999999999999999999");
	cl_edit_select_all(doc, 0);
	std::string text = cl_edit_copy(doc, 0);
	const char* next = nullptr;
	cl_edit_paste(doc, 0, text.c_str(), 10, 10, false, &next);
	CHECK(setting(doc, newest(doc, 0), "JUNCTION_ID") == "bus100000000000000000000", "a pasted link named bus99999999999999999999 becomes bus100000000000000000000");
	cl_document_close(doc);
}

// ---- The simulation at its edges ----------------------------------------------------

static void simulationEdges() {
	printf("the simulation at its edges\n");
	// An inverter feeding itself, with no delay: oscillates for ever, so each
	// step must stop on its own.
	std::string loop = page0(gate("AA_INVERTER", "1", "0", "0", " (lparam \"DEFAULT_DELAY\" \"0\")") +
	                         "    (wire (ids \"5\") (seg \"0\" h (pts -3 0 3 0) (connect \"1\" \"IN_0\") (connect \"1\" \"OUT_0\")))\n");
	CLDocument* doc = openText(loop);
	CHECK(doc != nullptr, "a zero-delay inverter loop opens (its settle stops)");
	if (doc) {
		cl_document_set_running(doc, true);
		for (int i = 0; i < 200; i++) cl_document_tick(doc, 50);
		cl_document_step(doc);
		CHECK(consistent(doc, "after running"), "... and runs 10 s of ticks");
		cl_document_close(doc);
	}

	// A counter whose MAX_COUNT is the largest number (maxCount + 1 is 0, and
	// counting up divided by it), an encoder with no inputs (log 0), a decoder
	// asked for 32 inputs (four billion outputs).
	auto wire = [](const char* id, const char* g1, const char* p1, const char* g2, const char* p2) {
		// Any shape: one that misses its pins is redrawn from them on open.
		return std::string("    (wire (ids \"") + id + "\") (seg \"0\" h (pts 0 0 1 0) (connect \"" + g1 + "\" \"" + p1 +
		       "\") (connect \"" + g2 + "\" \"" + p2 + "\")))\n";
	};
	doc = openText(page0(gate("AA_REGISTER4", "1", "0", "0", " (lparam \"MAX_COUNT\" \"18446744073709551615\") (lparam \"CURRENT_VALUE\" \"18446744073709551614\")") +
	                     gate("BB_CLOCK", "2", "-20", "0", " (lparam \"HALF_CYCLE\" \"1\")") +
	                     gate("AA_TOGGLE", "3", "-20", "6", " (lparam \"OUTPUT_NUM\" \"1\")") +
	                     gate("AA_TOGGLE", "4", "-20", "12", " (lparam \"OUTPUT_NUM\" \"1\")") +
	                     gate("CB_PRI_ENCODER_4x2", "8", "20", "0", " (lparam \"INPUT_BITS\" \"0\")") +
	                     gate("BA_DECODER_2x4", "9", "40", "0", " (lparam \"INPUT_BITS\" \"32\")") +
	                     wire("5", "2", "CLK", "1", "clock") + wire("6", "3", "OUT_0", "1", "count_enable") + wire("7", "4", "OUT_0", "1", "count_up")));
	CHECK(doc != nullptr, "a counter to the largest number, an encoder with no inputs and a 32-input decoder open");
	if (doc) {
		CHECK(doc->circuit.getGate(1)->isConnected("clock") && doc->circuit.getGate(1)->isConnected("count_up"), "... the counter wired up");
		cl_document_set_running(doc, true);
		for (int i = 0; i < 100; i++) cl_document_tick(doc, 50);
		CHECK(consistent(doc, "after running"), "... and count and run for 5 s");
		cl_document_close(doc);
	}

	// Pages with nothing on them.
	doc = cl_document_new();
	cl_document_add_page(doc);
	cl_document_add_page(doc);
	cl_document_set_running(doc, true);
	for (int i = 0; i < 20; i++) cl_document_tick(doc, 50);
	cl_document_step(doc);
	CHECK(cl_document_page_count(doc) == 3 && saveIsStable(doc), "three empty pages run and save stably");
	cl_document_close(doc);

	// A RAM read at every address: reading makes no entries (the memory had one
	// per address read, all saved with the circuit).
	doc = openText(page0(gate("AE_RAM_8x8", "1", "0", "0")));
	CHECK(doc != nullptr, "a RAM opens");
	if (doc) {
		guiGate* ram = doc->circuit.getGate(1);
		const size_t before = std::string(cl_document_save_text(doc)).size();
		for (int a = 0; a < 256; a++) {
			doc->circuit.sendMessageToCore(klsMessage::Message(klsMessage::MT_SET_GATE_PARAM,
				new klsMessage::Message_SET_GATE_PARAM(1, "lastRead", std::to_string(a))));
			cl_document_tick(doc, 20);
		}
		(void)ram;
		CHECK(std::string(cl_document_save_text(doc)).size() == before, "... and reading it leaves the save as it was");
		cl_document_close(doc);
	}

	// A Pauseulator's pause is a request, not saved with the circuit.
	doc = openText(page0(gate("AA_TOGGLE", "1", "0", "0", " (lparam \"OUTPUT_NUM\" \"1\")") + gate("Pauseulator", "2", "10", "0") +
	                     "    (wire (ids \"5\") (seg \"0\" h (pts 1.5 0 5 0) (connect \"1\" \"OUT_0\") (connect \"2\" \"signal\")))\n"));
	CHECK(doc != nullptr, "a Pauseulator on a switch opens");
	if (doc) {
		cl_document_set_running(doc, true);
		for (int i = 0; i < 10; i++) cl_document_tick(doc, 50);
		CHECK(std::string(cl_document_save_text(doc)).find("PAUSE_SIM") == std::string::npos && saveIsStable(doc),
		      "... and its PAUSE_SIM isn't saved");
		cl_document_close(doc);
	}

	// Undo and redo, over and over, after a busy session.
	doc = cl_document_new();
	for (int i = 0; i < 30; i++) cl_edit_add_gate(doc, 0, i % 2 ? "AA_AND2" : "AA_TOGGLE", (i % 6) * 8.0, (i / 6) * 8.0);
	cl_edit_select_all(doc, 0);
	std::string all = cl_edit_copy(doc, 0);
	const char* back = nullptr;
	cl_edit_paste(doc, 0, all.c_str(), 60, 0, false, &back);
	cl_edit_select_all(doc, 0);
	cl_edit_rotate(doc, 0);
	cl_edit_delete(doc, 0);
	bool ok = true;
	for (int round = 0; round < 50 && ok; round++) {
		while (cl_edit_can_undo(doc)) cl_edit_undo(doc);
		ok = consistent(doc, "after undo all");
		while (cl_edit_can_redo(doc)) cl_edit_redo(doc);
		ok = ok && consistent(doc, "after redo all");
	}
	CHECK(ok && saveIsStable(doc), "50 rounds of undo all, redo all");
	cl_document_close(doc);
}

// ---- Wires ------------------------------------------------------------------------

static void wireCases() {
	printf("wires\n");
	// A RAM's DATA_IN_n and DATA_OUT_n share a spot, and a wire holds both. Taking
	// that spot off a wire with one other pin left a wire holding one pin, whose
	// shape still recorded the two taken off.
	CLDocument* doc = cl_document_new();
	cl_edit_add_gate(doc, 0, "AE_RAM_8x8", 0, 0);
	const long ram = newest(doc, 0);
	cl_edit_add_gate(doc, 0, "AA_TOGGLE", -20, 0);
	const long sw = newest(doc, 0);
	guiGate* r = doc->circuit.getGate(ram);
	guiGate* t = doc->circuit.getGate(sw);
	float rx = 0, ry = 0, tx = 0, ty = 0;
	r->getHotspotCoords("DATA_IN_0", rx, ry);
	t->getHotspotCoords("OUT_0", tx, ty);
	cl_edit_press(doc, 0, tx, ty, 0, 0.05);
	cl_edit_drag(doc, (tx + rx) / 2, (ty + ry) / 2);
	cl_edit_drag(doc, rx, ry);
	cl_edit_release(doc, rx, ry);
	const bool joined = r->isConnected("DATA_IN_0") && r->isConnected("DATA_OUT_0");
	CHECK(joined, "a wire to a RAM's data spot holds DATA_IN_0 and DATA_OUT_0");
	cl_edit_disconnect_pin(doc, 0, rx, ry, 0.05);
	CHECK(!r->isConnected("DATA_IN_0") && !r->isConnected("DATA_OUT_0") && !t->isConnected("OUT_0") && consistent(doc, "after Disconnect"),
	      "Disconnect on that spot takes the whole wire (one pin would be left)");
	cl_edit_undo(doc);
	CHECK(r->isConnected("DATA_IN_0") && consistent(doc, "after Undo"), "... and Undo puts it back");
	cl_document_close(doc);
}

// ---- Smaller things the fuzzers found ------------------------------------------------

static void smallerCases() {
	printf("smaller things\n");
	// A version or page number past an int: refused or left out, not wrapped.
	CLDocument* doc = openText("(cedarlogic (version 4294967299) (generator \"x\") (page 0))");
	CHECK(doc == nullptr, "a version of 4294967299 isn't read as 3");
	if (doc) cl_document_close(doc);
	doc = openText("(cedarlogic (version 3) (generator \"x\") (page 4294967296" + gate("AA_TOGGLE", "1", "0", "0") + "))");
	CHECK(doc != nullptr && doc->page(0)->getGateList()->empty(), "a page 4294967296 isn't read as page 0");
	if (doc) cl_document_close(doc);

	// A register as wide as a bus may be shows 8 digits, not a crash.
	doc = openText(page0(gate("AA_REGISTER4", "1", "0", "0", " (lparam \"INPUT_BITS\" \"64\") (lparam \"CURRENT_VALUE\" \"-7\")")));
	CHECK(doc != nullptr && consistent(doc, "after open"), "a register 64 bits wide opens");
	if (doc) cl_document_close(doc);

	// The same crossing kept under two positions (float noise): kept once.
	const std::string parts = gate("AA_TOGGLE", "1", "0", "0") + gate("AA_INVERTER", "2", "10", "10") + gate("GA_LED", "3", "20", "-10");
	doc = openText(page0(parts + "    (wire (ids \"5\")\n"
		"      (seg \"0\" v (pts 4 -10 4 10) (cross -10 \"2\") (cross 0 \"1\") (cross 0.0000004 \"1\") (cross 10 \"3\"))\n"
		"      (seg \"1\" h (pts 1.5 0 4 0) (connect \"1\" \"OUT_0\") (cross 4 \"0\"))\n"
		"      (seg \"2\" h (pts 4 -10 19.24 -10) (connect \"3\" \"N_in0\") (cross 4 \"0\"))\n"
		"      (seg \"3\" h (pts 4 10 7 10) (connect \"2\" \"IN_0\") (cross 4 \"0\")))\n"));
	CHECK(doc != nullptr && consistent(doc, "after open") && saveIsStable(doc), "a crossing recorded twice opens once, and saves stably");
	if (doc) cl_document_close(doc);

	// Routing a straight trunk with the next id 0 gave a branch the trunk's id.
	cl::route::RouteInput in;
	in.pins = { { 0, 0, false }, { 10, 5, false }, { 0, 10, false } };
	in.snapTrunk = true;
	in.nextId = 0;
	cl::route::RouteResult out = cl::route::TrunkRouter().route(in);
	bool unique = true;
	for (size_t i = 0; i < out.segments.size(); i++)
		for (size_t j = i + 1; j < out.segments.size(); j++) unique = unique && out.segments[i].id != out.segments[j].id;
	CHECK(unique && out.segments.size() == 4, "a three-pin trunk route gives every segment its own id");

	// A rotated part's pins sit a few millionths off the grid: saves still agree.
	doc = cl_document_new();
	cl_edit_add_gate(doc, 0, "AA_AND2", 0, 0);
	guiGate* a = doc->circuit.getGate(newest(doc, 0));
	cl_edit_add_gate(doc, 0, "GA_LED", 12, 7);
	guiGate* led = doc->circuit.getGate(newest(doc, 0));
	cl_edit_select_none(doc, 0);
	a->select();
	for (int i = 0; i < 3; i++) cl_edit_rotate(doc, 0);
	float ax = 0, ay = 0, lx = 0, ly = 0;
	a->getHotspotCoords("OUT", ax, ay);
	led->getHotspotCoords("N_in0", lx, ly);
	cl_edit_press(doc, 0, ax, ay, 0, 0.05);
	cl_edit_drag(doc, lx, ly);
	cl_edit_release(doc, lx, ly);
	CHECK(a->isConnected("OUT") && consistent(doc, "after wiring") && saveIsStable(doc), "a wire on a rotated part saves the same after reopening");
	cl_document_close(doc);

	// A part at a position finer than a save writes, wired: the part was saved
	// rounded one way and the wire's end at its pin the other (2.0001, then 2).
	doc = openText(page0(gate("AA_TOGGLE", "1", "0.00005", "0.00015") + gate("GA_LED", "2", "20.33335", "7.77775") +
	                     "    (wire (ids \"5\") (seg \"0\" h (pts 0 0 1 0) (connect \"1\" \"OUT_0\") (connect \"2\" \"N_in0\")))\n"));
	CHECK(doc != nullptr && saveIsStable(doc), "a wired part at 0.00005 saves the same after reopening");
	if (doc) cl_document_close(doc);

	// An adder or a register with no bits (or one) from a file, given inputs
	// and a clock: read past an empty bus (the adder's sign bit at index -1,
	// the register's shift into the top of no bits).
	const char* widths[] = { "0", "1" };
	for (const char* bits : widths) {
		const std::string width = std::string(" (lparam \"INPUT_BITS\" \"") + bits + "\")";
		const std::string on = " (lparam \"OUTPUT_NUM\" \"1\")";
		auto link = [](const char* id, const char* g1, const char* p1, const char* g2, const char* p2) {
			return std::string("    (wire (ids \"") + id + "\") (seg \"0\" h (pts 0 0 1 0) (connect \"" + g1 + "\" \"" + p1 +
			       "\") (connect \"" + g2 + "\" \"" + p2 + "\")))\n";
		};
		doc = openText(page0(gate("AE_FULLADDER_4BIT", "10", "0", "0", width) + gate("AA_REGISTER4", "20", "0", "20", width) +
		                     gate("BA_SHIFT_REGISTER_4", "30", "0", "40", width) + gate("BB_CLOCK", "1", "-20", "30", " (lparam \"HALF_CYCLE\" \"1\")") +
		                     gate("AA_TOGGLE", "2", "-20", "0", on) + gate("AA_TOGGLE", "3", "-20", "10", on) +
		                     gate("AA_TOGGLE", "4", "-20", "20", on) + gate("AA_TOGGLE", "6", "-20", "40", on) +
		                     link("50", "2", "OUT_0", "10", "carry_in") + link("51", "3", "OUT_0", "30", "shift_enable") +
		                     link("52", "4", "OUT_0", "20", "count_enable") + link("53", "6", "OUT_0", "30", "carry_in") +
		                     "    (wire (ids \"54\") (seg \"0\" h (pts 0 0 1 0) (connect \"1\" \"CLK\") (connect \"20\" \"clock\") (connect \"30\" \"clock\")))\n"));
		CHECK(doc != nullptr, (std::string("an adder and registers ") + bits + " bits wide open").c_str());
		if (!doc) continue;
		cl_document_set_running(doc, true);
		for (int i = 0; i < 60; i++) cl_document_tick(doc, 50);
		cl_document_step(doc);
		// (Not saveIsStable: opening runs a clocked counter on, by design.)
		CHECK(consistent(doc, "after running"), "... and add, count and shift for 3 s");
		cl_document_close(doc);
	}
}

// A part drag that broke a wire (fuzz_edit seed 147, a 2000-op session,
// saved just before with CL_FUZZ_SAVEBEFORE): the circuit, and the same drag.
// (Seed 104, a wire in two pieces, needs the session's own history to happen
// again; the fuzz runs in CI cover it.)
static void dragCases() {
	printf("a part drag never leaves a wire broken\n");
	struct Case { const char* file; int page; bool all; double x0, y0, x1, y1; int steps; const char* what; };
	const Case cases[] = {
		{ "drag-leaves-a-dot.cdl", 4, false, 22.50, 28.85, 21.10, 17.50, 5, "a wire on a part's pins leaves no run of no length" },
	};
	for (const Case& c : cases) {
		const std::string text = readFile(fixtures + "/../../../tests/fixtures/core/" + c.file);
		CLDocument* doc = openText(text);
		if (doc == nullptr) { CHECK(false, c.file); continue; }
		if (c.all) cl_edit_select_all(doc, c.page); else cl_edit_select_none(doc, c.page);
		cl_edit_press(doc, c.page, c.x0, c.y0, 0, 0.05);
		for (int i = 1; i <= c.steps; i++)
			cl_edit_drag(doc, c.x0 + (c.x1 - c.x0) * i / c.steps, c.y0 + (c.y1 - c.y0) * i / c.steps);
		cl_edit_release(doc, c.x1, c.y1);
		CHECK(consistent(doc, "after the drag") && saveIsStable(doc), c.what);
		cl_edit_undo(doc);
		CHECK(consistent(doc, "after Undo"), "... and Undo puts it back whole");
		cl_document_close(doc);
	}
}

// Straighten Wires on many wires at once, then Undo and Redo: Redo gave a
// run's end at -28.5 where the step itself had left -28.4989 (fuzz_edit wide
// seed 21, op 292; the circuit's first page, cut to the two wires it needs).
static void straightenCases() {
	printf("Redo of Straighten Wires gives what the step gave\n");
	const std::string text = readFile(fixtures + "/../../../tests/fixtures/core/straighten-redo.cdl");
	CLDocument* doc = openText(text);
	if (doc == nullptr) { CHECK(false, "straighten-redo.cdl opens"); return; }
	cl_edit_select_all(doc, 0);
	cl_edit_straighten(doc, 0);
	const std::string done = cl_document_save_text(doc);
	cl_edit_undo(doc);
	cl_edit_redo(doc);
	const std::string redone = cl_document_save_text(doc);
	CHECK(done == redone && consistent(doc, "after Redo"), "two wires straightened at once: Redo gives the same shapes");
	cl_document_close(doc);
}

// The six steps the Linux session check undid and redid when a toggle went
// missing (seed 9, action 165): Paste, its drop (Move Selection), Delete
// Selection, Create Gate, its drop, Paste. In the engine they come back: what
// lost the last two there was a new step stored in the middle of the
// undoing (a new step clears Redo), which only the window can do.
static void pasteDeleteUndoCases() {
	printf("paste, delete, add, paste: undone and redone, all come back\n");
	for (int variant = 0; variant < 4; variant++) {
		CLDocument* doc = cl_document_new();
		if (variant >= 2) cl_document_add_page(doc);
		const int pg = variant >= 2 ? 1 : 0;
		cl_edit_add_gate(doc, pg, "AA_TOGGLE", -10, 0);
		cl_edit_add_gate(doc, pg, "AA_AND2", 0, 0);
		cl_edit_add_gate(doc, pg, "GA_LED", 10, 0);
		cl_edit_select_all(doc, pg);
		const std::string block = cl_edit_copy(doc, pg);
		auto floatAndDrop = [&](double x, double y) {
			if (!cl_edit_float_begin(doc, pg, x, y)) return;
			cl_edit_hover(doc, pg, x + 3, y + 2, 0.05);
			cl_edit_press(doc, pg, x + 3, y + 2, 0, 0.05);
			cl_edit_release(doc, x + 3, y + 2);
		};
		const char* back = nullptr;
		cl_edit_paste(doc, pg, block.c_str(), 20, 10, false, &back);
		floatAndDrop(20, 10);
		if (variant % 2) cl_edit_select_all(doc, pg); else { cl_edit_select_none(doc, pg); doc->circuit.getGate(newest(doc, pg))->select(); }
		cl_edit_delete(doc, pg);
		cl_edit_add_gate(doc, pg, "AA_TOGGLE", 16.5, -7.5);
		floatAndDrop(16.5, -7.5);
		cl_edit_select_none(doc, pg);
		doc->circuit.getGate(newest(doc, pg))->select();
		const std::string one = cl_edit_copy(doc, pg);
		cl_edit_paste(doc, pg, one.c_str(), -20, 15, false, &back);
		const std::string before = cl_document_save_text(doc);
		int undone = 0;
		for (int i = 0; i < 6 && cl_edit_undo(doc); i++) undone++;
		for (int i = 0; i < undone; i++) cl_edit_redo(doc);
		const std::string after = cl_document_save_text(doc);
		CHECK(undone == 6 && after == before && consistent(doc, "after redo"),
		      (std::string("six steps undone and redone give the circuit back (") + (variant >= 2 ? "second page, " : "") +
		       (variant % 2 ? "delete all)" : "delete one)")).c_str());
		cl_document_close(doc);
	}
}

// ---- One wire on three or more pins (a junction) --------------------------------

// Draw a wire from one pin to another, as a press, a drag and a release.
static void drawWire(CLDocument* doc, int pg, long ga, const char* pa, long gb, const char* pb) {
	float ax = 0, ay = 0, bx = 0, by = 0;
	doc->circuit.getGate(ga)->getHotspotCoords(pa, ax, ay);
	doc->circuit.getGate(gb)->getHotspotCoords(pb, bx, by);
	cl_edit_press(doc, pg, ax, ay, 0, 0.05);
	cl_edit_drag(doc, (ax + bx) / 2, (ay + by) / 2);
	cl_edit_drag(doc, bx, by);
	cl_edit_release(doc, bx, by);
}

static guiWire* wireOn(CLDocument* doc, long g, const char* pin) {
	guiGate* gt = doc->circuit.getGate(g);
	return gt && gt->isConnected(pin) ? gt->getConnection(pin) : nullptr;
}

static int wiresOn(CLDocument* doc, int pg) {
	int n = 0;
	for (auto& w : *doc->page(pg)->getWireList()) if (w.second) n++;
	return n;
}

// A toggle driving three AND gates over one wire: four pins. Variant 1 has
// two of them on one part (seed 31's shape: a wire on two pins of one part
// and one of another); variant 2 turns the AND gates first (their pins sit a
// little off the grid).
struct Junction { CLDocument* doc; long ids[4]; };
static const char* const kJunctionPins[4] = { "OUT_0", "IN_0", "IN_1", "IN_0" };
static Junction junction(int variant = 0) {
	Junction j;
	j.doc = cl_document_new();
	const char* types[4] = { "AA_TOGGLE", "AA_AND2", "AA_AND2", "AA_AND2" };
	const double at[4][2] = { { -20, 0 }, { 0, 8 }, { 2, -4 }, { -4, -14 } };
	for (int i = 0; i < 4; i++) {
		if (variant == 1 && i == 3) { j.ids[3] = j.ids[2]; continue; }
		cl_edit_add_gate(j.doc, 0, types[i], at[i][0], at[i][1]);
		j.ids[i] = newest(j.doc, 0);
		if (variant == 2 && i > 0) {
			cl_edit_select_none(j.doc, 0);
			j.doc->circuit.getGate(j.ids[i])->select();
			cl_edit_rotate(j.doc, 0);
		}
	}
	cl_edit_select_none(j.doc, 0);
	drawWire(j.doc, 0, j.ids[0], kJunctionPins[0], j.ids[1], kJunctionPins[1]);
	drawWire(j.doc, 0, j.ids[2], kJunctionPins[2], j.ids[0], kJunctionPins[0]);   // from a free pin to one on the wire
	drawWire(j.doc, 0, j.ids[3], kJunctionPins[3], j.ids[0], kJunctionPins[0]);
	cl_edit_select_none(j.doc, 0);
	return j;
}

// A run between two jogs, dragged onto the line of the runs either side of
// it: the jogs lose their length and the three runs are one straight run. The
// middle one then had no pin and no crossing, the merge took nothing from it,
// and the runs either side were trimmed back to their pins -- the wire in two
// pieces (fuzz_edit wide, seed 567 from tests/fixtures/tidy-adder.cdl, op 36).
// The three merge in the order of their numbers, so each order is tried:
// middle last, middle first, left to right.
static void jogCases() {
	printf("a run dragged onto the line of its neighbours\n");
	const long orders[3][3] = { { 1, 4, 2 }, { 2, 1, 4 }, { 1, 2, 4 } };   // left, middle, right
	for (const auto& o : orders) {
		CLDocument* doc = cl_document_new();
		cl_edit_add_gate(doc, 0, "AA_TOGGLE", -20, 0);
		const long sw = newest(doc, 0);
		cl_edit_add_gate(doc, 0, "GA_LED", 20, 0);
		const long led = newest(doc, 0);
		cl_edit_select_none(doc, 0);
		drawWire(doc, 0, sw, "OUT_0", led, "N_in0");
		guiWire* w = wireOn(doc, sw, "OUT_0");
		float ax = 0, ay = 0, bx = 0, by = 0;
		doc->circuit.getGate(sw)->getHotspotCoords("OUT_0", ax, ay);
		doc->circuit.getGate(led)->getHotspotCoords("N_in0", bx, by);
		const std::string name = "runs numbered " + std::to_string(o[0]) + ", " + std::to_string(o[1]) + ", " + std::to_string(o[2]);
		if (w == nullptr || ay != by || bx - ax < 12) { CHECK(false, (name + ": a straight wire to start from").c_str()); cl_document_close(doc); continue; }
		// Up from the switch, along, up a step, along, down a step, along, and
		// down to the LED: the runs either side of the step end on a corner,
		// not on a pin (a run that holds a pin is stretched back out to it).
		const long L = o[0], M = o[1], R = o[2], V1 = 6, J1 = 7, J2 = 8, V2 = 9;
		const float m1 = ax + 4, m2 = bx - 4, line = ay + 1, up = ay + 2;
		std::map<long, wireSegment> shape;
		shape[V1] = wireSegment(GLPoint2f(ax, ay), GLPoint2f(ax, line), true, (unsigned long)V1);
		shape[V1].connections.push_back(wireConnection{ (unsigned long)sw, "OUT_0" });
		shape[V1].intersects[line].push_back(L);
		shape[L] = wireSegment(GLPoint2f(ax, line), GLPoint2f(m1, line), false, (unsigned long)L);
		shape[L].intersects[ax].push_back(V1);
		shape[L].intersects[m1].push_back(J1);
		shape[J1] = wireSegment(GLPoint2f(m1, line), GLPoint2f(m1, up), true, (unsigned long)J1);
		shape[J1].intersects[line].push_back(L);
		shape[J1].intersects[up].push_back(M);
		shape[M] = wireSegment(GLPoint2f(m1, up), GLPoint2f(m2, up), false, (unsigned long)M);
		shape[M].intersects[m1].push_back(J1);
		shape[M].intersects[m2].push_back(J2);
		shape[J2] = wireSegment(GLPoint2f(m2, line), GLPoint2f(m2, up), true, (unsigned long)J2);
		shape[J2].intersects[line].push_back(R);
		shape[J2].intersects[up].push_back(M);
		shape[R] = wireSegment(GLPoint2f(m2, line), GLPoint2f(bx, line), false, (unsigned long)R);
		shape[R].intersects[m2].push_back(J2);
		shape[R].intersects[bx].push_back(V2);
		shape[V2] = wireSegment(GLPoint2f(bx, by), GLPoint2f(bx, line), true, (unsigned long)V2);
		shape[V2].connections.push_back(wireConnection{ (unsigned long)led, "N_in0" });
		shape[V2].intersects[line].push_back(R);
		w->setSegmentMap(shape);
		if (w->getSegmentMap().size() != 7 || !consistent(doc, "with the step in it")) { CHECK(false, (name + ": the wire takes the stepped shape").c_str()); cl_document_close(doc); continue; }
		// Drag the middle run down onto the line.
		const float mx = (m1 + m2) / 2;
		cl_edit_press(doc, 0, mx, up, 0, 0.05);
		cl_edit_drag(doc, mx, line);
		cl_edit_release(doc, mx, line);
		bool ok = consistent(doc, "after the drag") && w->getSegmentMap().size() == 3 && w->numConnections() == 2 && saveIsStable(doc);
		cl_edit_undo(doc);
		ok = ok && consistent(doc, "after Undo") && w->getSegmentMap().size() == 7;
		cl_edit_redo(doc);
		ok = ok && consistent(doc, "after Redo") && w->getSegmentMap().size() == 3;
		CHECK(ok, (name + ": one run between its two corners, whole, and Undo and Redo agree").c_str());
		cl_document_close(doc);
	}
}

static void junctionCases() {
	printf("a wire on three or more pins\n");
	{
		Junction j = junction();
		guiWire* w = wireOn(j.doc, j.ids[0], "OUT_0");
		bool all = w && w->numConnections() == 4 && wiresOn(j.doc, 0) == 1;
		for (int i = 1; i < 4; i++) all = all && wireOn(j.doc, j.ids[i], kJunctionPins[i]) == w;
		CHECK(all && consistent(j.doc, "after drawing"), "three wires drawn to one pin make one wire on four pins");
		CHECK(saveIsStable(j.doc), "... which saves and reopens the same");
		CLDocument* back = reopen(j.doc);
		guiWire* bw = back ? wireOn(back, j.ids[0], "OUT_0") : nullptr;
		CHECK(bw && bw->numConnections() == 4 && consistent(back, "after reopen"), "... and reopens on all four pins");
		if (back) cl_document_close(back);
		cl_document_close(j.doc);
	}
	// Copy every subset of the four parts, paste it, float it and drop it
	// (where it began, or elsewhere): the pasted wire holds just the pasted
	// pins, or isn't there when fewer than two were pasted.
	int bad = 0;
	for (int variant = 0; variant < 3; variant++)
	for (int mask = 1; mask < 16; mask++)
		for (int drop = 0; drop < 3; drop++) {
			Junction j = junction(variant);
			cl_edit_select_none(j.doc, 0);
			int chosen = 0;
			for (int i = 0; i < 4; i++) if (mask & (1 << i)) j.doc->circuit.getGate(j.ids[i])->select();
			for (int i = 0; i < 4; i++) if (j.doc->circuit.getGate(j.ids[i])->isSelected()) chosen++;
			const std::string block = cl_edit_copy(j.doc, 0);
			const int before = wiresOn(j.doc, 0), steps = cl_edit_undo_count(j.doc);
			guiWire* source = wireOn(j.doc, j.ids[0], "OUT_0");
			const char* back = nullptr;
			bool ok = cl_edit_paste(j.doc, 0, block.c_str(), 30, 30, false, &back);
			if (ok && cl_edit_float_begin(j.doc, 0, 30, 30)) {
				const double dx = drop == 0 ? 0 : drop == 1 ? 7 : -3.5, dy = drop == 0 ? 0 : drop == 1 ? -5 : 11;
				cl_edit_hover(j.doc, 0, 30 + dx / 2, 30 + dy / 2, 0.05);
				cl_edit_hover(j.doc, 0, 30 + dx, 30 + dy, 0.05);
				cl_edit_press(j.doc, 0, 30 + dx, 30 + dy, 0, 0.05);
				cl_edit_release(j.doc, 30 + dx, 30 + dy);
			}
			const int made = wiresOn(j.doc, 0) - before;
			ok = ok && made == (chosen >= 2 ? 1 : 0) && source->numConnections() == 4;
			for (auto& e : *j.doc->page(0)->getWireList())
				if (e.second && e.second != source) ok = ok && e.second->numConnections() == chosen;
			ok = ok && consistent(j.doc, "after the drop") && saveIsStable(j.doc);
			const std::string dropped = cl_document_save_text(j.doc);
			int undone = 0;
			while (cl_edit_undo_count(j.doc) > steps && cl_edit_undo(j.doc)) undone++;
			ok = ok && wiresOn(j.doc, 0) == before && consistent(j.doc, "after Undo");
			for (int i = 0; i < undone; i++) cl_edit_redo(j.doc);
			ok = ok && std::string(cl_document_save_text(j.doc)) == dropped && consistent(j.doc, "after Redo");
			if (!ok) { printf("    variant %d, parts %d, drop %d: %d wires made\n", variant, mask, drop, made); bad++; }
			cl_document_close(j.doc);
		}
	CHECK(bad == 0, "any of its parts copied, pasted and dropped: the copy holds the pasted pins; Undo, Redo");
	// Each pin joined to the wire, taken back and joined again: the same
	// drawing as the join made. (Redo can number a branch differently,
	// since a wire doesn't give an id out twice; the runs are the same.)
	auto drawing = [](CLDocument* d) {
		std::vector<std::string> wires;
		for (auto& e : *d->page(0)->getWireList()) {
			if (!e.second) continue;
			std::vector<std::string> segs;
			for (auto& sg : e.second->getSegmentMap()) {
				const wireSegment& g = sg.second;
				char b[160];
				snprintf(b, sizeof b, "%c %.3f,%.3f %.3f,%.3f", g.isVertical() ? 'v' : 'h', g.begin.x, g.begin.y, g.end.x, g.end.y);
				std::string k = b;
				std::vector<std::string> pins;
				for (const wireConnection& c : g.connections) pins.push_back(std::to_string(c.gid) + c.connection);
				std::sort(pins.begin(), pins.end());
				for (auto& pin : pins) k += " " + pin;
				segs.push_back(k);
			}
			std::sort(segs.begin(), segs.end());
			std::string w = std::to_string(e.first) + ":";
			for (auto& k : segs) w += " [" + k + "]";
			wires.push_back(w);
		}
		std::sort(wires.begin(), wires.end());
		std::string all;
		for (auto& w : wires) all += w + "\n";
		return all;
	};
	for (int variant = 0; variant < 3; variant++) {
		Junction j = junction(variant);
		std::vector<std::string> states;
		states.push_back(drawing(j.doc));
		bool ok = true;
		for (int i = 0; i < 2 && ok; i++) {
			ok = cl_edit_undo(j.doc) && consistent(j.doc, "after Undo");
			states.push_back(drawing(j.doc));
		}
		for (int i = 0; i < 2 && ok; i++) {
			ok = cl_edit_redo(j.doc) && consistent(j.doc, "after Redo") && drawing(j.doc) == states[1 - i];
		}
		ok = ok && saveIsStable(j.doc);
		CHECK(ok, (std::string("joins to the wire undone and redone give each drawing back (variant ") + std::to_string(variant) + ")").c_str());
		cl_document_close(j.doc);
	}
	// Disconnect one pin, or Delete one part: Undo and Redo, each time whole.
	for (int variant = 0; variant < 3; variant++)
	for (int which = 0; which < 4; which++)
		for (int del = 0; del < 2; del++) {
			if (variant == 1 && which == 3) continue;   // the same part as 2
			Junction j = junction(variant);
			const std::string first = cl_document_save_text(j.doc);
			if (del) {
				cl_edit_select_none(j.doc, 0);
				j.doc->circuit.getGate(j.ids[which])->select();
				cl_edit_delete(j.doc, 0);
			} else {
				float x = 0, y = 0;
				j.doc->circuit.getGate(j.ids[which])->getHotspotCoords(kJunctionPins[which], x, y);
				cl_edit_context(j.doc, 0, x, y, 0.05);
				cl_edit_disconnect_pin(j.doc, 0, x, y, 0.05);
			}
			const int rest = which == 0 ? 1 : 0;
			guiWire* w = wireOn(j.doc, j.ids[rest], kJunctionPins[rest]);
			const int left = variant == 1 && del && which == 2 ? 2 : 3;
			bool ok = w && w->numConnections() == left && consistent(j.doc, "after") && saveIsStable(j.doc);
			const std::string done = cl_document_save_text(j.doc);
			cl_edit_undo(j.doc);
			ok = ok && std::string(cl_document_save_text(j.doc)) == first && consistent(j.doc, "after Undo");
			cl_edit_redo(j.doc);
			ok = ok && std::string(cl_document_save_text(j.doc)) == done && consistent(j.doc, "after Redo");
			CHECK(ok, (std::string(del ? "Delete part " : "Disconnect pin ") + std::to_string(which) + " (variant " + std::to_string(variant) +
			           "): Undo and Redo give it back").c_str());
			cl_document_close(j.doc);
		}
	// A pin already on one wire is never joined to a second (0.3.4 joined it,
	// and deleting the part later left a wire on a part that was gone).
	{
		Junction j = junction();
		cl_edit_add_gate(j.doc, 0, "AA_TOGGLE", -20, -25); const long t2 = newest(j.doc, 0);
		cl_edit_add_gate(j.doc, 0, "AA_AND2", 10, -25); const long d = newest(j.doc, 0);
		cl_edit_select_none(j.doc, 0);
		drawWire(j.doc, 0, t2, "OUT_0", d, "IN_0");
		const int n = wiresOn(j.doc, 0);
		drawWire(j.doc, 0, j.ids[1], "IN_0", d, "IN_0");
		drawWire(j.doc, 0, j.ids[2], "IN_1", t2, "OUT_0");
		CHECK(wiresOn(j.doc, 0) == n && wireOn(j.doc, j.ids[0], "OUT_0")->numConnections() == 4 &&
		      wireOn(j.doc, t2, "OUT_0")->numConnections() == 2 && consistent(j.doc, "after"),
		      "a pin on one wire is never joined to a second");
		cl_edit_select_none(j.doc, 0);
		j.doc->circuit.getGate(j.ids[1])->select();
		cl_edit_delete(j.doc, 0);
		cl_edit_select_all(j.doc, 0);
		cl_edit_nudge(j.doc, 0, 1, 1);
		CHECK(consistent(j.doc, "after") && saveIsStable(j.doc), "... and deleting that part, then moving the rest, is safe");
		cl_document_close(j.doc);
	}
	// A drawing that no longer records one of the wire's pins (the drift
	// docs/CORE-HARDENING.md describes, which the doors -- open, paste, the
	// end of a move -- redraw, but any edit that missed one left on screen).
	// Save wrote the drawing, so the pin was connected on screen and gone
	// after reopening. Save writes the wire routed from its pins instead.
	{
		Junction j = junction();
		guiWire* w = wireOn(j.doc, j.ids[0], "OUT_0");
		auto shape = w->getSegmentMap();
		for (auto& e : shape) {
			auto& conns = e.second.connections;
			conns.erase(std::remove_if(conns.begin(), conns.end(), [&](const wireConnection& c) { return (long)c.gid == j.ids[3]; }), conns.end());
		}
		w->setSegmentMap(shape);
		const bool broken = !w->isSoundShape() && w->numConnections() == 4;
		const size_t onScreen = w->getSegmentMap().size();
		CLDocument* back = reopen(j.doc);
		guiWire* bw = back ? wireOn(back, j.ids[3], "IN_0") : nullptr;
		if (!broken || !bw) printf("    broken %d, reopened pin %s\n", (int)broken, bw ? "on a wire" : "free");
		CHECK(broken && bw && bw->numConnections() == 4 && consistent(back, "after reopen"),
		      "a wire whose drawing lost a pin still saves that pin");
		CHECK(!w->isSoundShape() && w->getSegmentMap().size() == onScreen, "... and saving leaves the circuit on screen as it is");
		if (back) cl_document_close(back);
		cl_document_close(j.doc);
	}
	// Disconnect on such a wire, of the pin the drawing lost or of another:
	// the wire left is drawn whole from the pins left (trimming started from
	// segment 0 when no segment recorded the pin), and Undo gives all four
	// pins back.
	for (int which = 1; which < 4; which++) {
		Junction j = junction();
		guiWire* w = wireOn(j.doc, j.ids[0], "OUT_0");
		auto shape = w->getSegmentMap();
		for (auto& e : shape) {
			auto& conns = e.second.connections;
			conns.erase(std::remove_if(conns.begin(), conns.end(), [&](const wireConnection& c) { return (long)c.gid == j.ids[3]; }), conns.end());
		}
		w->setSegmentMap(shape);
		float x = 0, y = 0;
		j.doc->circuit.getGate(j.ids[which])->getHotspotCoords(kJunctionPins[which], x, y);
		cl_edit_context(j.doc, 0, x, y, 0.05);
		cl_edit_disconnect_pin(j.doc, 0, x, y, 0.05);
		bool ok = w->numConnections() == 3 && !j.doc->circuit.getGate(j.ids[which])->isConnected(kJunctionPins[which]) &&
		          consistent(j.doc, "after Disconnect") && saveIsStable(j.doc);
		cl_edit_undo(j.doc);
		ok = ok && w->numConnections() == 4 && wireOn(j.doc, j.ids[which], kJunctionPins[which]) == w;
		cl_edit_redo(j.doc);
		ok = ok && w->numConnections() == 3 && consistent(j.doc, "after Redo");
		CHECK(ok, (std::string("Disconnect pin ") + std::to_string(which) + " of a wire whose drawing lost a pin leaves it whole").c_str());
		cl_document_close(j.doc);
	}
}

// ---- A keypad with a width or value it can't show -------------------------------------

// A Tidy Up still on show (not yet kept or put back) when something else is
// done. Any edit keeps it first, so the Tidy's step is under the edit's.
// Picking parts up onto the pointer, Connect Nearby and Disconnect did not:
// their step went in first and the Tidy's on top at the next edit, so undoing
// both put the moved part's wire back in its tidied shape with the parts at
// its other ends back where they were (fuzz_edit wide, seed 619 from
// res/samples/practice.cdl: "wire 20 does not reach gate 11 pin N_in1").
static void tidyPreviewCases() {
	printf("an edit while a Tidy Up is on show keeps the Tidy first\n");
	static const char* const what[3] = { "parts picked up onto the pointer and dropped", "Connect Nearby", "Disconnect" };
	for (int how = 0; how < 3; how++) {
		Junction j = junction();
		const std::string before = cl_document_save_text(j.doc);
		const int steps = cl_edit_undo_count(j.doc);
		if (!cl_edit_tidy_begin(j.doc, 0, 1)) { CHECK(false, (std::string(what[how]) + ": Tidy Up has something to move").c_str()); cl_document_close(j.doc); continue; }
		if (how == 0) {
			guiGate* sw = j.doc->circuit.getGate(j.ids[0]);
			klsBBox b = sw->getSelectionBBox();
			const float x = (b.getLeft() + b.getRight()) / 2, y = (b.getBottom() + b.getTop()) / 2;
			cl_edit_select_none(j.doc, 0);
			sw->select();
			cl_edit_float_begin(j.doc, 0, x, y);
			cl_edit_hover(j.doc, 0, x - 3, y + 2, 0.05);
			cl_edit_press(j.doc, 0, x - 3, y + 2, 0, 0.05);
			cl_edit_release(j.doc, x - 3, y + 2);
		} else if (how == 1) {
			cl_edit_connect_nearby(j.doc, 0, 0.05);
		} else {
			float x = 0, y = 0;
			j.doc->circuit.getGate(j.ids[1])->getHotspotCoords(kJunctionPins[1], x, y);
			cl_edit_disconnect_pin(j.doc, 0, x, y, 0.05);
		}
		bool ok = !cl_edit_tidy_active(j.doc) && cl_edit_undo_count(j.doc) > steps && consistent(j.doc, "after the edit");
		// The newest step is the edit's (when it made one), the Tidy's under it.
		if (how != 1) ok = ok && std::string(cl_edit_undo_name(j.doc)) != "Tidy Up" && cl_edit_undo_count(j.doc) == steps + 2;
		const std::string after = cl_document_save_text(j.doc);
		int undone = 0;
		while (cl_edit_undo_count(j.doc) > steps) { cl_edit_undo(j.doc); undone++; ok = ok && consistent(j.doc, "after an Undo"); }
		ok = ok && cl_document_save_text(j.doc) == before;
		for (int i = 0; i < undone; i++) cl_edit_redo(j.doc);
		ok = ok && consistent(j.doc, "after Redo") && cl_document_save_text(j.doc) == after;
		CHECK(ok, (std::string(what[how]) + ": the Tidy is kept under it, and Undo and Redo give both circuits back").c_str());
		cl_document_close(j.doc);
	}
}

// libFuzzer, run 41528025252: a damaged paste gave a keypad an OUTPUT_BITS far
// past its 8 hex digits, and guiGateKEYPAD::setLogicParam asked substr for a
// position before the start of the string. (std::out_of_range, and the app ended.)
static void keypadCases() {
	printf("a keypad with a width or value it can't show\n");
	const char* bad[][2] = {
		{ "OUTPUT_BITS", "2147483647" }, { "OUTPUT_BITS", "36" }, { "OUTPUT_BITS", "-4" }, { "OUTPUT_BITS", "99999999999999999999" },
		{ "OUTPUT_BITS", "x" }, { "OUTPUT_BITS", "" }, { "OUTPUT_NUM", "x" }, { "OUTPUT_NUM", "" },
		{ "OUTPUT_NUM", "99999999999999999999" }, { "OUTPUT_NUM", "-99999999999999999999" },
	};

	// The clipboard's way in (what the fuzzer found): the text of a real keypad, with its width changed.
	{
		CLDocument* src = cl_document_new();
		cl_edit_add_gate(src, 0, "DD_KEYPAD_HEX", 0, 0);
		cl_edit_select_all(src, 0);
		const std::string text = cl_edit_copy(src, 0);
		cl_document_close(src);
		CHECK(text.find("OUTPUT_BITS") != std::string::npos && text.find("OUTPUT_NUM") != std::string::npos,
		      "a copied keypad names its OUTPUT_BITS and OUTPUT_NUM");
		int pasted = 0, badOnes = 0;
		for (auto& b : bad) {
			std::string t = text;
			const size_t n = t.find(b[0]);
			const size_t v = n == std::string::npos ? n : t.find_first_of("\t ", n);
			const size_t e = v == std::string::npos ? v : t.find_first_of("\t\n", v + 1);
			if (e == std::string::npos) { printf("    no place for %s in: %s", b[0], text.c_str()); badOnes++; continue; }
			t.replace(v + 1, e - v - 1, b[1]);
			CLDocument* doc = cl_document_new();
			const char* back = nullptr;
			cl_edit_paste(doc, 0, t.c_str(), 5, 5, false, &back);
			bool ok = doc->page(0)->getGateList()->size() == 1 && consistent(doc, "after the paste");
			if (ok) {
				guiGate* g = doc->circuit.getGate(newest(doc, 0));
				ok = g != nullptr && guiGateKEYPAD::isUsableParam("OUTPUT_BITS", g->getLogicParam("OUTPUT_BITS")) &&
				     guiGateKEYPAD::isUsableParam("OUTPUT_NUM", g->getLogicParam("OUTPUT_NUM"));
			}
			while (cl_edit_can_undo(doc)) cl_edit_undo(doc);
			while (cl_edit_can_redo(doc)) cl_edit_redo(doc);
			ok = ok && consistent(doc, "after undo all, redo all") && saveIsStable(doc);
			if (!ok) { printf("    pasting %s %s\n", b[0], b[1]); badOnes++; }
			pasted++;
			cl_document_close(doc);
		}
		CHECK(pasted == (int)(sizeof bad / sizeof bad[0]) && badOnes == 0,
		      "pasted with each bad width or value: no crash, a width and value it can show, consistent, saves stably");
	}

	// The same set directly on a placed keypad (the settings dialog's way).
	{
		CLDocument* doc = cl_document_new();
		cl_edit_add_gate(doc, 0, "DD_KEYPAD_HEX", 0, 0);
		const long id = newest(doc, 0);
		bool ok = true;
		for (auto& b : bad) {
			doc->circuit.getGate(id)->setLogicParam(b[0], b[1]);
			ok = ok && guiGateKEYPAD::isUsableParam("OUTPUT_BITS", doc->circuit.getGate(id)->getLogicParam("OUTPUT_BITS")) &&
			     guiGateKEYPAD::isUsableParam("OUTPUT_NUM", doc->circuit.getGate(id)->getLogicParam("OUTPUT_NUM"));
		}
		CHECK(ok && consistent(doc, "after setting"), "set on a placed keypad: a width and value it can show are kept");
		doc->circuit.getGate(id)->setLogicParam("OUTPUT_BITS", "8");
		doc->circuit.getGate(id)->setLogicParam("OUTPUT_NUM", "-1");
		CHECK(doc->circuit.getGate(id)->getLogicParam("OUTPUT_BITS") == "8" && doc->circuit.getGate(id)->getLogicParam("OUTPUT_NUM") == "-1",
		      "... and a good width and value are kept as given");
		cl_document_close(doc);
	}

	// A file's way: the library's setting instead, with a notice for each.
	for (auto& b : bad) {
		CLDocument* doc = openText(page0(gate("DD_KEYPAD_HEX", "1", "0", "0", std::string(" (lparam \"") + b[0] + "\" \"" + b[1] + "\")")));
		bool ok = doc != nullptr;
		if (ok) {
			guiGate* g = doc->circuit.getGate(1);
			const bool bits = std::string(b[0]) == "OUTPUT_BITS";
			ok = g != nullptr && g->getLogicParam(b[0]) == (bits ? "4" : "0") && noticeCount(doc) >= 1 &&
			     consistent(doc, "after open") && saveIsStable(doc);
			cl_document_close(doc);
		}
		CHECK(ok, (std::string("a file's keypad with ") + b[0] + " \"" + b[1] + "\" opens with the library's setting and a notice").c_str());
	}
}

// ---- One wire on three or more parts (the 2026-11-02 report) ----------------------
//
// A tester on 0.3.4 saw crashes "when three or more elements were connected by
// one wire", connections not loading and copy/paste glitches on such wires.
// docs/BUG-REPORT-2026-11-02.md maps each to its fix; these are the flows from
// that report, as the Mac app drives them, so they stay fixed.

static int wireCount(CLDocument* doc, int pg) { return (int)doc->page(pg)->getWireList()->size(); }

static int connectionCount(CLDocument* doc, int pg) {
	int n = 0;
	for (auto& w : *doc->page(pg)->getWireList()) if (w.second) n += (int)w.second->getConnections().size();
	return n;
}

static int mostEnds(CLDocument* doc, int pg) {
	int m = 0;
	for (auto& w : *doc->page(pg)->getWireList()) if (w.second) m = std::max(m, (int)w.second->getConnections().size());
	return m;
}

static void drawBetween(CLDocument* doc, float ax, float ay, float bx, float by) {
	cl_edit_press(doc, 0, ax, ay, 0, 0.05);
	cl_edit_drag(doc, (ax + bx) / 2, (ay + by) / 2);
	cl_edit_drag(doc, bx, by);
	cl_edit_release(doc, bx, by);
}

static void drawPins(CLDocument* doc, long a, const char* ap, long b, const char* bp) {
	float ax = 0, ay = 0, bx = 0, by = 0;
	doc->circuit.getGate(a)->getHotspotCoords(ap, ax, ay);
	doc->circuit.getGate(b)->getHotspotCoords(bp, bx, by);
	drawBetween(doc, ax, ay, bx, by);
}

static void dragGate(CLDocument* doc, long id, float dx, float dy) {
	float x = 0, y = 0;
	doc->circuit.getGate(id)->getGLcoords(x, y);
	cl_edit_select_none(doc, 0);
	cl_edit_press(doc, 0, x, y, 0, 0.05);
	for (int i = 1; i <= 4; i++) cl_edit_drag(doc, x + dx * i / 4, y + dy * i / 4);
	cl_edit_release(doc, x + dx, y + dy);
}

// Cmd-V: the paste floats on the pointer until a click drops it.
static bool pasteAndDrop(CLDocument* doc, const std::string& block, float x, float y, float dx, float dy) {
	const char* back = nullptr;
	if (!cl_edit_paste(doc, 0, block.c_str(), x, y, false, &back) || !cl_edit_float_begin(doc, 0, x, y)) return false;
	for (int i = 1; i <= 5; i++) cl_edit_hover(doc, 0, x + dx * i / 5, y + dy * i / 5, 0.05);
	cl_edit_press(doc, 0, x + dx, y + dy, 0, 0.05);
	cl_edit_release(doc, x + dx, y + dy);
	return !cl_edit_is_floating(doc);
}

// The same wires and connections after a save and reopen.
static bool reopensWithSameWires(CLDocument* doc) {
	CLDocument* back = reopen(doc);
	if (back == nullptr) return false;
	const bool same = wireCount(back, 0) == wireCount(doc, 0) && connectionCount(back, 0) == connectionCount(doc, 0) &&
	                  mostEnds(back, 0) == mostEnds(doc, 0) && consistent(back, "after reopening");
	if (!same) printf("    %d wires / %d connections, reopened %d / %d\n", wireCount(doc, 0), connectionCount(doc, 0), wireCount(back, 0), connectionCount(back, 0));
	cl_document_close(back);
	return same;
}

static void multiWireCases() {
	printf("one wire on three or more parts (the 2026-11-02 report)\n");
	{
		// One switch to four AND inputs, joined every way the app joins a pin
		// to a wire: from the switch, onto its wired pin, from its wired pin,
		// and onto the wire itself.
		CLDocument* doc = cl_document_new();
		cl_edit_add_gate(doc, 0, "AA_TOGGLE", 0, 0);
		const long sw = newest(doc, 0);
		long ands[4];
		for (int i = 0; i < 4; i++) { cl_edit_add_gate(doc, 0, "AA_AND2", 16, 9 - 8 * i); ands[i] = newest(doc, 0); }
		cl_edit_select_none(doc, 0);
		drawPins(doc, sw, "OUT_0", ands[0], "IN_0");
		drawPins(doc, ands[1], "IN_0", sw, "OUT_0");
		drawPins(doc, sw, "OUT_0", ands[2], "IN_0");
		float wx = 0, wy = 0, best = 0, px = 0, py = 0;
		for (auto& s : doc->page(0)->getWireList()->begin()->second->getSegmentMap()) {
			const wireSegment& g = s.second;
			const float len = std::fabs(g.end.x - g.begin.x) + std::fabs(g.end.y - g.begin.y);
			if (len > best) { best = len; wx = (g.begin.x + g.end.x) / 2; wy = (g.begin.y + g.end.y) / 2; }
		}
		doc->circuit.getGate(ands[3])->getHotspotCoords("IN_0", px, py);
		drawBetween(doc, px, py, wx, wy);
		CHECK(wireCount(doc, 0) == 1 && mostEnds(doc, 0) == 5 && consistent(doc, "after wiring"), "one switch to four gates: one wire with five ends");
		CHECK(reopensWithSameWires(doc) && saveIsStable(doc), "... saves and reopens with every connection");
		dragGate(doc, sw, 0, 6);
		dragGate(doc, ands[1], 4, -2);
		CHECK(consistent(doc, "after the drags") && reopensWithSameWires(doc) && saveIsStable(doc), "... and after dragging the switch and a gate on it");
		cl_edit_select_all(doc, 0);
		const std::string block = cl_edit_copy(doc, 0);
		CHECK(pasteAndDrop(doc, block, 0, -40, 3, -4) && wireCount(doc, 0) == 2 && connectionCount(doc, 0) == 10 && consistent(doc, "after the paste"),
		      "copy, paste, drop: the copy has its own five-end wire");
		CHECK(reopensWithSameWires(doc) && saveIsStable(doc), "... saves and reopens with every connection");
		CHECK(pasteAndDrop(doc, block, 0, 0, 0.3f, 0.2f) && consistent(doc, "after a paste on top") && reopensWithSameWires(doc),
		      "a paste dropped on top of the original: the same");
		while (cl_edit_can_undo(doc)) cl_edit_undo(doc);
		while (cl_edit_can_redo(doc)) cl_edit_redo(doc);
		CHECK(consistent(doc, "after undo all, redo all") && reopensWithSameWires(doc), "undo everything, redo everything: the same");
		cl_document_close(doc);
	}
	{
		// Drawing between two pins that are each on a different wire put one
		// pin on both wires (0.3.4); deleting a gate, then dragging, aborted in
		// guiWire::gateOf. Now the connection is refused.
		CLDocument* doc = cl_document_new();
		long g[5];
		const float at[5][2] = { { 0, 6 }, { 0, -6 }, { 16, 6 }, { 16, -6 }, { 30, 0 } };
		for (int i = 0; i < 5; i++) { cl_edit_add_gate(doc, 0, i < 2 ? "AA_TOGGLE" : "AA_AND2", at[i][0], at[i][1]); g[i] = newest(doc, 0); }
		cl_edit_select_none(doc, 0);
		drawPins(doc, g[0], "OUT_0", g[2], "IN_0");
		drawPins(doc, g[1], "OUT_0", g[3], "IN_0");
		drawPins(doc, g[2], "IN_0", g[3], "IN_0");
		CHECK(wireCount(doc, 0) == 2 && mostEnds(doc, 0) == 2 && consistent(doc, "after joining two wired pins"),
		      "a wire between two pins already on different wires is refused");
		drawPins(doc, g[4], "IN_0", g[2], "IN_0");
		CHECK(mostEnds(doc, 0) == 3 && consistent(doc, "after a third part"), "a third part onto a wired pin joins its wire");
		cl_edit_select_none(doc, 0);
		cl_edit_select_gate(doc, 0, g[3]);
		cl_edit_delete(doc, 0);
		dragGate(doc, g[1], 0, -4);
		dragGate(doc, g[0], 0, 4);
		dragGate(doc, g[2], 2, 0);
		CHECK(consistent(doc, "after delete and drags") && reopensWithSameWires(doc), "delete a gate, drag the rest: no crash, nothing dangling");
		cl_document_close(doc);
	}
	{
		// What 0.3.4 saved after that join: AND 4's IN_0 claimed by both wires.
		// It opens with one claim refused (and the wire left with one pin
		// removed), and deleting any gate then dragging the rest is safe.
		// (The wires as 0.3.4 wrote them, gate settings left out.)
		const std::string text = page0(
			gate("AA_TOGGLE", "1", "0", "6") + gate("AA_TOGGLE", "2", "0", "-6") + gate("AA_AND2", "3", "16", "6") +
			gate("AA_AND2", "4", "16", "-6") + gate("AA_AND2", "5", "30", "0") +
			"    (wire (ids \"1\")\n"
			"      (seg \"0\" v (pts 7.5 6 7.5 7) (cross 6 \"2\") (cross 7 \"1\"))\n"
			"      (seg \"1\" h (pts 7.5 7 13 7) (connect \"3\" \"IN_0\") (cross 7.5 \"0\") (cross 13 \"3\"))\n"
			"      (seg \"2\" h (pts 2 6 7.5 6) (connect \"1\" \"OUT_0\") (cross 7.5 \"0\"))\n"
			"      (seg \"3\" v (pts 13 -5 13 7) (connect \"4\" \"IN_0\") (cross 1 \"4\") (cross 7 \"1\"))\n"
			"      (seg \"4\" h (pts 13 1 27 1) (connect \"5\" \"IN_0\") (cross 13 \"3\")))\n"
			"    (wire (ids \"2\")\n"
			"      (seg \"0\" v (pts 7.5 -6 7.5 -5) (cross -6 \"2\") (cross -5 \"1\"))\n"
			"      (seg \"1\" h (pts 7.5 -5 13 -5) (connect \"4\" \"IN_0\") (cross 7.5 \"0\"))\n"
			"      (seg \"2\" h (pts 2 -6 7.5 -6) (connect \"2\" \"OUT_0\") (cross 7.5 \"0\")))\n");
		CLDocument* doc = openText(text);
		CHECK(doc != nullptr && consistent(doc, "after opening") && noticeCount(doc) > 0,
		      "a 0.3.4 file with a pin on two wires opens consistent, with a notice");
		for (long id = 1; doc && id <= 5; id++) {
			CLDocument* d = openText(text);
			cl_edit_select_none(d, 0);
			cl_edit_select_gate(d, 0, id);
			cl_edit_delete(d, 0);
			std::vector<long> rest;
			for (auto& gg : *d->page(0)->getGateList()) rest.push_back((long)gg.first);
			for (long r : rest) dragGate(d, r, 1, 1);
			if (!consistent(d, "after delete and drags")) CHECK(false, "deleting a gate of it, then dragging the rest");
			cl_document_close(d);
		}
		if (doc) cl_document_close(doc);
	}
	{
		// Cmd-V, C while the paste floats, Cmd-Z, a click, then a drag of what
		// C connected to: aborted in guiWire::gateOf on 0.3.4.
		CLDocument* doc = cl_document_new();
		cl_edit_add_gate(doc, 0, "AA_TOGGLE", 0, 0);
		const long sw = newest(doc, 0);
		cl_edit_add_gate(doc, 0, "AA_AND2", 16, 4);
		const long a = newest(doc, 0);
		cl_edit_add_gate(doc, 0, "AA_AND2", 16, -4);
		const long b = newest(doc, 0);
		cl_edit_add_gate(doc, 0, "GA_LED", 40, 20);
		const long led = newest(doc, 0);
		cl_edit_select_none(doc, 0);
		drawPins(doc, sw, "OUT_0", a, "IN_0");
		drawPins(doc, b, "IN_0", sw, "OUT_0");
		cl_edit_select_none(doc, 0);
		cl_edit_select_gate(doc, 0, a);
		const std::string one = cl_edit_copy(doc, 0);
		const char* back = nullptr;
		cl_edit_paste(doc, 0, one.c_str(), 30, 30, false, &back);
		guiGate* p = doc->circuit.getGate(newest(doc, 0));
		float ox = 0, oy = 0, lx = 0, ly = 0;
		p->getHotspotCoords("OUT", ox, oy);
		guiGate* l = doc->circuit.getGate(led);
		l->getHotspotCoords(l->getHotspotList().begin()->first, lx, ly);
		cl_edit_float_begin(doc, 0, 30, 30);
		for (int i = 1; i <= 4; i++) cl_edit_hover(doc, 0, 30 + (lx - ox) * i / 4, 30 + (ly - oy) * i / 4, 0.05);
		const int made = cl_edit_connect_while_moving(doc, 0, 0.05);
		cl_edit_undo(doc);
		cl_edit_press(doc, 0, -30, -30, 0, 0.05);
		cl_edit_release(doc, -30, -30);
		dragGate(doc, led, 3, 3);
		CHECK(made == 1 && consistent(doc, "after Cmd-V, C, Cmd-Z, click, drag") && reopensWithSameWires(doc),
		      "Cmd-V, C, Cmd-Z, a click, then a drag: no crash, nothing dangling");
		cl_document_close(doc);
	}
	if (!fixtures.empty()) {
		// Lab5 (three wires with three or more ends): copy it all, paste, drop.
		CLDocument* doc = openText(readFile(fixtures + "/Lab5.cdl"));
		if (doc == nullptr) { CHECK(false, "Lab5.cdl opens"); return; }
		const int wires = wireCount(doc, 0), conns = connectionCount(doc, 0);
		double l = 0, bt = 0, r = 0, t = 0;
		cl_document_page_bounds(doc, 0, &l, &bt, &r, &t);
		cl_edit_select_all(doc, 0);
		const std::string block = cl_edit_copy(doc, 0);
		CHECK(pasteAndDrop(doc, block, (float)(r + 10), (float)t, 5, -3) && wireCount(doc, 0) == 2 * wires &&
		      connectionCount(doc, 0) == 2 * conns && consistent(doc, "after pasting Lab5"),
		      "Lab5 copied, pasted and dropped: every wire and connection twice");
		CHECK(reopensWithSameWires(doc), "... saves and reopens with every connection");
		cl_document_close(doc);
	}
}

// A file naming a gate type the library doesn't have: the gate is kept and
// saved, and the library (the palette's categories) stays as it was.
static void unknownGateCases() {
	printf("a gate type the library doesn't have\n");
	const int categories = cl_library_category_count();
	CLDocument* doc = cl_document_new();
	cl_edit_add_gate(doc, 0, "AA_AND2", 10, 10);
	std::string text = cl_document_save_text(doc);
	cl_document_close(doc);
	const size_t at = text.find("AA_AND2");
	CHECK(at != std::string::npos, "the saved text names the gate");
	text.replace(at, 7, "ZZ_NOSUCH");
	char err[512] = "";
	doc = cl_document_open_text(text.data(), (long)text.size(), err, sizeof err);
	CHECK(doc != nullptr, "the file opens");
	if (doc) {
		CHECK(cl_library_category_count() == categories, "opening it adds nothing to the library");
		const std::string again = cl_document_save_text(doc);
		CHECK(again.find("ZZ_NOSUCH") != std::string::npos, "the gate is written back out");
		CHECK(cl_library_category_count() == categories, "saving it adds nothing to the library");
		cl_document_close(doc);
	}
}

// libFuzzer on the loader (Core hardening): a damaged wire between a flip-flop's
// output and an LED's input, which sit on one spot, was redrawn from its pins
// on opening, and the redrawn wire reached neither pin. A fresh route of two
// pins on one spot is a single segment of no length, numbered 0;
// removeZeroLengthSegments then looked the wire's head segment up by the id
// its previous shape had (1), which made a default segment at (0, 0) and gave
// it both pins.
static void touchingPinsCases() {
	printf("a wire between two pins on one spot reaches them when redrawn\n");
	const std::string text =
		"<circuit>\n<CurrentPage>0</CurrentPage>\n<page 0>\n<PageViewport>-60,30,0,-10</PageViewport>\n"
		"<gate>\n<ID>49</ID>\n<type>AE_DFF_LOW</type>\n<position>-33.5,5.5</position>\n"
		"<output>\n<ID>OUT_0</ID>7 </output>\n<gparam>angle 0.0</gparam></gate>\n"
		"<gate>\n<ID>64</ID>\n<type>GA_LED</type>\n<position>-29.5,7.5</position>\n"
		"<input>\n<ID>N_in0</ID>7 </input>\n<gparam>angle 0.0</gparam></gate>\n"
		"<wire>\n<ID>7</ID>\n<shape>\n<hsegment>\n<ID>0</ID>\n<points>-30.5,7.5,-30.5,7.5</points>\n"
		"<connection>\n<GID>64</GID>\n<name>N_in0</name></connection>\n"
		"<connection>\n<GID>49</GID>\n<name>OUT_0</name></connection></hsegment></shape></wire></page 0></circuit>\n";
	CLDocument* doc = openText(text);
	guiWire* w = doc ? doc->circuit.getWire(7) : nullptr;
	CHECK(w != nullptr && w->numConnections() == 2 && consistent(doc, "on opening"),
	      "a flip-flop's output wired to an LED's input on the same spot opens");
	if (w == nullptr) { if (doc) cl_document_close(doc); return; }
	float px = 0, py = 0, qx = 0, qy = 0;
	doc->circuit.getGate(49)->getHotspotCoords("OUT_0", px, py);
	doc->circuit.getGate(64)->getHotspotCoords("N_in0", qx, qy);
	CHECK(px == qx && py == qy, "... the two pins are on one spot");

	// A shape numbered from 1 (as a damaged file leaves it): a run to the pins
	// and a branch off it, so it keeps its length and its numbering.
	wireSegment run(GLPoint2f(px - 4, py), GLPoint2f(px, py), false, 1);
	run.connections = w->getConnections();
	run.intersects[px - 4].push_back(2);
	run.calcBBox();
	wireSegment branch(GLPoint2f(px - 4, py), GLPoint2f(px - 4, py + 4), true, 2);
	branch.intersects[py].push_back(1);
	branch.calcBBox();
	std::map<long, wireSegment> shape;
	shape[1] = run;
	shape[2] = branch;
	w->setSegmentMap(shape);
	w->straightenRoute();
	bool reaches = !w->getSegmentMap().empty();
	for (auto& s : w->getSegmentMap())
		for (const wireConnection& c : s.second.connections) {
			float x = 0, y = 0;
			doc->circuit.getGate(c.gid)->getHotspotCoords(c.connection, x, y);
			reaches = reaches && std::fabs(s.second.begin.x - x) < 0.05f && std::fabs(s.second.begin.y - y) < 0.05f;
		}
	CHECK(reaches && consistent(doc, "after straightening"), "straightened, the wire is at its pins, not at (0, 0)");
	CHECK(saveIsStable(doc), "... and saves stably");
	cl_document_close(doc);

	// The fuzzer's own file, cut down: it opens consistent (or is refused).
	if (!fixtures.empty()) {
		CLDocument* fz = openText(readFile(fixtures + "/../../../tests/fixtures/fuzz-touching-pins.cdl"));
		CHECK(fz == nullptr || consistent(fz, "on opening"), "fuzz-touching-pins.cdl opens consistent");
		if (fz) cl_document_close(fz);
	}
}

// libFuzzer on the loader (Core hardening, PR #82's CI): a run whose file
// recorded a crossing with itself (damaged text). Merging trimmed the run's
// ends to its crossings before dropping the bad one, so it kept a tail out to
// where the bad crossing had been, past its last real junction. That tail
// leads nowhere; the next load trimmed it, and Save, Reopen, Save gave a
// different file. Now the run is trimmed to the crossings it keeps.
static void deadCrossingCases() {
	printf("a run is trimmed to the crossings it keeps, not to one it drops\n");
	const std::string text =
		"<circuit>\n<CurrentPage>0</CurrentPage>\n<page 0>\n"
		"<gate>\n<ID>48</ID>\n<type>AE_DFF_LOW</type>\n<position>-33.5,-3.5</position>\n"
		"<input>\n<ID>IN_0</ID>27 </input>\n<gparam>angle 0.0</gparam></gate>\n"
		"<gate>\n<ID>49</ID>\n<type>AE_DFF_LOW</type>\n<position>-33.5,5.5</position>\n"
		"<input>\n<ID>IN_0</ID>27 </input>\n<gparam>angle 0.0</gparam></gate>\n"
		"<wire>\n<ID>27</ID>\n<shape>\n"
		"<vsegment>\n<ID>0</ID>\n<points>-39.5,-20.5,-39.5,14.5</points>\n"
		"<intersection>-39.5 0</intersection>\n<intersection>-1.5 4</intersection>\n<intersection>7.5 5</intersection></vsegment>\n"
		"<hsegment>\n<ID>4</ID>\n<points>-39.5,-1.5,-36.5,-1.5</points>\n"
		"<connection>\n<GID>48</GID>\n<name>IN_0</name></connection>\n<intersection>-39.5 0</intersection></hsegment>\n"
		"<hsegment>\n<ID>5</ID>\n<points>-39.5,7.5,-36.5,7.5</points>\n"
		"<connection>\n<GID>49</GID>\n<name>IN_0</name></connection>\n<intersection>-39.5 0</intersection></hsegment>"
		"</shape></wire></page 0></circuit>\n";
	CLDocument* doc = openText(text);
	guiWire* w = doc ? doc->circuit.getWire(27) : nullptr;
	CHECK(w != nullptr && w->numConnections() == 2 && consistent(doc, "on opening"), "a run crossing itself opens");
	if (w == nullptr) { if (doc) cl_document_close(doc); return; }
	bool trimmed = false;
	for (auto& s : w->getSegmentMap())
		if (s.second.isVertical())
			trimmed = std::fabs(s.second.begin.y - -1.5f) < 0.001f && std::fabs(s.second.end.y - 7.5f) < 0.001f;
	CHECK(trimmed, "... its run ends at its two junctions (-1.5 to 7.5), not at -20.5");
	CHECK(saveIsStable(doc), "... and saves stably");
	cl_document_close(doc);

	// The fuzzer's file, cut down: opens consistent and saves stably.
	if (!fixtures.empty()) {
		CLDocument* fz = openText(readFile(fixtures + "/../../../tests/fixtures/fuzz-dead-crossing.cdl"));
		CHECK(fz != nullptr && consistent(fz, "on opening") && saveIsStable(fz), "fuzz-dead-crossing.cdl opens consistent and saves stably");
		if (fz) cl_document_close(fz);
	}
}

// ---- Formulas a student types ---------------------------------------------------

// Next tier of the 2026-11 review: the formula reader (Build from Formula, the
// truth table's formula check) recursed once per ( or NOT with no limit, and
// each ' made the tree a level deeper, which eval and the tree's destructor
// then walk by recursion. Windows and Linux read the formula on every key
// press, so pasting a long run of "(" or "'" overflowed the stack: the app quit.
static std::string repeated(const std::string& s, int n) {
	std::string out;
	for (int i = 0; i < n; i++) out += s;
	return out;
}

static bool formulaParses(const std::string& text, std::string* error = nullptr) {
	formula::Parsed p;
	std::string e;
	const bool ok = formula::parse(text, p, e);
	if (error) *error = e;
	return ok;
}

static std::vector<int> formulaValues(const std::string& text) {
	formula::Parsed p;
	std::string e;
	if (!formula::parse(text, p, e) || p.functions.empty()) return {};
	return p.functions[0].values;
}

#ifndef _WIN32
// The deepest formula allowed, read on a thread with a small stack (512 KB, a
// secondary thread's size on macOS), so the limit is safe wherever it's read.
static void* readDeepest(void* result) {
	const int n = formula::kMaxNesting - 1;
	*(bool*)result = formulaParses("F = " + repeated("(", n) + "A + B" + repeated(")", n))
		&& formulaParses("F = " + repeated("~", n) + "A");
	return nullptr;
}
#endif

static void formulaCases() {
	printf("formulas nested too deeply are refused, not a crash\n");
	// Formulas a person writes read as before.
	CHECK((formulaValues("F = A'B + AC") == std::vector<int>{ 0, 0, 1, 1, 0, 1, 0, 1 }), "F = A'B + AC reads as before");
	CHECK((formulaValues("F = ((A + B)')'") == std::vector<int>{ 0, 1, 1, 1 }), "F = ((A + B)')' reads as before");
	CHECK((formulaValues("F = NOT NOT A''") == std::vector<int>{ 0, 1 }), "F = NOT NOT A'' reads as before");
	CHECK((formulaValues("S = A xor B xor Cin") == std::vector<int>{ 0, 1, 1, 0, 1, 0, 0, 1 }), "S = A xor B xor Cin reads as before");

	// At the limit: still read.
	const int n = formula::kMaxNesting - 1;
	CHECK(formulaParses("F = " + repeated("(", n) + "A" + repeated(")", n)), "brackets just inside the limit are read");
	CHECK(formulaParses("F = A" + repeated("'", n)), "primes just inside the limit are read");
	CHECK(formulaValues("F = A" + repeated("'", n)) == formulaValues(n % 2 ? "F = A'" : "F = A"), "... and mean what they say");

	// Far past it: a message, not a crash. (Each of these overflowed the stack.)
	std::string error;
	const char* deep = "too many brackets or NOTs";
	CHECK(!formulaParses("F = " + repeated("(", 200000) + "A" + repeated(")", 200000), &error) && error.find(deep) != std::string::npos,
	      "200,000 ( in a row: refused with a message");
	CHECK(!formulaParses("F = " + repeated("(", 200000), &error) && error.find(deep) != std::string::npos,
	      "200,000 ( and no closing ones: refused");
	CHECK(!formulaParses("F = A" + repeated("'", 200000), &error) && error.find(deep) != std::string::npos,
	      "200,000 ' after a name: refused");
	CHECK(!formulaParses("F = " + repeated("~", 200000) + "A", &error) && error.find(deep) != std::string::npos,
	      "200,000 NOTs in front: refused");
	CHECK(!formulaParses("F = " + repeated("NOT ", 50000) + "A", &error) && error.find(deep) != std::string::npos,
	      "50,000 NOT words: refused");
	// Depth from both: brackets inside the limit, each with primes inside it.
	CHECK(!formulaParses("F = " + repeated("(", 40) + "A" + repeated(")''", 40), &error) && error.find(deep) != std::string::npos,
	      "((A)'')'' ... 40 deep, 81 levels of tree: refused");
	CHECK(formulaParses("F = " + repeated("(", 20) + "A" + repeated(")''", 20)), "... 20 deep, 41 levels: read");
	// Many lines, each fine: not counted together.
	std::string lines;
	for (int i = 0; i < 5; i++) lines += "F" + std::to_string(i) + " = " + repeated("(", 50) + "A + B" + repeated(")", 50) + "\n";
	CHECK(formulaParses(lines), "five lines each 50 deep: read");
	// Long but flat: no limit on length.
	CHECK(formulaParses("F = A" + repeated(" + A", 20000)), "a flat formula of 20,000 terms: read");

#ifndef _WIN32
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 512 * 1024);
	pthread_t thread;
	bool deepest = false;
	const bool started = pthread_create(&thread, &attr, readDeepest, &deepest) == 0;
	if (started) pthread_join(thread, nullptr);
	pthread_attr_destroy(&attr);
	CHECK(started && deepest, "the deepest formula allowed reads on a 512 KB stack");
#endif
}

// ---- No C++ exception reaches the app -------------------------------------------

// Next tier of the 2026-11 review: no cl_* function caught exceptions (one
// catch in Document.cpp), so any std::out_of_range, bad_alloc or the like
// unwound into Swift, Win32 or GTK frames: undefined behaviour, in practice
// the app quitting. Every one is now a function-try-block (ApiGuard.h);
// api-guard.py (ctest api_guard_check) checks none is missing. These calls
// stand in for an engine call that throws, one per kind of return value.
struct GuardRect { double x, y; int n; };
static bool throwNow = true;
static int guardedInt() try { if (throwNow) throw std::out_of_range("test"); return 7; } CL_API_CATCH
static bool guardedBool() try { if (throwNow) throw std::bad_alloc(); return true; } CL_API_CATCH
static CLDocument* guardedPointer() try { if (throwNow) throw 42; return reinterpret_cast<CLDocument*>(8); } CL_API_CATCH
static const char* guardedText() try { if (throwNow) throw std::runtime_error("test"); return "text"; } CL_API_CATCH
static char* guardedOwnedText() try { if (throwNow) throw std::runtime_error("test"); static char t[] = "x"; return t; } CL_API_CATCH
static double guardedDouble() try { if (throwNow) throw std::logic_error("test"); return 2.5; } CL_API_CATCH
static GuardRect guardedStruct() try { if (throwNow) throw std::logic_error("test"); return { 1, 2, 3 }; } CL_API_CATCH
static int voidRan = 0;
static void guardedVoid() try { voidRan++; if (throwNow) throw std::logic_error("test"); voidRan++; } CL_API_CATCH_VOID
// Its own failure value (cl_edit_build's -1), and an error buffer's reason (cl_document_export_legacy).
static int guardedMinusOne() try { if (throwNow) throw std::out_of_range("test"); return 3; } CL_API_CATCH_RETURN(-1)
static int guardedWithError(char* error, int errorLen) try {
	if (throwNow) throw std::out_of_range("test");
	return 0;
} CL_API_CATCH_RETURN(cl::apiFailedWithError(error, errorLen))
// A done callback (Classroom's, Sync's) told it failed, once; and one that throws back stays in.
struct DoneSeen { int calls = 0; bool ok = true; std::string message; };
static void noteDone(void* ctx, bool ok, const char* message) {
	auto* d = static_cast<DoneSeen*>(ctx);
	d->calls++;
	d->ok = ok;
	d->message = message ? message : "(null)";
}
static void guardedDone(void (*done)(void*, bool, const char*), void* ctx) try {
	if (throwNow) throw std::bad_alloc();
	if (done) done(ctx, true, "");
} CL_API_CATCH_DONE(if (done) done(ctx, false, cl::kApiFailedMessage))
static void throwingDone(void*, bool, const char*) { throw std::runtime_error("from the callback"); }

static void apiGuardCases() {
	printf("a C++ exception stops at the C API\n");
	// Everything before this ran hostile files, pastes and edits through the
	// real C API: none of it may have needed the guard.
	CHECK(cl_api_errors_caught() == 0, "no real call in core_check stopped on an exception");
	const long before = cl_api_errors_caught();
	throwNow = true;
	const GuardRect r = guardedStruct();
	const char* text = guardedText();
	CHECK(guardedInt() == 0 && !guardedBool() && guardedPointer() == nullptr && guardedOwnedText() == nullptr
	      && guardedDouble() == 0.0 && r.x == 0 && r.y == 0 && r.n == 0 && text != nullptr && text[0] == 0,
	      "a call that throws returns 0, false, NULL, an empty struct, or \"\" for text");
	guardedVoid();
	CHECK(voidRan == 1, "a void call that throws stops there, and returns");
	CHECK(guardedMinusOne() == -1, "CL_API_CATCH_RETURN(-1): a call whose failure is -1 returns -1, not 0");
	char why[64] = "unchanged";
	CHECK(guardedWithError(why, (int)sizeof why) == -1 && std::strcmp(why, cl::kApiFailedMessage) == 0 && guardedWithError(nullptr, 0) == -1,
	      "... and with an error buffer, the reason in it");
	DoneSeen seen;
	guardedDone(noteDone, &seen);
	CHECK(seen.calls == 1 && !seen.ok && seen.message == cl::kApiFailedMessage,
	      ("CL_API_CATCH_DONE: a call with a done callback that throws calls it once, as failed (" + seen.message + ")").c_str());
	guardedDone(throwingDone, nullptr);
	guardedDone(nullptr, nullptr);
	CHECK(true, "... and a callback that throws back, or none, doesn't leave the call");
	CHECK(cl_api_errors_caught() == before + 14, "... and each is counted (cl_api_errors_caught)");
	throwNow = false;
	CHECK(guardedInt() == 7 && guardedBool() && std::strcmp(guardedText(), "text") == 0 && guardedDouble() == 2.5
	      && guardedStruct().n == 3 && guardedMinusOne() == 3 && guardedWithError(why, (int)sizeof why) == 0,
	      "calls that don't throw return what they return");
	seen = DoneSeen();
	guardedDone(noteDone, &seen);
	CHECK(seen.calls == 1 && seen.ok, "... a done callback is called once, by the call itself");
	CHECK(cl_api_errors_caught() == before + 14, "... and aren't counted");
}

int main(int argc, char** argv) {
	if (argc < 2 || !cl_library_load(argv[1])) { fprintf(stderr, "usage: core_check gatedefs [fixtures-dir]\n"); return 2; }
	if (argc > 2) fixtures = argv[2];
	cl_set_settle_on_open(true);

	textRoundTrip();
	hostileFiles();
	hostileClipboard();
	simulationEdges();
	wireCases();
	smallerCases();
	if (!fixtures.empty()) dragCases();
	if (!fixtures.empty()) straightenCases();
	pasteDeleteUndoCases();
	junctionCases();
	jogCases();
	tidyPreviewCases();
	keypadCases();
	multiWireCases();
	unknownGateCases();
	touchingPinsCases();
	deadCrossingCases();
	formulaCases();
	apiGuardCases();

	printf(fails ? "%d FAILED\n" : "all passed\n", fails);
	return fails ? 1 : 0;
}
