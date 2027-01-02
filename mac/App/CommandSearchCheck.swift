// `CedarLogic --command-search-check [folder]`: Help > Search Commands
// (CommandSearch.swift) checked off screen, on a menu bar of its own: which
// commands it lists, the matching, its keys, ⌘K and who else may have it,
// VoiceOver's words and the contrast; with a folder, its pictures too, light
// and dark. Nothing is shown and the keyboard isn't taken.
//
// `CL_COMMAND_SEARCH_LIVE=<folder>` (a real launch): the same box over a real
// circuit window with the real menus, opened by ⌘K and typed into through the
// event queue. It takes the screen and the keyboard, so it's for CI.
//
// Both only in a copy of the app with a home folder of its own:
// mac/Tools/command-search-check.sh.

import AppKit
import SwiftUI

@MainActor
enum CommandSearchCheck {
    private static var fails = 0
    private static func check(_ ok: Bool, _ what: String) {
        print((ok ? "PASS " : "FAIL ") + what)
        if !ok { fails += 1 }
    }
    private static func requireOwnCopy() {
        setvbuf(stdout, nil, _IOLBF, 0)
        guard let id = Bundle.main.bundleIdentifier, id != LaunchSelfTest.realBundle, SessionCheck.isolatedHome() else {
            print("command-search-check: only in a copy of the app with a home folder of its own; run mac/Tools/command-search-check.sh")
            exit(2)
        }
    }

    private static func key(_ code: UInt16, _ chars: String, _ mods: NSEvent.ModifierFlags = [], in w: NSWindow) -> NSEvent {
        NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: mods, timestamp: ProcessInfo.processInfo.systemUptime,
                         windowNumber: w.windowNumber, context: nil, characters: chars, charactersIgnoringModifiers: chars, isARepeat: false, keyCode: code)!
    }

    // MARK: A menu bar to search

    private static func sampleBar() -> NSMenu {
        func item(_ title: String, _ key: String = "", _ mods: NSEvent.ModifierFlags = .command, on: Bool = true, tick: Bool = false) -> NSMenuItem {
            let i = NSMenuItem(title: title, action: #selector(NSText.selectAll(_:)), keyEquivalent: key)
            i.keyEquivalentModifierMask = mods
            i.isEnabled = on
            i.state = tick ? .on : .off
            return i
        }
        func menu(_ title: String, _ items: [NSMenuItem], on: Bool = true) -> NSMenuItem {
            let m = NSMenu(title: title)
            m.autoenablesItems = false
            items.forEach(m.addItem)
            let i = NSMenuItem(title: title, action: nil, keyEquivalent: "")
            i.submenu = m
            i.isEnabled = on
            return i
        }
        let recents = menu("Open Recent", [item("Lab 5.cdl"), NSMenuItem(title: "Clear Menu", action: #selector(NSDocumentController.clearRecentDocuments(_:)), keyEquivalent: "")])
        let hidden = item("Writing Tools")
        hidden.isHidden = true
        let alternate = item("Close All", "w", [.command, .option])
        alternate.isAlternate = true
        let openWindow = NSMenuItem(title: "Truth Lab", action: #selector(NSWindow.makeKeyAndOrderFront(_:)), keyEquivalent: "")
        let bar = NSMenu(title: "Main")
        bar.autoenablesItems = false
        for i in [
            menu("CedarLogic", [item("About CedarLogic"), item("Settings\u{2026}", ","), item("Quit CedarLogic", "q")]),
            menu("File", [item("New", "n"), item("Open\u{2026}", "o"), recents, item("New Tab", "t"), item("Reopen Closed Tab", "t", [.command, .shift]),
                          item("Close Tab", "w"), alternate, item("Close Split", "w", [.command, .option], on: false),
                          item("Export as Image\u{2026}", "e"), item("Export as CedarLogic File\u{2026}", "E"), item("Print\u{2026}", "p")]),
            menu("Edit", [item("Undo", "z", on: false), item("Rotate", on: false), hidden, .separator(),
                          menu("Colour", [item("Default", tick: true), item("Teal"), item("Custom\u{2026}")], on: false),
                          item("Straighten Wires"), item("Tidy Up: Keep My Layout"), item("Tidy Up: Full Rearrange")]),
            menu("View", [item("Show Actions", "s", [.command, .control]),
                          menu("Side Panel", [item("Sort by Default Order", tick: true), item("Sort by Name"), item("Sort by Number of Inputs"), item("All Parts", tick: true),
                                              item("NAND Only"), item("NOR Only"), item("Move Category Up", on: false), item("Move Category Down"), item("Panel on the Right")]),
                          item("Dark Mode", "D"), item("Truth Table\u{2026}"), item("Check My Circuit\u{2026}"), item("Hide Oscilloscope", "g")]),
            menu("Simulation", [item("Pause"), item("Step Clock"), item("Truth Table\u{2026}"), item("Lock the Circuit")]),
            menu("Window", [item("Minimize", "m"), openWindow]),
            menu("Help", [item(CommandSearch.menuTitle, "k"), item("CedarLogic Help", "?"), item("Contents\u{2026}", String(Character(UnicodeScalar(NSF1FunctionKey)!)), []),
                          item("Release Notes"), item("What's New in CedarLogic\u{2026}")]),
        ] { bar.addItem(i) }
        return bar
    }

    // MARK: Off screen

    static func runIfAsked() {
        let args = CommandLine.arguments
        guard let i = args.firstIndex(of: "--command-search-check") else { return }
        requireOwnCopy()
        _ = NSApplication.shared
        let dir = i + 1 < args.count ? URL(fileURLWithPath: args[i + 1], isDirectory: true) : nil
        shortcuts()   // first: it sets what the store reads as it's made
        listing()
        keys()
        looks()
        voiceOver()
        if let dir { pictures(dir) }
        print(fails == 0 ? "command search check: all passed" : "command search check: \(fails) FAILED")
        exit(fails == 0 ? 0 : 1)
    }

    private static func shortcuts() {
        let cmdK = KeyCombo(key: "k", mods: KeyCombo.command)
        // From before this version: Notes on ⌘K.
        if let data = try? JSONEncoder().encode(["notes": Optional(cmdK)]) { UserDefaults.standard.set(data, forKey: "cl.shortcuts") }
        let s = ShortcutStore.shared
        check(s.isCustom(.notes) && s.combo(.notes) == cmdK && s.combo(.searchCommands) == nil, "⌘K given to Notes before: Notes keeps it, Search Commands goes without")
        s.reset(.searchCommands)
        check(s.combo(.searchCommands) == cmdK && s.combo(.notes) == nil, "Reset on Search Commands takes ⌘K back")
        s.resetAll()
        s.set(.notes, cmdK)
        check(s.combo(.notes) == cmdK && s.combo(.searchCommands) == nil, "given to Notes now: the same")
        s.resetAll()
        check(ShortcutAction.searchCommands.rawValue == "searchCommands" && s.combo(.searchCommands) == cmdK, "Search Commands (searchCommands) is ⌘K")
        var taken: [KeyCombo: ShortcutAction] = [:], clashes: [String] = []
        for a in ShortcutAction.allCases { if let c = a.defaultCombo { if let o = taken[c] { clashes.append("\(o) and \(a): \(c.label)") } else { taken[c] = a } } }
        check(clashes.isEmpty, "no two commands start with the same keys \(clashes)")
        let w = NSWindow(contentRect: .zero, styleMask: [.titled], backing: .buffered, defer: true)
        check(s.canvasAction(for: key(40, "k", in: w)) == .stepClock && s.canvasAction(for: key(40, "k", .command, in: w)) == nil, "K alone is still Step Clock; the canvas leaves ⌘K to the menus")
        let doc = CoreDocument(), canvas = CanvasController()
        canvas.drivesClock = false
        canvas.attach(doc)
        let view = CircuitCanvasNSView(frame: NSRect(x: 0, y: 0, width: 400, height: 300))
        view.controller = canvas
        canvas.drawing = true
        check(!view.inkKeyDown(key(40, "k", .command, in: w)), "drawing doesn't take ⌘K")
        check(HelpText.fill("{searchCommands}") == "⌘K" && HelpBook.started.contains { $0.text.contains("Search Commands") }, "Help names it, with its keys as they're set")
    }

    private static func listing() {
        let bar = sampleBar(), all = CommandSearch.collect(bar)
        func e(_ title: String) -> CommandSearch.Entry? { all.first { $0.title == title } }
        func first(_ q: String) -> String { CommandSearch.search(all, q).first.map { all[$0].title } ?? "nothing" }
        func finds(_ q: String, _ title: String) -> Bool { CommandSearch.search(all, q).contains { all[$0].title == title } }
        check(e("Lab 5.cdl") == nil && e("Clear Menu") == nil && e("Truth Lab") == nil && e(CommandSearch.menuTitle) == nil,
              "not the recent circuits, the open windows or Search Commands itself")
        check(e("Writing Tools") == nil && e("Close All") == nil, "nor what its menu doesn't show")
        check(all.filter { $0.title == "Truth Table\u{2026}" }.map(\.path) == ["View"], "a command in two menus is listed once, at the first")
        check(e("NAND Only")?.path == "View \u{25B8} Side Panel", "a submenu's command has its whole path")
        check(e("Export as CedarLogic File\u{2026}")?.caps == ["⇧", "⌘", "E"] && e("Show Actions")?.caps == ["⌃", "⌘", "S"] && e("Contents\u{2026}")?.caps == ["F1"],
              "shortcuts as the menus show them")
        check(e("Truth Table\u{2026}")?.caps == ["T"] && e("Step Clock")?.caps == ["K"] && e("Check My Circuit\u{2026}")?.caps == ["⇧", "T"], "and the canvas's own keys, from Settings > Shortcuts")
        for mode in [0, 1] {
            UserDefaults.standard.set(mode, forKey: "tidyMode")
            let now = CommandSearch.collect(bar)
            let on = now.filter { $0.title.hasPrefix("Tidy Up") && $0.caps == ["⇧", "S"] }.map(\.title)
            check(on == [mode == 1 ? "Tidy Up: Full Rearrange" : "Tidy Up: Keep My Layout"], "⇧S is on the Tidy Up that Settings > Canvas picks (\(on))")
        }
        UserDefaults.standard.removeObject(forKey: "tidyMode")
        check(e("Close Split")?.enabled == false && e("New Tab")?.enabled == true && e("Teal")?.enabled == false, "greyed as in its menu, and all of a greyed submenu")
        check(e("Sort by Default Order")?.checked == true && e("Sort by Name")?.checked == false, "ticked as in its menu")
        // As the Windows and Linux checks ask.
        check(first("tidy") == "Tidy Up: Keep My Layout" && first("rearrange") == "Tidy Up: Full Rearrange" && first("signal flow") == "Tidy Up: Full Rearrange", "\"tidy\", \"rearrange\" and \"signal flow\"")
        check(first("TRUTH TaBlE") == "Truth Table\u{2026}" && first("tru tab") == "Truth Table\u{2026}" && finds("table truth", "Truth Table\u{2026}"), "any case, the start of each word, any order")
        check(first("screenshot") == "Export as Image\u{2026}" && first("preferences") == "Settings\u{2026}" && first("karnaugh") == "Truth Table\u{2026}", "other words for a command")
        check(finds("waveform", "Hide Oscilloscope") && finds("changelog", "Release Notes") && finds("alphabetical", "Sort by Name") && finds("hardcore", "NOR Only"), "also for items whose name changes, and the side panel's")
        check(first("cmd shift e") == "Export as CedarLogic File\u{2026}" && first("command shift t") == "Reopen Closed Tab", "its shortcut in words")
        check(first("teal") == "Teal" && first("colour custom") == "Custom\u{2026}" && finds("color", "Teal"), "a colour by name and menu")
        check(CommandSearch.search(all, "zzzq").isEmpty && CommandSearch.search(all, "   ").isEmpty, "nothing for words nothing has, or nothing typed")
        // A command nobody has told it about.
        bar.items[3].submenu?.addItem(withTitle: "Frobnicate Gates", action: nil, keyEquivalent: "")
        let more = CommandSearch.collect(bar)
        check(CommandSearch.search(more, "frob").first.map { more[$0].path } == "View", "a new menu item is found by itself")
        check(e("Teal").flatMap { CommandSearch.item(for: $0, in: bar) }.map { $0.item.title == "Teal" && !$0.enabled } == true, "its own menu item is what's performed, asked again whether it can")
    }

    private static func keys() {
        let w = NSWindow(contentRect: NSRect(x: -6000, y: -6000, width: 1280, height: 800), styleMask: [.titled], backing: .buffered, defer: true)
        w.isReleasedWhenClosed = false
        let b = CommandSearchBox(CommandSearch.collect(sampleBar()), over: w)
        let m = b.model
        var ran: [String] = [], cancelled = 0, said: [String] = []
        m.chose = { ran.append($0.title) }
        m.cancelled = { cancelled += 1 }
        m.say = { said.append($0) }
        func press(_ code: UInt16, _ mods: NSEvent.ModifierFlags = []) { b.panel.sendEvent(key(code, "\u{1}", mods, in: b.panel)) }
        check(m.shown.isEmpty && m.message.hasPrefix("Type part of"), "it opens empty, saying what to type")
        press(36)
        check(ran.isEmpty, "Return with nothing listed does nothing")
        let top = b.cardFrame.maxY, short = b.cardFrame.height, window = b.panel.frame
        m.query = "tab"
        check(m.shown.count >= 3 && m.selected == 0 && b.cardFrame.maxY == top && b.cardFrame.height > short && b.panel.frame == window && abs(b.cardFrame.midX - w.frame.midX) <= 1, "typing lists what matches, the first chosen; the card grows down from its place, its window staying the same size")
        press(125); press(125); press(126)
        check(m.selected == 1, "↓ ↓ ↑: the second")
        press(48); press(48, .shift)
        check(m.selected == 1, "Tab and Shift-Tab: down and up")
        press(121)
        check(m.selected == m.shown.count - 1, "Page Down stops at the last")
        press(116)
        check(m.selected == 0, "Page Up at the first")
        m.query = "close split"
        said = []
        press(36)
        check(ran.isEmpty && cancelled == 0 && said.last?.contains("not available right now") == true, "Return on a greyed command runs nothing, stays, and says so")
        m.query = "new tab"
        press(76)
        check(ran == ["New Tab"], "Enter runs the chosen one")
        press(53)
        check(cancelled == 1, "Escape closes")
        // The field itself: typed into through the panel, as the keyboard does.
        m.query = ""
        check(b.focusField(), "the field has the keyboard")
        for (code, ch) in [(17, "t"), (34, "i"), (2, "d"), (16, "y")] as [(UInt16, String)] { b.panel.sendEvent(key(code, ch, in: b.panel)) }
        RunLoop.main.run(until: Date().addingTimeInterval(0.2))
        check(m.query == "tidy" && m.entry?.title.hasPrefix("Tidy Up") == true, "letters go in it (\"\(m.query)\")")
        check(b.panel.performKeyEquivalent(with: key(17, "t", .command, in: b.panel)) && b.panel.performKeyEquivalent(with: key(2, "d", .command, in: b.panel)) && cancelled == 1,
              "the menus' shortcuts wait while it's up")
        _ = b.panel.performKeyEquivalent(with: key(13, "w", .command, in: b.panel))
        check(cancelled == 2, "⌘W closes the box, not the tab behind it")
        check(b.panel.performKeyEquivalent(with: key(40, "k", .command, in: b.panel)) && cancelled == 3, "⌘K again closes it")
        check(b.panel.canBecomeKey && !b.panel.canBecomeMain, "it takes the keyboard; the circuit's window stays the main one")
        for (size, rows) in [(NSSize(width: 1280, height: 800), 9), (NSSize(width: 700, height: 480), 7), (NSSize(width: 360, height: 220), 3)] {
            let small = NSWindow(contentRect: NSRect(origin: NSPoint(x: -6000, y: -6000), size: size), styleMask: [.borderless], backing: .buffered, defer: true)
            small.isReleasedWhenClosed = false
            let s = CommandSearchBox(CommandSearch.collect(sampleBar()), over: small, query: "e")
            check(s.model.maxRows == rows && s.cardFrame.width <= size.width - 20, "over a \(Int(size.width)) by \(Int(size.height)) window: \(s.model.maxRows) rows at most, \(Int(s.cardFrame.width)) wide")
        }
    }

    private static func looks() {
        var worst = (99.0, "")
        for dark in [false, true] {
            let ink = CommandSearchView.ink(dark)
            // Whatever is behind the card's blur, black to white.
            for (behind, a) in [0.0, 1.0].flatMap({ b in (0..<7).map { (b, $0) } }) {
                let paper = Contrast.over(CommandSearchView.paper(dark), CommandSearchView.paperOpacity, (behind, behind, behind))
                var r = 0.0, g = 0.0, b = 0.0
                cl_accent_color(Int32(a), dark, &r, &g, &b)
                let chosen = Contrast.over((r, g, b), CommandSearchView.selection(dark), paper)
                for (what, ratio) in [("the chosen name", Contrast.ratio(ink, chosen)),
                                      ("its menus", Contrast.ratio(Contrast.over(ink, CommandSearchView.secondaryOnSelected, chosen), chosen)),
                                      ("the dimmer text", Contrast.ratio(Contrast.over(ink, CommandSearchView.secondary, paper), paper))] where ratio < worst.0 {
                    worst = (ratio, "\(what), app colour \(a), \(dark ? "dark" : "light")")
                }
            }
        }
        check(worst.0 >= 4.5, String(format: "contrast at least 4.5:1 for every app colour, light and dark (lowest %.2f, %@)", worst.0, worst.1))
    }

    private static func voiceOver() {
        NSApplication.shared.accessibilitySetValue(true, forAttribute: NSAccessibility.Attribute(rawValue: "AXEnhancedUserInterface"))
        let all = CommandSearch.collect(sampleBar())
        let m = CommandSearchModel(all, query: "close split")
        check(m.spoken.hasPrefix("Close Split, not available right now, in File, Command Option W"), "said for a greyed one: \(m.spoken)")
        m.query = "split close zz"
        check(m.spoken == "No commands match \u{201C}split close zz\u{201D}.", "said when nothing matches: \(m.spoken)")
        m.query = "tab"
        let h = A11yCheck.host(CommandSearchView(model: m).frame(width: 600, height: CommandSearchView.height(rows: m.visibleRows)), dark: false)
        let nodes = A11yCheck.flatten(h.view)
        check(nodes.contains { $0.role == NSAccessibility.Role.textField.rawValue && $0.label.contains("Search commands") }, "VoiceOver: the field is named Search commands")
        let rows = nodes.filter { n in m.shown.contains { all[$0].spoken == n.label } }
        check(Set(rows.map(\.label)).count == m.visibleRows && rows.allSatisfy { $0.role == NSAccessibility.Role.button.rawValue }, "VoiceOver: each result is a button, with its menu and keys (\(rows.first?.label ?? "none"))")
        check(rows.filter(\.selected).map(\.label) == [m.entry?.spoken ?? ""], "VoiceOver: the chosen one is the selected one")
        h.window.close()
    }

    private static func pictures(_ dir: URL) {
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let all = CommandSearch.collect(sampleBar())
        for dark in [false, true] {
            Prefs.shared.dark = dark
            for (name, query, row) in [("empty", "", 0), ("results", "t", 1), ("no-results", "flux capacitor", 0), ("unavailable", "close", 0), ("unavailable-chosen", "close split", 0)] {
                let m = CommandSearchModel(all, query: query)
                m.select(row)
                let size = NSSize(width: 600, height: CommandSearchView.height(rows: m.visibleRows))
                let h = A11yCheck.host(CommandSearchView(model: m).frame(width: size.width, height: size.height).padding(20)
                    .background(Color(white: dark ? 0.2 : 0.85)), dark: dark)
                save(h.view, dir.appendingPathComponent("\(name)-\(dark ? "dark" : "light").png"))
                h.window.close()
            }
        }
    }

    private static func save(_ v: NSView, _ url: URL) {
        guard let rep = v.bitmapImageRepForCachingDisplay(in: v.bounds) else { return }
        v.cacheDisplay(in: v.bounds, to: rep)
        try? rep.representation(using: .png, properties: [:])?.write(to: url)
    }

    // MARK: Live, for CI

    static func startIfAsked() {
        guard let out = ProcessInfo.processInfo.environment["CL_COMMAND_SEARCH_LIVE"], !out.isEmpty else { return }
        requireOwnCopy()
        Task { @MainActor in
            await live(URL(fileURLWithPath: out, isDirectory: true))
            print(fails == 0 ? "command search live check: all passed" : "command search live check: \(fails) FAILED")
            exit(fails == 0 ? 0 : 1)
        }
    }

    private static func wait(_ s: Double) async { try? await Task.sleep(nanoseconds: UInt64(s * 1_000_000_000)) }
    private static func until(_ s: Double = 3, _ ok: () -> Bool) async -> Bool {
        var t = 0.0
        while !ok() && t < s { await wait(0.05); t += 0.05 }
        return ok()
    }

    private static func live(_ dir: URL) async {
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        _ = await until(25) { !Splash.shared.showing && LaunchFocusCheck.circuitWindow != nil }
        // The screens a first launch brings, put away.
        await wait(1)
        for w in NSApp.windows where Greeting.ids.contains(where: { w.identifier?.rawValue.contains($0) == true }) { w.close() }
        PrivacyConsent.sheetAnswered(.no, crash: false, usage: false)
        NSApp.activate()
        guard let w = LaunchFocusCheck.circuitWindow else { check(false, "a circuit window"); return }
        w.makeKeyAndOrderFront(nil)
        _ = await until(4) { ShowMeAround.shared.active }
        if ShowMeAround.shared.active { NSApp.postEvent(key(53, "\u{1b}", in: w), atStart: false) }
        await wait(1)
        guard await until(5, { w.isKeyWindow && w.attachedSheet == nil && CanvasController.front?.view?.window === w }), let c = CanvasController.front, let doc = c.document else {
            check(false, "the circuit window in front (key: \(NSApp.keyWindow?.title ?? "none"), sheet: \(w.attachedSheet != nil))"); return
        }

        CommandSearch.refreshMenus()
        let all = CommandSearch.collect(NSApp.mainMenu)
        try? all.map { "\($0.path)\t\($0.title)\t\($0.caps.joined())\t\($0.action)\t\($0.enabled ? "" : "greyed")\($0.checked ? "ticked" : "")" }
            .joined(separator: "\n").write(to: dir.appendingPathComponent("commands.txt"), atomically: true, encoding: .utf8)
        check(all.count >= 100, "it lists the menu bar's commands (\(all.count))")
        check(!all.contains { $0.title == CommandSearch.menuTitle || $0.path.contains("Services") || $0.path.contains("Open Recent") || $0.title == w.title }, "not the recents, services, open windows or itself")
        // Every command the action list has is there, but the few the menus word differently or don't have now.
        let listed = Set(all.map(\.action))
        let missing = ActionID.allCases.filter { $0.action.available() && !listed.contains($0.rawValue) }.map(\.rawValue).filter { !["tidyOtherWay", "present"].contains($0) }
        check(missing.isEmpty, "every action in the app's list is found in the menus (missing: \(missing))")
        for (q, id) in [("tidy", "tidy"), ("rearrange", "tidyFlow"), ("truth table", "truthTable"), ("screenshot", "exportImage"), ("sort name", "paletteSortName"), ("nand", "paletteNandOnly"), ("dark", "darkMode"), ("cmd shift e", "exportFile")] {
            let f = CommandSearch.search(all, q).first.map { all[$0] }
            check(f?.action == id, "\"\(q)\" finds \(id) first (\(f?.title ?? "nothing"))")
        }
        let help = NSApp.mainMenu?.items.last?.submenu
        let item = help?.items.first { $0.title == CommandSearch.menuTitle }
        check(item?.keyEquivalent == "k" && item?.keyEquivalentModifierMask == .command, "Help > Search Commands\u{2026} has ⌘K")
        check(NSApp.helpMenu == nil || NSApp.helpMenu === help, "macOS's search field still has the Help menu (\(NSApp.helpMenu?.title ?? "found by its name"))")

        func post(_ code: UInt16, _ chars: String, _ mods: NSEvent.ModifierFlags = []) { NSApp.postEvent(key(code, chars, mods, in: NSApp.keyWindow ?? w), atStart: false) }
        func open() async -> CommandSearchBox? {
            post(40, "k", .command)
            _ = await until { CommandSearch.box?.panel.isKeyWindow == true }
            await wait(0.3)
            return CommandSearch.box
        }
        let codes: [Character: UInt16] = ["a": 0, "s": 1, "d": 2, "f": 3, "h": 4, "g": 5, "z": 6, "x": 7, "c": 8, "v": 9, "b": 11, "q": 12, "w": 13, "e": 14, "r": 15,
                                          "y": 16, "t": 17, "o": 31, "u": 32, "i": 34, "p": 35, "l": 37, "j": 38, "k": 40, "n": 45, "m": 46, " ": 49]
        func type(_ s: String) async {
            for ch in s { post(codes[ch] ?? 0, String(ch)); await wait(0.03) }
            _ = await until(2) { CommandSearch.box?.model.query.hasSuffix(s) == true }
        }

        var b = await open()
        check(b?.panel.isKeyWindow == true && w.isMainWindow && b?.model.hasQuery == false, "⌘K opens it, empty, with the keyboard; the circuit's window stays the main one")
        guard b != nil else { return }
        await type("new tab")
        check(b?.model.query == "new tab" && b?.model.entry?.title == "New Tab", "typing goes in its field (\"\(b?.model.query ?? "")\", keyboard: \(b?.panel.firstResponder.map { String(describing: Swift.type(of: $0)) } ?? "none"))")
        if let v = b?.panel.contentView { save(v, dir.appendingPathComponent("live.png")) }
        var sent: [String] = []
        let watch = NotificationCenter.default.addObserver(forName: NSMenu.willSendActionNotification, object: nil, queue: nil) { n in
            let t = (n.userInfo?["MenuItem"] as? NSMenuItem)?.title
            MainActor.assumeIsolated { sent.append(t ?? "") }
        }
        let pages = doc.pageCount
        post(36, "\r")
        check(await until { doc.pageCount == pages + 1 }, "Return runs it on the window behind: a new tab")
        check(CommandSearch.box == nil && w.isKeyWindow, "the box is gone and that window has the keyboard")
        check(sent == ["New Tab"], "performed as its menu item, where usage stats count it, once (\(sent))")
        NotificationCenter.default.removeObserver(watch)

        b = await open()
        await type("close split")
        check(b?.model.entry?.title == "Close Split", "Close Split found")
        post(53, "\u{1b}")
        check(await until { CommandSearch.box == nil && w.isKeyWindow } && doc.pageCount == pages + 1, "Escape closes it, running nothing")

        b = await open()
        check(b != nil, "⌘K opens it again")
        post(40, "k", .command)
        check(await until { CommandSearch.box == nil && w.isKeyWindow }, "⌘K with it open closes it")
        await wait(0.3)
        check(CommandSearch.box == nil, "and it stays closed")

        b = await open()
        await type("unlock all parts")
        check(b?.model.entry?.enabled == false, "Unlock All Parts is greyed with none locked")
        post(36, "\r")
        await wait(0.5)
        check(CommandSearch.box != nil, "Return on it does nothing; the box stays")
        // A click on the window behind.
        if let e = NSEvent.mouseEvent(with: .leftMouseDown, location: NSPoint(x: w.frame.width / 2, y: 80), modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime,
                                      windowNumber: w.windowNumber, context: nil, eventNumber: 0, clickCount: 1, pressure: 1) { NSApp.postEvent(e, atStart: false) }
        check(await until { CommandSearch.box == nil && w.isKeyWindow }, "a click on the window behind closes it")

        let dark = Prefs.shared.dark
        _ = await open()
        await type("dark mode")
        post(36, "\r")
        check(await until { Prefs.shared.dark != dark }, "a ticked item works too: Dark Mode")
        Prefs.shared.dark = dark

        _ = await open()
        await type("export as image")
        post(36, "\r")
        check(await until { c.sheetHost.showExportImage && w.attachedSheet != nil }, "a command that opens a sheet opens it on that window")
        post(40, "k", .command)
        await wait(1.2)
        check(CommandSearch.box == nil, "not over a sheet")
        c.sheetHost.showExportImage = false
        _ = await until { w.attachedSheet == nil && w.isKeyWindow }

        // From Keyboard Shortcuts' list, the sheet on its way out.
        c.showShortcuts = true
        _ = await until { w.attachedSheet != nil }
        c.showShortcuts = false
        c.perform(.searchCommands)
        check(await until { CommandSearch.box != nil }, "from the Keyboard Shortcuts list")
        CommandSearch.box?.close()
        await wait(0.4)

        // Over another of the app's windows: that's the one it acts on.
        AppActions.openLibrary()
        _ = await until { NSApp.keyWindow !== w && NSApp.keyWindow != nil }
        await wait(0.6)
        if let other = NSApp.keyWindow, other !== w {
            b = await open()
            check(b?.panel.parent === other, "over Your Circuits when that's in front")
            await type("minimize")
            check(b?.model.entry?.title == "Minimize", "Minimize found")
            post(53, "\u{1b}")
            check(await until { CommandSearch.box == nil && other.isKeyWindow }, "Your Circuits has the keyboard back")
        } else { check(false, "Your Circuits in front") }
    }
}
