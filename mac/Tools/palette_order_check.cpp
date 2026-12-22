// Headless check of the side panel's order (CedarCore.h, the gate library):
// each sort keeps every gate of a category exactly once, Default is the
// library's order, Name is A to Z with numbers in number order, Inputs is
// fewest first with ties in the library's order, and a saved category order
// puts its titles first and the rest after, ignoring names it doesn't know.
//   palette_order_check <cl_gatedefs.xml>
#include "CedarCore.h"
#include <cstdio>
#include <set>
#include <string>
#include <vector>

static int fails = 0;
#define CHECK(c, what) do { if (c) printf("  ok   %s\n", what); else { printf("  FAIL %s\n", what); fails++; } } while (0)

static std::vector<int> gateOrder(int category, int sort) {
	std::vector<int> out(256, -1);
	const int n = cl_library_gate_order(category, sort, out.data(), (int)out.size());
	out.resize(n);
	return out;
}
static std::vector<int> categoryOrder(const char* saved) {
	std::vector<int> out(64, -1);
	const int n = cl_library_category_order(saved, out.data(), (int)out.size());
	out.resize(n);
	return out;
}
static int categoryNamed(const std::string& title) {
	for (int c = 0; c < cl_library_category_count(); c++)
		if (title == cl_library_category_title(c)) return c;
	return -1;
}
static std::string caption(int category, int gate) { return cl_library_gate_caption(cl_library_gate(category, gate)); }
static std::vector<std::string> captions(int category, const std::vector<int>& order) {
	std::vector<std::string> out;
	for (int g : order) out.push_back(caption(category, g));
	return out;
}
static bool isPermutation(const std::vector<int>& v, int n) {
	if ((int)v.size() != n) return false;
	std::set<int> s(v.begin(), v.end());
	return (int)s.size() == n && (n == 0 || (*s.begin() == 0 && *s.rbegin() == n - 1));
}

int main(int argc, char** argv) {
	if (argc < 2 || !cl_library_load(argv[1])) { fprintf(stderr, "usage: palette_order_check <cl_gatedefs.xml>\n"); return 2; }
	const int categories = cl_library_category_count();
	CHECK(categories >= 10, "the library has its categories");

	printf("Titles\n");
	CHECK(categoryNamed("Basic Gates") == 0, "\"1  - Basic Gates\" is Basic Gates, first");
	CHECK(categoryNamed("Chips") == categories - 1, "Chips (10) is last");

	printf("Every sort keeps every gate once\n");
	bool all = true, sameDefault = true, nameSorted = true, inputsSorted = true;
	for (int c = 0; c < categories; c++) {
		const int n = cl_library_gate_count(c);
		for (int sort = 0; sort < 4; sort++)
			if (!isPermutation(gateOrder(c, sort), n)) all = false;
		const std::vector<int> d = gateOrder(c, CL_PALETTE_SORT_DEFAULT);
		for (int i = 0; i < n; i++)
			if (d[i] != i) sameDefault = false;
		const std::vector<int> byName = gateOrder(c, CL_PALETTE_SORT_NAME);
		for (int i = 1; i < n; i++)
			if (cl_library_compare_names(caption(c, byName[i - 1]).c_str(), caption(c, byName[i]).c_str()) > 0) nameSorted = false;
		const std::vector<int> byInputs = gateOrder(c, CL_PALETTE_SORT_INPUTS);
		for (int i = 1; i < n; i++) {
			const int a = cl_library_gate_inputs(cl_library_gate(c, byInputs[i - 1]));
			const int b = cl_library_gate_inputs(cl_library_gate(c, byInputs[i]));
			if (a > b || (a == b && byInputs[i - 1] > byInputs[i])) inputsSorted = false;
		}
	}
	CHECK(all, "Default, Name, Inputs (and an unknown sort) each list every gate exactly once");
	CHECK(sameDefault, "Default is the library's order, as before");
	CHECK(nameSorted, "Name is in order in every category");
	CHECK(inputsSorted, "Inputs is fewest first, ties in the library's order");
	CHECK(gateOrder(-1, 0).empty() && gateOrder(categories, 1).empty(), "no such category: nothing");
	{
		int one = -1;
		const int n = cl_library_gate_order(0, CL_PALETTE_SORT_NAME, &one, 1);
		CHECK(n == cl_library_gate_count(0) && one >= 0, "a small buffer gets the first, and the count is whole");
	}

	printf("Names\n");
	CHECK(cl_library_compare_names("2-input AND", "12-input AND") < 0, "2 before 12");
	CHECK(cl_library_compare_names("4x4 RAM", "12x16 RAM") < 0, "4x4 RAM before 12x16 RAM");
	CHECK(cl_library_compare_names("and", "AND") == 0 && cl_library_compare_names("Adder", "and") < 0, "case is ignored");
	CHECK(cl_library_compare_names("LED", "LED Display") < 0, "shorter first");
	CHECK(cl_library_compare_names("x02", "x2") == 0 && cl_library_compare_names(nullptr, "") == 0, "leading zeros, NULL");
	{
		const int basic = categoryNamed("Basic Gates");
		const std::vector<std::string> n = captions(basic, gateOrder(basic, CL_PALETTE_SORT_NAME));
		CHECK(n.size() == 30 && n[0] == "2-input AND" && n[1] == "2-input NAND" && n[29] == "8-input OR",
		      "Basic Gates by name: 2-input AND, 2-input NAND ... 8-input OR");
		const std::vector<std::string> i = captions(basic, gateOrder(basic, CL_PALETTE_SORT_INPUTS));
		CHECK(i.size() == 30 && i[0] == "2-input AND" && i[1] == "2-input OR" && i[8] == "3-input AND" && i[24] == "8-input AND",
		      "Basic Gates by inputs: the 2-input family, then 3, 4 and 8");
		const int mux = categoryNamed("MUX and Decoder");
		const std::vector<std::string> m = captions(mux, gateOrder(mux, CL_PALETTE_SORT_INPUTS));
		CHECK(!m.empty() && m.front() == "2x1 Mux", "MUX and Decoder by inputs starts with 2x1 Mux");
		const int ram = categoryNamed("RAM and ROM");
		const std::vector<std::string> r = captions(ram, gateOrder(ram, CL_PALETTE_SORT_NAME));
		CHECK(r.size() == 8 && r[0] == "4x4 RAM" && r[1] == "4x4 ROM" && r[7] == "16x16 ROM", "RAM and ROM by name: 4x4 first, 16x16 last");
		CHECK(cl_library_gate_inputs("AA_AND2") == 2 && cl_library_gate_inputs("DA_AND8") == 8 && cl_library_gate_inputs("AA_TOGGLE") == 0,
		      "input pins: AND2 2, AND8 8, toggle 0");
		CHECK(cl_library_gate_inputs("NO_SUCH_GATE") == 0 && cl_library_gate_inputs(nullptr) == 0, "unknown gate: 0");
	}

	printf("Category order\n");
	std::vector<int> library;
	for (int c = 0; c < categories; c++) library.push_back(c);
	CHECK(categoryOrder(nullptr) == library && categoryOrder("") == library, "nothing saved: the library's order");
	{
		const std::vector<int> o = categoryOrder("Flip Flops\nBasic Gates\n");
		CHECK(isPermutation(o, categories), "every category once");
		CHECK(o.size() > 2 && o[0] == categoryNamed("Flip Flops") && o[1] == categoryNamed("Basic Gates"), "saved ones first, in their order");
		bool rest = true;
		int last = -1;
		for (size_t k = 2; k < o.size(); k++) {
			if (o[k] < last) rest = false;
			last = o[k];
		}
		CHECK(rest, "the rest in the library's order");
	}
	{
		const std::vector<int> o = categoryOrder("Gone Category\nChips\r\nChips\n\nText");
		CHECK(isPermutation(o, categories) && o[0] == categoryNamed("Chips") && o[1] == categoryNamed("Text"),
		      "unknown, repeated and blank lines are skipped; Windows line ends work");
	}
	{
		// A whole order written back reads back the same.
		std::string saved;
		std::vector<int> want;
		for (int c = categories - 1; c >= 0; c--) {
			saved += std::string(cl_library_category_title(c)) + "\n";
			want.push_back(c);
		}
		CHECK(categoryOrder(saved.c_str()) == want, "a reversed order reads back reversed");
	}

	printf(fails ? "palette order check: %d FAILED\n" : "palette order check: all passed\n", fails);
	return fails ? 1 : 0;
}
