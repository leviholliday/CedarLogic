// `CedarLogic --render-side-panel <dir>`: the side panel's options (View >
// Side Panel), checked and pictured in a full window drawn off screen, with a
// set of settings of its own (Prefs.store), so yours are never touched:
// the panel on the left as it always was, on the right, Basic Gates sorted
// by number of inputs and by name, the categories moved and reset,
// Settings > Appearance, NAND only (light and dark) and NOR only, and the
// Guided Tour showing all parts while it runs.
// Prints ok/FAIL lines; exits 1 if any check fails.

import AppKit
import SwiftUI

@MainActor
enum RenderSidePanel {
    static func runIfAsked() {
        let args = CommandLine.arguments
        guard let i = args.firstIndex(of: "--render-side-panel"), i + 1 < args.count else { return }
        let dir = URL(fileURLWithPath: args[i + 1], isDirectory: true)
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let prefs = Prefs.shared
        let store = Prefs.store
        precondition(store !== UserDefaults.standard, "the pictures' own settings")
        var fails = 0
        func check(_ ok: Bool, _ what: String) {
            print(ok ? "  ok   \(what)" : "  FAIL \(what)")
            if !ok { fails += 1 }
        }

        // The defaults: as before.
        check(prefs.paletteSort == 0 && prefs.paletteCategoryOrder.isEmpty && !prefs.paletteRight && prefs.paletteParts == 0,
              "defaults: library order, panel on the left, all parts")
        let library = GateLibrary.categories
        check(GateLibrary.categories(order: "").map(\.index) == library.map(\.index), "categories in the library's order")
        guard let basic = library.first(where: { $0.title == "Basic Gates" }),
              let flip = library.first(where: { $0.title == "Flip Flops" }) else { print("  FAIL no Basic Gates"); exit(1) }
        check(GateLibrary.gates(in: basic, sort: 0) == GateLibrary.gates(in: basic), "Default is the library's own order")
        let byInputs = GateLibrary.gates(in: basic, sort: 2).map(\.caption)
        check(byInputs.prefix(2) == ["2-input AND", "2-input OR"] && byInputs.count == GateLibrary.gates(in: basic).count,
              "Basic Gates by number of inputs: \(byInputs.prefix(3).joined(separator: ", "))...")
        let byName = GateLibrary.gates(in: basic, sort: 1).map(\.caption)
        check(byName.prefix(2) == ["2-input AND", "2-input NAND"], "Basic Gates by name: \(byName.prefix(3).joined(separator: ", "))...")

        // Moving: the shown category one place at a time, and back.
        check(!SidePanelOptions.move(library[0].index, by: -1, apply: false), "the first can't move up")
        check(!SidePanelOptions.move(library[library.count - 1].index, by: 1, apply: false), "the last can't move down")
        check(!SidePanelOptions.move(CLSidePanel.myPartsTag, by: 1, apply: false), "My Parts doesn't move")
        check(SidePanelOptions.move(flip.index, by: -1), "Flip Flops moves up")
        var order = GateLibrary.categories(order: prefs.paletteCategoryOrder)
        let at = order.firstIndex { $0.index == flip.index } ?? -1
        check(at >= 0 && at == (library.firstIndex { $0.index == flip.index } ?? 0) - 1, "one place up (\(order.map(\.title).joined(separator: ", ")))")
        check(store.string(forKey: "cl.paletteCategoryOrder") == prefs.paletteCategoryOrder && !prefs.paletteCategoryOrder.isEmpty, "the order is saved")
        SidePanelOptions.move(flip.index, by: 1)
        check(prefs.paletteCategoryOrder.isEmpty && store.object(forKey: "cl.paletteCategoryOrder") == nil, "moved back: the library's order, nothing saved")
        while SidePanelOptions.move(flip.index, by: -1) {}
        order = GateLibrary.categories(order: prefs.paletteCategoryOrder)
        check(order.first?.index == flip.index, "Flip Flops all the way to the top")

        // The window, each way.
        let doc = CoreDocument()
        let parts: [(String, Double, Double)] = [("AA_TOGGLE", 0, 0), ("AA_TOGGLE", 0, 6), ("AA_AND2", 10, 3), ("GA_LED", 20, 3)]
        let names = parts.map { strdup($0.0)! }
        let gates = parts.enumerated().map { k, g in CLBuildGate(gate: UnsafePointer(names[k]), x: g.1, y: g.2, label: nil, angle: 0) }
        _ = cl_edit_build(doc.handle, 0, gates, Int32(gates.count), [], 0, "Build")
        names.forEach { free($0) }
        cl_edit_select_none(doc.handle, 0)
        let size = NSSize(width: 1280, height: 800)

        /// Draws the window; returns the canvas's frame in it (nil if none).
        @discardableResult
        func shoot(_ name: String, dark: Bool, right: Bool, sort: Int, category: GateLibrary.Category) -> CGRect? {
            prefs.dark = dark
            prefs.paletteRight = right
            prefs.paletteSort = sort
            store.set(category.index, forKey: "paletteCategory")
            let canvas = CanvasController()
            canvas.drivesClock = false
            canvas.attach(doc)
            let win = NSWindow(contentRect: NSRect(origin: NSPoint(x: -4000, y: -4000), size: size),
                               styleMask: [.titled, .fullSizeContentView, .resizable], backing: .buffered, defer: false)
            win.titlebarAppearsTransparent = true
            win.titleVisibility = .hidden
            let host = NSHostingView(rootView: CLLayout(document: doc, canvas: canvas, page: .constant(0))
                .defaultAppStorage(store)
                .frame(width: size.width, height: size.height))
            host.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
            win.contentView = host
            host.frame = NSRect(origin: .zero, size: size)
            host.layoutSubtreeIfNeeded()
            RunLoop.main.run(until: Date().addingTimeInterval(0.8))
            canvas.view?.zoomToFit()
            RunLoop.main.run(until: Date().addingTimeInterval(0.8))
            let frame = canvas.view.map { $0.convert($0.bounds, to: nil) }
            if let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: Int(size.width * 2), pixelsHigh: Int(size.height * 2),
                                          bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                                          colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0) {
                rep.size = size
                host.cacheDisplay(in: NSRect(origin: .zero, size: size), to: rep)
                try? rep.representation(using: .png, properties: [:])?.write(to: dir.appendingPathComponent(name + ".png"))
            }
            win.close()
            return frame
        }
        let panel = CGFloat(max(176, min(prefs.gateSize * 3 + 30, 340)))
        prefs.paletteCategoryOrder = ""
        if let f = shoot("mac-left-light", dark: false, right: false, sort: 0, category: basic) {
            check(abs(f.minX - (panel + 1)) < 2, "on the left: the canvas starts right of the panel (\(Int(f.minX)))")
        } else { check(false, "the canvas is drawn (left)") }
        if let f = shoot("mac-right-inputs-light", dark: false, right: true, sort: 2, category: basic) {
            check(f.minX < 2 && f.maxX <= size.width - panel - 1 + 2, "on the right: the canvas starts at the window's edge, the panel after it (\(Int(f.minX))-\(Int(f.maxX)))")
        } else { check(false, "the canvas is drawn (right)") }
        shoot("mac-right-name-dark", dark: true, right: true, sort: 1, category: basic)
        shoot("mac-left-inputs-dark", dark: true, right: false, sort: 2, category: basic)

        // Settings > Appearance, with the categories moved.
        while SidePanelOptions.move(flip.index, by: -1) {}
        for dark in [false, true] {
            prefs.dark = dark
            prefs.paletteRight = true
            prefs.paletteSort = 2
            let host = NSHostingView(rootView: CLAppearanceSettings().padding(28).frame(width: 640)
                .background(Color(nsColor: .windowBackgroundColor)).defaultAppStorage(store))
            host.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
            host.frame = NSRect(origin: .zero, size: NSSize(width: 640, height: host.fittingSize.height))
            let win = NSWindow(contentRect: host.frame, styleMask: [.titled], backing: .buffered, defer: false)
            win.contentView = host
            host.layoutSubtreeIfNeeded()
            RunLoop.main.run(until: Date().addingTimeInterval(0.4))
            if let rep = host.bitmapImageRepForCachingDisplay(in: host.bounds) {
                host.cacheDisplay(in: host.bounds, to: rep)
                try? rep.representation(using: .png, properties: [:])?.write(to: dir.appendingPathComponent("mac-settings-\(dark ? "dark" : "light").png"))
            }
            win.close()
        }
        // NAND only: three categories with the NAND gates and the test
        // parts, the note over them, and Quick Add's list the same.
        prefs.paletteCategoryOrder = ""
        let every = GateLibrary.categories(order: "", parts: 0)
        check(every.map(\.index) == library.map(\.index), "all parts: every category")
        prefs.paletteParts = 1
        check(store.integer(forKey: "cl.paletteParts") == 1, "NAND only is saved")
        let nand = GateLibrary.categories(order: prefs.paletteCategoryOrder, parts: 1)
        check(nand.map(\.title) == ["Basic Gates", "Input and Output", "Text"], "NAND only lists \(nand.map(\.title).joined(separator: ", "))")
        let nandGates = nand.flatMap { GateLibrary.gates(in: $0, sort: prefs.paletteSort, parts: 1) }.map(\.caption)
        check(nandGates.count == 8 && nandGates.prefix(3).allSatisfy { $0.hasSuffix("NAND") } && nandGates.contains("LED") && nandGates.contains("Label"),
              "NAND only offers \(nandGates.joined(separator: ", "))")
        check(!GateLibrary.offered("AA_AND2", parts: 1) && GateLibrary.offered("BA_NAND2", parts: 1) && GateLibrary.offered("AA_AND2", parts: 0),
              "Quick Add's filter: AND hidden, NAND kept; all parts keeps AND")
        check(!SidePanelOptions.move(basic.index, by: 1, apply: false), "categories don't move while NAND only is on")
        let nor = GateLibrary.categories(order: "", parts: 2).flatMap { GateLibrary.gates(in: $0, sort: 0, parts: 2) }.map(\.name)
        check(nor.contains("BE_NOR2") && !nor.contains("BA_NAND2") && nor.count == 8, "NOR only offers NOR, not NAND")
        prefs.paletteSort = 0
        // A category NAND only hides (it was showing Flip Flops): the first that's left.
        shoot("mac-nand-only-light", dark: false, right: false, sort: 0, category: flip)
        shoot("mac-nand-only-dark", dark: true, right: false, sort: 0, category: basic)
        prefs.paletteParts = 2
        shoot("mac-nor-only-io-light", dark: false, right: true, sort: 0,
              category: library.first { $0.title == "Input and Output" } ?? basic)
        // The Guided Tour adds an AND gate: all parts while it runs, then
        // NOR only back (or what was picked during it), and said on its first card.
        let tour = TourModel.shared
        tour.showAllParts()
        check(prefs.paletteParts == 0 && store.integer(forKey: "cl.paletteParts.tour") == 2, "Guided Tour: all parts while it runs")
        check(GateLibrary.offered("AA_AND2", parts: prefs.paletteParts), "Guided Tour: the AND gate is offered")
        let first = TourModel.steps[0].body(tour, CanvasController())
        check(first.contains("all parts for the tour") && first.contains("NOR Only comes back"), "Guided Tour's first card says so: \(first)")
        tour.stop()
        check(prefs.paletteParts == 2 && store.object(forKey: "cl.paletteParts.tour") == nil, "Guided Tour ended: NOR only again")
        tour.showAllParts()
        prefs.paletteParts = 1
        tour.stop()
        check(prefs.paletteParts == 1, "Guided Tour: NAND only picked during it is kept")
        // Started again (Help) after NAND only was picked during it: all parts
        // again, and NAND only back at the end.
        prefs.paletteParts = 2
        tour.showAllParts()
        prefs.paletteParts = 1
        tour.showAllParts()
        check(prefs.paletteParts == 0, "Guided Tour started again: all parts again")
        tour.stop()
        check(prefs.paletteParts == 1 && store.object(forKey: "cl.paletteParts.tour") == nil, "Guided Tour started again: NAND only back after")
        prefs.paletteParts = 0
        tour.showAllParts()
        check(store.object(forKey: "cl.paletteParts.tour") == nil, "Guided Tour with all parts: nothing changed")
        tour.stop()
        check(prefs.paletteParts == 0, "and still all parts after it")
        prefs.paletteParts = 0
        check(store.integer(forKey: "cl.paletteParts") == 0, "Show All Parts: back to every part")

        prefs.paletteCategoryOrder = ""
        check(store.object(forKey: "cl.paletteCategoryOrder") == nil, "Reset: nothing saved")
        store.removePersistentDomain(forName: "com.leviholliday.cedarlogic.render-side-panel")
        print(fails == 0 ? "side panel check: all passed" : "side panel check: \(fails) FAILED")
        exit(fails == 0 ? 0 : 1)
    }
}
