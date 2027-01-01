// Every command the menus, the toolbar, the right-click menu and the keyboard
// shortcuts can run, by id (the WM_COMMAND id).

#ifndef CL_WINDOWS_COMMANDS_H
#define CL_WINDOWS_COMMANDS_H

enum Command {
	CMD_NONE = 0,
	// File
	CMD_NEW = 1000, CMD_OPEN, CMD_IMPORT, CMD_VERSIONS, CMD_NEW_TEMPLATE, CMD_SAVE_TEMPLATE, CMD_OPEN_SAMPLE, CMD_SAVE, CMD_SAVE_AS, CMD_EXPORT_IMAGE, CMD_EXPORT_V2, CMD_EXPORT_V1,
	CMD_PRINT, CMD_CLOSE_WINDOW, CMD_QUIT,
	// Edit
	CMD_UNDO, CMD_REDO, CMD_CUT, CMD_COPY, CMD_PASTE, CMD_DUPLICATE, CMD_DELETE, CMD_SELECT_ALL,
	CMD_ADD_GATE, CMD_GATE_SETTINGS, CMD_ROTATE, CMD_STRAIGHTEN, CMD_TIDY, CMD_TIDY_FLOW, CMD_TIDY_KEEP,
	CMD_TIDY_REVERT, CMD_TIDY_SWITCH, CMD_CONNECT_NEARBY, CMD_SAVE_PART, CMD_BUILD_FORMULA, CMD_FIND, CMD_PREFERENCES,
	// View
	CMD_ZOOM_IN, CMD_ZOOM_OUT, CMD_ZOOM_FIT, CMD_ZOOM_ACTUAL, CMD_DARK, CMD_PALETTE, CMD_STATUS_BAR,
	// Simulate
	CMD_RUNNING, CMD_STEP, CMD_SIM_VIEW, CMD_LOCK, CMD_TRUTH_TABLE, CMD_CHECK_CIRCUIT, CMD_SCOPE,
	// Tabs
	CMD_NEW_TAB, CMD_CLOSE_TAB, CMD_REOPEN_TAB, CMD_RENAME_TAB, CMD_NEXT_TAB, CMD_PREVIOUS_TAB,
	// Split view and focus mode
	CMD_SPLIT_VIEW, CMD_SWITCH_PANE, CMD_CLOSE_SPLIT, CMD_FOCUS_MODE,
	// Help
	CMD_SHORTCUTS, CMD_TOUR, CMD_HELP, CMD_CHECK_UPDATES, CMD_ABOUT, CMD_WHATS_NEW, CMD_FEEDBACK,
	// The right-click menu's Disconnect, and the recent files (CMD_RECENT + i).
	CMD_DISCONNECT,
	// Help's Add to / Remove from Start Menu, for a copy run from the zip.
	CMD_START_MENU,
	// File's Export Lab Report.
	CMD_EXPORT_REPORT,
	// File > Share Link…
	CMD_SHARE_LINK,
	// Simulate > Step Clock: one full cycle of each clock set to "Only on Step Clock".
	CMD_STEP_CLOCK,
	// Parts locked in place: Edit's Lock in Place (Unlock Part when every
	// selected part is locked), the right-click menu's lock and unlock, and
	// Edit's Unlock All Parts.
	CMD_LOCK_IN_PLACE, CMD_LOCK_PARTS, CMD_UNLOCK_PARTS, CMD_UNLOCK_ALL_PARTS,
	// Tabs > Connect All Pages and Disconnect All Pages: which pages' TO/FROM
	// links connect (docs/PAGE-LINKS.md; a tab's right-click menu does it page by page).
	CMD_CONNECT_ALL_PAGES, CMD_DISCONNECT_ALL_PAGES,
	// Drawing on the circuit (the Mac's Drawing.swift): Draw mode on or off,
	// Show or Hide Drawing, Clear Drawing on This Page; the drawing bar's
	// tools, its three widths and the tool's colours (by place).
	CMD_DRAW, CMD_SHOW_DRAWING, CMD_CLEAR_DRAWING, CMD_INK_PEN, CMD_INK_HIGHLIGHTER, CMD_INK_ERASER,
	CMD_INK_WIDTH, CMD_INK_WIDTH_LAST = CMD_INK_WIDTH + 2,
	CMD_INK_COLOR, CMD_INK_COLOR_LAST = CMD_INK_COLOR + 5,
	// Edit > Find Next and Find Previous: along the find bar's results (it
	// opens, with what it last looked for, when it's closed).
	CMD_FIND_NEXT, CMD_FIND_PREVIOUS,
	// View > Show Notes (Notes.h): the circuit's notes in a pane at the right.
	CMD_NOTES,
	// The menu bar's own (what the circuit's name and Settings offered
	// before): File > Rename and Duplicate, View's grid and wire dots, Help
	// > Welcome, and Window > Minimize.
	CMD_RENAME_CIRCUIT, CMD_DUPLICATE_CIRCUIT, CMD_SHOW_GRID, CMD_WIRE_DOTS, CMD_WELCOME, CMD_MINIMIZE,
	// View > Projector Mode (Simulation View for the back of the room, as the Mac's).
	CMD_PROJECTOR,
	// Simulate > Predict, Then Reveal and Reveal (Cover the Lights Again), as the Mac's.
	CMD_PREDICT, CMD_REVEAL,
	// The Actions panel (Rail.h): View > Show/Hide Actions, and the rail's
	// right-click Customize Actions... (the sheet).
	CMD_TOGGLE_ACTIONS, CMD_CUSTOMIZE_ACTIONS,
	// Help > Play the Intro (Intro.h): the first launch's intro again, over this window.
	CMD_PLAY_INTRO,
	// Help > Show Me Around (ShowMeAround.h): a spotlight walk round the window.
	CMD_SHOW_ME_AROUND,
	// Help > Learn Logic Online…: the website's lessons, with live circuits,
	// in the browser (kLearnOnlineUrl, App.h).
	CMD_LEARN_ONLINE,
	// A part's own colour (Circuit > Colour, and the right-click menu's):
	// Default, the ready-made colours (cl_part_color, by place), Custom...,
	// and Apply to All (every part of that type on the page).
	CMD_PART_COLOR_DEFAULT, CMD_PART_COLOR, CMD_PART_COLOR_LAST = CMD_PART_COLOR + 15,
	CMD_PART_COLOR_CUSTOM, CMD_PART_COLOR_SAME_TYPE,
	// Help > Search Commands… (CommandSearch.h): find a menu command by typing.
	CMD_SEARCH_COMMANDS,
	// View > Side Panel (Palette.h's sidepanel): how the gates in each
	// category are sorted (CMD_SORT_DEFAULT + CL_PALETTE_SORT_*), the shown
	// category moved up or down the category menu, the library's order back,
	// and which side of the canvas the panel is on.
	CMD_SORT_DEFAULT, CMD_SORT_NAME, CMD_SORT_INPUTS, CMD_CATEGORY_UP, CMD_CATEGORY_DOWN, CMD_CATEGORY_RESET,
	CMD_PANEL_LEFT, CMD_PANEL_RIGHT,
	// View > Side Panel's parts: every one, or NAND (or NOR) only
	// (CMD_PARTS_ALL + CL_PALETTE_PARTS_*).
	CMD_PARTS_ALL, CMD_PARTS_NAND, CMD_PARTS_NOR,
	// Help > Release Notes: this version's notes on the website's What's New
	// page, in the browser (releaseNotesUrl, App.h).
	CMD_RELEASE_NOTES,
	// Circuit > Tidy Up: Keep My Layout (Full Rearrange is CMD_TIDY_FLOW), and
	// the Actions rail's Tidy Up the Other Way. CMD_TIDY itself (Shift+S, the
	// rail's Tidy Up) goes the way Settings > Canvas says.
	CMD_TIDY_LAYOUT, CMD_TIDY_OTHER,
	CMD_RECENT = 1900,
	CMD_RECENT_LAST = 1909,
	// Window > the open circuits (CMD_WINDOW_LIST + i).
	CMD_WINDOW_LIST = 1920,
	CMD_WINDOW_LIST_LAST = 1939,
};

#endif  // CL_WINDOWS_COMMANDS_H
