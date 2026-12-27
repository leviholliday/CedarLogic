// A part's own colour (CedarCore.h, Part colours): a gate's body or a label's
// text, saved in the circuit. Picked in its settings, or from Colour in the
// right-click and Edit menus, for every selected part; Apply to All gives
// every part of the same type on the page this one's.

import AppKit
import SwiftUI

/// The selected parts' colour.
enum PartColor: Equatable {
    case none            // nothing selected
    case standard        // Default
    case own(NSColor)
    case mixed

    /// Which ready-made colour it is, if it's one.
    var preset: Int? {
        guard case .own(let c) = self else { return nil }
        return PartColors.presets.firstIndex { PartColors.hex($0.color) == PartColors.hex(c) }
    }
    var isCustom: Bool { if case .own = self { preset == nil } else { false } }
}

@MainActor enum PartColors {
    nonisolated static let presets: [(name: String, color: NSColor)] = (0..<cl_part_color_count()).map { i in
        var r = 0.0, g = 0.0, b = 0.0
        let name = String(cString: cl_part_color(i, &r, &g, &b))
        return (name, NSColor(srgbRed: r, green: g, blue: b, alpha: 1))
    }

    nonisolated static func hex(_ c: NSColor) -> Int {
        guard let c = c.usingColorSpace(.sRGB) else { return -1 }
        return [c.redComponent, c.greenComponent, c.blueComponent].reduce(0) { $0 << 8 | Int(($1 * 255).rounded()) }
    }

    /// A colour's dot for a menu item; `name` is what VoiceOver calls it.
    static func swatch(_ c: NSColor, name: String? = nil) -> NSImage {
        let img = CLAppearanceSettings.swatchImage(Color(nsColor: c))
        img.accessibilityDescription = name
        return img
    }

    /// "Apply to All AND 2-input Parts".
    static func applyTitle(_ caption: String) -> String { "Apply to All \(caption) Parts" }

    /// The right-click menu's Colour submenu.
    static func menuItem(_ controller: CanvasController) -> NSMenuItem {
        let now = controller.partColor
        let menu = NSMenu()
        func item(_ title: String, on: Bool = false, image: NSImage? = nil, _ action: @escaping () -> Void) {
            let i = NSMenuItem(title: title, action: #selector(MenuAction.run), keyEquivalent: "")
            let target = MenuAction(action)
            i.target = target
            i.representedObject = target
            i.state = on ? .on : .off
            i.image = image
            menu.addItem(i)
        }
        item("Default", on: now == .standard) { controller.colorSelection(nil) }
        for (i, p) in presets.enumerated() {
            item(p.name, on: now.preset == i, image: swatch(p.color, name: p.name)) { controller.colorSelection(p.color) }
        }
        item("Custom\u{2026}", on: now.isCustom) { PartColorPanel.shared.open(for: controller) }
        if let same = controller.sameTypeParts {
            menu.addItem(.separator())
            item(applyTitle(same.caption)) { controller.colorSameType() }
        }
        let top = NSMenuItem(title: "Colour", action: nil, keyEquivalent: "")
        top.submenu = menu
        return top
    }
}

/// The system colour panel, for a colour of your own. A drag through it is
/// one change (and one Undo), made when the colour rests for a moment.
///
/// Settings' wire colours use the same panel (their ColorPickers are colour
/// wells), so each keeps to its own: opening this turns off any well that
/// had the panel, and a colour picked here goes to the parts only while
/// their circuit's window is the main one and no well has taken the panel
/// since. Once one has, this lets go of the panel until Custom… is chosen again.
@MainActor final class PartColorPanel: NSObject {
    static let shared = PartColorPanel()
    private weak var controller: CanvasController?
    /// The parts it was opened for: with others selected, it does nothing.
    private var gates: [Int] = []
    private var pending: Timer?

    func open(for controller: CanvasController) {
        guard controller.canEdit else { controller.lockNudge(); return }
        let panel = NSColorPanel.shared
        pending?.invalidate()
        panel.setTarget(nil)
        panel.setAction(nil)
        // Before the colour below is set, or an active well would take it.
        Self.activeColorWells().forEach { $0.deactivate() }
        panel.showsAlpha = false
        panel.isContinuous = true
        if case .own(let c) = controller.partColor { panel.color = c }
        self.controller = controller
        gates = controller.selectedGateIDs
        panel.setTarget(self)
        panel.setAction(#selector(picked))
        panel.makeKeyAndOrderFront(nil)
    }

    /// Opened from Custom… for these parts, and still theirs.
    var owns: Bool {
        guard let controller, let w = controller.view?.window, NSApp.mainWindow === w else { return false }
        return Self.activeColorWells().isEmpty
    }

    @objc private func picked(_ panel: NSColorPanel) {
        pending?.invalidate()
        guard owns else { letGo(); return }
        pending = Timer.scheduledTimer(withTimeInterval: 0.2, repeats: false) { _ in
            MainActor.assumeIsolated { PartColorPanel.shared.apply() }
        }
    }

    private func apply() {
        guard owns else { letGo(); return }
        guard let controller, controller.canEdit, controller.selectedGateIDs == gates else { return }
        controller.colorSelection(NSColorPanel.shared.color)
    }

    /// Another picker has the panel: no more part colours from it.
    func letGo() {
        pending?.invalidate()
        controller = nil
        gates = []
        // Nothing else here gives the panel a target (colour wells don't need one).
        NSColorPanel.shared.setTarget(nil)
        NSColorPanel.shared.setAction(nil)
    }

    /// Colour wells (Settings' ColorPickers among them) that have the panel now.
    static func activeColorWells() -> [NSColorWell] {
        func wells(in v: NSView) -> [NSColorWell] {
            if let w = v as? NSColorWell { return w.isActive ? [w] : [] }
            return v.subviews.flatMap(wells)
        }
        return NSApp.windows.compactMap { $0.contentView.map(wells) }.flatMap { $0 }
    }
}

/// The settings sheet's Colour row: Default, the ready-made colours, Custom.
struct PartColorRow: View {
    @ObservedObject var controller: CanvasController
    let ink: Color
    let accent: Color

    var body: some View {
        let _ = controller.selectionVersion
        let now = controller.partColor
        VStack(alignment: .leading, spacing: 9) {
            HStack {
                Text("Colour").font(.system(size: 13)).foregroundStyle(ink)
                Spacer()
                // 0.65: at least 4.5:1 on the settings card, light and dark (WCAG AA).
                Text(name(now)).font(.system(size: 11.5)).foregroundStyle(ink.opacity(0.65))
            }
            HStack(spacing: 0) {
                dot("Default", on: now == .standard) { controller.colorSelection(nil) } label: {
                    Circle().strokeBorder(ink.opacity(0.75), lineWidth: 1.5)
                        .overlay(Rectangle().fill(ink.opacity(0.75)).frame(width: 1.5, height: 18).rotationEffect(.degrees(45)))
                        .clipShape(Circle())
                }
                ForEach(Array(PartColors.presets.enumerated()), id: \.offset) { i, p in
                    Spacer(minLength: 0)
                    dot(p.name, on: now.preset == i) { controller.colorSelection(p.color) } label: { Circle().fill(Color(nsColor: p.color)) }
                }
                Spacer(minLength: 0)
                dot("Custom\u{2026}", on: now.isCustom) { PartColorPanel.shared.open(for: controller) } label: {
                    if case .own(let c) = now, now.isCustom { Circle().fill(Color(nsColor: c)) } else {
                        Circle().fill(AngularGradient(colors: [.red, .yellow, .green, .cyan, .blue, .purple, .red], center: .center))
                    }
                }
            }
            // VoiceOver: "Colour, group", each dot a button by its colour's name.
            .accessibilityElement(children: .contain)
            .accessibilityLabel("Colour")
            if let same = controller.sameTypeParts {
                Button { controller.colorSameType() } label: {
                    Text("Apply to all \(same.count) \(same.caption) parts")
                        .font(.system(size: 12, weight: .medium)).lineLimit(1).truncationMode(.middle)
                        .padding(.horizontal, 10).padding(.vertical, 5)
                        .background(RoundedRectangle(cornerRadius: 7, style: .continuous).fill(ink.opacity(0.07)))
                        .foregroundStyle(ink)
                }
                .buttonStyle(.plain)
                .help("Every part of this type on the page gets this one's colour")
            }
        }
        .padding(.horizontal, 14).padding(.vertical, 10)
    }

    private func name(_ c: PartColor) -> String {
        if let i = c.preset { return PartColors.presets[i].name }
        return switch c { case .standard: "Default"; case .own: "Custom"; case .mixed: "Mixed"; case .none: "" }
    }

    private func dot<L: View>(_ name: String, on: Bool, action: @escaping () -> Void, @ViewBuilder label: () -> L) -> some View {
        Button(action: action) {
            label().frame(width: 18, height: 18).padding(4)
                .overlay(Circle().strokeBorder(on ? accent : .clear, lineWidth: 2))
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain).help(name).accessibilityLabel(name).accessibilityAddTraits(on ? .isSelected : [])
    }
}
