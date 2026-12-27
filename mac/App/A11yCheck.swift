// `CedarLogic --a11y-check`: what VoiceOver and the keyboard get from the
// newer parts of the app, checked without showing anything (windows far off
// screen, a set of settings of its own, so yours are never touched):
// Colour in the right-click menu (each item named, its dot described, the
// colour in use ticked), the settings sheet's Colour row (a group, a button
// per colour, the one in use selected), Settings > Appearance's side panel
// rows (named pickers, the Categories list and Move buttons saying what they
// move), the NAND only note (its words and a Show All Parts button), every
// control on every Settings page named (a pop-up, slider or text field by
// its row's label), and the contrast of the new text and of Settings' hints
// (WCAG AA, 4.5:1) for every app colour, light and dark. Prints ok/FAIL
// lines; exits 1 if any check fails. CL_A11Y_DUMP=1 prints the
// accessibility trees it walks.

import AppKit
import SwiftUI

/// WCAG 2 contrast, in sRGB.
enum Contrast {
    typealias RGB = (Double, Double, Double)

    static func luminance(_ c: RGB) -> Double {
        func lin(_ v: Double) -> Double { v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4) }
        return 0.2126 * lin(c.0) + 0.7152 * lin(c.1) + 0.0722 * lin(c.2)
    }
    static func ratio(_ a: RGB, _ b: RGB) -> Double {
        let la = luminance(a), lb = luminance(b)
        return (max(la, lb) + 0.05) / (min(la, lb) + 0.05)
    }
    /// `fg` at `alpha` over `bg`.
    static func over(_ fg: RGB, _ alpha: Double, _ bg: RGB) -> RGB {
        (fg.0 * alpha + bg.0 * (1 - alpha), fg.1 * alpha + bg.1 * (1 - alpha), fg.2 * alpha + bg.2 * (1 - alpha))
    }
    /// `fg`, or moved toward black (on a light `bg`) or white (on a dark
    /// one) just far enough to reach `minimum` on it.
    static func readable(_ fg: RGB, on bg: RGB, minimum: Double = 4.5) -> RGB {
        let to: RGB = luminance(bg) > 0.18 ? (0, 0, 0) : (1, 1, 1)
        var c = fg
        var t = 0.0
        while ratio(c, bg) < minimum && t < 1 {
            t += 0.02
            c = over(to, t, fg)
        }
        return c
    }
    static func color(_ c: RGB) -> Color { Color(.sRGB, red: c.0, green: c.1, blue: c.2) }
}

@MainActor
enum A11yCheck {
    static func runIfAsked() {
        guard CommandLine.arguments.contains("--a11y-check") else { return }
        let prefs = Prefs.shared
        let store = Prefs.store
        precondition(store !== UserDefaults.standard, "the check's own settings")
        var fails = 0
        func check(_ ok: Bool, _ what: String) {
            print(ok ? "  ok   \(what)" : "  FAIL \(what)")
            if !ok { fails += 1 }
        }

        // What VoiceOver sets on an app it's reading: without it SwiftUI
        // builds no accessibility tree for its views.
        NSApplication.shared.accessibilitySetValue(true, forAttribute: NSAccessibility.Attribute(rawValue: "AXEnhancedUserInterface"))

        // MARK: Colour, the right-click menu's submenu
        let doc = CoreDocument()
        let parts: [(String, Double, Double)] = [("AA_AND2", 0, 0), ("AA_AND2", 0, 8), ("AA_LABEL", 10, 4)]
        let names = parts.map { strdup($0.0)! }
        let built = parts.enumerated().map { k, g in CLBuildGate(gate: UnsafePointer(names[k]), x: g.1, y: g.2, label: nil, angle: 0) }
        _ = cl_edit_build(doc.handle, 0, built, Int32(built.count), [], 0, "Build")
        names.forEach { free($0) }
        doc.selectAll(page: 0)
        let ids = doc.selectedGateIDs(page: 0)
        doc.selectNone(page: 0)
        let canvas = CanvasController()
        canvas.drivesClock = false
        canvas.attach(doc)
        guard let and = ids.first(where: { doc.libraryName(ofGate: $0) == "AA_AND2" }) else {
            print("  FAIL no AND gate to colour"); exit(1)
        }
        _ = cl_edit_select_gate(doc.handle, 0, and)
        canvas.selectionChanged()

        func ticked(_ m: NSMenuItem) -> [String] { (m.submenu?.items ?? []).filter { $0.state == .on }.map(\.title) }
        var top = PartColors.menuItem(canvas)
        let items = top.submenu?.items.filter { !$0.isSeparatorItem } ?? []
        check(top.title == "Colour" && top.submenu != nil, "the right-click menu has Colour, a submenu")
        check(items.allSatisfy { !$0.title.isEmpty }, "every Colour item has a title: \(items.map(\.title).joined(separator: ", "))")
        let presetItems = PartColors.presets.map { p in items.first { $0.title == p.name } }
        check(presetItems.allSatisfy { $0 != nil }, "each ready-made colour is an item by its name")
        check(zip(PartColors.presets, presetItems).allSatisfy { p, i in i?.image?.accessibilityDescription == p.name },
              "each colour's dot is described by its name (not just \"image\")")
        check(ticked(top) == ["Default"], "a part of its default colour: Default ticked, nothing else (\(ticked(top)))")
        check(items.contains { $0.title == "Custom\u{2026}" }, "Custom\u{2026} is an item")
        check(items.contains { $0.title == PartColors.applyTitle(doc.caption(ofGate: and)) }, "Apply to All is an item, naming the part")
        let pick = PartColors.presets[min(2, PartColors.presets.count - 1)]
        _ = doc.colorSelection(page: 0, pick.color)
        canvas.selectionChanged()
        top = PartColors.menuItem(canvas)
        check(ticked(top) == [pick.name], "after \(pick.name): only \(pick.name) ticked (\(ticked(top)))")
        _ = doc.colorSelection(page: 0, NSColor(srgbRed: 0.31, green: 0.17, blue: 0.83, alpha: 1))
        canvas.selectionChanged()
        top = PartColors.menuItem(canvas)
        check(ticked(top) == ["Custom\u{2026}"], "a colour of its own: Custom\u{2026} ticked (\(ticked(top)))")
        _ = doc.colorSelection(page: 0, pick.color)
        canvas.selectionChanged()

        // MARK: The settings sheet's Colour row
        let row = host(PartColorRow(controller: canvas, ink: .primary, accent: .accentColor).frame(width: 400), dark: false)
        let nodes = flatten(row.view)
        let rowNames = ["Default"] + PartColors.presets.map(\.name) + ["Custom\u{2026}"]
        let buttons = nodes.filter { $0.role == NSAccessibility.Role.button.rawValue }
        let missing = rowNames.filter { n in !buttons.contains { $0.label == n } }
        check(missing.isEmpty, "the Colour row: a button per colour, by name\(missing.isEmpty ? "" : " (missing \(missing))")")
        check(nodes.contains { $0.label == "Colour" && $0.role == NSAccessibility.Role.group.rawValue },
              "the Colour row's dots are a group called Colour")
        let selected = buttons.filter { $0.selected && rowNames.contains($0.label) }.map(\.label)
        check(selected == [pick.name], "the colour in use is the selected one (\(selected))")
        check(buttons.contains { $0.label.hasPrefix("Apply to all") }, "Apply to all ... parts is a button")
        row.window.close()

        // MARK: Settings > Appearance: the side panel's rows
        for dark in [false, true] {
            prefs.dark = dark
            let s = host(CLAppearanceSettings().padding(28).frame(width: 640).defaultAppStorage(store), dark: dark)
            let n = flatten(s.view)
            let t = dark ? "dark" : "light"
            for name in ["Sort gates", "Parts", "Panel side"] {
                check(n.contains { $0.label == name && $0.role != NSAccessibility.Role.staticText.rawValue },
                      "\(t): Settings' \(name) control is named \(name)")
            }
            check(n.contains { $0.label == "Categories" && $0.role != NSAccessibility.Role.staticText.rawValue }, "\(t): the Categories list is named")
            let rows = n.filter { r in GateLibrary.categories.contains { $0.title == r.label || $0.title == r.value } && !r.actions.isEmpty }
            check(rows.contains { $0.actions.contains("Move Up") && $0.actions.contains("Move Down") },
                  "\(t): a category in the list has Move Up and Move Down actions (\(rows.first?.actions ?? []))")
            check(n.contains { $0.label == "Move Up" && $0.role == NSAccessibility.Role.button.rawValue }
                  && n.contains { $0.label == "Move Down" } && n.contains { $0.label == "Reset Category Order" },
                  "\(t): Move Up, Move Down, Reset Category Order are buttons")
            s.window.close()
        }
        check(CategoryOrderList.moveLabel("Flip Flops", up: true) == "Move Flip Flops Up"
              && CategoryOrderList.moveLabel("Flip Flops", up: false) == "Move Flip Flops Down"
              && CategoryOrderList.moveLabel(nil, up: true) == "Move Up",
              "a Move button says which category it moves")

        // MARK: The NAND only note
        for dark in [false, true] {
            let t = dark ? "dark" : "light"
            let note = host(PartsNote(parts: 1, dark: dark).frame(width: 220), dark: dark)
            let n = flatten(note.view)
            check(n.contains { $0.label == "NAND only is on" || $0.value == "NAND only is on" }, "\(t): the note's title is read")
            check(n.contains { ($0.label + $0.value).hasPrefix("Build other gates from NAND") }, "\(t): the note's words are read")
            check(n.contains { $0.label == "Show All Parts" && $0.role == NSAccessibility.Role.button.rawValue }, "\(t): Show All Parts is a button")
            note.window.close()
        }

        // MARK: Every Settings page: each control VoiceOver stops on has a name
        let controls: Set<String> = [NSAccessibility.Role.popUpButton, .checkBox, .slider, .textField, .button, .radioButton,
                                     .colorWell, .comboBox, .menuButton, .incrementor, .disclosureTriangle].reduce(into: []) { $0.insert($1.rawValue) }
        var pageNodes: [SettingsPage: [Node]] = [:]
        for page in SettingsPage.allCases {
            let s = host(SettingsPageView(page: page).defaultAppStorage(store), dark: false)
            let n = flatten(s.view)
            pageNodes[page] = n
            let found = n.filter { controls.contains($0.role) && !$0.inScrollBar }
            let unnamed = found.filter { !$0.name.contains(where: \.isLetter) }
            check(!found.isEmpty && unnamed.isEmpty, "Settings > \(page.title): all \(found.count) controls are named"
                  + (unnamed.isEmpty ? "" : " (not: \(unnamed.map { "\($0.role) = \"\($0.value)\"" }.joined(separator: ", ")))"))
            s.window.close()
        }
        func control(_ page: SettingsPage, _ role: NSAccessibility.Role, _ name: String) -> Node? {
            pageNodes[page]?.first { $0.role == role.rawValue && $0.name == name }
        }
        check(control(.appearance, .popUpButton, "Tabs") != nil && control(.canvas, .popUpButton, "Mouse wheel") != nil
              && control(.general, .popUpButton, "Testing group") != nil,
              "a pop-up is named by its row's label (Tabs, Mouse wheel, Testing group)")
        check(control(.appearance, .slider, "Gate size") != nil && control(.appearance, .slider, "Wire dot size") != nil,
              "a slider is named by its row's label (Gate size, Wire dot size)")
        check(control(.general, .textField, "Your name") != nil, "the name field is named Your name")
        check(control(.general, .checkBox, "Ask before quitting") != nil && control(.appearance, .checkBox, "Show the grid") != nil,
              "a checkbox keeps its own words (Ask before quitting, Show the grid)")
        let newCircuit = pageNodes[.shortcuts]?.first { $0.role == NSAccessibility.Role.button.rawValue && $0.name == "New circuit" }
        check((newCircuit.map { !$0.value.isEmpty } ?? false) && control(.shortcuts, .textField, "Search shortcuts") != nil,
              "Shortcuts: a shortcut is its command with its keys (New circuit = \(newCircuit?.value ?? "?")), the search box named")

        // MARK: Contrast (WCAG AA 4.5:1), every app colour, light and dark
        var worst = (99.0, "")
        for dark in [false, true] {
            for a in 0..<7 {
                var r = 0.0, g = 0.0, b = 0.0
                cl_accent_color(Int32(a), dark, &r, &g, &b)
                let c = PartsNote.colors(accent: (r, g, b), dark: dark)
                let ink: Contrast.RGB = dark ? (1, 1, 1) : (0, 0, 0)
                for (what, ratio) in [("title", Contrast.ratio(Contrast.over(ink, 0.85, c.tint), c.tint)),
                                      ("words", Contrast.ratio(c.text, c.tint)),
                                      ("Show All Parts", Contrast.ratio(c.link, c.tint))] where ratio < worst.0 {
                    worst = (ratio, "\(what), app colour \(a), \(dark ? "dark" : "light")")
                }
            }
        }
        check(worst.0 >= 4.5, String(format: "the NAND only note: at least 4.5:1 for every app colour (lowest %.2f, %@)", worst.0, worst.1))
        // The settings sheet's colour name: GateSettingsSheet's ink at 0.65 on its card.
        let sheet: [(Contrast.RGB, Contrast.RGB)] = [((30 / 255, 33 / 255, 40 / 255), (1, 1, 1)),
                                                     ((226 / 255, 230 / 255, 238 / 255), (36 / 255, 40 / 255, 47 / 255))]
        let low = sheet.map { ink, card in Contrast.ratio(Contrast.over(ink, 0.65, card), card) }.min() ?? 0
        check(low >= 4.5, String(format: "the Colour row's colour name: at least 4.5:1, light and dark (lowest %.2f)", low))

        // Settings' hints (Color.settingsHint) on the window, light and dark.
        func rgb(_ c: NSColor, _ look: NSAppearance.Name) -> (Contrast.RGB, Double) {
            var out: (Contrast.RGB, Double) = ((0, 0, 0), 1)
            NSAppearance(named: look)?.performAsCurrentDrawingAppearance {
                let s = c.usingColorSpace(.sRGB) ?? c
                out = ((Double(s.redComponent), Double(s.greenComponent), Double(s.blueComponent)), Double(s.alphaComponent))
            }
            return out
        }
        let hintRatios = [NSAppearance.Name.aqua, .darkAqua].map { look -> Double in
            let (bg, _) = rgb(.windowBackgroundColor, look)
            let (fg, a) = rgb(.settingsHint, look)
            return Contrast.ratio(Contrast.over(fg, a, bg), bg)
        }
        check(hintRatios.allSatisfy { $0 >= 4.5 }, String(format: "Settings' hints: at least 4.5:1 on the window (light %.2f, dark %.2f)", hintRatios[0], hintRatios[1]))

        store.removePersistentDomain(forName: "com.leviholliday.cedarlogic.a11y-check")
        print(fails == 0 ? "a11y check: all passed" : "a11y check: \(fails) FAILED")
        exit(fails == 0 ? 0 : 1)
    }

    /// A view in a window far off screen, laid out and drawn once.
    private static func host<V: View>(_ view: V, dark: Bool) -> (view: NSView, window: NSWindow) {
        let host = NSHostingView(rootView: view)
        host.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
        host.frame = NSRect(origin: .zero, size: host.fittingSize)
        let win = NSWindow(contentRect: NSRect(origin: NSPoint(x: -4000, y: -4000), size: host.frame.size),
                           styleMask: [.titled], backing: .buffered, defer: false)
        win.isReleasedWhenClosed = false
        win.contentView = host
        // Ordered in (transparent, far off every display): SwiftUI gives a
        // window's views their accessibility only once it's in.
        win.alphaValue = 0
        win.ignoresMouseEvents = true
        win.orderFrontRegardless()
        host.layoutSubtreeIfNeeded()
        RunLoop.main.run(until: Date().addingTimeInterval(0.4))
        return (host, win)
    }

    struct Node {
        let role: String
        let label: String
        let value: String
        let selected: Bool
        let actions: [String]
        var titleElement = ""   // the text its AXTitleUIElement says (a form's label beside it)
        var inScrollBar = false // a scroll bar's arrow or page area (VoiceOver doesn't stop on them)
        /// What VoiceOver calls it: its own label or title, else the label beside it.
        var name: String { label.isEmpty ? titleElement : label }
    }

    private static func text(_ v: Any?) -> String {
        (v as? String) ?? (v as? NSAttributedString)?.string ?? ""
    }

    /// The words of an element given as another's title (a Text: its label or value).
    private static func words(_ e: Any?) -> String {
        guard let o = e as? NSObject else { return "" }
        for key in ["accessibilityLabel", "accessibilityTitle", "accessibilityValue"] {
            if o.responds(to: NSSelectorFromString(key)), case let t = text(o.value(forKey: key)), !t.isEmpty { return t }
        }
        return text(o.accessibilityAttributeValue(.description)) + text(o.accessibilityAttributeValue(.value))
    }

    /// The accessibility tree under `root`, as VoiceOver walks it.
    private static func flatten(_ root: Any) -> [Node] {
        var out: [Node] = []
        func walk(_ e: Any, _ depth: Int, _ inBar: Bool = false) {
            guard depth < 40 else { return }
            // SwiftUI's nodes are NSAccessibilityElements; AppKit's controls views.
            var n: Node
            let children: [Any]
            if let el = e as? NSAccessibilityElement {
                n = Node(role: el.accessibilityRole()?.rawValue ?? "", label: el.accessibilityLabel() ?? el.accessibilityTitle() ?? "",
                         value: text(el.accessibilityValue()), selected: el.isAccessibilitySelected(),
                         actions: (el.accessibilityCustomActions() ?? []).map(\.name))
                children = el.accessibilityChildren() ?? []
                n.titleElement = words(el.accessibilityTitleUIElement())
            } else if let v = e as? NSView {
                n = Node(role: v.accessibilityRole()?.rawValue ?? "", label: v.accessibilityLabel() ?? v.accessibilityTitle() ?? "",
                         value: text(v.accessibilityValue()), selected: v.isAccessibilitySelected(),
                         actions: (v.accessibilityCustomActions() ?? []).map(\.name))
                children = (v.accessibilityChildren() ?? []) + ((v as? NSOutlineView)?.accessibilityRows() ?? [])
                n.titleElement = words(v.accessibilityTitleUIElement())
            } else if let o = e as? NSObject, o.responds(to: #selector(NSAccessibilityElement.accessibilityChildren)) {
                // SwiftUI's own nodes: asked the way the accessibility server asks.
                func get(_ key: String, _ sel: Selector) -> Any? { o.responds(to: sel) ? o.value(forKey: key) : nil }
                n = Node(role: text(get("accessibilityRole", #selector(NSAccessibilityElement.accessibilityRole))),
                         label: text(get("accessibilityLabel", #selector(NSAccessibilityElement.accessibilityLabel)))
                            + text(get("accessibilityTitle", #selector(NSAccessibilityElement.accessibilityTitle))),
                         value: text(get("accessibilityValue", #selector(NSAccessibilityElement.accessibilityValue))),
                         selected: (get("accessibilitySelected", #selector(NSAccessibilityElement.isAccessibilitySelected)) as? Bool) ?? false,
                         actions: ((get("accessibilityCustomActions", #selector(NSAccessibilityElement.accessibilityCustomActions)) as? [NSAccessibilityCustomAction]) ?? []).map(\.name))
                children = ((get("accessibilityChildren", #selector(NSAccessibilityElement.accessibilityChildren)) as? [Any]) ?? [])
                    + ((get("accessibilityRows", #selector(NSAccessibilityElement.accessibilityRows)) as? [Any]) ?? [])
                n.titleElement = words(get("accessibilityTitleUIElement", #selector(NSAccessibilityElement.accessibilityTitleUIElement)))
            } else if let o = e as? NSObject {
                // AppKit's table rows: the older, attribute-by-name way.
                func get(_ a: NSAccessibility.Attribute) -> Any? { o.accessibilityAttributeValue(a) }
                let actions = (o.accessibilityActionNames() as [NSAccessibility.Action]).map { o.accessibilityActionDescription($0) ?? $0.rawValue }
                n = Node(role: text(get(.role)), label: text(get(.description)) + text(get(.title)), value: text(get(.value)),
                         selected: (get(.selected) as? Bool) ?? false,
                         actions: actions + ((get(NSAccessibility.Attribute(rawValue: "AXCustomActions")) as? [NSAccessibilityCustomAction]) ?? []).map(\.name))
                children = (get(.children) as? [Any]) ?? []
                n.titleElement = words(get(.titleUIElement))
            } else { return }
            n.inScrollBar = inBar
            out.append(n)
            for c in children { walk(c, depth + 1, inBar || n.role == NSAccessibility.Role.scrollBar.rawValue) }
        }
        // SwiftUI builds its tree once something asks for it: ask, let it
        // update, then walk.
        if let v = root as? NSView {
            func touch(_ e: Any, _ d: Int) {
                guard d < 40 else { return }
                let kids = (e as? NSAccessibilityElement)?.accessibilityChildren() ?? (e as? NSView)?.accessibilityChildren() ?? []
                kids.forEach { touch($0, d + 1) }
            }
            for _ in 0..<3 {
                touch(v, 0)
                RunLoop.main.run(until: Date().addingTimeInterval(0.3))
            }
        }
        walk(root, 0)
        if ProcessInfo.processInfo.environment["CL_A11Y_DUMP"] != nil {
            for n in out where !(n.role.isEmpty && n.label.isEmpty) {
                print("    [\(n.role)] \"\(n.label)\"\(n.titleElement.isEmpty ? "" : " (titled \"\(n.titleElement)\")")\(n.value.isEmpty ? "" : " = \"\(n.value)\"")\(n.selected ? " selected" : "")\(n.actions.isEmpty ? "" : " actions \(n.actions)")")
            }
        }
        return out
    }
}
