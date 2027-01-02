# V4 feature parity matrix (Mac, Windows, Linux, Web)

Rewritten 2026-10-31 from the code, not from the 2026-10-15 version of this
file. Nothing was built or run: every cell is a read of the source named in
the last column. "Yes" means the feature is wired from a menu, key or control
down to a core call or its own implementation. It does not mean it was tried
on a screen, so behaviour bugs are out of scope here.

## What was read

| Tag | Tree | Branch / commit |
|---|---|---|
| Mac | `mac/App/*.swift`, `mac/CedarCore` | `private/v4/mac` @ 8855470 |
| Windows | `windows/App/*.cpp`, `windows/res`, `docs/WINDOWS-0.4.md` | `private/ui/windows-menubar` @ 54f1236 |
| Linux | `linux/App/*.cpp`, `linux/res`, `docs/LINUX-0.4.md` | `private/ui/linux-menubar` @ 46d32ba |
| Web | `public/assets/js/sim*.js`, `public/app/`, `scripts/build_pages.py` in `cedarlogic-site` | `main` @ d900041 |

**Re-checked 2026-10-31 against the 0.4 tips** (`private/v4/mac`,
`private/windows/native-v4-int3` @ 56ccf0e, `private/linux/native-v4-int3`
@ 53b67db), following section 16: `mac/CedarCore` is still identical on all
three, and these rows were re-read and updated: Predict, Then Reveal; drawing
in share links; Recently Deleted; Export as Image looks; Notes left out of
Share Link and feedback; "Request more"; testing groups; Tabs Modern/Classic.
Section 15 marks the gaps that closed. Other rows are still from the commits
above.

The Windows and Linux branches are being added to by other agents while this
was written. Anything on that list is marked **In progress** (never "No")
and collected in section 12.

The biggest change since the 10-15 version: **`mac/CedarCore` is identical
on all three native branches** (`diff -rq` of the directory against each of
the Windows and Linux branches prints nothing). Windows and Linux no longer
lack any core call, so every "No" or "Partial" for them below is app code
(menus, windows, drawing), not a missing engine feature. The web app now has
the oscilloscope, Build from Formula, Version History, split view, Straighten
and Tidy Up (the router compiled to WebAssembly, `sim-route.js`), dragging a
wire's runs, and a Settings window; `LOCKED_MENU` in `sim.js:612` is empty.

Legend: **Yes**, **Partial** (what is missing is in the Notes), **No**,
**In progress** (Windows/Linux only: another agent is on it now), **n/a**
(does not apply to that platform). Paths are relative to the tree named above.

## 1. Menus and commands

| Feature | Mac | Windows | Linux | Web | Notes / where |
|---|---|---|---|---|---|
| A menu bar | Yes | Yes | Yes | n/a | Mac `CedarLogicApp.swift` (commands from line 54). Windows File, Edit, Circuit, View, Simulate, Window, Help in the title bar (`Window.cpp:270 buildMenus`). Linux File, Edit, View, Simulation, Window, Help (`main.cpp:544 buildMenubar`, `MenuBar.cpp`). Web has one title menu (`sim.js:1620`) |
| Menus show the user's own (changed) shortcuts | Yes | Yes | Yes | n/a | Mac `keys.menu(...)`; Windows `shortcuts::menuKeys`; Linux `canvasKeys` in `main.cpp` |
| Alt / F10 opens the menus; Alt+letter opens one | n/a | Yes | Yes | n/a | Windows 0.4 doc (Alt, arrows, Escape, tested by `--menu-test`); Linux `MenuBar.cpp`. macOS has the system menu bar |
| Settings opens from a menu and Ctrl/Cmd+, | Yes | Yes | Yes | Yes | Mac app menu (`CedarLogicApp.swift:64`). Windows File > Settings (`Window.cpp`) plus the toolbar gear (`Toolbar.cpp:67`). Linux Edit > Settings (`main.cpp:605`), **moving to File: In progress**. Web title menu, `sim-prefs.js` |
| Open Recent | Yes | Yes | Yes | n/a | Mac: the system's, from `DocumentGroup` (`CedarLogicApp.swift:42`). Windows `Window.cpp` recentMenu. Linux `main.cpp` gRecentMenu. Web: Your Circuits |
| Window menu lists the open circuits | Yes | Yes | Yes | n/a | Windows `rebuildWindowList`; Linux `gWindowMenu`; Mac the system's |
| Open the Practice Circuit | No | Yes | Yes | n/a | Windows/Linux `main.cpp` (`open-sample`). Not on the Mac (see section 13) |
| Right-click / long-press context menus | Yes | Yes | Yes | Yes | Windows `Window.cpp`; Linux `showContextMenu`; Web `sim-settings.js` partMenu |
| Customizable shortcuts, searchable list, Restore Defaults | Yes | Yes | Yes | No | Mac `ShortcutStore.swift` (about 45 actions). Windows `Shortcuts.cpp` (67 entries), Linux `Shortcuts.cpp` (59). Web Settings > Shortcuts is a read-only list built from `sim-keys.js` |
| Actions rail on the right edge (icons, hover label with the shortcut, click runs; fold tab; folds in a window under 900 pt) | Yes | Yes | No | No | Mac `Actions.swift` (`ActionsRail`, PRs #8, #11). Windows `Rail.cpp` over `Actions.cpp` (the registry, by the Mac's ids) (added 2026-11-03, branch `windows/native-v4-rail`): a Drawn child window at the right of the tabs and canvas, the label a popup with Windows 11's small rounded corners and shadow; no shadow on the canvas when slid out. Windows has no VoiceOver Move Up/Down: Ctrl+Up/Down in the Customize list instead |
| Actions panel: one switch, Settings > Actions > "Show the Actions panel", "Open on hover" under it (greyed when off); no toolbar mode; on and open for everyone by one-time migrations, the choice kept after; no status line | Yes | Yes | Yes | No | Mac (2026-11-03, `mac/rail-simple-tour`): `Prefs.migrateActions`, keys `cl.actions.on04`, `cl.actions.open04`. Windows (2026-11-04, `windows/native-v4-tour`): `Util.cpp` `Prefs::loadFrom` (`actionsOn`, one-time `actionsOn04`/`actionsOpen04` in native.ini; the old `actionsMode`/`actionsHint` dropped), Settings > Actions and the Customize sheet have the two switches (`Settings.cpp`, `ActionsList.cpp`), the panel's menu "Turn Off the Actions Panel", the toolbar's actions group gone (`Toolbar.cpp`); `--rail-check` migrates every old setting. Linux (2026-11-04, `linux/native-v4-tour`): Settings > Actions' two check boxes (the Customize window has them too, and the panel's menu "Turn Off the Actions Panel"), no toolbar mode, on and open once for everyone by `actionsStart` (`native.ini` keys `actionsOn04`, `actionsOpen04`), the old `actionsMode`/`actionsHint` dropped; `--actions-check` checks every old setting |
| Actions rail: drag to reorder on the rail (6 pt or 0.45 s, dashed gap), one order with the Customize list | Yes | Yes | No | No | Mac `Prefs.moveRailAction`; Windows `actions::moveRail`/`moveListed` |
| Customize list: ticks, drag, search by name/menu/shortcut (drag off while searching, Escape clears), Reset to Default; in Settings > Actions and a sheet from the rail's right-click | Yes | Yes | No | No | Mac `ActionsCustomizeList`; Windows `ActionsList.cpp` (Settings > Actions is page 4; Shortcuts 5, Sync 6) |
| Folded rail opens when the pointer reaches the window's right edge (12 pt strip incl. the last pixel column, 100 ms dwell, 400 ms close, peek, Escape), on by default | Yes | Yes | No | No | Mac `EdgeHotStrip` (a tracking area); Windows polls the pointer on the window's 15 ms clock (`ActionsRail::tick`, `rail::inHotStrip`, `rail::Hover`), only while CedarLogic is in front |
| Focus mode folds the rail to a quiet tab (not hidden), restores it after | Yes | Yes | No | No | Mac `ActionsWindowParts`; Windows `ActionsRail::setFocus` (in focus mode the tabs keep the window's top row, the rail starts under them) |
| View > Show/Hide Actions, changeable in Settings > Shortcuts | Yes | Yes | No | No | Mac Ctrl+Cmd+S; Windows Ctrl+B (Ctrl+Shift+S is Export as CedarLogic File and Ctrl+Alt+S Split View there) |
| Keyboard Shortcuts sheet | Yes | Yes | Yes | Partial | Mac `ShortcutsSheet.swift`; Windows/Linux `ShortcutsSheet.cpp`. Web only inside Settings, and the `?` key does not open it |
| Actions rail on the right edge: icon buttons, hover label with the shortcut, a click on its edge folds it to a tab, folds itself under 900 pt | Yes | No | Yes | No | Mac `Actions.swift` `ActionsRail` (PRs #8, #11). Linux `Actions.cpp` (the list, order, search, timing), `Rail.cpp` (the dock in the window's row, the floater and labels in a `GtkOverlay` over the canvas), added 2026-11-03 on `linux/native-v4-rail`. Windows: not in `windows/App` on main. Web: not checked in `cedarlogic-site` |
| Actions: On screen / In the toolbar / Hidden; new installs On screen, earlier ones Hidden with a one-time "New: an Actions rail. Settings ▸ Actions." | Yes | No | Yes | No | Mac `Prefs.swift` (`cl.actions.*`; earlier = `cl.importedWx`, `cl.brandAccentSet` or the welcome seen). Linux `Prefs.cpp` `actionsStart` (earlier = `brandAccentSet` or `hasSeenWelcome` in `native.ini`); the line is a canvas note, after any welcome or What's New. In the toolbar: Linux in Classic and Seamless, before the zoom group (which gives way first); not in Minimal |
| Customize list: tick any menu command, drag to reorder, Reset to Default, search by name, menu or shortcut words; in Settings ▸ Actions and from the rail's right-click menu | Yes | No | Yes | No | Linux `GtkListBox`, drag by a row's handle (GTK drag and drop) or Alt+Up/Down; no dragging while a search is on; Escape clears the search, then closes the window |
| Drag to reorder on the rail itself (6 pt or 0.45 s picks it up, dashed gap, same order as the list, a plain click still runs) | Yes | No | Yes | No | Mac `Prefs.moveRailAction`; Linux `actions::moveOnRail`. Mac also has VoiceOver Move Up/Down; Linux has no screen-reader actions on the rail |
| Folded rail opens from the window's right edge: 12 pt full-height strip incl. the last pixel column, 100 ms dwell (pass-through cancels), peek, opens over the canvas, 400 ms close, held by its menu or a drag, Escape | Yes | No | Yes | No | Mac `EdgeHotStrip` (an AppKit tracking area). Linux: a capture-phase `GtkEventControllerMotion` on the whole window (GTK 3.24), plus the window's leave; the resize border past the edge counts too. "Open it when the mouse reaches the right edge" on by default on both |
| Focus mode folds the rail to a quiet tab (hover and click still open it), leaving restores it | Yes | No | Yes | No | Mac `ActionsWindowParts`; Linux `actions::FoldState` |
| View ▸ Show Actions / Hide Actions, changeable shortcut | Yes | No | Yes | No | Mac ⌃⌘S. Linux F9 (Ctrl+Shift+S is Export as CedarLogic File there; F9 is GNOME's side-pane key) |
| Predict, Then Reveal outside Simulation View goes into it with the lights covered (rail and menu) | Yes | No | Yes | No | Linux `CircuitWindow::startPredict`; enabled when the page has a light or Predict is on |

## 2. Editing

| Feature | Mac | Windows | Linux | Web | Notes / where |
|---|---|---|---|---|---|
| Select, move, rotate, copy, cut, paste, delete, undo, redo | Yes | Yes | Yes | Yes | |
| Duplicate (Cmd/Ctrl+D) and its clipboard setting | Yes | Yes | Yes | Partial | Web duplicates but has no "Duplicate uses the clipboard" setting |
| Add a Gate (A), quick add | Yes | Yes | Yes | Yes | Mac `QuickAddView.swift`; Web `sim.js:925` fuzzy search |
| Nudge with arrow keys | Yes | Yes | Yes | Yes | `cl_edit_nudge` |
| Connect Nearby Pins (menu) | Yes | Yes | Yes | No | Mac `CanvasView.swift:1177`; Windows/Linux `Window.cpp` `connectNearby`. Web: listed as not online in `build_pages.py` |
| C while dragging connects nearby pins | Yes | Yes | Yes | No | Mac `CLCanvas.swift:336`; Windows `Canvas.cpp:1522`; Linux `Canvas.cpp:1473` (`cl_edit_connect_while_moving`). Range tuning on Windows/Linux: **In progress** |
| Lock in Place, Unlock Part, Unlock All Parts | Yes | Yes | Yes | Yes | Mac `CedarLogicApp.swift:708`; Windows `CMD_LOCK_IN_PLACE`; Linux `win.lock-in-place`; Web `lockSel` (`sim.js`) |
| Lock the circuit (nothing editable, switches still work) | Yes | Yes | Yes | Yes | |
| Part settings (inspector) and RAM/ROM editor | Yes | Yes | Yes | Yes | Mac `InspectorView.swift`, `RamEditorView.swift`; Windows `Dialogs.cpp`; Linux `Dialogs.cpp`, `RamEditor.cpp`; Web `sim-settings.js` |
| Find, Find Next, Find Previous | Yes | Yes | Yes | No | Mac `FindBar.swift` + Find menu; Windows `FindBar.cpp`, Edit menu F3 / Shift+F3; Linux `FindBar.cpp`, Edit > Find. Web: palette search only |
| Zoom in/out/fit, Actual Size | Yes | Yes | Yes | Partial | Web has zoom, wheel/pinch and Fit; no Actual Size (`build_pages.py` KEY_GROUPS) |
| Focus mode | Yes | Yes | Yes | No | Mac `CLWindow.swift`; Windows/Linux `Window.cpp` |
| Minimap | Yes | Yes | Yes | Yes | Mac `CLSidePanel.swift`; Windows `Palette.cpp`; Linux `MiniMap.cpp`; Web `sim.js` |
| Side panel: categories, search, drag to canvas, Shift+1..0 jumps | Yes | Yes | Yes | Partial | Web has no category-jump keys |
| My Parts (save a selection as a part) | Yes | Yes | Yes | No | Mac `MyParts.swift`; Windows/Linux `Collections.cpp` + `Palette.cpp`. Web: "Templates and My Parts" are listed app-only in `build_pages.py:232` |
| Tabs: new, close, rename, reorder, Reopen Closed Tab | Yes | Yes | Yes | Partial | Web has new, close, rename (double-click), reorder; no Reopen command and no Cmd+T/W (Undo brings a closed page back) |
| Split view, Switch Side, Close Split | Yes | Yes | Yes | Yes | Mac `CLWindow.swift` SplitState; Windows `CMD_SPLIT_VIEW`; Linux `win.split-view`; Web `sim-split.js` |
| Ctrl/Cmd+Tab switcher (panel of tabs, most recent first) | Yes | Yes | Yes | Partial | Mac `TabSwitcher.swift`; Windows/Linux `TabSwitcher.cpp` (Ctrl+Tab look: **In progress**). Web steps tabs with Ctrl+Tab / Alt+Shift+arrows (`sim-files.js:417`), no panel |
| Page links (TO/FROM across pages), per-tab Connect to, Connect/Disconnect All Pages | Yes | Yes | Yes | Yes | Mac `CedarLogicApp.swift:391`; Windows `Window.cpp:833`; Linux `main.cpp:667`; Web `sim-files.js:521` |
| "New pages share links" setting | Yes | Yes | Yes | Yes | Mac `SettingsView.swift:464`; Windows `Settings.cpp:627`; Linux `Prefs.cpp`; Web `sim-prefs.js` links |
| Wire value tag when resting on a wire | Yes | Yes | Yes | Partial | Mac `SettingsView.swift:437`; Windows `Canvas.cpp:306`. Web highlights the hovered wire and sets a tooltip; no value tag found |

## 3. Wires and routing

| Feature | Mac | Windows | Linux | Web | Notes / where |
|---|---|---|---|---|---|
| Draw wire pin to pin | Yes | Yes | Yes | Yes | |
| Drag a wire's runs / bends | Yes | Yes | Yes | Yes | Web `sim-wire.js`, `sim.js:3548` (run cursors); the old file said No |
| Straighten Wires (S) | Yes | Yes | Yes | Yes | `cl_edit_straighten` (Windows `Window.cpp:2573`); Web `sim-route.js` (WebAssembly router) |
| Tidy Up, Keep My Layout and Full Rearrange, preview, Return/Esc/Tab | Yes | Yes | Yes | Yes | `cl_edit_tidy_*`; Windows `Canvas.cpp:1494`, `Window.cpp:2613 switchTidyMode`; Linux `Canvas.cpp:1402`; Web `sim-route.js:490` |
| Tidy Up mode setting (keep / rearrange) | Yes | Yes | Yes | Yes | Mac `SettingsView.swift:471`; Web Settings > Editing |
| Wire look settings (thickness, low-wire colour, bend dots, dot size) | Yes | Yes | Yes | Partial | Web: thickness, dots, dot size; no low-wire colour choice |

## 4. Simulation, checking, learning tools

| Feature | Mac | Windows | Linux | Web | Notes / where |
|---|---|---|---|---|---|
| Run, pause, step, speed | Yes | Yes | Yes | Yes | |
| Step Clock (K), toolbar button, click a manual clock to step it | Yes | Yes | Yes | Yes | Mac `CanvasView.swift:472, 1848`; Windows `Window.cpp:2770`, `Canvas.cpp:1211`, toolbar `Canvas.cpp:512`; Linux `Window.cpp:2406`, `Canvas.cpp:1306`; Web "Step Clock" in the title menu and `K` |
| Simulation View | Yes | Yes | Yes | Yes | Windows `CMD_SIM_VIEW`; Linux `win.sim-view`; Web `sim.js` |
| Projector mode | Yes | Yes | Yes | Yes | Windows `CMD_PROJECTOR`; Linux `win.projector`; Web `sim-prefs.js` |
| Predict, Then Reveal | Yes | Yes | Yes | Yes | Mac `Predict.swift`; Windows `Predict.cpp`, Simulate menu (`Window.cpp:380`); Linux `Predict.cpp`, Simulation menu; Web `sim.js` predict |
| Presenter mode (mirror to a second display) | Yes | No | No | No | Mac `Presenter.swift`, `RenderPresenter.swift`. Mac only by design |
| Oscilloscope and timing diagrams | Yes | Yes | Yes | Yes | Mac `ScopeView.swift`, `TimingDiagram.swift`; Windows/Linux `Scope.cpp`; Web `sim-scope.js` |
| Truth table, Karnaugh maps, simplest formulas, CSV | Yes | Yes | Yes | Yes | Mac `TruthTableView.swift`; Windows/Linux `TruthTableWindow.cpp`; Web `sim-truth.js`, `truth-table.js` |
| Build This as a Circuit (from the table) | Yes | Yes | Yes | Yes | Web `sim-truth.js:589` hands the table to `sim-formula.js` |
| Build from Formula | Yes | Yes | Yes | Yes | Mac `BuildFormulaView.swift`; Windows/Linux `Dialogs.cpp` + `Formula.cpp`; Web `sim-formula.js` |
| Check My Circuit: formula, minterms, table | Yes | Yes | Yes | Yes | Mac `CircuitCheck.swift`; Windows/Linux `TruthTableWindow.cpp` (`cl_check_expected`, `cl_check_table`); Web `sim-check.js` |
| Check My Circuit: clocked (count, state table, timing table) | Yes | Yes | Yes | Yes | Windows/Linux `cl_check_clocked*`, `cl_check_step_count` in `TruthTableWindow.cpp`; Web `sim-check.js:1026` |
| Templates: New from Template, Save as Template, Clock choice | Yes | Yes | Yes | Partial | Mac `Templates.swift`, `TemplatesExamples.swift`. Windows `Collections.cpp` reads `res/templates` (27 files plus the Lab Page built in code: Flip-Flops and Latches 10, Combinational 5, Registers 5, Classic Mistakes 4, Counters 1, Built In 2). Linux `Collections.cpp` + `res/templates`. Web has no New/Save as Template; it has Examples (below) |
| Built-in examples | Yes | Yes | Yes | Yes | Same 28 on Mac, Windows and Linux (Lab Page plus the 27 above; Windows and Linux are generated from the Mac's, `Templates.swift:141-429`). Web: about 33 examples in six groups incl. Classic Mistakes (`sim.js:553 EX_CATS`) |
| Lab Page starter | Yes | Yes | Yes | No | |

## 5. Drawing and notes

| Feature | Mac | Windows | Linux | Web | Notes / where |
|---|---|---|---|---|---|
| Draw on the circuit: pen, highlighter, eraser, three widths, colours | Yes | Yes | Yes | Yes | Mac `Drawing.swift`; Windows `Canvas.cpp:566` (drawing bar), `Ink.h`; Linux `Ink.cpp`, `Canvas.cpp`; Web `sim-draw.js`. Windows takes pen input (`WM_POINTER*`, `Canvas.cpp:1011`); Linux handles a tablet eraser (`Canvas.cpp:1274`) |
| Show / Hide Drawing, Done Drawing | Yes | Yes | Yes | Yes | |
| Clear Drawing on This Page | Yes (no prompt, one Undo step) | Yes | Yes | Yes | Mac `Drawing.swift:137` clears "without asking". A confirmation on Windows/Linux: **In progress**. Mac has none, so decide which behaviour is right and make all three match |
| Drawing carried in the .cdl, sync, share link (when shown and it fits) | Yes | Yes | Yes | Yes | Linux `main.cpp:801-815` as the Mac; Windows `Window.cpp:2330` (a plain and a drawn copy, as the Mac) |
| Notes for the circuit | Yes | Yes | Yes | Yes | Mac `Notes.swift`; Windows `Notes.cpp`; Linux `Notes.cpp`; Web `sim-notes.js`. Notes never go in a share link (Mac, Linux, Web; see Windows in section 7) |

## 6. Files and library

| Feature | Mac | Windows | Linux | Web | Notes / where |
|---|---|---|---|---|---|
| Your Circuits library, saves as you work | Yes | Yes | Yes | Yes | Mac `LibraryView.swift`; Windows `Library.cpp`, `LibraryWindow.cpp`; Linux same names; Web `sim-library.js` (IndexedDB) |
| Version History (restore a version) | Yes | Yes | Yes | Yes | Mac `LibraryView.swift:722`; Windows/Linux `LibraryWindow.cpp`; Web `sim-history.js` |
| Recently Deleted (a list you can restore from) | Yes | Yes | Yes | Yes | Mac sheet over Your Circuits (`LibraryView.swift:667`); Windows `LibraryWindow.cpp:44` ("Recently Deleted (N)" beside the title; `Library.cpp:257`); Linux `LibraryWindow.cpp:46`, `Library.cpp:247`; Web `sim-library.js` (30 days). All follow `docs/RECENTLY-DELETED.md`. Left over on Windows: `SyncApp.cpp:98 forWindows` still rewrites the engine's "Recently Deleted" to "the Trash folder" in sync notices, from before the list existed |
| Open / import .cdl v1, v2, v3 | Yes | Yes | Yes | Yes | |
| Save / export .cdl; Export for older CedarLogic (v2, v1.x) | Yes | Yes | Yes | Partial | Web only offers "Download for Classic CedarLogic" when needed (`sim-draw.js`). Windows/Linux submenu "For CedarLogic 2 / 1.x" |
| Recovery of unsaved work | Yes | Yes | Yes | Yes | Windows/Linux `Recovery.cpp`; Web IndexedDB |
| Double-click .cdl / `cedarlogic://` link opens the app | Yes | Yes | Yes | Yes | Mac `Info.plist`; Windows installer + `Integration.cpp`; Linux `res/cedarlogic.desktop`; Web manifest file handler |
| "Open .cdl files with CedarLogic" row in Settings | Yes | Partial | Yes | n/a | Windows has a Start menu switch (`Settings.cpp:537`) but no default-app row. Linux `Settings.cpp:365` (`xdg-mime`) |

## 7. Export, print and sharing

| Feature | Mac | Windows | Linux | Web | Notes / where |
|---|---|---|---|---|---|
| Export as Image: formats | PNG, PDF | PNG, PDF | PNG, PDF, SVG | PNG | Mac `ExportImageView.swift`; Windows `Export.cpp:346`; Linux `ExportImage.cpp:5`; Web `sim-picture.js` (no PDF) |
| Export as Image: looks | Match Window, Light, Black & White | Match Window, Light, Black & White | Match Window, Light, Black & White | Screen, Light, Dark, Print | Mac `ExportImageView.swift:209`; Windows `Export.cpp:260`; Linux `ExportImage.cpp:404` |
| Export as Image: preview, grid lines, Include drawing, name and result strip, Copy | Yes | Yes | Yes | Yes | Windows `Export.cpp:211-253`; Linux `ExportImage.cpp:316-345` |
| Export as Image: Share (system share sheet) | Yes | No | No | n/a | Mac `ExportImageView.swift:381` (macOS share picker). Web has a separate "Share…" (`sim.js`, Web Share) |
| Print | Yes | Yes | Yes | Yes | Mac `ExportPrint.swift`; Windows/Linux File > Print; Web through the browser |
| Export Lab Report (PDF) | Yes | Yes | Yes | No | Mac `LabReport.swift`; Windows `LabReport.cpp` + `Pdf.cpp`; Linux `LabReport.cpp`. Web can save only a timing-diagram picture (`sim-scope.js:76`) |
| Share Link (copy a link; website opens it) | Yes | Yes | Yes | Yes | Mac `ShareLink.swift`; Windows `ShareLink.cpp`, `Window.cpp:2302`; Linux `main.cpp:795`; Web `sim-share.js` |
| Share Link leaves out the student's Notes | Yes | Yes | Yes | Yes | Mac `ShareLink.swift:26` (`CL_SAVE_NO_NOTES`); Windows `Window.cpp:2330`; Linux `main.cpp:810` |
| Send Feedback > "send this circuit too" leaves out Notes | Yes | Yes | Yes | n/a | Mac `Feedback.swift:268`; Windows `Feedback.cpp:1542`; Linux `Feedback.cpp:885` (all `CL_SAVE_NO_NOTES`) |

## 8. Sync and Classroom

| Feature | Mac | Windows | Linux | Web | Notes / where |
|---|---|---|---|---|---|
| Sync: turn on, show code, "I have a code", QR to scan from a phone | Yes | Yes | Yes | Yes | Mac `Sync.swift`, `SyncSettingsView.swift`; Windows `SyncApp.cpp`, `SyncUI.cpp`; Linux same; Web `sim-library.js`, `sync-core.js`, `qrscan.js` |
| Sync: device list, name, Remove a device | Yes | Yes | Yes | Yes | Mac `Sync.swift:388`; Windows `SyncUI.cpp:549-669`; Linux `SyncUI.cpp:786-957`; Web `sim-library.js:840`. Old file said No for Windows/Linux |
| Sync: your name on every device (profile record) | Yes | Yes | Yes | Yes | Mac `Sync.swift:361`; Windows `SyncApp.cpp:346`; Linux `SyncApp.cpp:50` |
| Sync: Turn Off with "also remove synced circuits" | Yes | Yes | Yes | Yes | Windows `SyncUI.cpp:463` |
| Classroom (teacher and student) | Yes | No | No | Yes | Mac `Classroom*.swift`, `RenderClassroom.swift`; Web `sim-classroom.js`, `classroom-core.js`. The core compiles on Windows/Linux (`CMakeLists.txt`) but nothing in `App/` calls it. Out of 0.4 per the plan |
| Make This Window Editable / Hand In | Yes | No | No | Yes | Classroom only |

## 9. Send Feedback

| Feature | Mac | Windows | Linux | Web | Notes / where |
|---|---|---|---|---|---|
| Send Feedback window (summary, details, tags, priority, email, contact OK) | Yes | Yes | Yes | No | Mac `FeedbackView.swift`; Windows/Linux `Feedback.cpp`. Web has no feedback form in the simulator |
| Summary required before Send | Yes | Yes | Yes | n/a | Mac `Feedback.swift:259`; Windows `Feedback.cpp:1122`; Linux `Feedback.cpp:872` ("Write a short summary first."). Already on both branch tips; also on the in-progress list |
| Screenshot of the circuit window | Yes | Yes | Yes | n/a | Mac `FeedbackCapture.swift`; Windows `Feedback.cpp:793`; Linux `Capture.cpp` |
| Record the window (1 minute, only the app window, pointer and click ring) | Yes | Yes | Yes | n/a | Mac `AVAssetWriter` MP4 (`FeedbackCapture.swift`); Windows Media Foundation MP4 (`FeedbackCapture.cpp:229`, needs the Media Feature Pack on N editions); Linux MP4 through ffmpeg, else animated PNG (`Capture.cpp`) |
| Add image (up to three) | Yes | Yes | Yes | n/a | |
| Send the circuit too | Yes | Yes | Yes | n/a | Windows version leaks notes, see section 7 |
| Sending progress, and failure keeps the draft | Yes | Yes | Yes | n/a | Mac progress bar with MB (`Feedback.swift:298`); Windows/Linux text in the form and a "wasn't sent" note |
| Confirmation screen after sending ("Thank you", Send Another, Done) | Yes | Partial | Partial | n/a | Mac `FeedbackView.swift:379`. Windows/Linux: a one-line note "Feedback sent. Thank you!" and the window closes. **Confirmation screen: In progress** |
| "Request more" | Not found | Yes | Yes | n/a | Windows `Feedback.cpp:494`, Linux `Feedback.cpp:453` (`sender_cap`: offered while the server caps a sender). Not in the Mac code; the nearest thing is the sent screen's Send Another |
| Fades on the feedback and other windows | Yes | In progress | In progress | n/a | |

## 10. Updates, testing groups, diagnostics

| Feature | Mac | Windows | Linux | Web | Notes / where |
|---|---|---|---|---|---|
| In-app update check and install | Yes | Yes | Yes | Partial | Mac Sparkle (`Updates.swift`); Windows `Updater.cpp` and Linux `Updater.cpp` (signed manifest, SHA-256, `windows/linux-native-testing` tag). Web `/app/` shows an "Update ready" bar (`app.js:307`); the online page just loads the new site |
| "Check for new versions" switch | No | Yes | Yes | n/a | Windows `Settings.cpp:555`; Linux `Settings.cpp:382` |
| Beta / normal testing group (two update feeds) | Yes | Yes | Yes | n/a | Mac `Updates.swift:10,52`, `SettingsView.swift:326`; Windows `Updater.cpp`, `Settings.cpp:629`; Linux `Updater.cpp`, `Settings.cpp:400` |
| Crash reports (opt-in switch, Sentry) | Yes | Yes | Yes | No | Mac `CrashReports.swift` (Settings > Privacy since PR #29). Windows (2026-11-04): `CrashReports.cpp`, sentry-native 0.17.4 built in CI (in-process backend, static; no handler exe), the Mac's Sentry project tagged `platform=windows`, paths and names cleaned in before_send; CI crashes a copy on purpose and scans the report a stand-in for Sentry receives. Linux (2026-11-05): `CrashReports.cpp`, the same sentry-native 0.17.4 built in CI for x86_64 and aarch64 (in-process backend, static, no transport of its own: the envelope goes through the curl program the app already uses, so no libcurl in the .deb or AppImage), tagged `platform=linux`, `/home/<user>/` and names cleaned in before_send and again at send; CI crashes a copy run from under the home folder and scans the report a local stand-in receives (`linux/Tools/sentry-mock.py`); stripped .deb/AppImage, the unstripped app is a CI artifact. Linux `SessionCheck.cpp` is the CI `--session-check`, not a reporter |
| Usage stats (opt-in, `/api/usage`: snapshot, delta, ping) | Yes | Yes | Yes | No | Mac `UsageReport.swift`, `UsageStats.swift`. Windows (2026-11-04): `UsageReport.cpp`, `UsageStats.cpp` (WinHTTP; the Mac's setting names, plus `showPalette` and `checkUpdates`; `%APPDATA%\CedarLogic\Usage\usage.json`, the user's alone); `--usage-check` against the Mac's `server.py`, `--usage-live` against the draft. Linux (2026-11-05): `UsageReport.cpp` (the Windows engine, ported), `UsageStats.cpp` (curl from its argv, no shell; `app.os` from `/etc/os-release`, "debian 12"; `~/.config/CedarLogic/usage.json`, 0600); `--usage-check` against the same `server.py` in CI, `--usage-live` run against the draft |
| One consent: "A small favour" (welcome page; a sheet for updaters after What's New, before Show Me Around) | Yes | Yes | Yes | No | Mac `Privacy.swift`, `Welcome.swift`. Windows (2026-11-04): `Privacy.cpp`, `Welcome.cpp` (page 6 of 7, the sheet); `--privacy-check` presents both in real windows and answers them with real clicks and keys. Linux (2026-11-05): `Privacy.cpp`, `Welcome.cpp` (page 6 of 7, the sheet; both scroll on an 800x480 screen); `--privacy-check` under Xvfb clicks both with the real pointer (xdotool), at 1600x1000 and 800x480 |
| Lab policy keys (DisableCrashReporting, DisableUsageStats) | Yes | Yes | Yes | n/a | Mac managed preferences. Windows `HKLM\Software\Policies\CedarLogic` (DWORD 1; HKCU too); CI sets them and checks Settings > Privacy greys out. Linux `/etc/cedarlogic/policy.ini` (`DisableCrashReporting=true`, `DisableUsageStats=true`); CI checks with a stand-in (`CL_POLICY_FILE`) that nobody is asked and Settings > Privacy greys out |
| What's New window (4.2: one screen with Try It buttons, in place of the 0.4 tour) | Yes | Yes | Yes | Partial | Mac `WhatsNew.swift`; Windows/Linux `Welcome.cpp`; the words in `CedarWhatsNew.h`. Web's menu opens the website page `/whats-new/` (`sim.js:1678`) |
| Welcome / first run, Guided Tour | Yes | Yes | Yes | Partial | Mac (2026-11-03): the welcome has an Actions panel page (the two switches beside a picture), and as it closes Show Me Around starts; What's New's panel card has "Show or Hide It…". Windows (2026-11-04): the same page (`Welcome.cpp` `pageActions`, the switches and a drawn picture of the window), What's New's "Show or Hide It…" card, and its finale's "Show me around" and "Learn logic: the Guided Tour" tiles. Linux (2026-11-04): the welcome's "The Actions panel" page (six pages now), Show Me Around after it however it closes, What's New's "Show or Hide It…" card and its finale's "Show me around" tile (`Welcome.cpp`). Web: first-run toast and coach marks in the `/app/` phone shell only (`sim-mobile.js:1211`); no tour |
| Help > Learn Logic Online… (the website's lessons, cedarlogic.netlify.app/learn/, in the browser) | Yes | Yes | No | n/a | Mac (2026-11-04): Help menu beside Learn Logic: Guided Tour (`CedarLogicApp.swift`, `AppActions.openLearnOnline`), in the Actions list under Help (`learnOnline`, so it can go on the panel), and a line on Help's first page ("More lessons with live circuits: Learn on the CedarLogic website"). Windows (2026-11-04): Help menu beside Learn Logic: Guided Tour (`Window.cpp`, `CMD_LEARN_ONLINE`, ShellExecute), in the Actions list under Help (`learnOnline`), a line on Help's first page and "Learn Logic Online" under More in Help's list (`Help.cpp`). Linux: not yet |
| Help window with search | Yes | Yes | Yes | Partial | Mac `Help.swift`; Windows/Linux `Help.cpp`. Web links to the Learn pages |
| Launch screen with first-launch sound | Yes | Yes | Yes | No | Mac `Splash.swift`; Windows/Linux `Splash.cpp` |
| 0.4 intro (the circuit draws itself, the LED and "0.4" light, the icon flies into the launch screen) on the first launch and the first after an update | Yes | Yes | Yes | No | Mac `Intro.swift`; Windows and Linux `Intro.cpp` (added 2026-11-03: same timeline, look and once-only keys `introFirstLaunchPlayed`/`introUpdatePlayed`, `CL_INTRO`/`CL_NO_INTRO`, any key or click skips, `--render-intro <dir>` frames in CI's renders). Windows: Animation effects off = the launch screen's still. Linux: one window where the circuit window comes in; gives way to the still launch screen on slow frames. Mac rounds 4 and 5 (2026-11-03): the launch panel holds 1.1 s longer (6.07 s in all), a deeper backdrop (push-in, softer grid, light under the gate, motes, wider glow on lit wires), a breath and a lift of light at the LED, the chime on the first launch and the first after an update (on the picture's clock, the bell at 3.96 s into FirstLaunch landing on the LED), Help > Play the Intro (in the Actions list too), and Settings > General > "Play the intro every time CedarLogic opens" (silent; `CL_INTRO=every`); Mac 2026-11-04: that checkbox became "When CedarLogic opens" (Short intro by default, so every ordinary launch plays a 3.55 s silent short intro, no launch panel; see the launch screen row). Windows has all of it too (2026-11-03, `Intro.cpp`, `Splash.cpp`; `--rail-check` checks the rules, CI's renders the 365 frames). So does Linux (2026-11-03, `Intro.cpp`, `Splash.cpp`: the backdrop's grid, vignette and glows drawn once into images, so it stays cheap on a Raspberry Pi, and the slow-frame fallback to the still panel kept; the sound cut in memory and started after the first frame, offset by however long that took; Help > Play the Intro is Alt+H, I too; `--intro-check` checks the rules, CI's live check plays the update, every-launch and menu intros, and its renders keep the 365 frames' key moments) |
| Quit confirmation | Yes | Yes | Yes | n/a | Mac `QuitConfirm.swift`; Linux `QuitConfirm.cpp`; Windows `Window.cpp:2035` |

## 11. Settings window, row by row

Mac pages: General, Appearance, Canvas, Toolbar, Shortcuts, Sync
(`SettingsView.swift:10`). Windows (`Settings.cpp:486`) and Linux have the same
six. Web has five (`sim-prefs.js:26`): Appearance, Canvas, Editing, Shortcuts,
About.

| Setting | Mac | Windows | Linux | Web | Notes |
|---|---|---|---|---|---|
| Your name (printed on exports) | Yes | Yes | Yes | Yes | Web: Editing |
| Opening a circuit (replace / new window) | Yes | Yes | Yes | n/a | |
| New circuits start from (template) | Yes | Yes | Yes | No | |
| Opening .cdl files default-app row | Yes | Partial | Yes | n/a | see section 6 |
| Launch screen: "When CedarLogic opens" (Mac: Short intro, Full intro, Classic launch screen, None; was "Play the intro every time CedarLogic opens", silent) | Yes | Yes | Yes | n/a | Mac General (`SettingsView.swift`, `Intro.AtLaunch`, `cl.introAtLaunch`; 2026-11-04): four choices. Short intro (the default for everyone, new and earlier installs: the drawing alone, silent, 3.55 s, its bloom crossfading straight into the window, no launch panel; on a slow Mac it holds lit at 3.03 s until the window is ready, 10 s at most; `CL_INTRO=short`), Full intro (6.07 s with the panel, silent; `CL_INTRO=every`), Classic launch screen (the launch panel alone as before the intro, silent, about 2.5 s), None (no launch screen and no opening card, the window straight in). Settled once from 0.3's checkbox: never touched, Short; turned off (a saved `false`), Classic; on, Full. The first launch and the first after an update play the full intro with the chime whatever the choice. Windows General (`Settings.cpp`, `intro::AtLaunch`, `introAtLaunch`; 2026-11-04): the same four choices and the same short intro (3.55 s, `CL_INTRO=short`, `--render-intro <dir> short`: 214 frames; no slow-machine hold, as the Windows intro only starts once the launch's windows are made); settled once from the checkbox, which was on by default for a day: never touched or left on, Short; turned off, Classic; turned on when it began off (a saved `true` without `introEveryLaunchSet`), Full. Linux General (`Settings.cpp`, `intro::AtLaunch`, `introAtLaunch` in native.ini; 2026-11-04): the four choices and the short intro as the Mac's (3.55 s, 214 frames from `--render-intro short`, `CL_INTRO=short`; no hold, as its intro starts only once the windows are made); settled once from the old checkbox to Short whatever it said (it was saved with every save, off by default until 2026-11-04 and on after, so a choice can't be told from the default); the Lite tier kept. Windows doesn't have the short intro or the four choices yet |
| Ask before quitting | Yes | Yes | Yes | n/a | |
| Status bar | Yes | Yes | Yes | No | |
| Testing group (beta / normal) | Yes | Yes | Yes | n/a | |
| Crash reports | Yes | Yes | Yes | No | Settings > Privacy on the Mac, Windows and Linux (greyed by policy) |
| Privacy page (both switches, See What's Sent, Last sent, Delete What's Been Sent) | Yes | Yes | Yes | No | Mac `PrivacySettingsView`; Windows `Settings.cpp` (page 8, `--dialog preferences --page 7`); Linux `Settings.cpp` (page 8, `--show settings:7`) |
| Theme at launch | Yes | Yes | Yes | Partial | Web: Light or Dark only, no follow-system or last-used |
| App colour (accent) | Yes | Yes | Yes | Yes | Web 7 colours, same names |
| Tabs: Modern / Classic | Yes | Yes | Yes | No | Mac `Prefs.classicTabs`; Windows `Settings.cpp:661`; Linux `Settings.cpp:404` |
| Grid on/off, style, darker every 5 | Yes | Yes | Yes | Yes | |
| Wire thickness, low-wire colour, bend dots, dot size | Yes | Yes | Yes | Partial | Web has no low-wire colour |
| Gate size, side-panel names and category keys | Yes | Yes | Yes | No | |
| Wire value tag; mouse wheel; trackpad; reverse zoom; right-click rotates; Duplicate clipboard | Yes | Yes | Yes | No | Web only has Tidy, New pages, name, haptics |
| New pages share links; Tidy Up mode | Yes | Yes | Yes | Yes | |
| Toolbar: three styles (Seamless, Classic, Minimal) with pictures, groups, circuit name, Step Clock | Yes | Yes | Yes | No | Web has only "Show Step Clock in the top bar" |
| Dark-mode switch as a toolbar option | No | Yes | Yes | n/a | `showThemeToggle` |
| Shortcuts page: record, conflicts, Restore Defaults | Yes | Yes | Yes | No | |
| Actions page (where they go, open from the edge, the Customize list) | Yes | No | Yes | No | Linux Settings has seven pages now (Actions before Shortcuts, as the Mac) |
| Sync page | Yes | Yes | Yes | Yes (sheet) | |

## 12. In progress on Windows and Linux (do not count as gaps)

Being added by other agents at the time of writing. The Mac column says what
the target is.

| Item | Mac today | Windows | Linux |
|---|---|---|---|
| Feedback confirmation screen | `FeedbackView.swift:379` | In progress | In progress |
| Required summary | yes | on branch tip already | on branch tip already |
| "Request more" | not found in Mac code | done (`Feedback.cpp:494`) | done (`Feedback.cpp:453`) |
| Fades | yes | In progress | In progress |
| Ctrl+Tab look | `TabSwitcher.swift` | In progress | In progress |
| C-connect range | `CLCanvas.swift:336` | In progress | In progress |
| Clear-drawing confirmation | **none on Mac** ("without asking", one Undo) | In progress | In progress |
| Settings under File | app menu | already under File | In progress (now Edit > Settings) |

## 13. On Windows / Linux but not on the Mac (keep when merging)

Open the Practice Circuit (File); Gate Settings as a menu command; Rename Tab
as a menu command; Next/Previous Tab in the menu; Gate Palette / Status Bar
toggles in View; Tidy Up by Signal Flow as its own item; Windows Projector,
Show Grid and Dots at Bends in the menus; "Check for new versions" switch;
dark-mode toolbar button option; Alt/F10 menu navigation; Linux Full Screen
(F11), PNG/PDF/SVG export, ffmpeg-or-APNG recordings; Windows installer,
Start menu offer, ARM64 build; the CI helpers (`--screenshot`, `--show`,
`--menu-test`, `--feedback-capture-test`, `--session-check`).

## 14. Accessibility and keyboard-only use

| Feature | Mac | Windows | Linux | Web | Notes / where |
|---|---|---|---|---|---|
| Screen-reader labels on controls | Partial | No | No | Yes | Mac labels on the drawing tools, sim bar, notes, sync QR, Karnaugh map (`Drawing.swift`, `SimBar.swift`, `TruthTableView.swift:657`); the canvas is exposed only for Predict (`CanvasView.swift:272`). Windows: no UI Automation / `WM_GETOBJECT` code (owner-drawn Direct2D). Linux: one accessible name on the Notes box (`Notes.cpp:71`). Web `aria-*` throughout `sim*.js` |
| Pick and wire parts from the keyboard | No | No | No | Yes | Web `sim.js:2945 pickNext`, W to wire, arrows. The native canvases have arrow-key nudge but no way to pick a part or make a wire without the mouse |
| Menus reachable by keyboard | Yes | Yes | Yes | Yes | Windows Alt/F10 + letters; Linux F10 / Alt; Linux also context menu from the keyboard (`Window.cpp:909`, Menu key, Shift+F10) |
| Show Me Around: a spotlight walk round the window (palette, canvas, toolbar, Actions panel, run controls, tabs, menu bar), Next/Back/Skip, → ← Return Escape, skips what isn't showing, opens a folded panel for its stop; starts by itself until seen once (`cl.showMeAroundSeen`), after the welcome (any button; the lesson after it), after What's New, on any launch; Help > Show Me Around; the lesson renamed "Learn Logic: Guided Tour" | Yes | Yes | Yes | No | Mac `ShowMeAround.swift` (2026-11-03, `mac/rail-simple-tour`): places marked with `.tourSpot`, a dim with one rounded hole, a card with a pointer; Reduce Motion cuts with a fade. Windows `ShowMeAround.cpp` (2026-11-04, `windows/native-v4-tour`): the same seven stops and words, a layered popup over the window (the hole's pixels clear, so clicks reach what's lit), places from `CircuitWindow::tourSpot`; the menus are in the window's title row, so the last stop lights them (no picture of a menu bar) and says Settings is under File (Ctrl+,); "Animation effects" off cuts with a fade; hidden while a dialog is over the window; `prefs().showMeAroundSeen`; `--dialog show-me-around --page N` pictures, `--rail-check` lines `show me around: ...`. Linux `ShowMeAround.cpp` (2026-11-04, `linux/native-v4-tour`): the same seven stops and words (the last points at the window's own menus), two drawing layers (title bar and window) with one rounded hole, ring and card with a pointer; animations off or slow frames: a cut with a quick fade; only the changing part redrawn; `--session-check` walks it and its auto-starts, CI pictures every stop (`--show walk:N`) |
| About: "Questions? cedarlogic@proton.me", the address a mailto link | Yes | Yes | Yes | No | Mac `CedarLogicApp.swift` `aboutCredits`; Windows `Welcome.cpp` (about), `--rail-check` "about: ..."; Linux `About` card (2026-11-04), `--actions-check` checks the mailto |
| Settings: the mouse wheel over a closed drop-down scrolls the page, never changes its value | Yes | Yes | Yes | n/a | Windows `Dialogs.cpp` `choiceProc` (every Form's Choice: Settings and the other dialogs; Windows' hover scrolling sent the wheel to the combo box) passes it to the dialog unless its list is open; sliders and steppers already passed it on; `--rail-check` "settings: the wheel ..."; Linux (PR #23, 2026-11-03): every dropdown, spin button and slider app-wide passes the wheel to the page, `--settings-check` turns the wheel over each |
| Reduced motion respected | Partial | Yes | Yes | Yes | Mac only the splash and the intro (`Splash.swift`, `Intro.swift`); Windows `Welcome.cpp`, `Window.cpp`, `Splash.cpp`, `Intro.cpp`; Linux `Anim.h`; Web `prefers-reduced-motion` |
| High-contrast | No | No | No | Partial | One reference in `sim.js`; nothing in the native apps |

## 15. Gaps to close before 0.4

Ordered by how soon a student or teacher would run into it. "(IP)" is already
being worked on.

1. ~~**Windows has no Predict, Then Reveal.**~~ Done on the int3 tip (`windows/App/Predict.cpp`). Mac, Linux and Web have it, and it
   is the main Simulation View classroom activity. Windows needs the
   `Predict.cpp` equivalent, the Simulation menu items and the cover/ring
   drawing. (`linux/App/Predict.cpp` is the model.)
2. ~~**Windows leaks the student's Notes.**~~ Done on the int3 tip (`Window.cpp:2330`, `Feedback.cpp:1542`). Share Link (`Window.cpp:2307`) and
   Send Feedback's "send this circuit" (`Feedback.cpp:1132`) use
   `cl_document_save_text`. Switch to `cl_document_save_text_ex` with
   `CL_SAVE_NO_NOTES` (and the Mac/Linux drawing rules) as `linux/App/main.cpp:795-815`
   does. A student pasting a link into a chat shares their notes; this is the
   one gap that can hurt someone, and it is a few lines.
3. Match Window: done on both int3 tips. Still open: **Export as Image on Windows has no Share** (Linux has `_Share…`). Was: **Export as Image on Windows and Linux has no Match Window look** (dark
   mode circuits export light only) and no Share. Add the third look to
   `Export.cpp` / `ExportImage.cpp`.
4. ~~**Deleting a circuit has no way back inside any native app.**~~ Done: Recently Deleted on Mac, Windows and Linux (section 6). Windows,
   Linux and Mac move it to a hidden `.Trash` folder in the library; the web
   has a Recently Deleted sheet. Add a Recently Deleted list to Your Circuits
   (the sync dialogs on all three already promise "Recently Deleted").
5. **The web app is missing the teaching-day basics**: Find, New from Template
   / Save as Template / My Parts, a Lab Report PDF and PDF export, focus mode,
   Reopen Closed Tab, Connect Nearby (and C while dragging), Actual Size, a
   welcome/tour, and Send Feedback. These are exactly what `build_pages.py`
   `APP_ONLY` lists as "a few more tools".
6. **Polish a student will see on Windows/Linux (IP):** feedback confirmation
   screen and "Request more", fades, the Ctrl+Tab panel look, the C-connect
   range, Settings under File on Linux, and the clear-drawing confirmation
   (decide whether the Mac should confirm too, since it currently does not).
7. Tabs Modern/Classic: done on Windows. Was: **Windows Settings is missing Tabs Modern/Classic** and the "Opening .cdl
   files" row; Linux and Mac have both. Web Settings lacks most of the Mac's
   rows (toolbar, gate size, mouse/trackpad, status bar, template for new
   circuits, shortcut editing).
8. **Accessibility.** Windows and Linux are close to nothing for a screen
   reader (owner-drawn UI); Mac covers controls but not the canvas; nobody on
   a native app can pick or wire a part from the keyboard (the web can).
   Neither native app follows high-contrast settings.
9. **Update channel and diagnostics.** Testing groups: done on Windows and Linux (section 10). Crash reporting: Mac, Windows and Linux. Was: Windows and Linux have one update feed
   and no beta/normal setting, and no crash reporting. Only testers and the
   developer notice, but a beta channel is the way to ship a bad build to
   few people first.
10. **Classroom on Windows and Linux, Presenter mode on everything but the
    Mac.** Out of 0.4 per the plan; listed so they are not forgotten.
11. **Mac small items:** no Open the Practice Circuit (Windows and Linux have
    it); the sent-feedback and clear-drawing behaviours above should be
    decided once and copied to all three.

## 16. How to re-check

- Core in step: `diff -rq mac/CedarCore <other tree>/mac/CedarCore` (empty on
  all three branches today).
- Menus: Windows `Window.cpp:270 buildMenus`; Linux `main.cpp:544 buildMenubar`;
  Mac `CedarLogicApp.swift` commands; Web `sim.js:1620`.
- A feature's presence on a native app is usually one `cl_*` call:
  `cl_edit_lock_selection`, `cl_document_clock_step`, `cl_pages_*`, `cl_ink_*`,
  `cl_notes*`, `cl_check_clocked*`, `cl_edit_connect_while_moving`,
  `cl_document_save_text_ex`. Grep the other trees for the call the Mac makes.
- Web: `scripts/build_pages.py` `APP_ONLY`, `BOTH` and `KEY_GROUPS` are the
  site's own statement of what it has; this file agrees with them.
