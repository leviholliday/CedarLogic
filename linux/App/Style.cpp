// The app's CSS: the Mac app's look for the GTK widgets around the drawn
// parts (the side panel, its search and family menu, the divider, the
// dialogs), in the Mac palette's colours for the theme in use. Rebuilt on
// every theme change (applyTheme).

#include "App.h"
#include "Chrome.h"
#include "Window.h"

#include <pango/pangocairo.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace {

std::string css(const Color& c) {
	return format("rgba(%d,%d,%d,%.3f)", (int)(c.r * 255 + 0.5f), (int)(c.g * 255 + 0.5f), (int)(c.b * 255 + 0.5f), c.a);
}

GtkCssProvider* provider() {
	static GtkCssProvider* p = [] {
		GtkCssProvider* made = gtk_css_provider_new();
		gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(made),
		                                          GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
		return made;
	}();
	return p;
}

// The menus' and the lit, chosen and pressed rows' colours: over the user's
// own gtk.css too (USER priority, which beats the app's: Raspberry Pi OS's
// Appearance Settings and other desktops write one), so a lit row's text is
// always the app's and reads on the app's highlight.
GtkCssProvider* stateProvider() {
	static GtkCssProvider* p = [] {
		GtkCssProvider* made = gtk_css_provider_new();
		gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(made),
		                                          GTK_STYLE_PROVIDER_PRIORITY_USER + 1);
		return made;
	}();
	return p;
}

}  // namespace

// Raspberry Pi OS sets its desktop in PibotoLt, a light face: thin strokes
// that wash out in small and grey text. The app uses the regular weight of
// the same family when it's there (Piboto), and any other "Light" or "Thin"
// face the same way.
void sturdyUiFont() {
	GtkSettings* settings = gtk_settings_get_default();
	if (!settings) return;
	gchar* name = nullptr;
	g_object_get(settings, "gtk-font-name", &name, nullptr);
	if (!name) return;
	PangoFontDescription* d = pango_font_description_from_string(name);
	g_free(name);
	std::string family = pango_font_description_get_family(d) ? pango_font_description_get_family(d) : "";
	const bool lightWeight = pango_font_description_get_set_fields(d) & PANGO_FONT_MASK_WEIGHT &&
	                         pango_font_description_get_weight(d) < PANGO_WEIGHT_NORMAL;
	std::string regular = family;
	auto strip = [&](const char* suffix) {
		const size_t n = strlen(suffix);
		if (regular.size() > n && regular.compare(regular.size() - n, n, suffix) == 0) regular = regular.substr(0, regular.size() - n);
	};
	for (const char* suffix : { " ExtraLight", " Extra Light", " UltraLight", " Light", " Thin", " Lt", "Lt" }) strip(suffix);
	while (!regular.empty() && regular.back() == ' ') regular.pop_back();
	if (regular != family || lightWeight) {
		bool found = regular == family;
		PangoFontFamily** families = nullptr;
		int count = 0;
		pango_font_map_list_families(pango_cairo_font_map_get_default(), &families, &count);
		for (int i = 0; i < count && !found; i++) found = g_ascii_strcasecmp(pango_font_family_get_name(families[i]), regular.c_str()) == 0;
		g_free(families);
		if (found) {
			pango_font_description_set_family(d, regular.c_str());
			pango_font_description_set_weight(d, PANGO_WEIGHT_NORMAL);
			gchar* sturdy = pango_font_description_to_string(d);
			g_object_set(settings, "gtk-font-name", sturdy, nullptr);
			g_free(sturdy);
		}
	}
	pango_font_description_free(d);
}

void applyStyle() {
	const Chrome c = chrome();
	const bool dark = c.dark;
	const Color ink = c.barInk();
	const Color field = dark ? rgb255(41, 45, 53) : colorF(1, 1, 1);
	const Color line = dark ? colorF(1, 1, 1, 0.10f) : colorF(0, 0, 0, 0.10f);
	std::string s;
	// The side panel.
	// The side panel is the canvas's own colour, as the Mac's is.
	s += "#palette, #sidepanel { background-color: " + css(c.canvas()) + "; }\n";
	s += "#sash { background-color: " + css(c.sash()) + "; }\n";
	// A tab renamed in place: a bare field on its card.
	s += "#tab-rename { background: transparent; border: none; box-shadow: none; outline: none; min-height: 20px; padding: 0 2px; "
	     "font-weight: bold; font-size: 11.5px; color: " + css(c.tabInk()) + "; caret-color: " + css(c.accent()) + "; }\n";
	s += "#alert-entry { background: transparent; border: none; box-shadow: none; outline: none; min-height: 24px; padding: 0 2px; "
	     "font-size: 13px; color: " + css(ink) + "; caret-color: " + css(c.accent()) + "; }\n";
	// The sync code, big and selectable (SyncUI.cpp).
	s += "#sync-code { background: transparent; border: none; box-shadow: none; outline: none; min-height: 34px; padding: 0 2px; "
	     "font-family: monospace; font-weight: bold; font-size: 20px; color: " + css(ink) + "; caret-color: " + css(c.accent()) + "; }\n";
	s += "#ram-cell, #ram-jump { background: transparent; border: none; box-shadow: none; outline: none; min-height: 18px; padding: 0 2px; "
	     "font-family: monospace; font-size: 11.5px; color: " + css(ink) + "; caret-color: " + css(c.accent()) + "; }\n";
	s += "#ram-jump { font-size: 12px; padding-left: 4px; }\n";
	s += "#palette entry { border-radius: 8px; min-height: 28px; background-color: " + css(field) + "; border: 1px solid " + css(line) +
	     "; box-shadow: none; }\n";
	s += "#palette entry:focus { border-color: " + css(c.accent()) + "; }\n";
	s += "#palette combobox button { border-radius: 8px; min-height: 28px; padding: 0 10px; background-image: none; background-color: " +
	     css(withAlpha(ink, dark ? 0.08f : 0.05f)) + "; border: 1px solid " + css(line) + "; box-shadow: none; font-weight: bold; }\n";
	s += "#palette combobox button:hover { background-color: " + css(withAlpha(ink, dark ? 0.13f : 0.09f)) + "; }\n";
	s += "#palette flowboxchild { padding: 2px; border-radius: 8px; }\n";
	s += "#palette flowboxchild:hover { background-color: " + css(withAlpha(ink, 0.06f)) + "; }\n";
	s += "#palette label.dim-label { color: " + css(withAlpha(ink, 0.7f)) + "; opacity: 1; }\n";
	s += "#palette scrollbar { background: transparent; border: none; }\n";
	// A hairline between the side panel and the canvas, easy to grab: the
	// line is 1 point, the handle around it wider and invisible.
	s += "paned > separator, paned.wide > separator { min-width: 1px; min-height: 1px; background-color: " + css(c.sash()) +
	     "; background-image: none; margin: 0 -4px; border-left: 4px solid transparent; border-right: 4px solid transparent; "
	     "background-clip: content-box; }\n";
	s += "paned > separator:hover { background-color: " + css(withAlpha(c.accent(), 0.6f)) + "; }\n";
	// The status bar, when it's on.
	s += "#status { background-color: " + css(c.bar()) + "; }\n";
	s += "#status label { font-size: 0.9em; }\n";
	// Dialogs, as the Mac's sheets: paper, filled rounded fields that light
	// in the accent when focused, soft rounded buttons with the default one
	// in the accent, switches in the accent.
	const Color paper = dark ? rgb255(28, 31, 37) : rgb255(250, 250, 252);
	const Color fieldFill = dark ? rgb255(41, 45, 53) : rgb255(239, 240, 243);
	const Color text = dark ? rgb255(226, 230, 238) : rgb255(30, 33, 40);
	s += "dialog, dialog > box, dialog .dialog-vbox, messagedialog .dialog-vbox { background-color: " + css(paper) + "; }\n";
	s += "dialog .dialog-action-area { padding: 6px 12px 12px 12px; }\n";
	s += "dialog entry, dialog spinbutton, dialog textview, dialog combobox button { border-radius: 7px; background-image: none; background-color: " +
	     css(fieldFill) + "; border: 1px solid " + css(line) + "; box-shadow: none; min-height: 28px; color: " + css(text) + "; }\n";
	// A multi-line field (Send Feedback's details) as the one-line ones: filled, rounded, lit when focused.
	s += "dialog frame > border { border-radius: 3px; border: 1px solid " + css(line) + "; }\n";
	s += "dialog frame textview text { background-color: " + css(fieldFill) + "; color: " + css(text) + "; }\n";
	s += "dialog entry:focus, dialog spinbutton:focus { border-color: " + css(c.accent()) + "; box-shadow: 0 0 0 1px " + css(c.accent()) + "; }\n";
	s += "dialog button { border-radius: 8px; background-image: none; background-color: " + css(withAlpha(text, 0.07f)) +
	     "; border: none; box-shadow: none; min-height: 30px; padding: 0 14px; text-shadow: none; }\n";
	s += "dialog button:hover { background-color: " + css(withAlpha(text, 0.12f)) + "; }\n";
	s += "dialog button.default, dialog button.suggested-action { background-color: " + css(c.accent()) + "; color: " + css(c.onAccent()) +
	     "; font-weight: bold; }\n";
	s += "dialog button.default label, dialog button.suggested-action label { color: " + css(c.onAccent()) + "; }\n";
	s += "dialog button.default:hover, dialog button.suggested-action:hover { background-color: " + css(withAlpha(c.accent(), 0.88f)) + "; }\n";
	s += "dialog button.destructive-action { background-color: rgba(229,72,77,0.14); color: rgb(229,72,77); }\n";
	// Off (Send Feedback with no summary yet): plainly off, not just unclickable.
	s += "dialog button:disabled { opacity: 0.45; }\n";
	s += "switch { border-radius: 14px; } switch:checked { background-color: " + css(c.accent()) + "; border-color: " + css(c.accent()) + "; }\n";
	s += "check:checked, radio:checked { background-color: " + css(c.accent()) + "; border-color: " + css(c.accent()) + "; color: " +
	     css(c.onAccent()) + "; }\n";
	// The pickers' search: a bare entry over the drawn field.
	s += "#picker-search { background: transparent; border: none; box-shadow: none; outline: none; min-height: 24px; color: " + css(text) +
	     "; }\n";
	// Search Commands' field (CommandSearch.h): bare, over the drawn box, a little larger.
	s += "#command-search-field { background: transparent; border: none; box-shadow: none; outline: none; min-height: 28px; font-size: 15px; color: " +
	     css(text) + "; }\n";
	// The find bar: a pill floating over the top of the page.
	s += "#findbar { background-color: " + css(dark ? rgb255(40, 43, 50) : rgb255(250, 250, 252)) + "; border: 1px solid " +
	     css(withAlpha(ink, 0.18f)) + "; border-radius: 21px; padding: 4px 6px 4px 8px; box-shadow: 0 2px 8px " +
	     css(colorF(0, 0, 0, dark ? 0.35f : 0.12f)) + "; min-height: 32px; }\n";
	s += "#findbar entry, #findbar-entry { background: transparent; border: none; box-shadow: none; min-height: 24px; color: " + css(ink) +
	     "; }\n";
	s += "#findbar button { border-radius: 8px; background-image: none; border: none; box-shadow: none; min-height: 26px; min-width: 26px; }\n";
	s += "#findbar-done { background-color: " + css(withAlpha(ink, 0.07f)) + "; padding: 0 12px; }\n";
	s += "#findbar label.warning { color: rgb(245,148,33); }\n";
	// The welcome's name box: a bare entry on its drawn field.
	s += "#welcome-name { background: transparent; border: none; box-shadow: none; outline: none; color: rgb(242,242,242); "
	     "caret-color: rgb(56,255,107); font-size: 15px; min-height: 28px; }\n";
	// Every label in the app's own colours (not left to the desktop theme),
	// and the hints a solid grey strong enough to read in small type.
	const Color hint = dark ? rgb255(170, 176, 188) : rgb255(82, 87, 97);
	s += "#settings label, #gate-settings label, dialog label { color: " + css(text) + "; }\n";
	// A dialog's problem (Send Feedback couldn't send) in red; its progress in the accent.
	s += "dialog label.problem { color: rgb(229,72,77); }\n";
	// Send Feedback: the summary's hint (orange when the server asked), "You
	// can send 10 more.", and the box over the daily cap, in the Mac's High orange.
	s += "dialog label.hint { font-size: 0.92em; color: " + css(hint) + "; }\n";
	s += "dialog label.hint.problem { color: rgb(242,140,31); }\n";
	s += std::string("dialog label.notice { font-weight: bold; color: ") + (dark ? "rgb(64,214,110)" : "rgb(30,150,66)") + "; }\n";
	s += std::string("#feedback-cap { padding: 12px; border-radius: 11px; border: 1px solid rgba(242,140,31,0.35); background-color: ") +
	     (dark ? "rgba(242,140,31,0.12)" : "rgba(242,140,31,0.08)") + "; }\n";
	s += "dialog entry.problem, dialog entry.problem:focus { border-color: rgb(242,140,31); box-shadow: 0 0 0 1px rgb(242,140,31); }\n";
	s += "dialog progressbar progress { background-image: none; background-color: " + css(c.accent()) + "; border-color: " + css(c.accent()) +
	     "; border-radius: 3px; min-height: 6px; }\n";
	s += "dialog progressbar trough { background-image: none; background-color: " + css(withAlpha(text, 0.10f)) +
	     "; border: none; border-radius: 3px; min-height: 6px; }\n";
	s += "#gate-settings check:not(:checked) { background-image: none; "
	     "background-color: " + css(fieldFill) + "; border: 1px solid " + css(withAlpha(text, 0.38f)) + "; box-shadow: none; }\n";
	// Selected text in any field: the accent, not the desktop theme's colour.
	s += "entry selection, textview text selection, label selection, spinbutton selection { background-color: " + css(c.accent()) +
	     "; color: " + css(c.onAccent()) + "; }\n";
	// Quieter text (a slider's value, notes) dims less than GTK's 55%.
	s += ".dim-label { opacity: 0.8; }\n";
	s += ".keycap { border-radius: 5px; padding: 1px 6px; min-width: 14px; font-size: 0.85em; font-weight: bold; background-color: " +
	     css(withAlpha(text, 0.07f)) + "; border: 1px solid " + css(withAlpha(text, 0.16f)) + "; }\n";
	// Settings and Customize Actions: the app's own paper, ink and fields
	// throughout, set on every part that shows (text, dropdowns, fields,
	// buttons, icons, lists, sliders), so nothing is left to the desktop's
	// theme -- a dark one under the light app, or a light one under the dark
	// app, would otherwise paint some of it in its own colours, and words
	// went unreadable. Hints a solid grey, not faded; text in the accent
	// (section names) darkened or lightened to read at 4.5:1.
	{
		const Color accentText = readableOn(c.accent(), paper);
		const Color hover = withAlpha(text, 0.07f);
		for (const char* id : { "#settings", "#customize-actions" }) {
			const std::string w = id;
			auto all = [&](std::initializer_list<const char*> parts) {
				std::string sel;
				for (const char* p : parts) sel += (sel.empty() ? "" : ", ") + w + (*p ? " " : "") + p;
				return sel;
			};
			s += all({ "", "> box" }) + " { background-color: " + css(paper) + "; }\n";
			s += all({ "scrolledwindow", "viewport", "scrolledwindow undershoot", "scrolledwindow overshoot" }) +
			     " { background-color: transparent; background-image: none; }\n";
			s += w + " viewport { border: none; box-shadow: none; }\n";
			s += all({ "label", "cellview", "image", "arrow" }) + " { color: " + css(text) + "; -gtk-icon-shadow: none; text-shadow: none; }\n";
			s += all({ ".hint", ".dim-label" }) + " { color: " + css(hint) + "; opacity: 1; }\n";
			s += all({ ".hint" }) + " { font-size: 0.9em; }\n";
			s += all({ ".heading", ".style-name", ".sheet-title" }) + " { font-weight: bold; }\n";
			s += w + " .sheet-title { font-size: 15px; }\n";
			s += w + " .section { font-size: 0.8em; font-weight: bold; color: " + css(accentText) + "; }\n";
			s += w + " .recording { color: " + css(accentText) + "; font-size: 0.9em; }\n";
			// Unticked boxes and rings outlined, so they show on a dark page too.
			s += all({ "check:not(:checked)", "radio:not(:checked)" }) + " { background-image: none; background-color: " + css(fieldFill) +
			     "; border: 1px solid " + css(withAlpha(text, 0.38f)) + "; box-shadow: none; }\n";
			s += w + " check:not(:checked) { border-radius: 4px; } " + w + " radio:not(:checked) { border-radius: 50%; }\n";
			// Fields and dropdowns: filled, rounded, lit in the accent when focused.
			s += all({ "entry", "combobox button", "spinbutton", "spinbutton entry" }) +
			     " { border-radius: 7px; background-image: none; background-color: " + css(fieldFill) + "; border: 1px solid " + css(line) +
			     "; box-shadow: none; min-height: 28px; color: " + css(text) + "; text-shadow: none; }\n";
			s += all({ "spinbutton entry" }) + " { border: none; }\n";
			s += all({ "combobox button:hover", "combobox button:checked" }) + " { background-color: " + css(mixColor(fieldFill, text, 0.06f)) + "; }\n";
			s += all({ "entry:focus", "spinbutton:focus" }) + " { border-color: " + css(c.accent()) + "; box-shadow: 0 0 0 1px " + css(c.accent()) + "; }\n";
			s += all({ "entry selection", "spinbutton selection", "label selection" }) + " { background-color: " + css(c.accent()) + "; color: " +
			     css(c.onAccent()) + "; }\n";
			// Buttons: soft rounded, the suggested one in the accent.
			s += w + " button { border-radius: 8px; background-image: none; background-color: " + css(hover) +
			     "; border: none; box-shadow: none; min-height: 28px; padding: 0 12px; text-shadow: none; color: " + css(text) + "; }\n";
			s += w + " button:hover { background-color: " + css(withAlpha(text, 0.12f)) + "; }\n";
			s += all({ "button.suggested-action", "button.suggested-action:hover" }) + " { background-color: " + css(c.accent()) + "; color: " +
			     css(c.onAccent()) + "; }\n";
			s += all({ "button.suggested-action label", "button.suggested-action image" }) + " { color: " + css(c.onAccent()) + "; }\n";
			s += all({ "button:disabled", "button:disabled label", "check:disabled + label", "radio:disabled + label", "label:disabled" }) +
			     " { color: " + css(withAlpha(text, 0.6f)) + "; }\n";
			// Sliders in the accent, on a plain track.
			s += w + " scale trough { background-image: none; background-color: " + css(withAlpha(text, 0.16f)) + "; border: none; }\n";
			s += w + " scale highlight { background-image: none; background-color: " + css(c.accent()) + "; border: none; }\n";
			s += w + " scale slider { background-image: none; background-color: " + css(dark ? rgb255(210, 215, 224) : colorF(1, 1, 1)) +
			     "; border: 1px solid " + css(withAlpha(text, 0.3f)) + "; box-shadow: none; }\n";
			// Lists (Settings > Actions, Customize Actions): rows on a card.
			s += all({ "list", "row" }) + " { background-image: none; background-color: transparent; color: " + css(text) + "; }\n";
			s += w + " row:hover { background-color: " + css(withAlpha(text, 0.05f)) + "; }\n";
			s += w + " row:selected, " + w + " row:selected:hover { background-color: " + css(withAlpha(c.accent(), 0.16f)) + "; }\n";
			s += w + " #actions-list { background-color: " + css(fieldFill) + "; }\n";
			s += w + " scrolledwindow.frame { border: 1px solid " + css(withAlpha(text, 0.14f)) + "; }\n";
			s += w + " separator { background-color: " + css(line) + "; }\n";
			s += w + " flowboxchild { padding: 0; background-color: transparent; background-image: none; }\n";
			// The scroll bar in the page's colours (the theme's own is light grey even on the dark page).
			s += all({ "scrollbar", "scrollbar trough" }) + " { background-image: none; background-color: transparent; border: none; box-shadow: none; }\n";
			s += w + " scrollbar slider { background-image: none; background-color: " + css(withAlpha(text, 0.32f)) + "; border: none; box-shadow: none; }\n";
			s += w + " scrollbar slider:hover, " + w + " scrollbar slider:active { background-color: " + css(withAlpha(text, 0.5f)) + "; }\n";
			s += w + " scrollbar button { background-image: none; background-color: transparent; border: none; box-shadow: none; color: " +
			     css(withAlpha(text, 0.55f)) + "; }\n";
		}
		s += "#settings #shortcut-keys { padding: 2px 4px; border-radius: 6px; background-color: transparent; min-height: 24px; }\n";
		s += "#settings #shortcut-keys:hover { background-color: " + css(withAlpha(text, 0.06f)) + "; }\n";
	}
	// A gate's settings: the Mac's sheet, its settings in a card.
	const Color cardColor = dark ? rgb255(36, 40, 47) : rgb255(255, 255, 255);
	s += "#gate-settings, #gate-settings > box { background-color: " + css(paper) + "; }\n";
	s += "#gate-settings .sheet-title { font-weight: bold; font-size: 16px; }\n";
	s += "#gate-settings .hint { font-size: 0.9em; color: " + css(hint) + "; }\n";
	s += "#gate-settings .problem { color: rgb(229,72,77); }\n";
	s += "#gate-settings entry.problem { border-color: rgb(229,72,77); }\n";
	s += "#settings-card { background-color: " + css(cardColor) + "; border: 1px solid " + css(line) + "; border-radius: 12px; }\n";
	s += "#settings-card separator { background-color: " + css(line) + "; min-height: 1px; }\n";
	s += "#gate-settings button.destructive-action { background-color: rgba(229,72,77,0.10); color: rgb(229,72,77); }\n";
	s += "#gate-settings button.destructive-action label { color: rgb(229,72,77); }\n";
	// Tooltips: small dark rounded labels, as the Mac's.
	s += "tooltip { border-radius: 6px; background-color: " + css(dark ? rgb255(52, 56, 64, 0.96f) : rgb255(40, 43, 50, 0.94f)) +
	     "; color: white; padding: 2px; }\n";
	s += "tooltip label { color: white; }\n";
	// The notes pane at the right of the canvas (Notes.cpp): the panel's
	// colour, its text in the canvas's ink.
	s += "#notes, #notes-text, #notes-text text { background-color: " + css(c.panel()) + "; }\n";
	s += "#notes-text text { color: " + css(text) + "; caret-color: " + css(c.accent()) + "; }\n";
	s += "#notes label { color: " + css(text) + "; }\n";
	s += "#notes .notes-title { font-weight: bold; }\n";
	s += "#notes .notes-placeholder { color: " + css(hint) + "; }\n";
	s += "#notes .notes-count { font-size: 0.85em; color: " + css(hint) + "; }\n";
	s += "#notes .notes-count.full { color: rgb(245,148,33); }\n";
	s += "#notes-close { min-height: 22px; min-width: 22px; padding: 0; border-radius: 6px; }\n";
	// Send Feedback's recording bar over the canvas (Capture.cpp): the Mac's
	// dark capsule, whatever the theme.
	s += "#rec-hud { background-color: rgba(30,32,38,0.94); border: 1px solid rgba(255,255,255,0.12); border-radius: 24px; "
	     "padding: 6px 7px 6px 16px; box-shadow: 0 3px 12px rgba(0,0,0,0.30); }\n";
	s += "#rec-hud label { color: white; }\n";
	s += "#rec-hud .rec-title { font-weight: bold; font-size: 0.92em; }\n";
	s += "#rec-hud .rec-time { color: rgba(255,255,255,0.68); font-size: 0.85em; font-feature-settings: \"tnum\"; }\n";
	s += "#rec-hud button { border: none; box-shadow: none; background-image: none; text-shadow: none; outline-color: rgba(255,255,255,0.5); }\n";
	s += "#rec-hud button.rec-stop { background-color: rgb(229,72,77); border-radius: 15px; min-height: 26px; padding: 0 16px; }\n";
	s += "#rec-hud button.rec-stop:hover { background-color: rgb(240,90,94); }\n";
	s += "#rec-hud button.rec-stop label { color: white; font-weight: bold; }\n";
	s += "#rec-hud button.rec-cancel { background-color: transparent; border-radius: 13px; min-height: 26px; min-width: 26px; padding: 0; "
	     "color: rgba(255,255,255,0.75); }\n";
	s += "#rec-hud button.rec-cancel:hover { background-color: rgba(255,255,255,0.12); }\n";
	s += "#rec-hud button.rec-cancel image { color: rgba(255,255,255,0.8); }\n";
	// The notebook holding the pages draws nothing of its own.
	s += "notebook, notebook > stack { background: transparent; border: none; }\n";
	gtk_css_provider_load_from_data(provider(), s.c_str(), -1, nullptr);

	// ---- Menus, and lit, chosen and pressed rows (stateProvider) ----
	std::string m;
	// Menus (the menu bar's, right-click, the side panel's, a dropdown's
	// list): the Mac's rounded panel, rows lit with the accent, shortcuts
	// dimmed, and a lit row's text in the ink that reads on the accent
	// (onAccent: dark on the greens), whatever the desktop's theme says.
	{
		const Color accent = c.accent(), on = c.onAccent();
		const Color menuBg = dark ? rgb255(38, 42, 49, 0.98f) : rgb255(250, 250, 252, 0.98f);
		const Color dimInk = withAlpha(ink, 0.66f);
		const std::string lit = "background-color: " + css(accent) + "; background-image: none; box-shadow: none; border-color: transparent; ";
		m += "menu, .menu, .context-menu { background-color: " + css(menuBg) + "; background-image: none; border: 1px solid " + css(line) +
		     "; padding: 5px; }\n";
		m += ".csd menu, .csd .menu, .csd .context-menu { border-radius: 10px; }\n";
		m += "menu menuitem { padding: 4px 10px; min-height: 20px; border-radius: 6px; color: " + css(ink) +
		     "; text-shadow: none; background-color: transparent; background-image: none; box-shadow: none; }\n";
		m += "menu menuitem label { color: " + css(ink) + "; text-shadow: none; }\n";
		m += "menu menuitem accelerator { color: " + css(dimInk) + "; margin-left: 18px; }\n";
		// A dropdown's rows (Settings' choices) are cell views, drawn through a
		// node of their own under the cell view's (so only a descendant rule
		// reaches the text: the child rules below miss it).
		m += "menu menuitem cellview { color: " + css(ink) + "; }\n";
		m += "menu menuitem:hover, menu menuitem:hover:backdrop { " + lit + "color: " + css(on) + "; }\n";
		// Only the lit row's own text: an open submenu counts as inside its
		// lit parent row, so a plain descendant rule would light all of it.
		m += "menuitem:hover > label, menuitem:hover > label > accelerator, menuitem:hover > box > label, menuitem:hover > box > image, "
		     "menuitem:hover > arrow, menuitem:hover > accelerator, menuitem:hover > check, menuitem:hover > radio, "
		     "menuitem:hover:backdrop > label, menuitem:hover:backdrop > label > accelerator, menuitem:hover:backdrop > box > label { color: " +
		     css(on) + "; text-shadow: none; }\n";
		m += "menuitem:hover cellview, menuitem:hover:backdrop cellview { color: " + css(on) + "; }\n";
		m += "menuitem:disabled > label, menuitem:disabled > label > accelerator, menuitem:disabled > box > label { color: " + css(withAlpha(ink, 0.5f)) + "; }\n";
		// A menu's tick or dot: just the mark (not the dialogs' filled box), in the row's ink.
		m += "menu menuitem check, menu menuitem radio { margin-right: 6px; background-color: transparent; background-image: none; "
		     "border-color: transparent; box-shadow: none; color: " + css(ink) + "; }\n";
		// (The lit row's own, not an open submenu's inside it.)
		m += "menu menuitem:hover > check, menu menuitem:hover > radio { color: " + css(on) + "; }\n";
		m += "menu separator { margin: 4px 8px; min-height: 1px; background-color: " + css(line) + "; }\n";
		m += "menu arrow { min-width: 14px; min-height: 14px; color: " + css(dimInk) + "; }\n";
		// Popovers (a model's menu drawn as a popover): the same rows.
		m += "popover, popover.menu { border-radius: 12px; border: 1px solid " + css(line) + "; background-color: " + css(menuBg) +
		     "; background-image: none; padding: 4px; }\n";
		m += "popover modelbutton { padding: 5px 10px; border-radius: 6px; min-height: 20px; color: " + css(ink) + "; text-shadow: none; "
		     "background-image: none; }\n";
		m += "popover modelbutton label, popover modelbutton accelerator { color: " + css(ink) + "; }\n";
		m += "popover modelbutton:hover, popover modelbutton:hover:backdrop, popover modelbutton:checked, popover modelbutton:active { " + lit +
		     "color: " + css(on) + "; }\n";
		m += "popover modelbutton:hover label, popover modelbutton:hover accelerator, popover modelbutton:hover image, popover modelbutton:checked label, "
		     "popover modelbutton:active label { color: " + css(on) + "; }\n";
		// A dropdown some themes show as a list (appears-as-list), and any list's chosen row.
		m += "treeview.view:selected, treeview.view:selected:focus, treeview.view:selected:backdrop, .view:selected, .view:selected:focus { " +
		     lit + "color: " + css(on) + "; }\n";
		// The menu bar (MenuBar.h): bare titles on the toolbar's colour, in
		// its ink whatever the desktop theme greys (PiXflat greys a window
		// that isn't in front), the open one lit as the menus' rows are.
		m += "menubar.cl-bar { background: transparent; background-image: none; box-shadow: none; border: none; padding: 0; margin: 0; "
		     "min-height: 0; }\n";
		m += "menubar.cl-bar > menuitem { padding: 3px 9px; margin: 0 1px; min-height: 20px; border-radius: 6px; border: none; "
		     "box-shadow: none; text-shadow: none; background-image: none; background-color: transparent; }\n";
		for (const bool onDark : { false, true }) {
			const Color barInk = Chrome{ onDark }.barInk();
			const std::string cls = onDark ? "menubar.cl-bar.on-dark" : "menubar.cl-bar.on-light";
			m += cls + " > menuitem, " + cls + " > menuitem > label { color: " + css(withAlpha(barInk, 0.92f)) + "; }\n";
			m += cls + " > menuitem:disabled > label { color: " + css(withAlpha(barInk, 0.4f)) + "; }\n";
			// (As specific as the line above, and after it: the lit title's ink wins.)
			m += cls + " > menuitem:hover, " + cls + " > menuitem:hover > label, " + cls + " > menuitem:hover:backdrop > label, " + cls +
			     " > menuitem:active > label { color: " + css(on) + "; }\n";
		}
		m += "menubar.cl-bar > menuitem:hover, menubar.cl-bar > menuitem:hover:backdrop, menubar.cl-bar > menuitem:active { " + lit + "}\n";
	}
	// Settings and Customize Actions: a row, button or box lit, pressed,
	// chosen or ticked keeps the page's ink on a tint that keeps it readable
	// (and the suggested button its onAccent), whatever the desktop's theme
	// paints them with.
	{
		const Color paper = dark ? rgb255(28, 31, 37) : rgb255(250, 250, 252);
		const Color text = dark ? rgb255(226, 230, 238) : rgb255(30, 33, 40);
		const Color fieldFill = dark ? rgb255(41, 45, 53) : rgb255(239, 240, 243);
		(void)paper;
		for (const char* id : { "#settings", "#customize-actions", "#gate-settings" }) {
			const std::string w = id;
			auto all = [&](std::initializer_list<const char*> parts) {
				std::string sel;
				for (const char* p : parts) sel += (sel.empty() ? "" : ", ") + w + " " + p;
				return sel;
			};
			m += all({ "button:hover", "button:active", "button:checked", "button:hover:active", "button:checked:hover" }) +
			     " { background-image: none; box-shadow: none; text-shadow: none; color: " + css(text) + "; }\n";
			m += all({ "button:hover", "button:checked" }) + " { background-color: " + css(withAlpha(text, 0.12f)) + "; }\n";
			m += all({ "button:active", "button:hover:active", "button:checked:hover" }) + " { background-color: " + css(withAlpha(text, 0.18f)) + "; }\n";
			m += all({ "button:hover label", "button:active label", "button:checked label", "button:hover image", "button:active image",
			           "button:checked image" }) + " { color: " + css(text) + "; text-shadow: none; }\n";
			m += all({ "button.suggested-action", "button.suggested-action:hover", "button.suggested-action:active", "button.suggested-action:checked" }) +
			     " { background-color: " + css(c.accent()) + "; color: " + css(c.onAccent()) + "; }\n";
			m += all({ "button.suggested-action label", "button.suggested-action:hover label", "button.suggested-action:active label",
			           "button.suggested-action image" }) + " { color: " + css(c.onAccent()) + "; }\n";
			m += all({ "button:disabled", "button:disabled label" }) + " { color: " + css(withAlpha(text, 0.6f)) + "; }\n";
			// The ticks and dots, and their words, in any state.
			m += all({ "checkbutton:hover label", "checkbutton:active label", "checkbutton:checked label", "radiobutton:hover label",
			           "radiobutton:active label", "radiobutton:checked label", "checkbutton:hover", "radiobutton:hover" }) +
			     " { color: " + css(text) + "; background-image: none; text-shadow: none; }\n";
			m += all({ "checkbutton:hover", "radiobutton:hover", "checkbutton:active", "radiobutton:active" }) + " { background-color: transparent; }\n";
			// Dropdowns and fields, lit or open.
			m += all({ "combobox button:hover", "combobox button:checked", "combobox button:active" }) + " { background-image: none; background-color: " +
			     css(mixColor(fieldFill, text, 0.06f)) + "; color: " + css(text) + "; }\n";
			m += all({ "combobox button cellview", "combobox button:hover cellview", "combobox button:checked cellview", "combobox button:active cellview" }) +
			     " { color: " + css(text) + "; }\n";
			// The lists' rows: a soft tint of the accent, the page's ink on it.
			m += all({ "row:hover" }) + " { background-image: none; background-color: " + css(withAlpha(text, 0.05f)) + "; color: " + css(text) + "; }\n";
			m += all({ "row:selected", "row:selected:hover", "row:selected:focus", "row:selected:backdrop", "row:active" }) +
			     " { background-image: none; background-color: " + css(withAlpha(c.accent(), 0.16f)) + "; color: " + css(text) + "; }\n";
			m += all({ "row:hover label", "row:selected label", "row:active label", "row:selected image", "row:hover image" }) +
			     " { color: " + css(text) + "; }\n";
			// A row's quieter text (its menu, its shortcut) made to read on the tint too.
			{
				const Color hint = dark ? rgb255(170, 176, 188) : rgb255(82, 87, 97);
				const Color chosen = mixColor(fieldFill, c.accent(), 0.16f), lit = mixColor(fieldFill, text, 0.05f);
				m += all({ "row:hover .hint", "row:hover .dim-label" }) + " { color: " + css(readableOn(hint, lit, 4.7)) + "; opacity: 1; }\n";
				// (After the lit row's, and as specific: chosen and lit is chosen's tint.)
				m += all({ "row:selected .hint", "row:selected .dim-label", "row:active .hint", "row:selected:hover .hint", "row:selected:hover .dim-label" }) +
				     " { color: " + css(readableOn(hint, chosen, 4.7)) + "; opacity: 1; }\n";
			}
		}
	}
	gtk_css_provider_load_from_data(stateProvider(), m.c_str(), -1, nullptr);
}

// Sliding in, but ready for the keyboard at once: a revealer shows its child
// only from the slide's first frame, so keys typed straight after the
// shortcut (Ctrl+F and on with the word) went to a field not made yet -- a
// GTK critical each, and the keys lost.
void readyForKeys(GtkWidget* revealer, GtkWidget* field) {
	GtkWidget* child = gtk_bin_get_child(GTK_BIN(revealer));
	if (child == nullptr || gtk_widget_get_realized(field) || !gtk_widget_get_realized(revealer)) return;
	gtk_widget_set_child_visible(child, TRUE);
	gtk_widget_realize(field);
}

// ---- Contrast ------------------------------------------------------------------------

namespace {
double linear(float c) { return c <= 0.04045f ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
double luminance(const Color& c) { return 0.2126 * linear(c.r) + 0.7152 * linear(c.g) + 0.0722 * linear(c.b); }
}  // namespace

double contrastRatio(const Color& a, const Color& b) {
	const double x = luminance(a), y = luminance(b);
	return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

Color readableOn(const Color& fg, const Color& bg, double ratio) {
	const Color solid = withAlpha(fg, 1);
	if (contrastRatio(solid, bg) >= ratio) return solid;
	// Darker on a light page, lighter on a dark one, in small steps, keeping its hue.
	const Color to = luminance(bg) > 0.18 ? colorF(0, 0, 0) : colorF(1, 1, 1);
	for (int i = 1; i <= 20; i++) {
		const Color c = mixColor(solid, to, i * 0.05f);
		if (contrastRatio(c, bg) >= ratio) return c;
	}
	return to;
}

// ---- The mouse wheel over a control ----------------------------------------------------

namespace {
// Not handled: GTK passes the scroll on to what the control sits in (a
// scrolled page scrolls), and the control's own handler, which would step
// its value, never runs.
gboolean wheelPassesBy(GtkWidget*, GdkEventScroll*) { return FALSE; }
}  // namespace

void wheelLeavesValuesAlone() {
	static bool done = false;
	if (done) return;
	done = true;
	// Scrollbars are ranges too, and keep the wheel: only the scales (sliders).
	for (GType t : { GTK_TYPE_COMBO_BOX, GTK_TYPE_SPIN_BUTTON, GTK_TYPE_SCALE }) {
		g_type_class_ref(t);   // its signals are known once its class is made (kept for good)
		g_signal_override_class_handler("scroll-event", t, G_CALLBACK(wheelPassesBy));
	}
}

// ---- Room on the screen ------------------------------------------------------------------

void inputShape(GtkWidget* w, const cairo_region_t* region) {
	if (w == nullptr) return;
	gtk_widget_input_shape_combine_region(w, const_cast<cairo_region_t*>(region));
	GdkWindow* own = gtk_widget_get_window(w);
	GtkWidget* parent = gtk_widget_get_parent(w);
	if (own == nullptr || parent == nullptr || !GTK_IS_OVERLAY(parent) || !gtk_widget_get_has_window(w)) return;
	GdkWindow* around = gdk_window_get_parent(own);
	if (around && around != gtk_widget_get_window(parent)) gdk_window_input_shape_combine_region(around, region, 0, 0);
}

bool onWayland() {
	GdkDisplay* d = gdk_display_get_default();
	return d && strcmp(G_OBJECT_TYPE_NAME(d), "GdkWaylandDisplay") == 0;
}

GdkRectangle usableArea(GtkWidget* near) {
	GdkDisplay* d = gdk_display_get_default();
	GdkMonitor* mon = nullptr;
	auto monitorOf = [&](GtkWidget* w) -> GdkMonitor* {
		GdkWindow* gw = w ? gtk_widget_get_window(w) : nullptr;
		return gw && d ? gdk_display_get_monitor_at_window(d, gw) : nullptr;
	};
	if (d && near) {
		GtkWidget* top = gtk_widget_get_toplevel(near);
		mon = monitorOf(top);
		if (!mon && GTK_IS_WINDOW(top))
			if (GtkWindow* parent = gtk_window_get_transient_for(GTK_WINDOW(top))) mon = monitorOf(GTK_WIDGET(parent));
	}
	// Not on a screen yet (a window about to open): the main window's monitor.
	for (CircuitWindow* w : circuitWindows()) {
		if (mon) break;
		mon = monitorOf(GTK_WIDGET(w->window()));
	}
	if (!mon && d) mon = gdk_display_get_primary_monitor(d);
	if (!mon && d && gdk_display_get_n_monitors(d) > 0) mon = gdk_display_get_monitor(d, 0);
	if (!mon) return GdkRectangle{ 0, 0, 4000, 4000 };
	GdkRectangle work, whole;
	gdk_monitor_get_workarea(mon, &work);
	gdk_monitor_get_geometry(mon, &whole);
	// A margin all round; where the work area is the whole monitor (Wayland
	// never says where the panels are through GTK 3, nor X without a window
	// manager), room for a panel at the top or bottom (Raspberry Pi OS's is
	// 36 points); and on Wayland, room for a title bar the desktop draws round
	// the window itself (server-side: Raspberry Pi OS's labwc and wayfire draw
	// one, which the window's own size leaves out, and there the desktop, not
	// the app, places the window).
	const int margin = 8;
	const bool unreported = work.width == whole.width && work.height == whole.height;
	const int panel = unreported ? 44 : 0;
	const int titleBar = onWayland() ? 36 : 0;
	GdkRectangle r{ work.x + margin, work.y + margin + (panel + titleBar) / 2, work.width - 2 * margin, work.height - 2 * margin - panel - titleBar };
	r.width = std::max(r.width, 320);
	r.height = std::max(r.height, 240);
	return r;
}
