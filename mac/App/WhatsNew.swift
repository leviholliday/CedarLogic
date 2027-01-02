// "What's New in CedarLogic 4.2": one screen after the update, in the launch
// screen's look: five short points, "Try It" where there's something to open
// (it only opens it: nothing in the circuit or the settings is changed), the
// release notes, and Start Building. Shown once, to someone who's used
// CedarLogic before (a new install gets the welcome instead); Help > What's
// New in CedarLogic brings it back. The words, and when it's due, are
// CedarWhatsNew.h's, the same in all three apps.

import AppKit
import SwiftUI

@MainActor
enum WhatsNew {
    /// The 0.4 tour's key, never shown. The tour is gone; its key stays "0.4" through 4.1 and on,
    /// so that only someone coming from before 0.4 is owed an update's full intro (Intro.swift).
    static let tourVersion = CL_WHATS_NEW_TOUR_KEY
    /// This copy's version, as people see it: the intro's lit digits.
    static var shownVersion: String {
        Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "4.1"
    }
    static let tourKey = "cl.whatsNewSeen"
    static let key = "cl.whatsNewScreenSeen"

    /// Someone who's used CedarLogic before, and hasn't seen this screen.
    static var shouldShow: Bool {
        cl_whats_new_due(Prefs.shared.hasSeenWelcome, UserDefaults.standard.string(forKey: key) ?? "")
    }
    /// Someone coming from before 0.4: the update's full intro plays.
    static var beforeTour: Bool {
        Prefs.shared.hasSeenWelcome && UserDefaults.standard.string(forKey: tourKey) != tourVersion
    }
    /// Both keys: one What's New, whichever version it was before.
    static func markSeen() {
        UserDefaults.standard.set(CL_WHATS_NEW_KEY, forKey: key)
        UserDefaults.standard.set(tourVersion, forKey: tourKey)
    }

    /// What a point's Try It opens.
    enum Try { case appearance, templates, search }
    struct Point: Identifiable {
        let id: Int
        let icon: String, title: String, line: String
        let tryIt: Try?
    }
    /// The points, Search Commands with its key as it's set now.
    static var points: [Point] {
        let search = ShortcutStore.shared.combo(.searchCommands).map { CL_WHATS_NEW_SEARCH_BEFORE + $0.label + CL_WHATS_NEW_SEARCH_AFTER }
            ?? CL_WHATS_NEW_SEARCH_NO_KEYS
        return [
            Point(id: 0, icon: "paintpalette", title: CL_WHATS_NEW_WIRES_TITLE, line: CL_WHATS_NEW_WIRES, tryIt: .appearance),
            // (A part's right-click menu: there's nothing to open for it.)
            Point(id: 1, icon: "paintbrush", title: CL_WHATS_NEW_PARTS_TITLE, line: CL_WHATS_NEW_PARTS, tryIt: nil),
            Point(id: 2, icon: "puzzlepiece", title: CL_WHATS_NEW_NAND_TITLE, line: CL_WHATS_NEW_NAND, tryIt: .templates),
            Point(id: 3, icon: "magnifyingglass", title: CL_WHATS_NEW_SEARCH_TITLE, line: search, tryIt: .search),
            Point(id: 4, icon: "sidebar.left", title: CL_WHATS_NEW_PANEL_TITLE, line: CL_WHATS_NEW_PANEL, tryIt: .appearance),
        ]
    }
}

struct WhatsNewView: View {
    static let size = CGSize(width: 760, height: 612)

    /// What the keyboard's ring goes round, in order.
    enum Control: Hashable { case tryIt(Int), notes, done }

    @Environment(\.dismiss) private var dismiss
    @Environment(\.openWindow) private var openWindow
    @State private var keyMonitor: Any?
    /// The ring, once Tab or an arrow has been pressed (nil: Return is Start Building).
    @State private var ring: Control?
    private let points = WhatsNew.points

    init(ring: Control? = nil) { _ring = State(initialValue: ring) }

    private var order: [Control] { points.filter { $0.tryIt != nil }.map { .tryIt($0.id) } + [.notes, .done] }

    var body: some View {
        VStack(spacing: 0) {
            VStack(alignment: .leading, spacing: 20) {
                HStack(spacing: 16) {
                    Image(nsImage: Brand.icon).resizable().interpolation(.high)
                        .frame(width: 54, height: 54)
                        .clipShape(RoundedRectangle(cornerRadius: 54 * 0.2237, style: .continuous))
                        .shadow(color: Brand.neon.opacity(0.35), radius: 10)
                        .accessibilityHidden(true)
                    VStack(alignment: .leading, spacing: 5) {
                        Text(CL_WHATS_NEW_TITLE).font(.system(size: 27, weight: .bold)).foregroundStyle(BrandText.primary)
                            .accessibilityAddTraits(.isHeader)
                        Text(CL_WHATS_NEW_LINE).font(.system(size: 13.5)).foregroundStyle(BrandText.secondary)
                    }
                }
                VStack(spacing: 9) { ForEach(points) { card($0) } }
            }
            .padding(.horizontal, 44).padding(.top, 38)
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
            Rectangle().fill(Color.white.opacity(0.07)).frame(height: 1)
            HStack {
                // In the browser: this screen stays.
                Button { AppActions.openReleaseNotes() } label: {
                    HStack(spacing: 6) {
                        Text(CL_WHATS_NEW_NOTES)
                        Image(systemName: "arrow.up.right").font(.system(size: 10, weight: .bold)).accessibilityHidden(true)
                    }
                    .font(.system(size: 13, weight: .semibold)).foregroundStyle(Brand.neon)
                    .padding(.horizontal, 10).frame(height: 30).contentShape(Rectangle())
                }
                .buttonStyle(.plain).overlay(ringShape(.notes))
                .padding(.leading, -10)
                Spacer()
                Button(CL_WHATS_NEW_DONE) { finish() }.buttonStyle(BrandButtonStyle(width: 160)).overlay(ringShape(.done))
            }
            .padding(.horizontal, 44).frame(height: 74)
        }
        .frame(width: Self.size.width, height: Self.size.height)
        .background(BrandBackground())
        .background(Greeting.NotRestored())
        .preferredColorScheme(.dark)
        .tint(Brand.neon)
        .onAppear { WhatsNew.markSeen(); installKeys() }
        .onDisappear { if let m = keyMonitor { NSEvent.removeMonitor(m); keyMonitor = nil } }
    }

    private func card(_ p: WhatsNew.Point) -> some View {
        BrandCard {
            HStack(spacing: 14) {
                Image(systemName: p.icon).font(.system(size: 17, weight: .semibold)).foregroundStyle(Brand.neon)
                    .frame(width: 28).accessibilityHidden(true)
                VStack(alignment: .leading, spacing: 3) {
                    Text(p.title).font(.system(size: 13.5, weight: .bold)).foregroundStyle(BrandText.primary)
                    Text(p.line).font(.system(size: 12)).foregroundStyle(BrandText.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
                .accessibilityElement(children: .combine)
                Spacer(minLength: 12)
                if let what = p.tryIt {
                    Button { finish(); open(what) } label: {
                        Text(CL_WHATS_NEW_TRY).font(.system(size: 12, weight: .semibold)).foregroundStyle(BrandText.primary)
                            .padding(.horizontal, 15).frame(height: 28)
                            .background(Capsule().fill(Color.white.opacity(0.08)))
                            .overlay(Capsule().strokeBorder(Brand.neon.opacity(0.45), lineWidth: 1))
                            .contentShape(Capsule())
                    }
                    .buttonStyle(.plain).overlay(ringShape(.tryIt(p.id)))
                    .accessibilityLabel(CL_WHATS_NEW_TRY + ": " + p.title)
                }
            }
            .padding(.horizontal, 16).frame(maxWidth: .infinity, minHeight: 70, alignment: .leading)
        }
    }

    private func ringShape(_ c: Control) -> some View {
        Capsule().strokeBorder(Brand.neon, lineWidth: 2).padding(-4).opacity(ring == c ? 1 : 0).allowsHitTesting(false)
    }

    /// Closed: Show Me Around follows, the first time (ShowMeAround.swift),
    /// then asking about usage stats, if that's due (Privacy.swift waits for this).
    private func finish() {
        dismiss()
        NSApp.windows.first { $0.identifier?.rawValue.contains("whatsnew") == true }?.close()
        ShowMeAround.shared.startWhenReady()
    }

    /// The real thing, opened and nothing more.
    private func open(_ what: WhatsNew.Try) {
        switch what {
        case .appearance: PrefsWindow.shared.show(page: .appearance)
        case .templates: openWindow(id: "templates")
        case .search:
            // Over the circuit window, once it has the keys (its menus say what it can run).
            CanvasController.front?.view?.window?.makeKeyAndOrderFront(nil)
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.2) { MainActor.assumeIsolated { CommandSearch.show() } }
        }
    }

    private func press(_ c: Control) {
        switch c {
        case .tryIt(let id):
            if let what = points.first(where: { $0.id == id })?.tryIt { finish(); open(what) }
        case .notes: AppActions.openReleaseNotes()
        case .done: finish()
        }
    }

    /// Escape closes; Tab, Shift-Tab and the arrows move the ring; Return or
    /// Space presses what it's round (Return alone: Start Building).
    private func installKeys() {
        guard keyMonitor == nil else { return }
        keyMonitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { e in
            guard e.window?.identifier?.rawValue.contains("whatsnew") == true,
                  e.modifierFlags.intersection([.command, .control, .option]).isEmpty else { return e }
            switch e.keyCode {
            case 53: finish(); return nil
            case 36, 76: press(ring ?? .done); return nil
            case 49 where ring != nil: press(ring!); return nil
            case 48: move(e.modifierFlags.contains(.shift) ? -1 : 1); return nil
            case 123, 126: move(-1); return nil
            case 124, 125: move(1); return nil
            default: return e
            }
        }
    }

    private func move(_ d: Int) {
        let all = order
        guard let now = ring.flatMap({ all.firstIndex(of: $0) }) else { ring = d > 0 ? all.first : all.last; return }
        ring = all[(now + d + all.count) % all.count]
    }
}
