# Core hardening (2026-10-28)

The shared engine (`src/gui`, `include/gui`, `logic`, `format`, `mac/CedarCore`) is
what the Mac, Windows and Linux apps all run on. This round set out to make it
never crash, hang or quietly change a circuit, whatever file is opened, whatever
is pasted, and whatever a student does. It follows on from
`docs/V4-CORE-DIAGNOSIS.md` (rounds 1 to 5), which explains the edit fuzzer.

In short: three new kinds of check (a file fuzzer, a self-check of the circuit,
and a set of regression cases) and much longer fuzz runs found 43 bugs. All are
fixed; nearly all have a case in `core_check` or the clipboard tests, and the
rest (a few that need a long session's history to happen) are covered by the
fuzz runs. Everything runs in CI on every push, including ThreadSanitizer on the
engine's threads. The engine is now also deterministic: the same edits give the
same circuit every run (before, which of two close pins or two meeting runs a
click took depended on memory addresses), which is what made a few fuzz
failures impossible to reproduce.

## The wire question: repair or replace?

A wire is stored three ways: the list of pins the wire holds, each gate's record
of which wire is on each of its pins, and the wire's drawing (segments, each
noting the pins it ends on and the segments it crosses). A save writes the
drawing, and opening rebuilds the other two from it. The old trouble, a wire
that stops reaching its pin until Save and Reopen, is the drawing drifting away
from the pins.

**Decision: repair in place, with the pins as the one source of truth and a
safety net that redraws a wire from its pins whenever its drawing is wrong.**
A full replacement (geometry always derived from pins) was not done, because:

- The drawing is not only derived: students drag segments, and Straighten,
  Tidy Up and the page router all produce shapes worth keeping. A model that
  re-derives everything would throw that away, or need a second store for
  hand-made shapes, which is the same problem again.
- Every front end, the file format, undo/redo and copy/paste use the segment
  model. Replacing it means rewriting and re-testing all of them on three
  platforms; repairing it changes nothing outside the engine.
- The fuzzer shows the incremental model is right almost always. What was
  missing was a precise statement of "right" and a fallback when it isn't.

So the work was:

1. **One definition of a sound drawing** (`guiWire::isSoundShape`): every pin
   the wire holds is recorded once, on a segment that reaches it, and nothing
   else is recorded; each segment runs along its own direction; each crossing is
   on both segments, once, and names a segment that exists; no segment leads
   nowhere or has no length; the segments touch as one piece; two runs along
   one line that meet are one run. This is exactly what a reopen would produce,
   so a sound drawing saves and reopens the same.
2. **One self-check of the whole circuit** (`cl_document_check`): the three
   stores agree (a wire's pins, the gates' records, the drawing), every wire's
   drawing is sound, nothing is on two pages, every position is a number. The
   fuzzers run it after every step.
3. **A safety net at every door**: a drawing that isn't sound is redrawn from the
   pins when a file is opened, when text is pasted, and when a part move ends.
   The user sees a tidy wire where they would have seen a broken one. Saving
   (since 2026-11-02, bug 41) writes such a wire as routed from its pins, so
   a drawing that drifted between doors can't drop a connection from the file.
4. **Fixes where the fuzzers found the incremental model going wrong** (below).

Result: zero reports from the edit fuzzer with every check on, over the runs in
the numbers section.

## Bugs found and fixed

"Seen as" is what a student would notice.

### Files (found by the new file fuzzer)

| # | Seen as | Cause | Fix |
|---|---|---|---|
| 1 | Opening a crafted .cdl overwrites any file on the computer, or reads one into the circuit | A memory part's `READ_FILE`/`WRITE_FILE` settings in a file were carried out on open | They are actions the user takes, never taken from a file or paste (`CircuitParse.cpp`, `cmdSetParams.cpp`) |
| 2 | App hangs, then runs out of memory, opening a file | A bus width of -1 or millions declared that many pins one by one | Widths held to 0..32 (`logic/include/logic_params.h`) |
| 3 | Same, for a decoder | 2^n outputs: 32 inputs is four billion | Decoders held to 12 inputs |
| 4 | Crash opening a file (undefined behaviour) | Positions of `nan`/`inf`, or huge ones, reached the collision grid and float maths | NaN and infinity refused with a message; parts far off are brought to the edge with a notice; the grid saturates |
| 5 | A file that saved then would not open ("number out of range") | A tiny angle (1e-320) was written in a form the reader refuses | Underflow reads as 0; angles kept in [0, 360) in the form a save writes |
| 6 | Save after opening a damaged file is unreadable | A NUL byte in a name cut every later save short | NUL bytes are dropped on reading |
| 7 | Two parts with one id: one silently replaced, wires to the wrong part | Duplicate and out-of-range ids were merged | Left out with a notice; ids normalised ("007" is gate 7) |
| 8 | Crash on open | A segment id of LONG_MAX overflowed the next id | Segment ids out of range are renumbered |
| 9 | Crash (version or page number too big for an int) | Unchecked conversions | Range-checked |
| 10 | A wire drawn at the origin, saved for ever | A file named a pin the part doesn't have | Not connected |
| 11 | A connection lost on the next save | A pin claimed by two wires, or a pin no segment recorded | Refused / wire redrawn from its pins |
| 12 | A wire that reaches nothing until reopened | The file's drawing didn't match its pins | Redrawn from its pins on open, with a notice |
| 13 | Taking back a paste of thousands of parts takes minutes | Each removal re-ran the whole collision update | Removal updates only what it touches |

### Copy and paste (clipboard text can come from anywhere)

| # | Seen as | Cause | Fix |
|---|---|---|---|
| 14 | **App quits when pasting a label with two lines** (the backslash/newline report) | The clipboard format is one line per command; a newline in a value cut it, and the half-line threw `out_of_range` | Values escape `\`, tab and newline; a plain backslash reads as itself |
| 15 | App hangs on a damaged paste | A line cut after "connection" looped for ever; counts past the line's end read on | Reads stop at the line's end |
| 16 | App quits pasting a TO/FROM named e.g. `bus99999999999999999999` | Counting the name on used `stoi` | Counts on as text |
| 17 | Damaged paste wires a part that wasn't pasted (gate 0) | Unknown ids were looked up with `[]`, giving 0 | They name nothing |
| 18 | Part pasted over another; wire left behind when the paste moves | A doubled id reused the first's | Every pasted part and wire gets a new id; everything pasted is selected |
| 19 | A wire with no ends, or a crash, after a damaged paste | `createwire` with no ids | Refused |
| 20 | Pasted wires drawn wrongly | The pasted drawing wasn't checked | Unsound pasted wires are redrawn, as a step of the paste |

### Editing and wires

| # | Seen as | Cause | Fix |
|---|---|---|---|
| 21 | **A wire falls into two pieces after dragging a part** (the known drift) | Several pins of one part on one wire stretch one at a time; the merge then dropped the run joining them | A move's end redraws any wire left unsound (`Editor.cpp commitMove`) |
| 22 | A zero-length bit of wire after a drag, gone after reopening | As above | As above |
| 23 | Disconnect on a RAM's data pin leaves a wire to nothing | DATA_IN_n and DATA_OUT_n share a spot; both came off a 3-pin wire | The whole wire goes when fewer than two ends remain |
| 24 | Wire saved twice over the same crossing, different after reopening | Float noise kept one crossing under two positions | Crossings kept once, where the crossed run lies |
| 25 | Straighten makes a wire whose middle vanishes | The straight-trunk route could give a branch the trunk's id 0 | Branches skip the trunk's id |
| 26 | Same file saved twice, different bytes | Pin order in a segment wasn't fixed | Written in a fixed order |
| 27 | Save, reopen, save gives different numbers (18 vs 17.99999428; -20.5357 vs -20.5358) | A rotated part's pins sit a few millionths off the grid; a reopen trims wire ends to them; the part and the wire's end were rounded apart | Positions kept, taken in and saved to a ten-thousandth of a grid unit (`savedPrecision`) |
| 28 | A pasted wire left stretched and broken | A wire on a pasted part locked in place isn't carried by the paste's move | Redrawn from its pins, in the paste's undo step |
| 36 | A click on a pin where two pins are close picks one or the other, differently each time the app runs | The pin was the first hit in a set ordered by memory address | The nearest pin (ties: by name) (`guiGate::checkHotspots`) |
| 37 | Dragging a wire at a corner drags one run or the other, differently each run | Same: the first segment hit, by address | The nearest segment (ties: the lowest id) (`guiWire::startSegDrag`) |
| 40 | Redo of Straighten Wires (or Tidy Up, or a Build) on several wires gives a wire slightly different from the step itself (an end at -28.4989 against -28.5) | The router's shape was left on screen, but Redo puts the recorded shape through `setSegmentMap`, which tidies it (merges runs, trims ends); a step of several wires keeps what's on screen on its first Do | Each rerouted wire goes through `setSegmentMap` as the step is made (`rerouteWires`), so the step and its Redo agree (fuzz_edit wide seed 21) |
| 38 | App stops responding for minutes on Connect while moving, or Connect Nearby, with a few thousand parts | Every free pin of the moving parts against every free pin on the page, each looked up by name | The page's free pins placed once in a grid; each moving pin looks only at the cells near it. Same result, in the same order (checked against the old search at every call in 79 fuzz sessions) |
| 41 | A wire connected on screen comes back without one of its pins after Save and Reopen (a 0.3.4 tester: "connections not loading properly") | Save writes a wire's drawing, and the loader joins only the pins the drawing records; a drawing that no longer recorded a pin (the drift above, between two doors) silently saved the wire without it. No fuzz run on main has left such a drawing, so this is a net, not a fix of a known path | Save writes a wire whose drawing isn't sound as routed from its pins, on a copy (the circuit on screen is untouched) (`buildCircuitFile`, `CircuitParse.cpp`). core_check case |
| 42 | Disconnect on such a wire left it drifted (or trimmed a run that had nothing to do with the pin) | `removeConnection` trimmed from segment 0 when no segment recorded the pin, and followed crossings with `segMap[]`, which makes a segment for a missing id; Disconnect wasn't a door | The trim starts only from the segment that recorded the pin and follows only crossings to segments that are there; Disconnect redraws a wire it leaves unsound from the pins left, and its Undo puts the old drawing back (`guiWire.cpp`, `cmdDisconnectWire.cpp`). core_check case |
| 43 | App quits pasting (or opening) a keypad with a damaged width: libFuzzer, CI run 41528025252, `std::out_of_range` from `substr` | `guiGateKEYPAD::setLogicParam` takes the low `OUTPUT_BITS / 4` of the value's 8 hex digits with `substr(8 - n, n)`, and read both settings straight from the text: a width of 2147483647 (or 36, or -4) asked for a position before the start of the string, and a value that isn't a number was read uninitialised. Old 2016 code, never guarded | A width or value the keypad can't show (not a number; width outside 0..32; value outside 32 bits) is replaced by what the gate had, or the default (4 bits, 0), in the gate itself (`guiGateKEYPAD::isUsableParam`), and on opening a file the library's setting is used with a notice (`CircuitParse::parseGateToSend`), so the engine and the save agree. Same audit of the other `substr`/`find` parsers in `guiGate.cpp`, `CircuitParse.cpp`, `klsClipboard.cpp` and `logic/`: none other can run off a string (each checks the prefix first, or starts at 0); a RAM's `Address:` data read uninitialised on an empty value, now 0. core_check cases; corpus file `tests/fixtures/keypad-bad-param.cdl` |
| 44 | A wire falls into two pieces when a run between two steps is dragged onto the line of the runs either side of it | The steps lose their length and are removed, which leaves the dragged run with no pin and no crossing. The merge stretched the run it kept only to its pins and crossings, so the dragged run added nothing, and the runs either side were trimmed back to a dot each. (And a crossing with a run merged into one that was then merged into another was dropped) | The run kept covers the run merged into it, end to end, and a crossing follows its run through every merge (`mergeSegments`, `guiWire.cpp`). core_check case, each order the three runs can be numbered in (fuzz_edit wide, seed 567 from `tests/fixtures/tidy-adder.cdl`) |
| 45 | Undo after a Tidy Up leaves a wire off its pin: the wire in its tidied shape, the parts at its other ends back where they were | A Tidy Up still on show is kept by the next edit, so its step sits under that edit's. Picking parts up onto the pointer, Connect Nearby, Disconnect and a page-link change didn't keep it: their step went in first and the Tidy's on top at the next edit, so the two were undone in the wrong order | Those keep the Tidy first, like every other edit (`cl_edit_float_begin`, `cl_edit_connect_nearby`, `cl_edit_disconnect_pin` in `Editor.cpp`; `PageLinks.cpp`). core_check case (fuzz_edit wide, seed 619 from `res/samples/practice.cdl`) |
| 46 | A file opens with a wire that reaches neither of its pins, when the two pins sit on one spot (a flip-flop's output touching an LED's input): libFuzzer on the loader, "wire 7 segment 0 records gate 49 pin OUT_0 but doesn't reach it". Intermittent: one CI run in four found it | The loader redraws a wire whose saved shape doesn't match its pins (`straightenRoute`). Two pins on one spot route to a single segment of no length, numbered 0, and `removeZeroLengthSegments` then looked the wire's head segment up by the id its old shape had (1): `segMap[]` made a default segment at (0, 0) and gave it both pins | The head segment is looked up with `find`, and the shape's first segment used when it isn't there (`guiWire.cpp`). Valid files were unaffected: their head is the segment they have. core_check case (a shape numbered from 1, straightened); corpus file `tests/fixtures/fuzz-touching-pins.cdl` (the fuzzer's file, cut down), also opened by ctest's `fuzz_load_corpus` |
| 60 | A file that changes on Save and Reopen: a run of wire keeps a dead end past its last junction, and the next open trims it off. libFuzzer on the loader, PR #82's CI (run 52240151976, attempt 1): "save, reopen, save is not stable" | The file (a fuzzer's splice) gave a run a crossing with itself. `mergeSegments` trimmed each run's ends to its pins and crossings *before* resolving the crossings' ids and dropping the bad ones, so the dropped crossing still held one end out (to -20.5, the junctions at -1.5 and 7.5). The shape passed `isSoundShape` (the run has two junctions), so it was saved as is; the next merge, without the bad crossing, trimmed the tail | Crossings are resolved first, any left naming nothing are removed, then the run is trimmed to the pins and the crossings kept (`guiWire.cpp`). Shapes with no bad crossing trim exactly as before. core_check case; corpus file `tests/fixtures/fuzz-dead-crossing.cdl` (the fuzzer's file, cut down), also opened by ctest's `fuzz_load_corpus` and seeded into the libFuzzer step |

### Simulation

| # | Seen as | Cause | Fix |
|---|---|---|---|
| 29 | App quits when a counter with MAX_COUNT at the largest number counts up | `maxCount + 1` wrapped to 0, then divided by it | Handled |
| 30 | Undefined behaviour on every step of a priority encoder with no inputs | Output width worked out as log(0) | Uses the width already set |
| 31 | RAM memory grows without bound; huge saves | Reading an address made an entry for it | Reads leave memory alone |
| 32 | App quits showing a wide register | More than 8 hex digits asked of an 8-digit string | Digits held to 8 |
| 33 | File differs after a Pauseulator fires | Its pause request was saved as a setting | Not saved |
| 34 | Crash on opening a RAM part with a short file name set | `substr` on a name under 3 characters | Checked |
| 35 | Reads past a bus (undefined behaviour, can crash) for an adder, register or equivalence gate with 0 or 1 inputs from a file | Code assumed at least the library's width | Guarded |

### Sync (found on a Windows PC)

| # | Seen as | Cause | Fix |
|---|---|---|---|
| 39 | `--sync-test` fails 1 run in 3 on a Windows PC (s47, line 2014) | Moving a circuit's folder to `.Trash` failed for a moment: Windows can't rename a folder while any file in it is open, and Defender or the indexer opens newly written files. The test ignored the failure; the circuit stayed and was sent again after the reset. (Skipping the trash on a Mac gives the same failure at the same line.) | `files::rename` and `writeAtomic` retry for about a second while the source is there; the test's `remove()` fails at once if the trash does. 50 runs of s47 and 5 of the whole suite pass |

### Next tier (2026-12, from the November review's "next tier" list)

| # | Seen as | Cause | Fix |
|---|---|---|---|
| 47 | App quits while typing or pasting a formula (Build from Formula, the truth table's formula check) with a long run of `(`, `NOT`/`~`, or `'` | The formula reader (`Formula.cpp`) recursed once per `(` and per NOT with no limit, and each `'` made the tree a level deeper, which `eval`, the circuit planner and the tree's own destructor walk by recursion: a stack overflow. Windows and Linux read the formula on every key press | Brackets and NOTs held to 64 inside each other, and the tree to 64 levels (`formula::kMaxNesting`); past that the formula is refused with a message. Length is not limited, only depth. core_check cases (200,000 `(`, `'`, `~`, `NOT`; the deepest allowed read on a 512 KB stack) |
| 48 | App quits (or worse, undefined behaviour) when anything inside the engine throws a C++ exception (`std::out_of_range` from a `substr`, `bad_alloc`, a parser's `runtime_error`) | The C API (`mac/CedarCore`'s `cl_*` functions) is called from Swift, Win32 and GTK code, and only one place (`Document.cpp`) caught anything: an exception unwound into the app's frames | Every `cl_*` function in `CedarCore.h` and `CedarMessage.h` (257) is a function-try-block ending in `CL_API_CATCH` (`ApiGuard.h`): the call stops, returns 0, false, NULL, an empty struct or `""` for `const char*`, writes the error to stderr and counts it (`cl_api_errors_caught`, new). `mac/Tools/api-guard.py` checks none is missing (ctest `api_guard_check`) and adds it with `--fix`. The fuzzers now fail a seed whose calls needed the guard, so a caught exception is still a bug found. core_check case (each kind of return value). Sync and Classroom's own C APIs (`CedarSync.h`, `CedarClassroom.h`) followed in 53 |
| 49 | In a big circuit, some lights stay wrong after a switch flips (one switch driving 12,000 gates lit 10,000), until the part driving them changes again | `Circuit::step` handles at most 10,000 events a time step (added in February against a freeze in a circuit fighting itself) and threw the rest of that step's events away (`logic_circuit.cpp`) | The rest stay queued: their time has come, so the next step takes them first. Only if the queue passes 200,000 events (a circuit making more events every step than a step can handle) are the overdue ones dropped, as before, so memory stays bounded and no step takes longer than it did. Circuits under 10,000 events a step run exactly as before. logic/ tests: 12,000 gates on one switch, both ways; 11,000 self-oscillating gates settle once stopped |
| 52 | The Mac app quits while typing or pasting a formula (Build from Formula, Check my circuit's formula key) with a long run of `(`, `NOT`/`~`, or `'`: as 47, in the Mac app's own reader | The Mac app reads formulas with its own Swift parser (`mac/App/BooleanAlgebra.swift`), not `Formula.cpp`, and it had the same unlimited recursion: one call per `(` and per NOT, and a tree a level deeper per `'`, which `eval`, `renumber`, the circuit builder and the tree's release walk by recursion | The same limit and message as the core: brackets and NOTs held to 64 inside each other, the tree to 64 levels. The number is now `CL_FORMULA_MAX_NESTING` in `CedarCore.h`, which `formula::kMaxNesting` and the Swift reader both use. Formulas within the limit read exactly as before. `mac/Tools/formula-check.sh` cases, as core_check's for 47 (200,000 `(`, `'`, `~`, `NOT`; one past the limit; brackets with primes; the deepest allowed read on a 512 KB stack) |
| 53 | As 48, for Sync and Classroom: an exception inside the sync or classroom engine (a bad server answer, `bad_alloc`) would unwind into the app | `CedarSync.h` and `CedarClassroom.h` are C APIs of their own, built apart from the engine (Sync on all three apps, Classroom on the Mac), and weren't covered by 48 | Their 192 functions (45 in `SyncCApi.cpp`, `cl_sync_core_gate_default`, 146 in `ClassroomCApi.cpp`, 76 of those made by its `*_FIELD` macros) end in `CL_API_CATCH` the same way. `api-guard.py` checks the four headers, counts a function a macro makes as guarded when the macro's body has the try and the catch (`--fix` leaves macros to be edited by hand), and now fails if a header declares a function it can't find defined, so a new way of writing one can't slip past. Checked: `sync-selftest.sh`, `classroom-selftest.sh`, the Mac app, Windows and Linux native workflows |
| 54 | After a caught exception (48, 53), `cl_edit_build` said 0 ("made nothing") rather than -1, `cl_document_export_legacy` said 0 ("written"), Check my circuit's `cl_check_first_wrong` said step 0 was wrong; a Classroom or Sync call (Turn On, Link, a hand-in, Quit's push) never called its done, so a window waiting on it waited for ever | `CL_API_CATCH` returns 0 for every type; a call whose none or failure is -1 (or a `*_FIELD` macro's fallback) needs that, and nothing called a done callback the call hadn't handed on yet | `ApiGuard.h`'s `CL_API_CATCH_RETURN(value)` (16 functions return -1, `cl_document_export_legacy` -1 with the reason in `error`, the Classroom `*_FIELD` macros their fallback) and `CL_API_CATCH_DONE(...)`, which calls the done as failed ("Something went wrong. Try again."); each of those calls hands its done on as its last step, so it's never called twice (`cl_sync_quitting` keeps a once-flag; `cl_sync_pair_start` cancels the pairing first). `api-guard.py` now fails a guarded function whose body returns -1 without `CL_API_CATCH_RETURN`, one with a `CL...Done` parameter without `CL_API_CATCH_DONE`, and one with no catch after its body. core_check cases for both |

Flaky checks (from CI history, 300 runs to 2026-12-27; Skia (macOS) being
cancelled is GitHub's runners running short, not ours, and left alone):

| # | Seen as | Cause | Fix |
|---|---|---|---|
| 50 | Core hardening fails at "Install toolchain" before building anything (main, 2026-12-12) | `apt-get update` exits 100 when one third-party list (packages.microsoft.com) answers 403, though clang, cmake and ninja come from Ubuntu's | Update retried once, then the install goes ahead from the lists it got (`core-hardening.yml`, all three jobs) |
| 51 | Mac `session-check.sh` fails "gestures: nudge leaves the window edited" once, with the machine under load (4.1.2 beta 1); the rerun passes | The scripted gestures' check wanted the window edited right after each gesture. An earlier change's autosave (2 s after it) can land between the nudge and the look, and saves the nudge too, so unedited was right. The random session's `checkEdited` already allowed that and a turn's delay | The gestures use the same rule: edited, or (after one more turn) the file on disk is the circuit as it is (`SessionCheck.swift`) |

### The apps and release scripts (2026-12-27)

The review's items that were app or script work, not the engine's (PR #63
left them). Each was checked in the code first; two weren't real.

| # | Seen as | Cause | Fix |
|---|---|---|---|
| 54 | (Review: "Classroom opens and steps documents off the main thread", a likely data race.) **Not a race.** The Mac app's `check_circuit` and `lights_of` hooks (`Classroom.swift`) run on the classroom engine's worker thread and open, check, step and read a submission there | Checked rather than assumed: the hooks touch only the document they open (its truth table, check, 40 steps, named lights) and nothing of the app's; the Swift around them (`TruthTable`, `CircuitCheck`, `FormulaParser`, `lightKey`) holds no shared state; engine documents share only the gate library, read-only once loaded. They never wait on the main thread, so stopping Classroom (which joins that thread) can't deadlock on them | Nothing changed in the app but a comment saying where they run and why that's safe. `thread_check` now also runs exactly those calls for every case (344 submissions on 6 threads in 2 rounds) while the main thread runs, opens, edits, saves and closes other documents: ThreadSanitizer clean on this Mac, every result the same as run alone; CI's TSan job runs it on each push |
| 55 | A crash report could hang or be lost instead of written, on Windows and Linux: the app's `before_send` ran while the app was crashing and asked the system for this computer's names each time (Linux: `g_get_real_name`, which is `getpwuid` and NSS, `/etc/hostname`, `uname`, `/etc/machine-info`; Windows: the profile folder, `GetUserName`, four `GetComputerNameEx`), any of which can wait on a lock the crashed thread holds | sentry-native 0.17.4's in-process backend runs `before_send` for a crash on its handler thread with the crashed thread stopped (in the signal handler itself if that thread can't run) | The names are looked up once, when crash reports start, and `before_send` asks the system nothing; it still cleans the event (that has to happen there on Windows, which has no transport of the app's own). Tried and dropped on Linux: `on_crash` doing only the key removal, with the cleaning left to `sendEnvelope` at the next launch: sentry-native adds `user` and `breadcrumbs` after `on_crash`, and the workflow's real crash sent them (caught by `sentry-mock.py --check`). Mac: not affected: Sentry Cocoa's crash handler only writes the report (async-signal-safe), and `beforeSend` runs on it at the next launch. Checked by `--crash-check` and both workflows' real crash (`CL_TEST_CRASH`) sent to `sentry-mock.py` and scanned for names |
| 56 | (Review: "Windows: choosing Exit while an update download is running".) **Not a problem.** | Checked: the download runs on a thread inside `withProgress` (`windows/App/Updater.cpp`), which disables the window it was asked over; Exit, Close and the taskbar's Close all go through `quitApp()` or the window's `WM_CLOSE`, and both refuse while any circuit window is disabled: they beep and bring the "Downloading the update…" window forward. The app can't have the update running with no circuit window (closing the last one quits), so Exit can't land mid-download; signing out (`WM_ENDSESSION`) saves and lets Windows end the process, and a part-downloaded zip stays in the temp folder, as any cut-off download would. The download can't hang either (WinHTTP timeouts, 512 MB cap) | Nothing changed |
| 57 | Linux AppImage update: the download went to a name anyone could guess, `.CedarLogic-update-<pid>` beside the AppImage, opened by curl or wget without O_EXCL. Where the AppImage sits in a folder others can write to (`/tmp`, a shared drive), someone could put a link there first (the download then writes through it, over a file of the user's) or a file of their own that they change after it's checked and before it's renamed over the AppImage | The name came from the process id, and curl `-o`/wget `-O` open whatever is at the path; `download()` also removed the file between the curl and wget tries, freeing the name again | The file is made first with `g_mkstemp_full` (random name, O_EXCL, 0600) and the download goes into it; `download()` no longer removes it between tries (each truncates it), only when both fail. A folder that won't take one says so. curl itself was already optional: wget is tried when it's missing, and with neither the update says "CedarLogic needs curl or wget"; that is now tested. `--update-self-test` cases: two files get different random names, not the pid; plain, empty, 0600, the user's; a link planted at the old name is never written through; with an empty PATH the check gets nothing and the download fails leaving no file (Linux native workflow, also run on the AppImage) |
| 58 | `scripts/publish-update.sh` would sign and publish an old wx app build: with `--native`, a wx DMG left at `build/CedarLogic-<v>-mac.dmg` (its default `--mac`), or any `*-mac.dmg`/`*-win32.exe`/AppImage of that version in `dist/<v>/`, was signed with the update key and put in the wx feeds | The script dates from the wx app; its wx half (the DMG, the old "Windows build"/"Linux build" CI downloads, `appcast.xml`) was dead: `appcast.xml` in the releases repo has never had an item, release-day always passes `--native --no-ci`, and the native Windows and Linux apps don't use these feeds | The wx half is removed: beta and normal need `--native`, only the zip made from that app is signed and published, anything else in `dist/<v>/` is listed and ignored; `--no-ci` is accepted and does nothing; `promote` is unchanged. Checked with `--dry-run` only, against a copy with a stand-in `sign_update`: the feed diff has just the one Mac item, an old DMG and .exe in `dist/` are ignored, no `--native` refuses |
| 59 | A release could go ahead past a CI job that ran and failed, if `CL_WAIVE_JOBS` (set on 2026-11-05 for a macOS runner GitHub couldn't start) was still in the shell | `check_main_green` (`scripts/release-lib.sh`) waived any job named in `CL_WAIVE_JOBS` whatever had happened to it; the comment said "never for a test that failed", the code didn't check | A named job is waived only when none of its steps ran and failed (GitHub never started it, or cancelled it); otherwise the CI run isn't green. A waiver is printed as a warning. `scripts/tests/waive-jobs-check.sh` (10 cases on made-up GitHub answers through the real jq filters; the old code fails one), in CI's "Engine checks with asserts compiled out" job |

### Already fixed before this round

The two fixes in the hand-over patch (`wireSegment` fields left uninitialised,
and a pin able to belong to two wires, with its Escape companion in
`Editor.cpp`) were already on v4/mac when this round started, as were the
fuzzer and `bench_drag` it described, so there was nothing to apply.

## How it is checked

All of these build from one CMake project with no graphics at all
(`mac/Tools/headless`, using `CL_HEADLESS`: a drawing scene that draws nothing):

```bash
cmake -S mac/Tools/headless -B build/headless -DCL_SANITIZE=ON
cmake --build build/headless
ctest --test-dir build/headless --output-on-failure
```

- **`core_check`**: a regression case for every bug above. Fast (seconds).
- **`api_guard_check`**: every `cl_*` function (CedarCore.h, CedarMessage.h,
  CedarSync.h, CedarClassroom.h) stops C++ exceptions at its edge, with the
  right catch for a -1 result or a done callback (`mac/Tools/api-guard.py`;
  `--fix` adds the guard to a new one).
  `api_guard_selftest` checks that the script still catches a missing one,
  and a wrong catch for a -1 result or a done callback.
- **`palette_order_check`**, **`examples_check`**: the side panel's sorts,
  category order, NAND Only and NOR Only; every example and NAND/NOR exercise
  template, worked in the engine.
- **`command_match_check`**: Search Commands' matching (`mac/CedarCore/CommandMatch.h`,
  the one copy all three apps use) and the C interface the Mac calls it through;
  `command_match_one_copy` fails if an app has a copy of its own.
- **`thread_check`**: Check My Circuit's clock-by-clock check, the engine's one
  off-main-thread path, as the apps run it: many jobs at once on worker threads
  while the main thread keeps their circuits running, opens, edits, saves and
  closes other documents, and cancels some jobs mid-run. Each result must match
  the same check run alone. Then the Mac app's Classroom hooks the same way
  (open a submission from text, truth table, check, 40 steps, named lights,
  close: what `check_circuit` and `lights_of` do on the classroom engine's
  worker thread), for every case. CI runs it under ThreadSanitizer (`-DCL_TSAN=ON`),
  with the sync engine's self-test (`TSAN=1 mac/Tools/sync-selftest.sh`).
- **`test_cmdserialize`**: the clipboard line format, including escapes and
  damaged lines.
- **`fuzz_edit`** (from round 1): random editing sessions. New:
  `CL_FUZZ_CHECK=1` runs `cl_document_check` after every operation.
- **`fuzz_load`** (new): takes real files from `format/tests/fixtures` and
  damages them thousands of ways (flipped bytes, cuts, repeats, odd numbers,
  duplicate ids, deep nesting, hostile text, enormous files), then opens,
  checks, simulates, draws, copies, pastes a damaged copy of the clipboard,
  undoes, saves, reopens and saves again. `fuzz_load gatedefs 0 0 0 file.cdl`
  reruns one kept file.
- **`fuzz-determinism.sh`**: 40 fuzz_edit sessions run four times each must
  save the same circuit (in CI, about 90 s under ASan).
- **`fuzz-sweep.py`**: runs either fuzzer over many seeds in parallel with a
  time cap, keeps the output of any seed that fails:

```bash
CL_FUZZ_CHECK=1 CL_FUZZ_BOTH=1 CL_FUZZ_REACH=1 CL_FUZZ_INVARIANT=1 \
  python3 mac/Tools/fuzz-sweep.py build/headless/fuzz_edit 1 200 2000
CL_FUZZ_DUMP=/tmp/kept python3 mac/Tools/fuzz-sweep.py build/headless/fuzz_load 1 300 100 \
  format/tests/fixtures/*.cdl format/tests/fixtures/pagelinks/*.cdl tests/fixtures/*.cdl
```

**CI** (`.github/workflows/core-hardening.yml`, every push, Linux, about 8
minutes): the logic/ and format/ suites, the headless build under ASan+UBSan,
`ctest`, a few minutes of each fuzzer, two minutes of libFuzzer on the loader,
the checks again with asserts compiled out (as a release build has them), and
a ThreadSanitizer job (`thread_check`, the sync self-test).
Anything that fails is uploaded as an artifact to rerun.

## Numbers

All on this Mac (10 cores), ASan+UBSan build, every check on
(`CL_FUZZ_CHECK BOTH REACH INVARIANT DUP TREE NOSIM`; "wide" adds `WIDE SIM
UNDOSTEP REOPEN=25 UNDOALL=50`). "Unfinished" is a seed past its time cap.

| Run | 2026-10-28 (tip 6229520) | 2026-10-31 (this round's end) |
|---|---|---|
| fuzz_load, files | 1000 seeds x 100: all passed | 300 seeds x 100: all passed |
| fuzz_edit basic, new circuit | 300 x 2000: 296 passed, 4 unfinished | (not rerun; the 4 pass without sanitizers in 9 to 15 min) |
| fuzz_edit basic, fixtures | 150 x 2000: 148 passed, 2 unfinished | (not rerun) |
| fuzz_edit wide, new circuit | 200 x 300: 198 passed, 2 unfinished | 200 x 300: 198 passed, 2 unfinished (74, 183) |
| fuzz_edit wide, fixtures | 1000 ops: seed 21 failed, cut short | seeds 1-55 x 500: 43 passed, 1 failed (21, then fixed: bug 40), 11 unfinished; after the fix seed 21 passes at 500 and 1000 ops, seeds 1-10 pass |
| thread_check under TSan | (didn't exist) | 474 jobs on 6 threads, 31 cancelled mid-run: clean |
| sync self-test under TSan | (not run) | 265 of 265, clean |
| Same session run 5 times | sessions 16 and 38 differed run to run | 60 wide sessions: identical every time |
| Mac app | | `mac/build.sh` (clean), `session-check.sh`, `launch-selftest.sh`: pass |

The unfinished seeds are slow, not stuck: those profiled spend their time
pasting a page onto itself (copy, paste, collision update on undo) until it
holds thousands of overlapping parts; before this round wide seeds 74 and
183 also spent minutes in each Connect while moving (bug 38, fixed). See
Known limits.

2026-11-20, on 4.1 (12cc8511) with bugs 44 and 45 fixed, same build and
settings: basic, new circuit, 80 x 300 and basic from lab6, Lab5, practice
and tidy-adder, 80 x 300: all passed. Wide from CI's start files (Lab5,
Broadcast, Routing Backwards, and now `res/samples/practice.cdl`), 40 x 300:
all passed. Wide from Lab5, practice and tidy-adder, seeds 500-619 x 300: 108
passed, 12 unfinished (every one from tidy-adder). Sweeps like it found bugs
44 and 45: wide seed 567 from tidy-adder.cdl alone, wide seed 619 from
practice.cdl alone. Wide, new circuit, 120 x 300: 118 passed, 2 unfinished
(63, 74). `fuzz-determinism.sh`: no differences.
Wide sessions from tidy-adder or lab6 mostly run past CI's 120 s cap, so they
stay out of the workflow; run them by hand before a release:

```bash
CL_FUZZ_CHECK=1 CL_FUZZ_BOTH=1 CL_FUZZ_REACH=1 CL_FUZZ_INVARIANT=1 CL_FUZZ_DUP=1 CL_FUZZ_TREE=1 CL_FUZZ_NOSIM=1 \
CL_FUZZ_WIDE=1 CL_FUZZ_SIM=1 CL_FUZZ_UNDOSTEP=1 CL_FUZZ_REOPEN=25 CL_FUZZ_UNDOALL=50 \
  python3 mac/Tools/fuzz-sweep.py --timeout 180 mac/build/fuzz_edit 500 120 300 \
  format/tests/fixtures/Lab5.cdl res/samples/practice.cdl tests/fixtures/tidy-adder.cdl
```

## Still open

- **Bug 28 has no `core_check` case, and may not be reachable.** The fix (a
  pasted wire whose shape the paste's move broke is routed fresh, in
  `cl_edit_paste`) is a safety net that stays. But no sequence found leaves a
  pasted part locked, which is what its description assumes: a pasted copy
  always comes unlocked (`withoutLocks` in `klsClipboard.cpp`, since the lock
  feature itself), the paste selects only what it pasted, and a move takes
  only selected, unlocked parts. Tried, on the engine before the fix and
  after: pastes of copies with a locked part at each end of a wire and a wire
  holding two pins of one part (18 cases), 27 locked parts with awkward
  settings copied and pasted, 14 damaged LOCKED lines in two orders, locking
  a floating paste mid-move, and about 360 fuzz sessions with a print in the safety
  net: nothing broke, nothing stayed locked, the net never fired. The seed and
  operation that found it weren't recorded, so the exact sequence can't be
  replayed. If the net ever fires, the fuzzers' consistency check will say so.

- **Linux session check, seed 9, action 165** (run 41222327466 on
  linux/native-polish 38c7ea5; the same seed passed on the base branch and in
  run 41227191708): after six steps undone and redone (Paste, its drop, Delete
  Selection, Create Gate, its drop, Paste) a pasted toggle was missing. Not
  reproduced in the engine: the same six steps, as a `core_check` case (one
  page or two, deleting one part or all), come back exactly, and about 8,000
  random sessions of pastes, drops, take-backs, deletes, cuts, new parts,
  locks and drags on the dumped circuit, each undone and redone 1 to 8 steps,
  never differed. What fits the dump exactly (the newest Paste and its drop
  gone, nothing else changed) is a new step stored partway through the undoing:
  a new step clears Redo (`wxCommandProcessor::Store`), so the steps undone
  before it can't come back. Only the window can store one there, from an
  event that lands while the check pumps the main loop between key presses (a
  clipboard answer to an earlier Ctrl+V, or the like). Suggested for the Linux
  check (not changed here): note `cl_edit_steps_made` before the undoing and
  after the redoing, and when it moved, report the round trip as interrupted
  rather than as a mismatch.

## Known limits (left as they are)

- **Opening a circuit runs the simulation until it settles.** A running clock
  rises at time 0, so a counter it drives counts once more every time the file
  is opened, and its saved value (`CURRENT_VALUE`) differs between a save and a
  save after reopening (Lab5.cdl and res/samples/practice.cdl do this with no
  edits at all). This is the design (the first frame shows real states), not
  damage: read back without the settle, every value is as saved. `fuzz_edit`
  checks both at the end of a session, whatever its settings: its save reopened
  unsettled must save the same, simulation values included (`CL_FUZZ_REOPEN`
  does that during the session too), and reopened settled must save the same
  circuit, simulation values left out (as `fuzz_load` compares).
  `CL_FUZZ_NOSIM` now only matters to the undo and redo comparisons.
- **Thousands of TO/FROM parts with one name are slow to join and take
  apart**: every join walks the whole group. A crafted file can make opening
  take seconds. Not a crash; worth a rewrite of junction groups if it ever
  matters.
- Coordinates are held to +/-1,000,000 on the way in (files, pastes). A part
  dragged past that by hand (impossible in practice) still works.
- **Undo of a huge paste onto a crowded page is slow.** The collision update
  after it rechecks every part the paste touched against its neighbours; a
  fuzz session that pastes a page onto itself over and over, until thousands
  of parts sit on top of each other, spends most of its time there (2,000
  operations take 10 to 20 minutes without sanitizers, hence the long sweeps'
  "unfinished" seeds). No real circuit is that dense.

## For the front ends

No changes are needed in the Mac, Windows or Linux apps. Added, not changed:
`cl_document_check` and `cl_api_errors_caught` in `CedarCore.h` (for tests; apps need not call them), and
`CL_HEADLESS` builds, which the apps don't use. New engine files
(`Consistency.cpp`, `NullScene.cpp`, `NullScene.h`, `logic_params.h`) are
picked up by each app's existing globs; `NullScene.cpp` is empty unless
`CL_HEADLESS` is set.
