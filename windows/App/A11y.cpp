// Accessibility for what's drawn (see A11y.h).

#include "A11y.h"
#include "Actions.h"
#include "Chrome.h"
#include "CommandSearch.h"
#include "Commands.h"
#include "Dialogs.h"
#include "Palette.h"
#include "Window.h"

#include <commctrl.h>

#include <algorithm>
#include <cctype>

namespace a11y {

namespace {

// Windows' annotation service and the properties it carries (oleacc.h's
// values, spelled out here so no header has to define them for us).
const CLSID kAccPropServices = { 0xb5f8350b, 0x0548, 0x48b1, { 0xa6, 0xee, 0x88, 0xbd, 0x00, 0xb4, 0xa5, 0xe7 } };
const IID kIAccPropServices = { 0x6e26e776, 0x04f0, 0x495d, { 0x80, 0xe4, 0x33, 0x30, 0x35, 0x2e, 0x31, 0x69 } };
const GUID kName = { 0x608d3df8, 0x8128, 0x4aa7, { 0xa4, 0x28, 0xf5, 0x5e, 0x49, 0x26, 0x72, 0x91 } };
const GUID kValue = { 0x123fe443, 0x211a, 0x4615, { 0x95, 0x27, 0xc4, 0x5a, 0x7e, 0x93, 0x71, 0x7a } };
const GUID kDescription = { 0x4d48dfe4, 0xbd3f, 0x491f, { 0xa6, 0x48, 0x49, 0x2d, 0x6f, 0x20, 0xc5, 0x88 } };
const GUID kRole = { 0xcb905ff2, 0x7bd1, 0x4c05, { 0xb3, 0xc8, 0xe6, 0xc2, 0x41, 0x36, 0x4d, 0x70 } };
const GUID kState = { 0xa8d4d5b0, 0x0a21, 0x42d0, { 0xa5, 0xc0, 0x51, 0x4e, 0x98, 0x4f, 0x45, 0x7b } };

IAccPropServices* services() {
	static IAccPropServices* s = [] {
		IAccPropServices* made = nullptr;
		if (FAILED(CoCreateInstance(kAccPropServices, nullptr, CLSCTX_INPROC_SERVER, kIAccPropServices, (void**)&made))) made = nullptr;
		return made;
	}();
	return s;
}

// What's put on a window stays with the annotation service, kept by its
// handle, after the window is gone: a dialog opened again and again would
// add more each time, and a new window given the same handle would be read
// with the old one's name. So it's all cleared as the window goes (its last
// message, WM_NCDESTROY).
int g_cleared = 0;
const UINT_PTR kClearId = 0xA11C;
LRESULT CALLBACK clearOnDestroy(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
	if (msg == WM_NCDESTROY) {
		if (IAccPropServices* s = services()) {
			const MSAAPROPID all[] = { kName, kValue, kDescription, kRole, kState };
			s->ClearHwndProps(h, OBJID_CLIENT, CHILDID_SELF, all, (int)(sizeof all / sizeof all[0]));
			g_cleared++;
		}
		RemoveWindowSubclass(h, clearOnDestroy, id);
	}
	return DefSubclassProc(h, msg, wp, lp);
}
// (Once per window: the same subclass again just replaces itself.)
void clearWhenDestroyed(HWND hwnd) { SetWindowSubclass(hwnd, clearOnDestroy, kClearId, 0); }

void setString(HWND hwnd, const GUID& prop, const std::string& text) {
	IAccPropServices* s = services();
	if (s == nullptr || hwnd == nullptr) return;
	if (text.empty()) {
		s->ClearHwndProps(hwnd, OBJID_CLIENT, CHILDID_SELF, &prop, 1);
	} else if (SUCCEEDED(s->SetHwndPropStr(hwnd, OBJID_CLIENT, CHILDID_SELF, prop, W(text).c_str()))) {
		clearWhenDestroyed(hwnd);
	}
}

// UI Automation's notification (Windows 10 1709 and later), looked up as
// it's needed: an older Windows just doesn't say it.
using HostProvider = HRESULT(WINAPI*)(HWND, IUnknown**);
using RaiseNotification = HRESULT(WINAPI*)(IUnknown*, int kind, int processing, BSTR text, BSTR activity);

std::string g_last;

}  // namespace

void setName(HWND hwnd, const std::string& name) { setString(hwnd, kName, name); }
void setValue(HWND hwnd, const std::string& value) { setString(hwnd, kValue, value); }
void setDescription(HWND hwnd, const std::string& text) { setString(hwnd, kDescription, text); }

namespace {
void setNumber(HWND hwnd, const GUID& prop, DWORD n) {
	IAccPropServices* s = services();
	if (s == nullptr || hwnd == nullptr) return;
	VARIANT v;
	VariantInit(&v);
	v.vt = VT_I4;
	v.lVal = (LONG)n;
	if (SUCCEEDED(s->SetHwndProp(hwnd, OBJID_CLIENT, CHILDID_SELF, prop, v))) clearWhenDestroyed(hwnd);
}
}  // namespace

void setRole(HWND hwnd, DWORD role) { setNumber(hwnd, kRole, role); }
void setState(HWND hwnd, DWORD state) { setNumber(hwnd, kState, state); }

void changed(HWND hwnd) {
	if (hwnd == nullptr) return;
	NotifyWinEvent(EVENT_OBJECT_NAMECHANGE, hwnd, OBJID_CLIENT, CHILDID_SELF);
	NotifyWinEvent(EVENT_OBJECT_VALUECHANGE, hwnd, OBJID_CLIENT, CHILDID_SELF);
}

void announce(HWND hwnd, const std::string& text) {
	g_last = text;
	if (hwnd == nullptr || text.empty()) return;
	static HMODULE uia = LoadLibraryExW(L"uiautomationcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	static const HostProvider host = uia ? (HostProvider)(void*)GetProcAddress(uia, "UiaHostProviderFromHwnd") : nullptr;
	static const RaiseNotification raise = uia ? (RaiseNotification)(void*)GetProcAddress(uia, "UiaRaiseNotificationEvent") : nullptr;
	if (host == nullptr || raise == nullptr) return;
	IUnknown* provider = nullptr;
	if (FAILED(host(hwnd, &provider)) || provider == nullptr) return;
	BSTR said = SysAllocString(W(text).c_str());
	BSTR activity = SysAllocString(L"CedarLogic");
	// NotificationKind_Other, NotificationProcessing_MostRecent.
	raise(provider, 4, 3, said, activity);
	SysFreeString(said);
	SysFreeString(activity);
	provider->Release();
}

const std::string& lastAnnouncement() { return g_last; }

int clearedOnDestroy() { return g_cleared; }

Read read(HWND hwnd) {
	Read r;
	IAccessible* acc = nullptr;
	if (hwnd == nullptr || FAILED(AccessibleObjectFromWindow(hwnd, (DWORD)OBJID_CLIENT, IID_IAccessible, (void**)&acc)) || acc == nullptr) return r;
	VARIANT self;
	VariantInit(&self);
	self.vt = VT_I4;
	self.lVal = CHILDID_SELF;
	auto text = [](HRESULT hr, BSTR b) {
		std::string s = SUCCEEDED(hr) && b ? U(b) : std::string();
		if (b) SysFreeString(b);
		return s;
	};
	BSTR b = nullptr;
	HRESULT hr = acc->get_accName(self, &b);
	r.name = text(hr, b);
	b = nullptr;
	hr = acc->get_accValue(self, &b);
	r.value = text(hr, b);
	b = nullptr;
	hr = acc->get_accDescription(self, &b);
	r.description = text(hr, b);
	VARIANT role;
	VariantInit(&role);
	if (SUCCEEDED(acc->get_accRole(self, &role)) && role.vt == VT_I4) r.role = role.lVal;
	VARIANT state;
	VariantInit(&state);
	if (SUCCEEDED(acc->get_accState(self, &state)) && state.vt == VT_I4) r.state = state.lVal;
	acc->Release();
	r.ok = true;
	return r;
}

// ---- --a11y-check -------------------------------------------------------------------

namespace {

std::function<void(const std::string&)> g_out;
std::function<void(int)> g_finish;
int g_step = 0, g_failures = 0, g_passes = 0;
long g_gate = -1;
HWND g_dialog = nullptr;
bool g_actionsWere = false;

void check(bool ok, const std::string& what) {
	g_out(strf("%s a11y: %s\n", ok ? "PASS" : "FAIL", what.c_str()));
	(ok ? g_passes : g_failures)++;
}

bool startsWith(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }
bool has(const std::string& s, const std::string& p) { return s.find(p) != std::string::npos; }

// The new text's contrast, from the colours it's drawn in, in both themes
// with every accent: 4.5:1 at least (WCAG AA for normal text).
void contrastChecks() {
	const Prefs was = prefs();
	double note = 99, link = 99, search = 99, searchChosen = 99, keys = 99, keysChosen = 99;
	for (int dark = 0; dark < 2; dark++)
		for (int a = 0; a < 7; a++) {
			prefs().dark = dark != 0;
			prefs().accent = a;
			const Chrome c = chrome();
			// The NAND only note (Palette.cpp's PartsNote): its body, title and Show All Parts.
			const D2D1_COLOR_F tint = Chrome::over(withAlpha(c.accent(), c.dark ? 0.16f : 0.09f), c.panel());
			note = std::min({ note, Chrome::contrast(Chrome::over(withAlpha(c.barInk(), 0.76f), tint), tint), Chrome::contrast(c.barInk(), tint) });
			link = std::min(link, Chrome::contrast(c.accentText(tint), tint));
			// The command search's dimmer text (CommandSearch.cpp: kSecondary), and on the chosen row.
			const D2D1_COLOR_F paper = c.dark ? rgb255(32, 35, 41) : rgb255(250, 250, 252);
			const D2D1_COLOR_F ink = c.dark ? rgb255(226, 230, 238) : rgb255(30, 33, 40);
			const D2D1_COLOR_F chosen = Chrome::over(withAlpha(c.accent(), c.dark ? 0.26f : 0.15f), paper);
			search = std::min(search, Chrome::contrast(Chrome::over(withAlpha(ink, 0.7f), paper), paper));
			searchChosen = std::min(searchChosen, Chrome::contrast(Chrome::over(withAlpha(ink, 0.85f), chosen), chosen));
			// Settings' Categories: Shift+1... on the field, and on the chosen row.
			const FormLook look = formLook();
			const D2D1_COLOR_F row = Chrome::over(withAlpha(c.accent(), 0.22f), look.field);
			keys = std::min(keys, Chrome::contrast(Chrome::over(withAlpha(look.ink, 0.7f), look.field), look.field));
			keysChosen = std::min(keysChosen, Chrome::contrast(Chrome::over(withAlpha(look.ink, 0.85f), row), row));
		}
	prefs() = was;
	check(note >= 4.5 && link >= 4.5, strf("contrast: the NAND only note's text %.2f:1 and Show All Parts %.2f:1 at worst", note, link));
	check(search >= 4.5 && searchChosen >= 4.5, strf("contrast: the command search's dimmer text %.2f:1, on the chosen row %.2f:1 at worst", search, searchChosen));
	check(keys >= 4.5 && keysChosen >= 4.5, strf("contrast: Settings' Categories' Shift+1... %.2f:1, on the chosen row %.2f:1 at worst", keys, keysChosen));
}

void noteChecks(CircuitWindow* w) {
	GatePalette* pal = w->paletteWidget();
	if (pal == nullptr) { check(false, "the side panel"); return; }
	const int was = prefs().paletteParts;
	sidepanel::setParts(CL_PALETTE_PARTS_NAND);
	const Read r = read(pal->noteWidget());
	check(r.ok && r.role == ROLE_SYSTEM_LINK && r.name == "Show All Parts" && startsWith(r.description, "NAND only is on. Build other gates"),
	      "the NAND only note reads as a link, Show All Parts, described by the note (" + r.name + strf(", role %ld: ", r.role) + r.description + ")");
	sidepanel::setParts(CL_PALETTE_PARTS_NOR);
	const Read nor = read(pal->noteWidget());
	check(startsWith(nor.description, "NOR only is on"), "  and NOR only's says so (" + nor.description + ")");
	sidepanel::setParts(was);
}

void type(HWND edit, const std::string& text, bool replace) {
	if (replace) PostMessageW(edit, EM_SETSEL, 0, -1);
	for (wchar_t c : W(text)) PostMessageW(edit, WM_CHAR, c, 1);
}

HWND searchEdit() { return cmdsearch::window() ? FindWindowExW(cmdsearch::window(), nullptr, L"EDIT", nullptr) : nullptr; }

BOOL CALLBACK findDialog(HWND h, LPARAM) {
	wchar_t cls[16] = L"";
	GetClassNameW(h, cls, 15);
	if (wcscmp(cls, L"#32770") == 0 && IsWindowVisible(h)) { g_dialog = h; return FALSE; }
	return TRUE;
}
HWND openDialog() {
	g_dialog = nullptr;
	EnumThreadWindows(GetCurrentThreadId(), findDialog, 0);
	return g_dialog;
}

// A control in `dialog` whose accessible name starts with `name`.
struct Found { std::string name; HWND hwnd = nullptr; };
BOOL CALLBACK findNamed(HWND h, LPARAM lp) {
	Found* f = reinterpret_cast<Found*>(lp);
	if (startsWith(read(h).name, f->name)) { f->hwnd = h; return FALSE; }
	return TRUE;
}
HWND named(HWND dialog, const std::string& name) {
	Found f;
	f.name = name;
	EnumChildWindows(dialog, findNamed, (LPARAM)&f);
	return f.hwnd;
}
// A button by its text.
HWND button(HWND dialog, const wchar_t* text) {
	for (HWND h = FindWindowExW(dialog, nullptr, L"BUTTON", nullptr); h; h = FindWindowExW(dialog, h, L"BUTTON", nullptr)) {
		wchar_t t[64] = L"";
		GetWindowTextW(h, t, 63);
		if (wcscmp(t, text) == 0) return h;
	}
	return nullptr;
}
void key(HWND h, UINT vk) { SendMessageW(h, WM_KEYDOWN, vk, 1); }
void click(HWND dialog, HWND b) { SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(b), BN_CLICKED), (LPARAM)b); }

void colorRowChecks(CircuitWindow* w) {
	const HWND d = openDialog();
	const HWND row = d ? named(d, "Colour: ") : nullptr;   // (not its label, "Colour")
	const Read r = read(row);
	check(row && r.role == ROLE_SYSTEM_LIST && startsWith(r.name, "Colour: ") && (GetWindowLongPtrW(row, GWL_STYLE) & WS_TABSTOP),
	      "a gate's Colour row: a list Tab reaches, named with its colour (" + r.name + ")");
	if (!row) { if (d) PostMessageW(d, WM_COMMAND, IDCANCEL, 0); return; }
	const int n = cl_part_color_count();
	const std::string first = cl_part_color(0, nullptr, nullptr, nullptr), fifth = cl_part_color(4, nullptr, nullptr, nullptr);
	SetFocus(row);
	key(row, VK_HOME);
	// (", current" between when the AND gate found already has that colour.)
	auto firstOne = [&first](const std::string& v) { return startsWith(v, first + ", 1 of ") || startsWith(v, first + ", current, 1 of "); };
	check(firstOne(read(row).value) && firstOne(lastAnnouncement()),
	      "  Home: the first colour, said and its value (" + read(row).value + ")");
	for (int i = 0; i < 4; i++) key(row, VK_RIGHT);
	check(startsWith(read(row).value, fifth + ", 5 of"), "  Right four times: " + read(row).value);
	key(row, VK_SPACE);
	double cr = 0, cg = 0, cb = 0;
	const bool own = cl_gate_color(w->document(), g_gate, &cr, &cg, &cb);
	check(own && read(row).name == "Colour: " + fifth && lastAnnouncement() == "Colour: " + fifth && has(read(row).value, "current"),
	      "  Space applies it: " + read(row).name + " (said: " + lastAnnouncement() + ")");
	// Circuit > Colour: each colour its name, the one it has ticked (what MSAA reads).
	const std::vector<cmdsearch::Entry> all = cmdsearch::collect(w);
	int ticked = 0;
	bool named5 = false, untickedDefault = false;
	for (const cmdsearch::Entry& e : all) {
		if (e.command >= CMD_PART_COLOR && e.command <= CMD_PART_COLOR_LAST && e.checked) ticked++;
		if (e.command == CMD_PART_COLOR + 4) named5 = e.title == fifth && e.checked;
		if (e.command == CMD_PART_COLOR_DEFAULT) untickedDefault = !e.checked && e.title == "Default";
	}
	check(named5 && untickedDefault && ticked == 1, "Circuit > Colour's items: named (" + fifth + "), the part's ticked, the rest not");
	key(row, VK_END);
	check(startsWith(read(row).value, strf("Custom\u2026, %d of %d", n + 2, n + 2)), "  End: Custom\u2026 (" + read(row).value + ")");
	key(row, VK_LEFT);
	key(row, VK_SPACE);
	check(!cl_gate_color(w->document(), g_gate, &cr, &cg, &cb) && read(row).name == "Colour: Default",
	      "  Left, Space: Default (" + read(row).name + ")");
	const UINT code = (UINT)SendMessageW(row, WM_GETDLGCODE, 0, 0);
	check((code & DLGC_WANTARROWS) && !(code & DLGC_WANTALLKEYS) && !(code & DLGC_WANTTAB), "  Tab and Escape still leave it (it takes only the arrows and Space)");
	PostMessageW(d, WM_COMMAND, IDCANCEL, 0);
}

// A name a screen reader can say: some letters (not "", "+" or "\u2212").
bool sayable(const std::string& name) {
	for (char c : name) if (isalpha((unsigned char)c)) return true;
	return false;
}

// Every control Tab reaches on every Settings page has a name (the older
// rows' as well as the newer), the toggles read as check boxes, ticked as
// they are, and a slider has its number.
void settingsNameChecks(Form* f) {
	struct Seen { std::vector<HWND> list; };
	for (int pg = 0; pg < (int)f->pages.size(); pg++) {
		f->showPage(pg);
		Seen seen;
		EnumChildWindows(f->dialog, [](HWND h, LPARAM lp) -> BOOL {
			if (IsWindowVisible(h) && (GetWindowLongPtrW(h, GWL_STYLE) & WS_TABSTOP)) reinterpret_cast<Seen*>(lp)->list.push_back(h);
			return TRUE;
		}, (LPARAM)&seen);
		std::string unnamed;
		for (HWND h : seen.list) {
			const Read r = read(h);
			if (sayable(r.name)) continue;
			wchar_t cls[32] = L"", text[64] = L"";
			GetClassNameW(h, cls, 31);
			GetWindowTextW(h, text, 63);
			unnamed += (unnamed.empty() ? "" : "; ") + U(cls) + " \"" + U(text) + "\" (\"" + r.name + "\")";
		}
		check(!seen.list.empty() && unnamed.empty(),
		      strf("Settings > %s: all %d controls Tab reaches are named", f->pages[(size_t)pg].c_str(), (int)seen.list.size()) +
		          (unnamed.empty() ? "" : " (not: " + unnamed + ")"));
	}
	// Some of the older rows by what they're called, as a screen reader has them.
	auto field = [f](FormField::Kind kind, const std::string& label) {
		for (size_t i = 0; i < f->fields.size(); i++) {
			const FormField& x = f->fields[i];
			if (x.kind == kind && (x.label == label || x.side == label)) return (int)i;
		}
		return -1;
	};
	const int quit = field(FormField::Check, "Ask before quitting");
	if (quit < 0) { check(false, "Settings' Ask before quitting"); return; }
	f->showPage(f->fields[(size_t)quit].page);
	const HWND q = f->fields[(size_t)quit].hwnd;
	const bool was = f->checked(quit);
	const Read on1 = read(q);
	f->setChecked(quit, !was);
	const Read on2 = read(q);
	f->setChecked(quit, was);
	check(on1.name == "Ask before quitting" && on1.role == ROLE_SYSTEM_CHECKBUTTON && ((on1.state & STATE_SYSTEM_CHECKED) != 0) == was &&
	          ((on2.state & STATE_SYSTEM_CHECKED) != 0) == !was,
	      strf("a toggle (Ask before quitting): a check box by its words, ticked as it is (role %ld, state %lx then %lx)", on1.role, on1.state, on2.state));
	const int tabs = field(FormField::Choice, "Tabs:");
	if (tabs >= 0) {
		f->showPage(f->fields[(size_t)tabs].page);
		const Read r = read(f->fields[(size_t)tabs].hwnd);
		check(r.name == "Tabs" && r.role == ROLE_SYSTEM_COMBOBOX, "a dropdown by its row's label: Tabs (" + r.name + strf(", role %ld)", r.role));
	} else {
		check(false, "Settings' Tabs");
	}
	const int size = field(FormField::Slider, "Gate size:");
	if (size >= 0) {
		const Read r = read(f->fields[(size_t)size].hwnd);
		check(r.name == "Gate size" && r.role == ROLE_SYSTEM_SLIDER && r.value == strf("%.0f", f->number(size)),
		      "a slider by its row's label with its number: Gate size (" + r.name + ", " + r.value + ")");
	} else {
		check(false, "Settings' Gate size");
	}
	const int colour = field(FormField::Picture, "App colour:");
	if (colour >= 0) {
		const Read r = read(f->fields[(size_t)colour].hwnd);
		check(r.name == "App colour" && r.role == ROLE_SYSTEM_LIST && has(r.value, " of 7"), "App colour: a list, the colour its value (" + r.value + ")");
	} else {
		check(false, "Settings' App colour");
	}
}

// Settings > Actions' list: the chosen row and whether it's ticked as its
// value, said as the keyboard chooses, ticks and moves.
void actionsChecks(Form* f) {
	int page = -1;
	for (int i = 0; i < (int)f->pages.size(); i++)
		if (f->pages[(size_t)i] == "Actions") page = i;
	if (page >= 0) f->showPage(page);
	const HWND list = named(f->dialog, "Actions on the panel");
	const std::vector<std::string> ids = actions::listed();
	if (!list || ids.size() < 3) { check(false, "Settings' Actions list"); return; }
	const int n = (int)ids.size();
	auto row = [n](const std::string& id, bool ticked, int at) {
		const actions::Def* d = actions::find(id);
		return strf("%s, %s, %d of %d", d ? d->title : "?", ticked ? "ticked" : "not ticked", at, n);
	};
	SetFocus(list);
	key(list, VK_HOME);
	const std::string first = row(ids[0], actions::shown(ids[0]), 1);
	check(read(list).value == first && lastAnnouncement() == first,
	      "Settings' Actions: a row's name and tick as the list's value (" + read(list).value + ")");
	key(list, VK_DOWN);
	const bool was = actions::shown(ids[1]);
	check(read(list).value == row(ids[1], was, 2) && lastAnnouncement() == row(ids[1], was, 2),
	      "  Down chooses the next action, said (" + lastAnnouncement() + ")");
	key(list, VK_SPACE);
	const bool flipped = actions::shown(ids[1]) == !was && read(list).value == row(ids[1], !was, 2) && lastAnnouncement() == row(ids[1], !was, 2);
	const std::string said = lastAnnouncement();
	key(list, VK_SPACE);
	check(flipped && read(list).value == row(ids[1], was, 2), "  Space ticks or unticks it, said (" + said + ", then " + lastAnnouncement() + ")");
	// (Ctrl held, as GetKeyState has it for this thread.)
	BYTE keys[256] = {}, held[256] = {};
	GetKeyboardState(keys);
	memcpy(held, keys, sizeof held);
	held[VK_CONTROL] |= 0x80;
	SetKeyboardState(held);
	key(list, VK_DOWN);
	const std::string moved = strf("%s moved to 3 of %d", actions::find(ids[1])->title, n);
	const bool down = actions::listed()[2] == ids[1] && read(list).value == row(ids[1], was, 3) && lastAnnouncement() == moved;
	const std::string saidMove = lastAnnouncement();
	key(list, VK_UP);
	SetKeyboardState(keys);
	check(down && actions::listed()[1] == ids[1], "  Ctrl+Down moves it, said (" + saidMove + ")");
}

void categoryChecks() {
	Form* f = openPagedForm();
	if (f == nullptr || f->dialog == nullptr) { check(false, "Settings open"); return; }
	int field = -1;
	for (size_t i = 0; i < f->fields.size(); i++)
		if (f->fields[i].kind == FormField::Picture && f->fields[i].side == "Categories:") field = (int)i;
	if (field < 0) { check(false, "Settings' Categories"); PostMessageW(f->dialog, WM_COMMAND, IDCANCEL, 0); return; }
	f->showPage(f->fields[(size_t)field].page);
	const HWND list = f->fields[(size_t)field].hwnd;
	const std::vector<std::string> before = sidepanel::titles();
	const Read r = read(list);
	check(r.name == "Categories" && r.role == ROLE_SYSTEM_LIST && (GetWindowLongPtrW(list, GWL_STYLE) & WS_TABSTOP) &&
	          r.value == strf("%s, 1 of %d", before[0].c_str(), (int)before.size()),
	      "Settings' Categories: a list Tab reaches, named, the chosen one its value (" + r.value + ")");
	SetFocus(list);
	key(list, VK_DOWN);
	check(before.size() > 1 && read(list).value == strf("%s, 2 of %d", before[1].c_str(), (int)before.size()) &&
	          startsWith(lastAnnouncement(), before[1] + ", 2 of"),
	      "  Down chooses the next, said (" + lastAnnouncement() + ")");
	const HWND up = button(f->dialog, L"Move Up"), reset = button(f->dialog, L"Reset");
	check(up && IsWindowEnabled(up), "  Move Up can be chosen for it");
	if (up) click(f->dialog, up);
	const std::vector<std::string> after = sidepanel::titles();
	check(after.size() > 1 && after[0] == before[1] && startsWith(lastAnnouncement(), before[1] + " moved to 1 of"),
	      "  Move Up moves it, said (" + lastAnnouncement() + ")");
	if (reset) click(f->dialog, reset);
	check(sidepanel::isDefaultOrder(), "  Reset puts the order back");
	settingsNameChecks(f);
	actionsChecks(f);
	PostMessageW(f->dialog, WM_COMMAND, IDCANCEL, 0);
}

void CALLBACK tick(HWND, UINT, UINT_PTR id, DWORD) {
	CircuitWindow* w = circuitWindows().empty() ? nullptr : circuitWindows().back();
	if (!w) { KillTimer(nullptr, id); check(false, "a window"); g_finish(1); return; }
	const HWND edit = searchEdit();
	switch (g_step++) {
	case 0: {
		contrastChecks();
		noteChecks(w);
		// A window that's annotated has it cleared as it goes, once.
		const int before = clearedOnDestroy();
		HWND gone = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 10, 10, w->window(), nullptr, GetModuleHandleW(nullptr), nullptr);
		setName(gone, "Going");
		setRole(gone, ROLE_SYSTEM_LINK);
		const bool named = read(gone).name == "Going";
		DestroyWindow(gone);
		check(gone && named && clearedOnDestroy() == before + 1,
		      strf("a window's labels are cleared as it's destroyed (cleared %d, wanted 1)", clearedOnDestroy() - before));
		PostMessageW(w->window(), WM_COMMAND, CMD_SEARCH_COMMANDS, 0);
		break;
	}
	case 1:
		check(edit && read(edit).name == "Search commands" && GetFocus() == edit && startsWith(lastAnnouncement(), "Type part of a command"),
		      "Search Commands: its box is named, has the keyboard, and says what to type (" + lastAnnouncement() + ")");
		if (edit) type(edit, "tab", false);
		break;
	case 2:
		check(has(lastAnnouncement(), ", in ") && has(lastAnnouncement(), ", 1 of ") && cmdsearch::resultCount() > 1,
		      "  typing: the first result said, with its menus, keys and place (" + lastAnnouncement() + ")");
		if (edit) PostMessageW(edit, WM_KEYDOWN, VK_DOWN, 1);
		break;
	case 3:
		check(has(lastAnnouncement(), ", 2 of ") && GetFocus() == edit, "  Down: the next result said, the keyboard still in the box (" + lastAnnouncement() + ")");
		if (edit) type(edit, "close split", true);
		break;
	case 4:
		check(has(lastAnnouncement(), "not available right now"), "  a greyed one says so (" + lastAnnouncement() + ")");
		if (edit) type(edit, "zzzq", true);
		break;
	case 5:
		check(lastAnnouncement() == "No commands match.", "  nothing found: said (" + lastAnnouncement() + ")");
		if (edit) PostMessageW(edit, WM_KEYDOWN, VK_ESCAPE, 1);
		break;
	case 6: {
		check(!cmdsearch::window(), "  Escape leaves it");
		CLFindResult found;
		if (cl_find(w->document(), "AND", &found, 1) > 0) {
			w->showPage(found.page);
			cl_edit_select_gate(w->document(), found.page, found.gate);
			g_gate = found.gate;
			PostMessageW(w->window(), WM_COMMAND, CMD_GATE_SETTINGS, 0);
		} else {
			check(false, "an AND gate to colour");
		}
		break;
	}
	case 7:
		colorRowChecks(w);
		break;
	case 8:
		check(openDialog() == nullptr, "the gate's settings closed");
		// (The Actions list is greyed with the panel off.)
		g_actionsWere = prefs().actionsOn;
		prefs().actionsOn = true;
		PostMessageW(w->window(), WM_COMMAND, CMD_PREFERENCES, 0);
		break;
	case 9:
		categoryChecks();
		prefs().actionsOn = g_actionsWere;
		break;
	default:
		KillTimer(nullptr, id);
		g_out(g_failures ? strf("a11y check: %d of %d failed\n", g_failures, g_passes + g_failures)
		                 : strf("a11y check: all passed (%d)\n", g_passes));
		g_finish(g_failures ? 1 : 0);
		break;
	}
}

}  // namespace

void startCheck(std::function<void(const std::string&)> out, std::function<void(int)> finish) {
	g_out = std::move(out);
	g_finish = std::move(finish);
	SetTimer(nullptr, 0, 600, tick);
}

}  // namespace a11y
