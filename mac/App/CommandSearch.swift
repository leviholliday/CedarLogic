// Help > Search Commands… (⌘K): a box over the window in front to find any
// menu command by typing part of its name ("tidy", "truth table"), as on
// Windows and Linux (their App/CommandSearch.h). It lists what the menu bar
// has now, each menu brought up to date first as when it opens: the name as
// its menu says it, the menus it's in and its shortcut, greyed when its menu
// item is. ↑ and ↓ (Tab, Page Up and Page Down too) choose, Return or a click
// runs it, Escape or a click outside closes it. The matching is the core's
// (CommandMatch.h), the same as the other two apps'.
//
// The chosen command runs once the box has gone and the window it opened
// over has the keyboard back: its own menu item, performed as a click on it
// would be. So it acts on that window, and usage stats count it as they count
// the menu (UsageStats.swift) -- the command, never what was typed.
//
// macOS's own search field in the Help menu is untouched.

import AppKit
import SwiftUI

@MainActor
enum CommandSearch {
    nonisolated static let arrow = " \u{25B8} "
    static let menuTitle = "Search Commands\u{2026}"

    /// A command in the menu bar.
    struct Entry: Identifiable {
        let id: Int            // its place in the list
        let action: String     // its action's id (ActionID, ShortcutAction...), or ""
        let title: String      // as its menu says it now
        let path: String       // "View ▸ Side Panel"
        let caps: [String]     // ["⇧", "⌘", "E"]
        let keys: String       // "Cmd+Shift+E", for the matching
        let enabled: Bool
        let checked: Bool

        /// What VoiceOver says for it.
        var spoken: String {
            var s = title
            if checked { s += ", ticked" }
            if !enabled { s += ", not available right now" }
            if !path.isEmpty { s += ", in " + path.replacingOccurrences(of: CommandSearch.arrow, with: ", ") }
            if !caps.isEmpty { s += ", " + CommandSearch.spokenKeys(keys) }
            return s
        }
    }

    // MARK: The menu bar's commands

    /// Every menu, as it is when it opens: its wording, keys and greying.
    static func refreshMenus() {
        MenuRefresh.now()
        func update(_ menu: NSMenu) {
            guard menu !== NSApp.servicesMenu else { return }
            menu.update()
            for item in menu.items { if let sub = item.submenu { update(sub) } }
        }
        if let main = NSApp.mainMenu { for item in main.items { if let menu = item.submenu { update(menu) } } }
        MenuFixup.apply()
    }

    /// Every command in `main`, in the menus' order, once each: not the recent
    /// circuits, the open windows or other apps' services (lists, not
    /// commands), nor Search Commands itself.
    static func collect(_ main: NSMenu?) -> [Entry] {
        var out: [Entry] = []
        var seen: Set<String> = []
        walk(main) { item, path, enabled in
            // A command in two menus (Truth Table in View and Simulation) is listed at the first.
            guard seen.insert(plain(item.title)).inserted else { return }
            let action = actionId(item.title)
            let (caps, keys) = shortcut(item, action)
            out.append(Entry(id: out.count, action: action, title: item.title, path: path, caps: caps, keys: keys,
                             enabled: enabled, checked: item.state == .on))
        }
        return out
    }

    /// The menu item an entry came from, as the menus are now, and whether it can run.
    static func item(for e: Entry, in main: NSMenu?) -> (item: NSMenuItem, enabled: Bool)? {
        var found: (NSMenuItem, Bool)?
        walk(main) { item, path, enabled in
            if found == nil, item.title == e.title, path == e.path { found = (item, enabled) }
        }
        return found.map { (item: $0.0, enabled: $0.1) }
    }

    private static func walk(_ main: NSMenu?, _ visit: (NSMenuItem, String, Bool) -> Void) {
        func go(_ menu: NSMenu, _ path: String, _ enabled: Bool) {
            for item in menu.items where !item.isSeparatorItem && !item.isHidden && !item.isAlternate && item.view == nil {
                let title = item.title.isEmpty ? item.submenu?.title ?? "" : item.title
                guard !title.isEmpty else { continue }
                if let sub = item.submenu {
                    let recents = sub.items.contains { $0.action == #selector(NSDocumentController.clearRecentDocuments(_:)) }
                    guard sub !== NSApp.servicesMenu, !recents, title != "Open Recent" else { continue }
                    go(sub, path.isEmpty ? title : path + arrow + title, enabled && item.isEnabled)
                    continue
                }
                guard !path.isEmpty, title != menuTitle else { continue }
                if item.target is NSWindow || item.action == #selector(NSWindow.makeKeyAndOrderFront(_:)) { continue }
                visit(item, path, enabled && item.isEnabled)
            }
        }
        if let main { go(main, "", true) }
    }

    /// A title to compare: no "…", straight apostrophes, lower case.
    private static func plain(_ title: String) -> String {
        title.replacingOccurrences(of: "\u{2026}", with: "").replacingOccurrences(of: "\u{2019}", with: "'")
            .trimmingCharacters(in: .whitespaces).lowercased()
    }

    /// Titles that aren't the action registry's own (Actions.swift): ones that
    /// change with what's on, and the items it doesn't have. Only for a
    /// command's other words and its bare key: one that's missing here is
    /// still listed and found by its name.
    private static let otherTitles: [String: String] = [
        "new": "newCircuit", "open": "openLibrary", "resume": "pause", "pause": "pause",
        "hide actions": "toggleActions", "show actions": "toggleActions",
        "hide oscilloscope": "scope", "show oscilloscope": "scope", "leave simulation view": "simView",
        "done drawing": "draw", "hide drawing": "showDrawing", "show drawing": "showDrawing",
        "hide notes": "notes", "show notes": "notes", "stop predicting": "predict", "unlock the circuit": "lock",
        "unlock part": "lockInPlace", "stop presenting": "present", "present in this window": "present",
        "tidy up: keep my layout": "tidy", "tidy up: full rearrange": "tidyFlow",
        "enter full screen": "fullScreen", "exit full screen": "fullScreen", "contents": "help",
        "move category up": "paletteCategoryUp", "move category down": "paletteCategoryDown",
        "reset category order": "paletteCategoryReset", "panel on the left": "panelLeft", "panel on the right": "panelRight",
    ]
    private static let titles: [String: String] = {
        var m: [String: String] = [:]
        for a in ActionRegistry.all where m[plain(a.title)] == nil { m[plain(a.title)] = a.id.rawValue }
        for (i, name) in SidePanelOptions.sortNames.enumerated() { m[plain(name)] = ["paletteSortDefault", "paletteSortName", "paletteSortInputs"][i] }
        for (i, name) in SidePanelOptions.partsNames.enumerated() { m[plain(name)] = ["paletteAllParts", "paletteNandOnly", "paletteNorOnly"][i] }
        return m.merging(otherTitles) { _, other in other }
    }()
    static func actionId(_ title: String) -> String { titles[plain(title)] ?? "" }

    // MARK: Shortcuts

    /// The item's keys; or, for a key of the canvas's own (R, T, ⇧S), which
    /// the menus can't show, the one set in Settings > Shortcuts.
    private static func shortcut(_ item: NSMenuItem, _ action: String) -> (caps: [String], keys: String) {
        if !item.keyEquivalent.isEmpty {
            var m = item.keyEquivalentModifierMask
            // An upper-case letter is Shift and the letter.
            if item.keyEquivalent.count == 1, item.keyEquivalent != item.keyEquivalent.lowercased() { m.insert(.shift) }
            return written(item.keyEquivalent, m)
        }
        var a = ShortcutAction(rawValue: action)
        // Tidy Up's key goes the way Settings > Canvas picks.
        if ["tidy", "tidyFlow"].contains(action) {
            a = (action == "tidyFlow") == (UserDefaults.standard.integer(forKey: "tidyMode") == 1) ? .tidy : nil
        }
        guard let a, let c = ShortcutStore.shared.combo(a), !c.isMenuShortcut else { return ([], "") }
        var m: NSEvent.ModifierFlags = []
        if c.mods & KeyCombo.shift != 0 { m.insert(.shift) }
        if c.mods & KeyCombo.option != 0 { m.insert(.option) }
        return written(c.key, m)
    }

    private static func written(_ key: String, _ m: NSEvent.ModifierFlags) -> ([String], String) {
        let named: [Int: (String, String)] = [
            NSF1FunctionKey: ("F1", "F1"), NSLeftArrowFunctionKey: ("←", "Left"), NSRightArrowFunctionKey: ("→", "Right"),
            NSUpArrowFunctionKey: ("↑", "Up"), NSDownArrowFunctionKey: ("↓", "Down"), NSDeleteFunctionKey: ("⌦", "Del"),
            8: ("⌫", "Del"), 127: ("⌫", "Del"), 9: ("⇥", "Tab"), 13: ("↩", "Return"), 27: ("⎋", "Esc"), 32: ("Space", "Space"),
        ]
        let code = key.unicodeScalars.first.map { Int($0.value) } ?? 0
        let (cap, word) = named[code] ?? (key == "tab" ? ("⇥", "Tab") : key == "right" ? ("→", "Right") : (key == "-" ? "−" : key.uppercased(), key.uppercased()))
        // As the menus draw them; and in the order they're said, for the matching.
        let drawn: [(NSEvent.ModifierFlags, String)] = [(.function, "fn"), (.control, "⌃"), (.option, "⌥"), (.shift, "⇧"), (.command, "⌘")]
        let said: [(NSEvent.ModifierFlags, String)] = [(.function, "Fn"), (.control, "Ctrl"), (.command, "Cmd"), (.option, "Option"), (.shift, "Shift")]
        return (drawn.filter { m.contains($0.0) }.map(\.1) + [cap], (said.filter { m.contains($0.0) }.map(\.1) + [word]).joined(separator: "+"))
    }

    fileprivate nonisolated static func spokenKeys(_ keys: String) -> String {
        keys.components(separatedBy: "+").map { ["Cmd": "Command", "Ctrl": "Control", "Del": "Delete", "Esc": "Escape"][$0] ?? $0 }.joined(separator: " ")
    }

    // MARK: Matching

    /// The ones `query` finds, best first (indexes into `all`).
    static func search(_ all: [Entry], _ query: String) -> [Int] {
        guard !all.isEmpty else { return [] }
        var strings: [UnsafeMutablePointer<CChar>?] = []
        defer { strings.forEach { free($0) } }
        func c(_ s: String) -> UnsafePointer<CChar>? {
            let p = strdup(s)
            strings.append(p)
            return UnsafePointer(p)
        }
        let given = all.map { CLCommandCandidate(title: c($0.title), path: c($0.path), keys: c($0.keys), id: c($0.action), enabled: $0.enabled) }
        var out = [Int32](repeating: 0, count: all.count)
        let n = Int(cl_command_rank(given, Int32(all.count), query, &out))
        return out.prefix(n).map(Int.init)
    }

    // MARK: The box

    private(set) static var box: CommandSearchBox?

    /// The box, over the window in front, with `query` typed in it.
    static func show(_ query: String = "", tries: Int = 0) {
        guard box == nil else { return }
        // Not under a sheet or a question: that's answered first. One on its
        // way out (Keyboard Shortcuts, which runs this from its list) is waited for.
        let front = NSApp.keyWindow
        guard NSApp.modalWindow == nil, front?.sheetParent == nil, front?.attachedSheet == nil, !Splash.shared.showing else {
            guard tries < 10 else { NSSound.beep(); return }
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.08) { MainActor.assumeIsolated { show(query, tries: tries + 1) } }
            return
        }
        // Read while that window is still in front: the menus say what it can do.
        refreshMenus()
        let b = CommandSearchBox(collect(NSApp.mainMenu), over: front ?? NSApp.mainWindow, query: query)
        b.closed = { chosen, parent in
            box = nil
            if let chosen { run(chosen, over: parent, hadWindow: b.hadWindow) }
        }
        box = b
        b.open()
    }

    /// Performs the entry's menu item, once its window is in front again and
    /// the menus have caught up with that (SwiftUI's do on a later pass).
    private static func run(_ e: Entry, over parent: NSWindow?, hadWindow: Bool, tries: Int = 0) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.05) {
            MainActor.assumeIsolated {
                if hadWindow && parent == nil { return }   // its window closed: nothing to act on
                refreshMenus()
                if parent == nil || parent?.isKeyWindow == true, let found = item(for: e, in: NSApp.mainMenu), found.enabled,
                   let menu = found.item.menu {
                    menu.performActionForItem(at: menu.index(of: found.item))
                } else if tries < 12 {
                    run(e, over: parent, hadWindow: hadWindow, tries: tries + 1)
                } else {
                    NSSound.beep()   // it can't run any more
                }
            }
        }
    }
}

// MARK: - What the box shows

@MainActor
final class CommandSearchModel: ObservableObject {
    let all: [CommandSearch.Entry]
    @Published var query: String { didSet { if query != oldValue { refilter() } } }
    @Published private(set) var shown: [Int] = []
    @Published private(set) var selected = 0
    /// The most rows the window has room for.
    var maxRows = 9
    var chose: (CommandSearch.Entry) -> Void = { _ in }
    var cancelled: () -> Void = {}
    var say: (String) -> Void = { _ in }

    init(_ all: [CommandSearch.Entry], query: String) {
        self.all = all
        self.query = query
        shown = CommandSearch.search(all, query)
    }

    var hasQuery: Bool { !query.trimmingCharacters(in: .whitespaces).isEmpty }
    var entry: CommandSearch.Entry? { shown.indices.contains(selected) ? all[shown[selected]] : nil }
    var visibleRows: Int { min(shown.count, maxRows) }
    var message: String {
        hasQuery ? "No commands match \u{201C}\(query)\u{201D}." : "Type part of a command\u{2019}s name, like tidy or truth table."
    }
    /// The chosen result for VoiceOver, the keyboard staying in the field.
    var spoken: String {
        guard let entry else { return message }
        return entry.spoken + ", \(selected + 1) of \(shown.count)"
    }

    private func refilter() {
        shown = CommandSearch.search(all, query)
        selected = 0
        say(spoken)
    }

    func select(_ k: Int) {
        guard !shown.isEmpty else { return }
        selected = max(0, min(shown.count - 1, k))
        say(spoken)
    }

    func choose(_ k: Int) {
        guard shown.indices.contains(k) else { return }
        if k != selected { selected = k }
        let e = all[shown[k]]
        guard e.enabled else { NSSound.beep(); say(spoken); return }   // greyed, as in its menu
        chose(e)
    }

    /// A key the box takes before the field; false leaves it to the field.
    func key(_ code: UInt16, shift: Bool) -> Bool {
        switch code {
        case 125: select(selected + 1)
        case 126: select(selected - 1)
        case 48: select(selected + (shift ? -1 : 1))
        case 121: select(selected + visibleRows)
        case 116: select(selected - visibleRows)
        case 36, 76: choose(selected)
        case 53: cancelled()
        default: return false
        }
        return true
    }
}

struct CommandSearchView: View {
    @ObservedObject var model: CommandSearchModel
    @ObservedObject private var prefs = Prefs.shared
    @State private var hover: Int?

    static let fieldHeight: CGFloat = 54, rowHeight: CGFloat = 38, footHeight: CGFloat = 32, pad: CGFloat = 8, messageHeight: CGFloat = 64
    static let radius: CGFloat = 16

    /// The dimmer text (a command's menus, the footer): ink at these, 4.5:1 or
    /// more on the box and on the chosen row, for every app colour, light and
    /// dark (--command-search-check works it out).
    static let secondary = 0.7, secondaryOnSelected = 0.85
    /// The canvas's own near-black (CLChrome.canvas), or near-white, over a
    /// blur of what's behind, as the Quit question's card is.
    static func paper(_ dark: Bool) -> Contrast.RGB { dark ? rgb(19, 21, 25) : rgb(250, 250, 252) }
    static let paperOpacity = 0.9
    static func ink(_ dark: Bool) -> Contrast.RGB { dark ? rgb(226, 230, 238) : rgb(30, 33, 40) }
    private static func rgb(_ r: Double, _ g: Double, _ b: Double) -> Contrast.RGB { (r / 255, g / 255, b / 255) }
    static func selection(_ dark: Bool) -> Double { dark ? 0.26 : 0.16 }

    static func height(rows: Int) -> CGFloat {
        fieldHeight + 1 + (rows == 0 ? messageHeight : CGFloat(rows) * rowHeight + 2 * pad) + 1 + footHeight
    }

    private var dark: Bool { prefs.dark }
    private var ink: Color { Contrast.color(Self.ink(dark)) }

    var body: some View {
        let accent = prefs.accentColor(dark: dark)
        VStack(spacing: 0) {
            HStack(spacing: 10) {
                Image(systemName: "magnifyingglass").font(.system(size: 16, weight: .medium)).foregroundStyle(accent)
                    .accessibilityHidden(true)
                TextField("", text: $model.query)
                    .textFieldStyle(.plain)
                    .font(.system(size: 18))
                    .foregroundStyle(ink)
                    // The prompt drawn here: the field shows its own as dark as what's typed.
                    .background(alignment: .leading) {
                        if model.query.isEmpty {
                            Text("Search commands").font(.system(size: 18)).foregroundStyle(ink.opacity(Self.secondary)).accessibilityHidden(true)
                        }
                    }
                    .accessibilityLabel("Search commands")
                    .accessibilityHint("Up and Down choose a command, Return runs it, Escape closes.")
            }
            .padding(.horizontal, 18)
            .frame(height: Self.fieldHeight)
            // The wire under the field: lit in the app colour, fading along it
            // (CommandSearchBox sends a pulse down it as the box opens).
            Rectangle().fill(LinearGradient(colors: [accent.opacity(0.7), ink.opacity(0.12)], startPoint: .leading, endPoint: .trailing)).frame(height: 1)
            Group {
            if model.shown.isEmpty {
                Text(model.message).font(.system(size: 13)).foregroundStyle(ink.opacity(Self.secondary))
                    .lineLimit(2).multilineTextAlignment(.center)
                    .padding(.horizontal, 20)
                    .frame(maxWidth: .infinity).frame(height: Self.messageHeight)
            } else {
                results(accent)
            }
            }
            // The list changes at once; only the card's edge glides to it.
            .transaction(value: model.visibleRows) { $0.animation = nil }
            .frame(minHeight: 0, maxHeight: .infinity, alignment: .top)
            .clipped()
            Rectangle().fill(ink.opacity(0.08)).frame(height: 1)
            HStack {
                Text("\u{2191}\u{2193} choose    \u{21A9} runs it    esc closes").accessibilityHidden(true)
                Spacer()
                Text(count)
            }
            .font(.system(size: 11.5)).foregroundStyle(ink.opacity(Self.secondary)).lineLimit(1)
            .padding(.horizontal, 18)
            .frame(height: Self.footHeight)
        }
        .background {
            ZStack {
                VisualEffectBlur()
                Contrast.color(Self.paper(dark)).opacity(Self.paperOpacity)
            }
        }
        .clipShape(RoundedRectangle(cornerRadius: Self.radius, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: Self.radius, style: .continuous).strokeBorder(LinearGradient(colors: dark ? [.white.opacity(0.24), .white.opacity(0.09)] : [.black.opacity(0.08), .black.opacity(0.16)],
                                                                                                                startPoint: .top, endPoint: .bottom)))
        .tint(accent)
        .environment(\.colorScheme, dark ? .dark : .light)
        .accessibilityElement(children: .contain)
        .accessibilityLabel("Search Commands")
    }

    private var count: String {
        guard let e = model.entry else { return "" }
        return e.enabled ? "\(model.shown.count) command\(model.shown.count == 1 ? "" : "s")" : "Not available right now"
    }

    private func results(_ accent: Color) -> some View {
        ScrollViewReader { proxy in
            ScrollView {
                VStack(spacing: 0) {
                    ForEach(Array(model.shown.enumerated()), id: \.element) { k, i in
                        row(model.all[i], k, accent).id(k)
                    }
                }
                .padding(.horizontal, Self.pad)
            }
            .padding(.vertical, Self.pad)
            .frame(height: CGFloat(model.visibleRows) * Self.rowHeight + 2 * Self.pad)
            .onChange(of: model.selected) { _, k in
                if Splash.reduceMotion { proxy.scrollTo(k) } else { withAnimation(.easeOut(duration: 0.12)) { proxy.scrollTo(k) } }
            }
            .onChange(of: model.query) { _, _ in proxy.scrollTo(0, anchor: .top) }
        }
        .accessibilityElement(children: .contain)
        .accessibilityLabel("Commands found")
    }

    private func row(_ e: CommandSearch.Entry, _ k: Int, _ accent: Color) -> some View {
        let on = k == model.selected
        return HStack(spacing: 0) {
            Text(e.checked ? "\u{2713}" : "").font(.system(size: 13)).frame(width: 22)
            Text(e.title).font(.system(size: 13.5)).layoutPriority(1)
            Text(e.path).font(.system(size: 11.5)).foregroundStyle(ink.opacity(on ? Self.secondaryOnSelected : Self.secondary))
                .padding(.leading, 12)
            Spacer(minLength: 12)
            HStack(spacing: 4) { ForEach(Array(e.caps.enumerated()), id: \.offset) { KeyCap(label: $0.element) } }
        }
        .lineLimit(1)
        .foregroundStyle(ink)
        .opacity(e.enabled ? 1 : 0.45)
        .padding(.leading, 6).padding(.trailing, 10)
        .frame(height: Self.rowHeight)
        .background {
            let shape = RoundedRectangle(cornerRadius: 9, style: .continuous)
            if on {
                shape.fill(LinearGradient(colors: [accent.opacity(Self.selection(dark)), accent.opacity(Self.selection(dark) * 0.55)], startPoint: .leading, endPoint: .trailing))
                    .overlay(shape.strokeBorder(accent.opacity(0.45)))
            } else if hover == k {
                shape.fill(ink.opacity(0.06))
            }
        }
        .contentShape(Rectangle())
        .onHover { h in hover = h ? k : (hover == k ? nil : hover) }
        .onTapGesture { model.choose(k) }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(e.spoken)
        .accessibilityAddTraits(on ? [.isButton, .isSelected] : .isButton)
        .accessibilityAction { model.choose(k) }
    }
}

/// The card in its window, which stays one size, with room round it for the
/// shadow: the card alone grows and shrinks with the results.
struct CommandSearchStage: View {
    @ObservedObject var model: CommandSearchModel
    let width: CGFloat
    /// Room round the card for its shadow.
    static let margin: CGFloat = 56

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: CommandSearchView.radius, style: .continuous)
        CommandSearchView(model: model)
            .frame(width: width, height: CommandSearchView.height(rows: model.visibleRows))
            // Only round the card: under it, it would darken the blur.
            .background {
                shape.fill(.black).shadow(color: .black.opacity(Prefs.shared.dark ? 0.55 : 0.28), radius: 20, y: 10)
                    .overlay(shape.fill(.black).blendMode(.destinationOut))
                    .compositingGroup()
            }
            .animation(Splash.reduceMotion ? nil : .easeOut(duration: 0.14), value: model.visibleRows)
            .padding(Self.margin)
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
    }
}

// MARK: - The box's window

/// A borderless panel that takes the keyboard but never becomes the main
/// window: the circuit's stays that.
final class CommandSearchPanel: NSPanel {
    var model: CommandSearchModel?
    override var canBecomeKey: Bool { true }
    override var canBecomeMain: Bool { false }

    override func sendEvent(_ e: NSEvent) {
        // Not while an input method is composing: the arrows and Return are its.
        if e.type == .keyDown, (firstResponder as? NSTextView)?.hasMarkedText() != true,
           e.modifierFlags.isDisjoint(with: [.command, .option]),
           model?.key(e.keyCode, shift: e.modifierFlags.contains(.shift)) == true { return }
        super.sendEvent(e)
    }

    /// The menus' shortcuts wait while it's up (⌘W would close the circuit's
    /// tab behind it): only the ones for editing text work, in the field.
    override func performKeyEquivalent(with e: NSEvent) -> Bool {
        // Its own shortcut (⌘K, or what it's been changed to) again: closed.
        // Not the key still held down from opening it.
        if let own = ShortcutStore.shared.combo(.searchCommands), own.isMenuShortcut, KeyCombo(event: e) == own {
            if !e.isARepeat { model?.cancelled() }
            return true
        }
        let f = e.modifierFlags.intersection([.command, .option, .control, .shift])
        guard f.contains(.command) else { return super.performKeyEquivalent(with: e) }
        if [123, 124, 125, 126, 51, 117].contains(e.keyCode), !f.contains(.option), !f.contains(.control) { return false }
        let key = e.charactersIgnoringModifiers?.lowercased() ?? ""
        let edits: [String: Selector] = ["a": #selector(NSText.selectAll(_:)), "c": #selector(NSText.copy(_:)), "v": #selector(NSText.paste(_:)),
                                         "x": #selector(NSText.cut(_:)), "z": Selector(("undo:"))]
        if f == .command, let s = edits[key] { _ = firstResponder?.tryToPerform(s, with: nil); return true }
        if f == [.command, .shift], key == "z" { _ = firstResponder?.tryToPerform(Selector(("redo:")), with: nil); return true }
        if f == .command, key == "w" || key == "." { model?.cancelled(); return true }
        if f == .command, key == "h" { return false }   // Hide CedarLogic
        return true
    }
}

@MainActor
final class CommandSearchBox {
    let model: CommandSearchModel
    let panel: CommandSearchPanel
    private(set) weak var parent: NSWindow?
    let hadWindow: Bool
    /// What was chosen (nil for none) and the window it was over.
    var closed: (CommandSearch.Entry?, NSWindow?) -> Void = { _, _ in }
    private var clicks: Any?
    private var observers: [NSObjectProtocol] = []
    private var isClosed = false
    /// What moves as it opens and closes: the card with its shadow, and the pulse.
    private let stage = NSView()
    private let wire = CALayer()
    private let cardWidth: CGFloat

    private static let width: CGFloat = 600, minWidth: CGFloat = 340, belowTop: CGFloat = 62, minRows = 3, mostRows = 9

    init(_ all: [CommandSearch.Entry], over parent: NSWindow?, query: String = "") {
        self.parent = parent
        hadWindow = parent != nil
        model = CommandSearchModel(all, query: query)
        let area = Self.area(parent)
        cardWidth = max(Self.minWidth, min(Self.width, area.width - 32)).rounded()
        let room = area.height - Self.belowTop - CommandSearchView.height(rows: 1) + CommandSearchView.rowHeight - 16
        model.maxRows = max(Self.minRows, min(Self.mostRows, Int(room / CommandSearchView.rowHeight)))
        panel = CommandSearchPanel(contentRect: .zero, styleMask: [.borderless], backing: .buffered, defer: false)
        panel.title = "Search Commands"
        panel.model = model
        panel.isOpaque = false
        panel.backgroundColor = .clear
        panel.hasShadow = false   // the card draws its own, which moves with it
        panel.isReleasedWhenClosed = false
        panel.hidesOnDeactivate = false
        panel.animationBehavior = .none
        panel.collectionBehavior = [.fullScreenAuxiliary, .moveToActiveSpace]
        panel.appearance = NSAppearance(named: Prefs.shared.dark ? .darkAqua : .aqua)
        // At the top of the window, in the middle, with room for the longest list.
        let m = CommandSearchStage.margin
        let size = NSSize(width: cardWidth + 2 * m, height: CommandSearchView.height(rows: model.maxRows) + 2 * m)
        panel.setFrame(NSRect(x: (area.midX - size.width / 2).rounded(), y: (area.maxY - Self.belowTop + m - size.height).rounded(),
                              width: size.width, height: size.height), display: false)
        let root = NSView(frame: NSRect(origin: .zero, size: size))
        root.wantsLayer = true
        stage.frame = root.bounds
        stage.wantsLayer = true
        let host = NSHostingView(rootView: CommandSearchStage(model: model, width: cardWidth))
        host.sizingOptions = []
        host.frame = stage.bounds
        stage.addSubview(host)
        root.addSubview(stage)
        panel.contentView = root
        model.cancelled = { [weak self] in self?.close() }
        model.chose = { [weak self] e in self?.close(running: e) }
        model.say = { announce($0) }
    }

    /// The window it's over, or the screen when there's none.
    private static func area(_ parent: NSWindow?) -> NSRect {
        parent?.frame ?? NSScreen.main?.visibleFrame ?? NSRect(x: 0, y: 0, width: 1280, height: 800)
    }

    /// The card in its window, and on the screen.
    private var cardInWindow: NSRect {
        let m = CommandSearchStage.margin, h = CommandSearchView.height(rows: model.visibleRows)
        return NSRect(x: m, y: panel.frame.height - m - h, width: cardWidth, height: h)
    }
    var cardFrame: NSRect { cardInWindow.offsetBy(dx: panel.frame.minX, dy: panel.frame.minY) }

    // MARK: Opening and closing

    /// Both are Core Animation's, which macOS draws apart from the app: work
    /// here (reading the menus, running the command) can't make them stutter.
    /// Neither is waited for: the keyboard is in the field from the first frame.
    static let openTime = 0.2, fadeInTime = 0.1, closeTime = 0.11, pulseTime = 0.42

    /// Smaller by `scale` about the card's top middle, and `up` points higher.
    private func small(_ scale: CGFloat, up: CGFloat) -> CATransform3D {
        let x = stage.bounds.midX, y = stage.bounds.height - CommandSearchStage.margin
        var t = CATransform3DMakeTranslation(x, y + up, 0)
        t = CATransform3DScale(t, scale, scale, 1)
        return CATransform3DTranslate(t, -x, -y, 0)
    }

    private func animateOpen() {
        guard let layer = stage.layer else { return }
        let fade = CABasicAnimation(keyPath: "opacity")
        fade.fromValue = 0
        fade.toValue = 1
        fade.duration = Self.fadeInTime
        fade.timingFunction = CAMediaTimingFunction(name: .easeOut)
        layer.add(fade, forKey: "fade")
        guard !Splash.reduceMotion else { return }
        let grow = CABasicAnimation(keyPath: "transform")
        grow.fromValue = small(0.965, up: 10)
        grow.toValue = CATransform3DIdentity
        grow.duration = Self.openTime
        grow.timingFunction = CAMediaTimingFunction(controlPoints: 0.2, 0.9, 0.3, 1)
        layer.add(grow, forKey: "grow")
        pulse(on: layer)
    }

    /// A signal down the wire under the field, once.
    private func pulse(on layer: CALayer) {
        let m = CommandSearchStage.margin, length: CGFloat = 170
        wire.frame = CGRect(x: m, y: stage.bounds.height - m - CommandSearchView.fieldHeight - 1.5, width: cardWidth, height: 2)
        wire.masksToBounds = true
        let spark = CAGradientLayer()
        let c = NSColor(Prefs.shared.accentColor(dark: Prefs.shared.dark))
        spark.colors = [c.withAlphaComponent(0).cgColor, c.cgColor, c.withAlphaComponent(0).cgColor]
        spark.locations = [0, 0.8, 1]
        spark.startPoint = CGPoint(x: 0, y: 0.5)
        spark.endPoint = CGPoint(x: 1, y: 0.5)
        spark.frame = CGRect(x: cardWidth, y: 0, width: length, height: 2)   // where it ends: past the edge, unseen
        wire.addSublayer(spark)
        layer.addSublayer(wire)
        let run = CABasicAnimation(keyPath: "position.x")
        run.fromValue = -length / 2
        run.toValue = cardWidth + length / 2
        run.duration = Self.pulseTime
        run.timingFunction = CAMediaTimingFunction(name: .easeOut)
        spark.add(run, forKey: "run")
    }

    private func animateClose(then done: @escaping @MainActor () -> Void) {
        guard let layer = stage.layer else { done(); return }
        // From wherever it is, if it's still opening.
        let now = layer.presentation()
        let fade = CABasicAnimation(keyPath: "opacity")
        fade.fromValue = now?.opacity ?? 1
        fade.toValue = 0
        let shrink = CABasicAnimation(keyPath: "transform")
        shrink.fromValue = now?.transform ?? CATransform3DIdentity
        shrink.toValue = small(0.98, up: 5)
        let both = CAAnimationGroup()
        both.animations = Splash.reduceMotion ? [fade] : [fade, shrink]
        both.duration = Self.closeTime
        both.timingFunction = CAMediaTimingFunction(name: .easeOut)
        both.fillMode = .forwards
        both.isRemovedOnCompletion = false
        CATransaction.begin()
        CATransaction.setCompletionBlock { MainActor.assumeIsolated { done() } }
        layer.removeAnimation(forKey: "fade")
        layer.removeAnimation(forKey: "grow")
        layer.add(both, forKey: "close")
        CATransaction.commit()
    }

    func open() {
        // Laid out first, so its first frame is the whole card.
        panel.contentView?.layoutSubtreeIfNeeded()
        parent?.addChildWindow(panel, ordered: .above)
        panel.makeKeyAndOrderFront(nil)
        focusField()
        animateOpen()
        // A click on the window behind closes it, and does nothing else.
        clicks = NSEvent.addLocalMonitorForEvents(matching: [.leftMouseDown, .rightMouseDown, .otherMouseDown]) { [weak self] e in
            guard let self else { return e }
            // The window behind, or the card's shadow over it.
            let outside = e.window === self.panel && !self.cardInWindow.contains(e.locationInWindow)
            guard outside || (self.parent != nil && e.window === self.parent) else { return e }
            self.close()
            return nil
        }
        let nc = NotificationCenter.default
        // Another window or another app: it goes, as a menu would, and that keeps the keyboard.
        observers.append(nc.addObserver(forName: NSWindow.didResignKeyNotification, object: panel, queue: nil) { [weak self] _ in
            MainActor.assumeIsolated { self?.close(leftFor: true) }
        })
        if let parent {
            observers.append(nc.addObserver(forName: NSWindow.willCloseNotification, object: parent, queue: nil) { [weak self] _ in
                MainActor.assumeIsolated { self?.close(leftFor: true) }
            })
        }
        DispatchQueue.main.async { [weak self] in
            guard let self, !self.isClosed else { return }
            self.focusField()
            announce(self.model.spoken)
        }
    }

    /// The keyboard in the field, the caret after anything already typed. By
    /// hand, once the panel is key, not left to when SwiftUI's own focus comes.
    @discardableResult
    func focusField() -> Bool {
        func field(_ v: NSView) -> NSTextField? {
            if let f = v as? NSTextField, f.isEditable { return f }
            for s in v.subviews { if let f = field(s) { return f } }
            return nil
        }
        panel.contentView?.layoutSubtreeIfNeeded()
        guard let root = panel.contentView, let f = field(root) else { return false }
        if f.currentEditor() == nil { panel.makeFirstResponder(f) }
        (panel.firstResponder as? NSTextView)?.moveToEndOfDocument(nil)
        return panel.firstResponder is NSTextView
    }

    func close(running e: CommandSearch.Entry? = nil, leftFor: Bool = false) {
        guard !isClosed else { return }
        isClosed = true
        if let clicks { NSEvent.removeMonitor(clicks) }
        observers.forEach { NotificationCenter.default.removeObserver($0) }
        observers = []
        parent?.removeChildWindow(panel)
        if !leftFor { parent?.makeKeyAndOrderFront(nil) }
        let p = panel
        p.ignoresMouseEvents = true   // on its way out
        animateClose { p.orderOut(nil) }
        closed(e, parent)
    }
}
