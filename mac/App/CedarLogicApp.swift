// CedarLogic for Mac: the native front end. The engine underneath is the same
// C++ the wx app runs.

import SwiftUI
import UniformTypeIdentifiers

@main
struct CedarLogicApp: App {
    @StateObject private var look = LookStore.shared
    @NSApplicationDelegateAdaptor(LaunchDelegate.self) private var launch

    init() {
        // CedarLogic has page tabs of its own; the Mac's window tabs (View >
        // Show Tab Bar, Window > Merge All Windows and the rest) only confuse.
        NSWindow.allowsAutomaticWindowTabbing = false
        // The Edit menu's Start Dictation and Emoji & Symbols are no use in a
        // circuit editor (MenuFixup takes out what's left).
        UserDefaults.standard.set(true, forKey: "NSDisabledDictationMenuItem")
        UserDefaults.standard.set(true, forKey: "NSDisabledCharacterPaletteMenuItem")
        loadGateLibrary()
        // Loading the library sets the drawing's defaults; now the user's.
        MainActor.assumeIsolated {
            Prefs.shared.applyWireDots()
            KeyMonitor.install()
            TabSwitcher.shared.install()
            MenuFixup.install()
            MenuRefresh.install()
            SessionCheck.runIfAsked()
            LaunchSelfTest.runIfAsked()
            RenderUI.runIfAsked()
            RenderActions.runIfAsked()
            RenderWindow.runIfAsked()
            RenderSidePanel.runIfAsked()
            CommandSearchCheck.runIfAsked()
            A11yCheck.runIfAsked()
            RenderPresenter.runIfAsked()
            RenderClassroom.runIfAsked()
            RenderIntro.runIfAsked()
            LabReport.runIfAsked()
            UndoCheck.runIfAsked()
            LeakCheck.runIfAsked()
            DispatchQueue.main.async { Updates.shared.start() }
            AppMessages.checkSoonIfTesting()
            // Recently Deleted: circuits deleted over 30 days ago go for good.
            DispatchQueue.global(qos: .utility).async { Library.removeRepeats(); RecentlyDeleted.sweep() }
        }
    }

    var body: some Scene {
        DocumentGroup(newDocument: { CircuitDocument() }) { file in
            CircuitWindow(document: file.document.core)
                .environmentObject(look)
        }
        .defaultSize(width: 1280, height: 800)
        .commands {
            NewOpenCommands()
            EditCommands()
            ViewCommands()
            SimulationCommands()
            FileCommands()
            HelpCommands()
            CommandGroup(replacing: .appInfo) {
                Button("About CedarLogic") { showAbout() }
                Button("Check for Updates…") { Updates.shared.checkNow() }
            }
            CommandGroup(replacing: .appTermination) {
                // Only Cmd-Q and this item ask: an update's relaunch or the
                // Mac shutting down quit straight away.
                Button("Quit CedarLogic") { QuitConfirm.ask() }
                    .keyboardShortcut("q", modifiers: .command)
            }
            CommandGroup(replacing: .appSettings) {
                Button("Settings…") { PrefsWindow.shared.show() }
                    .keyboardShortcut(",", modifiers: .command)
            }
        }

        Window("Welcome to CedarLogic", id: "welcome") {
            WelcomeView()
        }
        .windowResizability(.contentSize)
        .windowStyle(.hiddenTitleBar)
        .defaultPosition(.center)

        Window("What's New in CedarLogic", id: "whatsnew") {
            WhatsNewView()
        }
        .windowResizability(.contentSize)
        .windowStyle(.hiddenTitleBar)
        .defaultPosition(.center)

        Window("Your Circuits", id: "library") {
            LibraryView()
        }
        .windowResizability(.contentMinSize)
        .defaultSize(width: 600, height: 540)
        .defaultPosition(.center)

        Window("Classroom", id: "classroom") {
            ClassroomView()
        }
        .windowResizability(.contentMinSize)
        .defaultSize(width: 960, height: 680)
        .defaultPosition(.center)

        Window("CedarLogic Help", id: "help") {
            HelpView()
        }
        .defaultSize(width: 1000, height: 700)
        .defaultPosition(.center)

        Window("Send Feedback", id: "feedback") {
            FeedbackView()
        }
        .windowStyle(.hiddenTitleBar)
        .windowResizability(.contentSize)
        .defaultPosition(.center)

        Window("New from Template", id: "templates") {
            TemplatePicker()
        }
        .windowResizability(.contentMinSize)
        .defaultSize(width: 940, height: 620)
        .defaultPosition(.center)

        Window("Version History", id: "versions") {
            VersionHistoryView()
        }
        .windowResizability(.contentMinSize)
        .defaultSize(width: 940, height: 620)
        .defaultPosition(.center)

        // Settings is an AppKit window of its own (PrefsWindow): its page
        // switch is the wx one, which SwiftUI's settings window can't do.
    }
}

/// What happens at launch: the wx app reopens the circuit you had last, so
/// this does too -- no Open panel, no empty "Untitled" on top of it. With
/// nothing to reopen, a new circuit.
final class LaunchDelegate: NSObject, NSApplicationDelegate {
    /// The welcome or What's New this launch owes (Greeting.due), decided
    /// before the last session's windows come back.
    private var greetingDue: String?

    override init() {
        super.init()
        // Without this, a document app shows an Open panel at launch.
        UserDefaults.standard.register(defaults: ["NSShowAppCentricOpenPanelInsteadOfUntitledFile": false])
    }

    func applicationShouldOpenUntitledFile(_ sender: NSApplication) -> Bool { false }

    /// The launch screen goes up before any window, so they can wait for it.
    func applicationWillFinishLaunching(_ notification: Notification) {
        greetingDue = MainActor.assumeIsolated { Greeting.due }
        CrashReports.start()
        // cedarlogic://open links (ShareLink.swift).
        MainActor.assumeIsolated { ShareLink.install() }
        Splash.shared.showIfLaunching()
        // Crash reports and usage stats, asked once (Privacy.swift): for
        // anyone past the welcome who hasn't been, as a sheet over the
        // circuit once it has the keys (after What's New, before Show Me Around).
        MainActor.assumeIsolated { PrivacyConsent.askWhenReady() }
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        // A welcome or What's New the last session left open, restored with
        // it: only the one owed now stays (Greeting).
        let due = greetingDue
        MainActor.assumeIsolated { Greeting.closeRestored(keeping: due) }
        // CL_MENU_DUMP=<file>: as a menu opens (MenuFixup runs then), write the
        // titles in the File, Edit, View and Window menus to <file> and quit.
        if let out = ProcessInfo.processInfo.environment["CL_MENU_DUMP"] {
            DispatchQueue.main.asyncAfter(deadline: .now() + 4) {
                NotificationCenter.default.post(name: NSMenu.didBeginTrackingNotification, object: nil)
                var text = ""
                for item in NSApp.mainMenu?.items ?? [] where ["File", "Edit", "View", "Window"].contains(item.submenu?.title ?? "") {
                    text += "\(item.submenu?.title ?? ""): " + (item.submenu?.items.map { $0.isSeparatorItem ? "-" : $0.title }.joined(separator: " | ") ?? "") + "\n"
                }
                try? text.write(toFile: out, atomically: true, encoding: .utf8)
                exit(0)
            }
        }
        DevSnapshot.runIfAsked()
        LaunchFocusCheck.startIfAsked()
        CommandSearchCheck.startIfAsked()
        BarTest.start()
        FeedbackModel.selfTestIfAsked()
        // Sync starts once the first window is up (SYNC.md 4.3), never in the
        // test and picture modes.
        let env = ProcessInfo.processInfo.environment
        if !BarTest.on, env["CL_SNAPSHOT"] == nil, env["CL_MENU_DUMP"] == nil {
            DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) { MainActor.assumeIsolated { SyncCenter.shared.start() } }
            // Classroom (behind its flag) polls the classes this Mac teaches or is in.
            DispatchQueue.main.asyncAfter(deadline: .now() + 3) { MainActor.assumeIsolated { ClassroomCenter.shared.start() } }
            // Usage stats, if they're on: counted from here, sent in the background (UsageStats.swift).
            DispatchQueue.main.asyncAfter(deadline: .now() + 4) { MainActor.assumeIsolated { UsageStats.shared.start() } }
        }
        // Once anything macOS was asked to open (a file double-clicked in
        // Finder) has arrived: the circuit you were last in (LastCircuit), as
        // the wx app reopens the one you had; else the most recent; else a
        // new one. It opens hidden behind the launch screen, which plays only
        // after it's open and drawn, so the loading can't stutter its
        // animation.
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.05) {
            let dc = NSDocumentController.shared
            let launched = { Self.afterFirstDraw { Splash.shared.begin() } }
            guard dc.documents.isEmpty, !CommandLine.arguments.contains("--render-ui") else { launched(); return }
            // A link that launched the app brings its own circuit.
            if MainActor.assumeIsolated({ ShareLink.handedOver }) { launched(); return }
            // The toolbar test works on a new circuit, never one of yours.
            if BarTest.on && ProcessInfo.processInfo.environment["CL_BAR_WATCH"] == nil { Self.newHidden(); launched(); return }
            if let last = Self.circuitToReopen(remembered: LastCircuit.url, recents: dc.recentDocumentURLs) {
                dc.openDocument(withContentsOf: last, display: false) { doc, _, error in
                    if let doc { Self.showHidden(doc) } else { Self.newHidden() }
                    launched()
                }
            } else {
                Self.newHidden()
                launched()
            }
        }
    }

    /// The circuit a launch reopens: the one you were last in, else the most
    /// recent one still there (`--launch-selftest` checks the choice).
    static func circuitToReopen(remembered: URL?, recents: [URL]) -> URL? {
        ((remembered.map { [$0] } ?? []) + recents).first { FileManager.default.fileExists(atPath: $0.path) }
    }

    /// A document's window, made and hidden before it's ever ordered in:
    /// it waits behind the launch screen without a single frame showing.
    @MainActor private static func showHidden(_ doc: NSDocument) {
        if doc.windowControllers.isEmpty { doc.makeWindowControllers() }
        for wc in doc.windowControllers {
            if let w = wc.window { Splash.shared.holdEarly(w, from: "launch") }
        }
        doc.showWindows()
    }

    @MainActor private static func newHidden() {
        if let doc = try? NSDocumentController.shared.openUntitledDocumentAndDisplay(false) { showHidden(doc) }
        else { NSDocumentController.shared.newDocument(nil) }
    }

    /// After the windows that just opened have laid out, drawn once and
    /// settled (their title bars, first status), so the launch screen plays
    /// on a main thread with nothing else to do.
    @MainActor private static func afterFirstDraw(_ then: @escaping @MainActor () -> Void) {
        DispatchQueue.main.async {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.14) { then() }
        }
    }

    /// With sync on, quitting first sends what's changed (at most 5 s; Sync.swift).
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        MainActor.assumeIsolated { SyncCenter.shared.terminate() }
    }

    /// Clicking the Dock icon with no window open: the same.
    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        if !flag && NSDocumentController.shared.documents.isEmpty { NSDocumentController.shared.newDocument(nil) }
        return false
    }
}

/// `CL_SNAPSHOT=<dir>`: the circuit window draws itself to PNGs (as it
/// opens, then split, then with the second side active) -- a look at the
/// window without screen capture, for development.
@MainActor
enum DevSnapshot {
    static func runIfAsked() {
        guard let dir = ProcessInfo.processInfo.environment["CL_SNAPSHOT"] else { return }
        let url = URL(fileURLWithPath: dir, isDirectory: true)
        // CL_SNAPSHOT_OPEN=<window id>: open that window and draw it instead.
        if let id = ProcessInfo.processInfo.environment["CL_SNAPSHOT_OPEN"] {
            try? FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
            DispatchQueue.main.asyncAfter(deadline: .now() + 2.0) { CanvasController.front?.openWindow?(id) }
            DispatchQueue.main.asyncAfter(deadline: .now() + 4.0) {
                for (i, w) in NSApp.windows.enumerated() where w.isVisible && CanvasController.front?.view?.window !== w {
                    guard let v = w.contentView?.superview, let rep = v.bitmapImageRepForCachingDisplay(in: v.bounds) else { continue }
                    v.cacheDisplay(in: v.bounds, to: rep)
                    try? rep.representation(using: .png, properties: [:])?.write(to: url.appendingPathComponent("\(id)-\(i).png"))
                }
                exit(0)
            }
            return
        }
        try? FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        func shot(_ name: String) {
            guard let w = NSApp.windows.first(where: { $0.isVisible && $0.frame.width > 400 && $0.title != "Welcome" }),
                  let v = w.contentView?.superview else { return }
            guard let rep = v.bitmapImageRepForCachingDisplay(in: v.bounds) else { return }
            v.cacheDisplay(in: v.bounds, to: rep)
            try? rep.representation(using: .png, properties: [:])?.write(to: url.appendingPathComponent(name + ".png"))
        }
        func frames(_ label: String) {
            guard let w = NSApp.windows.first(where: { $0.isVisible && $0.frame.width > 400 }) else { return }
            func walk(_ v: NSView) {
                if let c = v as? CircuitCanvasNSView {
                    print(label, "canvas page \(c.page) frame-in-window \(c.convert(c.bounds, to: nil)) visible \(c.visibleRect)")
                }
                v.subviews.forEach(walk)
            }
            if let root = w.contentView { walk(root) }
        }
        setvbuf(stdout, nil, _IONBF, 0)
        let steps: [(Double, () -> Void)] = [
            (2.5, { shot("1-open") }),
            (2.6, { CanvasController.front?.perform(.splitView) }),
            (3.4, {
                frames("split")
                // A gate on the second side, where its view's middle is.
                if let side = CanvasController.front?.partner { side.addGateFloating("AA_AND2", at: side.view?.visibleCenter) }
            }),
            (3.5, { CanvasController.front?.partner?.view.map { v in
                if let d = v.document { _ = d.press(page: v.page, at: v.visibleCenter, modifiers: [], unitsPerPoint: v.unitsPerPoint); d.release(at: v.visibleCenter) }
                CanvasController.front?.partner?.edited()
            } }),
            (3.6, { shot("2-split") }),
            (3.7, { CanvasController.front?.perform(.newTab) }),
            (4.6, { shot("3-newtab") }),
            (4.7, { CanvasController.front?.perform(.splitView) }),
            (5.6, { shot("4-closed"); exit(0) }),
        ]
        for (t, f) in steps { DispatchQueue.main.asyncAfter(deadline: .now() + t) { f() } }
    }
}

/// The standard About panel, plus which build this is: the Native app and the
/// wx app can both be installed, and several builds of either.
/// The project's address, for questions (About). Send Feedback stays the
/// way to report a problem.
let contactEmail = "cedarlogic@proton.me"

/// About's credits: where CedarLogic came from, its licence and build, and
/// a quiet line with the project's address (a link that starts a new mail).
func aboutCredits() -> NSAttributedString {
    let info = Bundle.main.infoDictionary ?? [:]
    let commit = info["CLCommit"] as? String ?? "unknown"
    let small = NSFont.systemFont(ofSize: NSFont.smallSystemFontSize)
    let center = NSMutableParagraphStyle()
    center.alignment = .center
    let base: [NSAttributedString.Key: Any] = [.font: small, .foregroundColor: NSColor.secondaryLabelColor, .paragraphStyle: center]
    let credits = NSMutableAttributedString(
        string: "CedarLogic began at Cedarville University and was modernized and brought to the Mac by Kieran Klukas. This version was rebuilt and extended with Claude.\nFree software under the GPL-3.0 · build \(commit)\nQuestions? ",
        attributes: base)
    var link = base
    link[.link] = URL(string: "mailto:\(contactEmail)")
    credits.append(NSAttributedString(string: contactEmail, attributes: link))
    return credits
}

private func showAbout() {
    NSApp.orderFrontStandardAboutPanel(options: [.credits: aboutCredits()])
    NSApp.activate()
}

/// The gate library ships in the app's Resources. `swift`-style dev builds
/// without a bundle fall back to the copy in the repo.
private func loadGateLibrary() {
    var candidates: [String] = []
    if let bundled = Bundle.main.path(forResource: "cl_gatedefs", ofType: "xml") { candidates.append(bundled) }
    let repo = URL(fileURLWithPath: #filePath).deletingLastPathComponent()
        .deletingLastPathComponent().deletingLastPathComponent()
        .appendingPathComponent("res/cl_gatedefs.xml").path
    candidates.append(repo)
    for path in candidates where FileManager.default.fileExists(atPath: path) {
        if cl_library_load(path) { return }
    }
    NSLog("CedarLogic: the gate library couldn't be loaded")
}

/// The File items. Open is Your Circuits and Import
/// opens a file, as in the wx app: the keys are answered by KeyMonitor and
/// the Mac's own Open item is relabelled to match (MenuFixup) -- replacing
/// that group outright upsets SwiftUI's document handling.
struct NewOpenCommands: Commands {
    @FocusedObject private var canvas: CanvasController?
    @ObservedObject private var keys = ShortcutStore.shared
    @Environment(\.openWindow) private var openWindow

    var body: some Commands {
        let _ = { AppActions.openWindow = openWindow }()
        CommandGroup(after: .newItem) {
            Button("Your Circuits…") { openWindow(id: "library") }
            // Your Circuits, open at its Recently Deleted (Actions.swift).
            Button("Recently Deleted…") { ActionID.recentlyDeleted.run(canvas) }
            Button("New from Template…") { openWindow(id: "templates") }
            Button("Open the Practice Circuit") { Templates.openPractice() }
            Button("Save as Template…") { if let canvas { Templates.saveCurrent(from: canvas) } }
                .disabled(canvas == nil)
            if ClassroomFlag.on {
                Menu("Classroom") {
                    Button("Classroom…") { openWindow(id: "classroom") }
                    Button("Create Classroom…") { ActionID.createClassroom.run(canvas) }
                    Button("Join a Class…") { ActionID.joinClass.run(canvas) }
                    Button("I Have a Teacher Key…") { ActionID.teacherKey.run(canvas) }
                    Divider()
                    Button("Hand In") { ClassroomCenter.shared.handInFront() }
                        .disabled(canvas == nil)
                    ProjectorMenuItem()
                }
            }
            Divider()
            Button("New Tab") { canvas?.perform(.newTab) }
                .keyboardShortcut(keys.menu(.newTab))
                .disabled(canvas == nil)
            Button("Close Tab") { canvas?.perform(.closeTab) }
                .disabled(canvas == nil)
            Button("Reopen Closed Tab") { canvas?.perform(.reopenTab) }
                .keyboardShortcut(keys.menu(.reopenTab))
                .disabled(canvas == nil)
            Button("Split View") { canvas?.perform(.splitView) }
                .keyboardShortcut(keys.menu(.splitView))
                .disabled(canvas == nil)
            Button("Close Split") { canvas?.perform(.closeSplit) }
                .keyboardShortcut(keys.menu(.closeSplit))
                .disabled(canvas == nil)
            Button("Switch Pane") { canvas?.perform(.switchPane) }
                .keyboardShortcut(keys.menu(.switchPane))
                .disabled(canvas == nil)
            // Which pages' TO/FROM links connect (docs/PAGE-LINKS.md); a
            // tab's right-click menu connects pages one by one.
            Divider()
            Button("Connect All Pages") { canvas?.connectAllPages() }
                .disabled(!(canvas?.canConnectAllPages ?? false))
            Button("Disconnect All Pages") { canvas?.disconnectAllPages() }
                .disabled(!(canvas?.canDisconnectAllPages ?? false))
        }
    }
}

/// The circuit you were last working in: the last saved circuit whose window
/// was in front. Launching reopens it (window restoration is off for
/// circuit windows, so it's this, not whatever macOS kept).
@MainActor
enum LastCircuit {
    private static let key = "cl.lastCircuit"
    static var url: URL? {
        UserDefaults.standard.string(forKey: key).map { URL(fileURLWithPath: $0) }
    }
    static func note(_ window: NSWindow?) {
        guard let window, let url = NSDocumentController.shared.document(for: window)?.fileURL else { return }
        // Not a scratch copy (an old version opened to look at, say).
        let temp = FileManager.default.temporaryDirectory.standardizedFileURL.path
        guard !url.standardizedFileURL.path.hasPrefix(temp), !url.path.contains("/.Trash/") else { return }
        UserDefaults.standard.set(url.path, forKey: key)
    }
}

/// Things the key monitor needs from SwiftUI.
@MainActor
enum AppActions {
    static var openWindow: OpenWindowAction?
    static func openLibrary() { openWindow?(id: "library") }
    static func openHelp() { openWindow?(id: "help") }
    /// Help > Learn Logic Online…: the website's lessons, in the browser.
    static let learnOnlineURL = URL(string: "https://cedarlogic.netlify.app/learn/")!
    static func openLearnOnline() { NSWorkspace.shared.open(learnOnlineURL) }
    /// Help > Release Notes: this version's notes on the website's What's New page
    /// (cedarlogic.netlify.app/whats-new/#v4.1.1), or the page itself (cl_release_notes_link).
    static var releaseNotesURL: URL {
        let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? ""
        guard let p = cl_release_notes_link(version) else { return URL(string: "https://cedarlogic.netlify.app/whats-new/")! }
        defer { free(p) }
        return URL(string: String(cString: p)) ?? URL(string: "https://cedarlogic.netlify.app/whats-new/")!
    }
    static func openReleaseNotes() { NSWorkspace.shared.open(releaseNotesURL) }
}

/// Which app opens a .cdl file double-clicked in Finder. The classic
/// CedarLogic claims them too, and the Mac lets only one win.
@MainActor
enum CDLHandler {
    private static var types: [UTType] {
        [UTType("edu.cedarville.cedarlogic.circuit"), UTType(filenameExtension: "cdl")].compactMap { $0 }
    }
    private static var current: URL? { types.lazy.compactMap { NSWorkspace.shared.urlForApplication(toOpen: $0) }.first }
    static var isUs: Bool { current?.standardizedFileURL == Bundle.main.bundleURL.standardizedFileURL }
    static var currentName: String {
        guard let url = current else { return "no app" }
        return FileManager.default.displayName(atPath: url.path).replacingOccurrences(of: ".app", with: "")
    }
    static func makeUs() async {
        for t in types { try? await NSWorkspace.shared.setDefaultApplication(at: Bundle.main.bundleURL, toOpen: t) }
    }
}

/// Shows CedarLogic's keys on the Mac's own File items as a
/// menu opens: Open… (⌘O) is Your Circuits, Import File… (⇧⌘O) a .cdl file,
/// and Close Tab carries ⌘W while the window's Close moves off it.
@MainActor
enum MenuFixup {
    private static var observer: NSObjectProtocol?

    private static var editWatch: [NSObjectProtocol] = []
    private static var tidying = false

    static func install() {
        guard observer == nil else { return }
        // The Mac adds Writing Tools and AutoFill to the Edit menu as it opens,
        // after any tidying done before; so take them out as they arrive.
        for name in [NSMenu.didAddItemNotification, NSMenu.didChangeItemNotification] {
            editWatch.append(NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { note in
                MainActor.assumeIsolated {
                    guard !tidying, let menu = note.object as? NSMenu, menu.title == "Edit" else { return }
                    tidying = true
                    tidyEdit()
                    tidying = false
                }
            })
        }
        observer = NotificationCenter.default.addObserver(forName: NSMenu.didBeginTrackingNotification, object: nil, queue: .main) { _ in
            MainActor.assumeIsolated { apply() }
        }
    }

    /// Only what differs is set: this runs on every refresh (MenuRefresh),
    /// and each change redraws the menu bar.
    private static func set(_ item: NSMenuItem, _ c: KeyCombo?) {
        guard let c else { if !item.keyEquivalent.isEmpty { item.keyEquivalent = "" }; return }
        let key = c.key == "tab" ? "\t" : c.key
        if item.keyEquivalent != key { item.keyEquivalent = key }
        var m: NSEvent.ModifierFlags = []
        if c.mods & KeyCombo.shift != 0 { m.insert(.shift) }
        if c.mods & KeyCombo.option != 0 { m.insert(.option) }
        if c.mods & KeyCombo.control != 0 { m.insert(.control) }
        if c.mods & KeyCombo.command != 0 { m.insert(.command) }
        if item.keyEquivalentModifierMask != m { item.keyEquivalentModifierMask = m }
    }

    private static func retitle(_ item: NSMenuItem, _ title: String) {
        if item.title != title { item.title = title }
    }

    /// What the Mac adds to the Edit menu that a circuit editor has no use for,
    /// and the separators left round the gaps.
    private static func tidyEdit() {
        guard let edit = NSApp.mainMenu?.items.first(where: { $0.submenu?.title == "Edit" })?.submenu else { return }
        // Hidden, not taken out: taking items out while the menu was
        // updating for a key press lost that key (the first ⌘A or ⌘N after
        // launch did nothing), and doing it later made the menu flicker as
        // the Mac put them back.
        let unwanted = ["Writing Tools", "AutoFill", "Start Dictation", "Emoji & Symbols"]
        for item in edit.items where !item.isHidden && (unwanted.contains(where: { item.title.hasPrefix($0) })
            || item.action == NSSelectorFromString("startDictation:")
            || item.action == NSSelectorFromString("orderFrontCharacterPalette:")) {
            item.isHidden = true
        }
        // Separators: none twice in a row, none at the end.
        var lastShownIsSeparator = true
        var lastSeparator: NSMenuItem?
        for item in edit.items {
            if item.isSeparatorItem {
                let hide = lastShownIsSeparator
                if item.isHidden != hide { item.isHidden = hide }
                if !hide { lastShownIsSeparator = true; lastSeparator = item }
            } else if !item.isHidden {
                lastShownIsSeparator = false
            }
        }
        if lastShownIsSeparator, let sep = lastSeparator, !sep.isHidden { sep.isHidden = true }
    }

    static func apply() {
        tidyEdit()
        guard let file = NSApp.mainMenu?.items.first(where: { $0.submenu?.title == "File" })?.submenu else { return }
        let keys = ShortcutStore.shared
        for item in file.items {
            if item.action == #selector(NSDocumentController.openDocument(_:)) {
                retitle(item, "Import File…")
                set(item, keys.combo(.importFile))
            } else if item.title == "Your Circuits…" || item.title == "Open…" && item.action != #selector(NSDocumentController.openDocument(_:)) {
                retitle(item, "Open…")
                set(item, keys.combo(.openLibrary))
            } else if item.title == "Close Tab" {
                set(item, keys.combo(.closeTab))
            } else if item.action == NSSelectorFromString("duplicateDocument:") {
                // Not Edit > Duplicate (the selected parts): a copy of the whole circuit.
                retitle(item, "Duplicate Circuit")
            } else if item.action == #selector(NSWindow.performClose(_:)) {
                retitle(item, "Close Circuit")
                set(item, KeyCombo(key: "w", mods: KeyCombo.command | KeyCombo.shift))
            }
        }
    }
}

/// SwiftUI fills in each menu of the menu bar -- which items are enabled,
/// what they act on -- only as that menu opens (its NSMenuDelegate's
/// menuNeedsUpdate). In between, the items stay as they were made: at
/// launch, before any circuit window was in front, so every circuit command
/// disabled. A disabled item has no action left, and AppKit matches key
/// equivalents against the items as they are: after launch ⌘E (Export as
/// Image…) did nothing and File > Export as Image… read off, and an item
/// an edit enables (Undo) stayed disabled, until a menu was opened. (PR #7's
/// fix had SwiftUI look at the front window again; it did -- the commands
/// saw the circuit -- but that never reached the items.)
///
/// So the menus are brought up to date as they would be by opening them:
/// whenever a window comes in front or goes, and before each ⌘/⌃ key
/// (KeyMonitor), which only costs anything when something has changed.
@MainActor
enum MenuRefresh {
    private static var observers: [NSObjectProtocol] = []
    private static var pending = false

    static func install() {
        guard observers.isEmpty else { return }
        for name in [NSWindow.didBecomeKeyNotification, NSWindow.didResignKeyNotification] {
            observers.append(NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { _ in
                MainActor.assumeIsolated { soon() }
            })
        }
    }

    /// Every menu of the menu bar, filled in from what the commands say now.
    static func now() {
        guard let main = NSApp.mainMenu else { return }
        for item in main.items {
            if let menu = item.submenu { menu.delegate?.menuNeedsUpdate?(menu) }
        }
        // Filling them in can bring back the Mac's own titles and keys.
        MenuFixup.apply()
    }

    /// Once SwiftUI has caught up with what just changed (which window is in
    /// front): its focused values update on its next pass, not inside the
    /// notification.
    static func soon() {
        guard !pending else { return }
        pending = true
        DispatchQueue.main.async {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.05) {
                MainActor.assumeIsolated {
                    pending = false
                    now()
                }
            }
        }
    }
}

struct ViewCommands: Commands {
    @FocusedObject private var canvas: CanvasController?
    @ObservedObject private var ink = InkSettings.shared
    @AppStorage("cl.showGrid") private var showGrid = true
    @AppStorage("cl.wireDots") private var wireDots = true
    @AppStorage("cl.lastDark") private var dark = false
    @AppStorage("cl.projector") private var projector = false
    @AppStorage("paletteCategory") private var paletteCategory = 0
    @ObservedObject private var prefs = Prefs.shared
    @ObservedObject private var keys = ShortcutStore.shared

    var body: some Commands {
        CommandGroup(after: .toolbar) {
            Button("Zoom In") { canvas?.zoomIn() }
                .keyboardShortcut(keys.menu(.zoomIn))
                .disabled(canvas == nil)
            Button("Zoom Out") { canvas?.zoomOut() }
                .keyboardShortcut(keys.menu(.zoomOut))
                .disabled(canvas == nil)
            Button("Zoom to Fit") { canvas?.zoomToFit() }
                .keyboardShortcut(keys.menu(.zoomFit))
                .disabled(canvas == nil)
            Button("Actual Size") { canvas?.zoomActual() }
                .keyboardShortcut(keys.menu(.zoomActual))
                .disabled(canvas == nil)
            Divider()
            Button("Focus Mode") { canvas?.perform(.focusMode) }
                .keyboardShortcut(keys.menu(.focusMode))
                .disabled(canvas == nil)
            // The Actions rail (Actions.swift): open or fold it.
            Button(canvas?.actionsRailShown == true ? "Hide Actions" : "Show Actions") { canvas?.perform(.toggleActions) }
                .keyboardShortcut(keys.menu(.toggleActions))
                .disabled(canvas == nil)
            // The palette's sort, its categories' order and its side (CLSidePanel.swift).
            Menu("Side Panel") { SidePanelOptions.items(prefs: prefs, category: paletteCategory) }
            Toggle("Display Gridlines", isOn: Binding(get: { showGrid }, set: { Prefs.shared.showGrid = $0 }))
            Toggle("Display Wire Connection Points", isOn: Binding(get: { wireDots }, set: { Prefs.shared.wireDotsAtBends = $0 }))
            Toggle("Dark Mode", isOn: Binding(get: { dark }, set: { Prefs.shared.dark = $0 }))
                .keyboardShortcut(keys.menu(.darkMode))
            Divider()
            Button("Truth Table…") { canvas?.makeTruthTable() }
                .keyboardShortcut(keys.menu(.truthTable))
                .disabled(canvas == nil)
            Button("Check My Circuit…") { canvas?.perform(.checkCircuit) }
                .keyboardShortcut(keys.menu(.checkCircuit))
                .disabled(canvas == nil)
            Button(canvas?.simView == true ? "Leave Simulation View" : "Simulation View") { canvas?.simView.toggle() }
                .keyboardShortcut(keys.menu(.simView))
                .disabled(canvas == nil)
            // Simulation View drawn big and bright, for a projector (this Mac only).
            Toggle("Projector Mode", isOn: Binding(get: { projector }, set: { Prefs.shared.projector = $0 }))
            Divider()
            Button(canvas?.showScope == true ? "Hide Oscilloscope" : "Show Oscilloscope") { canvas?.showScope.toggle() }
                .keyboardShortcut(keys.menu(.scope))
                .disabled(canvas == nil)
            Divider()
            // Drawing on the circuit and the notes (Drawing.swift, Notes.swift).
            let _ = canvas?.inkVersion
            Button(canvas?.drawing == true ? "Done Drawing" : "Draw on the Circuit") { canvas?.perform(.draw) }
                .keyboardShortcut(keys.menu(.draw))
                .disabled(canvas == nil)
            Menu("Drawing") {
                ForEach(InkTool.allCases, id: \.self) { t in
                    Button("\(t.name) (\(t.key))") {
                        InkSettings.shared.tool = t
                        if canvas?.drawing != true { canvas?.drawing = true }
                    }
                }
                Divider()
                // The line's width (1, 2, 3 while drawing).
                ForEach(0..<3, id: \.self) { i in
                    Toggle("\(InkSettings.widthNames[i]) Line (\(i + 1))", isOn: Binding(
                        get: { ink.widthIndex == i },
                        set: { if $0 { ink.setWidthIndex(i) } }))
                }
                .disabled(ink.tool == .eraser)
                Divider()
                Button("Clear Drawing on This Page") { canvas?.routed.clearDrawing() }
                    .disabled(canvas?.routed.pageHasInk != true || canvas?.routed.pageIsInkReadOnly == true)
            }
            .disabled(canvas == nil)
            Button(canvas?.drawingShown == false ? "Show Drawing" : "Hide Drawing") { canvas?.perform(.showDrawing) }
                .keyboardShortcut(keys.menu(.showDrawing))
                .disabled(canvas == nil)
            Button(canvas?.sheetHost.showNotes == true ? "Hide Notes" : "Show Notes") { canvas?.perform(.notes) }
                .keyboardShortcut(keys.menu(.notes))
                .disabled(canvas == nil)
            Divider()
            PresentMenu(canvas: canvas)
            Divider()
            // If clicks ever stop editing: everything back to plain editing.
            Button("Make This Window Editable") { canvas?.makeEditable() }
                .disabled(canvas == nil)
        }
    }
}

struct SimulationCommands: Commands {
    @FocusedObject private var canvas: CanvasController?
    @ObservedObject private var keys = ShortcutStore.shared

    var body: some Commands {
        CommandMenu("Simulation") {
            Button(canvas?.simView == true ? "Leave Simulation View" : "Simulation View") { canvas?.simView.toggle() }
                .disabled(canvas == nil)
            Button(canvas?.isRunning == false ? "Resume" : "Pause") { canvas?.toggleRunning() }
                .disabled(canvas == nil)
            Button("Step") { canvas?.stepOnce() }
                .keyboardShortcut(keys.menu(.step))
                .disabled(canvas == nil)
            Button("Step Clock") { canvas?.perform(.stepClock) }
                .keyboardShortcut(keys.menu(.stepClock))
                .help("\(keys.combo(.stepClock).map { $0.label + ": " } ?? "")each clock set to \u{201C}Only on Step Clock\u{201D} makes one full cycle")
                .disabled(canvas?.routed.hasManualClock != true)
            Divider()
            // Outside Simulation View, Predict goes into it with the lights covered (as the Actions rail's does).
            Button(canvas?.predict.on == true ? "Stop Predicting" : "Predict, Then Reveal") { ActionID.predict.run(canvas) }
                .disabled(!ActionID.predict.enabled(canvas))
            Button(canvas?.predict.revealed == true ? "Cover the Lights Again" : "Reveal") { ActionID.reveal.run(canvas) }
                .disabled(!ActionID.reveal.enabled(canvas))
            Divider()
            Button("Truth Table…") { canvas?.makeTruthTable() }
                .help("T: every combination of the page's switches (or the selected ones) and what the lights show")
                .disabled(canvas == nil)
            Button("Check My Circuit…") { canvas?.perform(.checkCircuit) }
                .help("Shift-T: compare the lights with a formula or truth table the assignment gives")
                .disabled(canvas == nil)
            Divider()
            Button(canvas?.locked == true ? "Unlock the Circuit" : "Lock the Circuit") { canvas?.locked.toggle() }
                .keyboardShortcut(keys.menu(.lock))
                .disabled(canvas == nil)
        }
    }
}

/// Edit menu. While a text field has the keyboard (the palette search, an
/// inspector field), the usual text commands go to it instead.
struct EditCommands: Commands {
    @FocusedObject private var canvas: CanvasController?
    @AppStorage("tidyMode") private var defaultMode = 0
    @ObservedObject private var keys = ShortcutStore.shared

    private func tidyTitle(_ mode: Int) -> String { mode == 1 ? "Tidy Up: Full Rearrange" : "Tidy Up: Keep My Layout" }

    private var typing: Bool { NSApp.keyWindow?.firstResponder is NSText }

    private func textAction(_ selector: Selector) { NSApp.sendAction(selector, to: nil, from: nil) }


    var body: some Commands {
        CommandGroup(replacing: .undoRedo) {
            Button("Undo") { if typing { textAction(Selector(("undo:"))) } else { canvas?.undo() } }
                .keyboardShortcut(keys.menu(.undo))
                .disabled(canvas?.canUndo != true && !typing)
            Button("Redo") { if typing { textAction(Selector(("redo:"))) } else { canvas?.redo() } }
                .keyboardShortcut(keys.menu(.redo))
                .disabled(canvas?.canRedo != true && !typing)
        }
        CommandGroup(replacing: .pasteboard) {
            Button("Cut") { if typing { textAction(#selector(NSText.cut(_:))) } else { canvas?.perform(.cut) } }
                .keyboardShortcut(keys.menu(.cut))
            Button("Copy") { if typing { textAction(#selector(NSText.copy(_:))) } else { canvas?.copy() } }
                .keyboardShortcut(keys.menu(.copy))
            Button("Paste") {
                if typing { textAction(#selector(NSText.paste(_:))) } else { canvas?.perform(.paste) }
            }
            .keyboardShortcut(keys.menu(.paste))
            Button("Duplicate") { canvas?.perform(.duplicate) }
                .keyboardShortcut(keys.menu(.duplicate))
                .disabled(canvas?.hasGateSelection != true)
            Button("Delete") { if typing { textAction(#selector(NSText.delete(_:))) } else { canvas?.deleteSelection() } }
            Button("Select All") { if typing { textAction(#selector(NSText.selectAll(_:))) } else { canvas?.selectAll() } }
                .keyboardShortcut(keys.menu(.selectAll))
            Divider()
            Button("Add a Gate…") { canvas?.perform(.addGate) }
                .keyboardShortcut(keys.menu(.addGate))
                .disabled(canvas == nil)
            Button("Rotate") { canvas?.perform(.rotate) }
                .keyboardShortcut(keys.menu(.rotate))
                .disabled(canvas?.hasGateSelection != true)
            // Parts locked in place stay put: a teacher's starter parts.
            Button(canvas?.routed.lockMenuUnlocks == true ? canvas?.routed.unlockPartsTitle ?? "Unlock Part" : "Lock in Place") { canvas?.routed.toggleLockInPlace() }
                .disabled(canvas?.routed.hasGateSelection != true)
                .help("Locked parts can't be moved, rotated or deleted. Wires to them still work.")
            Button("Unlock All Parts") { canvas?.routed.unlockAll() }
                .disabled(canvas?.routed.hasLockedParts != true)
            // A gate's or a label's own colour, saved in the circuit.
            Menu("Colour") {
                if let c = canvas?.routed {
                    let now = c.partColor
                    Toggle("Default", isOn: Binding(get: { now == .standard }, set: { _ in c.colorSelection(nil) }))
                    ForEach(Array(PartColors.presets.enumerated()), id: \.offset) { i, p in
                        Toggle(isOn: Binding(get: { now.preset == i }, set: { _ in c.colorSelection(p.color) })) {
                            Label { Text(p.name) } icon: { Image(nsImage: PartColors.swatch(p.color, name: p.name)) }
                        }
                    }
                    Toggle("Custom…", isOn: Binding(get: { now.isCustom }, set: { _ in PartColorPanel.shared.open(for: c) }))
                    if let same = c.sameTypeParts {
                        Divider()
                        Button(PartColors.applyTitle(same.caption)) { c.colorSameType() }
                    }
                }
            }
            .disabled(canvas?.routed.hasGateSelection != true)
            Menu("Find") {
                Button("Find…") { canvas?.perform(.find) }
                    .keyboardShortcut(keys.menu(.find))
                Button("Find Next") { canvas?.perform(.findNext) }
                    .keyboardShortcut(keys.menu(.findNext))
                Button("Find Previous") { canvas?.perform(.findPrevious) }
                    .keyboardShortcut(keys.menu(.findPrevious))
            }
            .disabled(canvas == nil)
            Button("Save as Part…") { if let canvas { MyParts.saveSelection(of: canvas) } }
                .disabled(canvas?.hasGateSelection != true)
            Button("Build from Formula…") { canvas?.perform(.buildFormula) }
                .keyboardShortcut(keys.menu(.buildFormula))
                .disabled(canvas == nil)
            Button("Straighten Wires") { canvas?.perform(.straighten) }
                .keyboardShortcut(keys.menu(.straighten))
                .help("S: the selected wires, or the wires of the selected parts")
            Button(tidyTitle(defaultMode)) { canvas?.tidy(mode: defaultMode) }
                .help("Shift-S. Lines parts up and reroutes their wires (the selection, or the whole page).")
            Button(tidyTitle(1 - defaultMode)) { canvas?.tidy(mode: 1 - defaultMode) }
        }
    }
}

struct FileCommands: Commands {
    @FocusedObject private var canvas: CanvasController?
    @ObservedObject private var keys = ShortcutStore.shared
    @Environment(\.openWindow) private var openWindow

    var body: some Commands {
        CommandGroup(after: .saveItem) {
            Button("Export as Image…") { canvas?.perform(.exportImage) }
                .keyboardShortcut(keys.menu(.exportImage))
                .disabled(canvas == nil)
            Button("Export Lab Report…") { canvas?.perform(.exportReport) }
                .keyboardShortcut(keys.menu(.exportReport))
                .disabled(canvas == nil)
            Button("Export as CedarLogic File…") { canvas?.perform(.exportFile) }
                .keyboardShortcut(keys.menu(.exportFile))
                .disabled(canvas == nil)
            Button("Share Link…") { ActionID.shareLink.run(canvas) }
                .disabled(!ActionID.shareLink.enabled(canvas))
            Button("Version History…") { openWindow(id: "versions") }
                .disabled(canvas == nil)
            // As in wx's File menu: copies an older CedarLogic can open
            // (a school's lab computers, say).
            Button("Export as V2 (legacy XML)…") { canvas?.exportOlder(2) }
                .disabled(canvas == nil)
            Button("Export as V1.x Compatible…") { canvas?.exportOlder(1) }
                .disabled(canvas == nil)
        }
        CommandGroup(replacing: .printItem) {
            Button("Print…") { canvas?.printPage() }
                .keyboardShortcut(keys.menu(.print))
                .disabled(canvas == nil)
        }
    }
}

struct HelpCommands: Commands {
    @FocusedObject private var canvas: CanvasController?
    @Environment(\.openWindow) private var openWindow
    @ObservedObject private var keys = ShortcutStore.shared

    var body: some Commands {
        CommandGroup(replacing: .help) {
            // Any menu command, found by typing (CommandSearch.swift), as on
            // Windows and Linux. macOS's own search field stays above it.
            Button(CommandSearch.menuTitle) {
                UsageStats.shared.counting(ShortcutAction.searchCommands.rawValue) {
                    // Once this menu is done with its item: the box reads every menu.
                    DispatchQueue.main.async { CommandSearch.show() }
                }
            }
            .keyboardShortcut(keys.menu(.searchCommands))
            Divider()
            // Contents… on F1, as in the wx app's Help menu.
            Button("CedarLogic Help") { openWindow(id: "help") }
                .keyboardShortcut("?", modifiers: .command)
            Button("Contents…") { openWindow(id: "help") }
                .keyboardShortcut(KeyEquivalent(Character(UnicodeScalar(NSF1FunctionKey)!)), modifiers: [])
            Divider()
            Button("Send Feedback…") { ActionID.feedback.run(canvas) }
                .keyboardShortcut(keys.menu(.feedback))
            Divider()
            Button("Keyboard Shortcuts") { (canvas ?? CanvasController.front)?.showShortcuts = true }
            Divider()
            Button("What's New in CedarLogic…") { openWindow(id: "whatsnew") }
            Button("Release Notes") { AppActions.openReleaseNotes() }
            Button("Play the Intro") { Splash.shared.playIntroNow() }
            Button("Welcome to CedarLogic…") { openWindow(id: "welcome") }
            Button("Set Up CedarLogic…") { ActionID.setUp.run(canvas) }
            // Where everything is in the window (ShowMeAround.swift), then the logic lesson.
            Button("Show Me Around") { ActionID.showMeAround.run(canvas) }
            Button("Learn Logic: Guided Tour") { TourModel.shared.start() }
            Button("Learn Logic Online\u{2026}") { AppActions.openLearnOnline() }
            Button("Open the Practice Circuit") { Templates.openPractice() }
        }
    }
}

/// Keys the menus can't take: Close Tab on ⌘W (the window's Close owns it
/// in the menu), and the canvas's bare keys while a sheet or panel over the
/// canvas doesn't want them. Watched app-wide, before the menus see them.
@MainActor
enum KeyMonitor {
    private static var monitor: Any?

    static func install() {
        guard monitor == nil else { return }
        monitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { e in
            // A menu key: matched against the menus' items, so first those
            // are brought up to date (MenuRefresh).
            if !e.modifierFlags.intersection([.command, .control]).isEmpty { MenuRefresh.now() }
            // F1: Help, as in the wx app.
            if e.keyCode == 122 && e.modifierFlags.intersection([.command, .option, .control, .shift]).isEmpty {
                AppActions.openHelp()
                return nil
            }
            // ⌘Q asks here rather than through the Quit menu item, whose key
            // is missed the first time after launch.
            if e.charactersIgnoringModifiers?.lowercased() == "q",
               e.modifierFlags.intersection([.command, .option, .control, .shift]) == .command {
                QuitConfirm.ask()
                return nil
            }
            guard let c = KeyCombo(event: e) else { return e }
            let keys = ShortcutStore.shared
            let typing = NSApp.keyWindow?.firstResponder is NSText
            if !typing && NSApp.keyWindow?.attachedSheet == nil {
                if c == keys.combo(.openLibrary) { AppActions.openLibrary(); return nil }
                if c == keys.combo(.importFile) { NSDocumentController.shared.openDocument(nil); return nil }
            }
            // ⇧⌘W closes the whole circuit (⌘W is the tab's).
            if c == KeyCombo(key: "w", mods: KeyCombo.command | KeyCombo.shift), c != keys.combo(.closeTab),
               let w = NSApp.keyWindow, CanvasController.front?.view?.window === w {
                w.performClose(nil)
                return nil
            }
            guard let window = NSApp.keyWindow, let canvas = CanvasController.front,
                  canvas.view?.window === window else { return e }
            // Close Tab: while there's more than one tab; the last one's ⌘W
            // closes the window, as usual.
            if c == ShortcutStore.shared.combo(.closeTab), let doc = canvas.document, doc.pageCount > 1,
               window.attachedSheet == nil, !(window.firstResponder is NSText) {
                canvas.perform(.closeTab)
                return nil
            }
            return e
        }
    }
}
