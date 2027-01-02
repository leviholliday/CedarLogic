// `CedarLogic --render-whatsnew <dir>` draws just What's New.
// `CedarLogic --render-ui <dir> [circuit.cdl]`: draws the CedarLogic
// interface's panels (toolbar styles, tabs, side panel, quick add, the
// shortcut list, Settings pages, the memory editor, the welcome) to PNGs,
// light and dark, then quits -- a way to look at them without clicking
// through the app (the wx app's --render-ui does the same).

import AppKit
import SwiftUI

@MainActor
enum RenderUI {
    private static func wireColors(_ dir: URL, _ circuit: String?) {
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let prefs = Prefs.shared
        let saved = (prefs.wireColorsLight, prefs.wireColorsDark, prefs.dark)
        defer { (prefs.wireColorsLight, prefs.wireColorsDark, prefs.dark) = saved }
        func write(_ rep: NSBitmapImageRep, _ name: String) {
            try? rep.representation(using: .png, properties: [:])?.write(to: dir.appendingPathComponent(name + ".png"))
        }
        func snap<V: View>(_ name: String, _ view: V, width: CGFloat) {
            let host = NSHostingView(rootView: view.frame(width: width).background(Color(nsColor: .windowBackgroundColor)))
            host.appearance = NSAppearance(named: prefs.dark ? .darkAqua : .aqua)
            host.frame = NSRect(origin: .zero, size: NSSize(width: width, height: host.fittingSize.height))
            let win = NSWindow(contentRect: host.frame, styleMask: [.titled], backing: .buffered, defer: false)
            win.contentView = host
            host.layoutSubtreeIfNeeded()
            RunLoop.main.run(until: Date().addingTimeInterval(0.3))
            guard let rep = host.bitmapImageRepForCachingDisplay(in: host.bounds) else { return }
            host.cacheDisplay(in: host.bounds, to: rep)
            write(rep, name)
        }
        let doc = circuit.flatMap { try? Data(contentsOf: URL(fileURLWithPath: $0)) }.flatMap { try? CoreDocument(data: $0) }
        if let doc { copiedImages(doc, write) }
        // (`dark-only`: colours picked in dark mode, light mode left alone.)
        let sets = [("default", "", ""), ("dark-only", "", "FF8800,5577FF,,,"),
                    ("colour-blind", String(cString: cl_signal_colors_colorblind(false)), String(cString: cl_signal_colors_colorblind(true)))]
        for (name, light, darkSet) in sets {
            (prefs.wireColorsLight, prefs.wireColorsDark) = (light, darkSet)
            for dark in [false, true] {
                prefs.dark = dark
                let t = "\(name)-\(dark ? "dark" : "light")"
                snap("settings-\(t)", CLAppearanceSettings().padding(28), width: 640)
                if let page = HelpBook.using.first(where: { $0.id == "wiring" }) { snap("help-\(t)", HelpPageView(page: page), width: 720) }
                guard let doc else { continue }
                let theme = dark ? ImageExport.windowTheme(prefs: prefs, look: LookStore.shared.settings) : nil
                if let img = ImageExport.image(doc, page: 0, multiplier: 1, blackAndWhite: false, grid: true, info: nil, screen: theme) {
                    write(NSBitmapImageRep(cgImage: img), "export-\(name)-\(dark ? "match-window" : "light")")
                }
                // The canvas itself, and Simulation View's, as the window draws them.
                canvas(doc, sim: false, "canvas-\(t)", write)
                if dark { canvas(doc, sim: true, "simview-\(name)", write) }
            }
        }
    }

    /// 4.1.2's one set of wire colours, moved to the theme that's on (prints
    /// ok/FAIL lines; false if any fails).
    private static func migrationChecks() -> Bool {
        var fails = 0
        func check(_ ok: Bool, _ what: String) {
            print(ok ? "  ok   \(what)" : "  FAIL \(what)")
            if !ok { fails += 1 }
        }
        for one in ["FF0000,,,,", ",,00AA44,,", "FF0000,111111,00AA44,0000FF,FF00FF"] {
            let light = Prefs.wireColorsMoved(one, darkNow: false), dark = Prefs.wireColorsMoved(one, darkNow: true)
            check(light == (one, "") && dark == ("", one), "\(one): kept for the theme that's on")
        }
        let old = Prefs.wireColorsMoved("D55C03,64626B,14A87E,B383C1,A407CC", darkNow: false)
        check(old == (String(cString: cl_signal_colors_colorblind(false)), String(cString: cl_signal_colors_colorblind(true))),
              "the old colour-blind set: each theme's own")
        // The whole move, on a settings store of its own, from what each
        // version left behind ("-" for nothing saved).
        let suite = "com.leviholliday.cedarlogic.render-wire-colors.move"
        func after(_ saved: [String: Any], darkNow: Bool = false, launches: Int = 1) -> [String] {
            guard let d = UserDefaults(suiteName: suite) else { return ["no store"] }
            d.removePersistentDomain(forName: suite)
            defer { d.removePersistentDomain(forName: suite) }
            for (k, v) in saved { d.set(v, forKey: k) }
            for _ in 0..<launches { _ = Prefs.moveWireColors(d, darkNow: darkNow) }
            return [d.string(forKey: "cl.wireColorsLight") ?? "-", d.string(forKey: "cl.wireColorsDark") ?? "-"]
        }
        let mine = "FF0000,,00AA44,,"
        check(after(["cl.wireColors": mine]) == [mine, ""], "from 4.1.2: moved to light")
        check(after(["cl.wireColors": mine], darkNow: true) == ["", mine], "from 4.1.2: moved to dark")
        check(after(["cl.wireColors": mine, "cl.wireColorsLight": "", "cl.wireColorsDark": ""]) == [mine, ""],
              "wiped by 4.1.3 (both empty): repaired")
        check(after(["cl.wireColors": mine, "cl.wireColorsLight": "\u{1}\u{7f}zz", "cl.wireColorsDark": ""], darkNow: true) == ["", mine],
              "wiped by 4.1.3 (garbage): repaired")
        check(after(["cl.wireColors": mine, "cl.wireColorsLight": "", "cl.wireColorsDark": "0000FF,,,,"]) == ["", "0000FF,,,,"],
              "colours picked after 4.1.3: kept")
        check(after(["cl.wireColors": mine, "cl.wireColorsLight": mine, "cl.wireColorsDark": ""]) == [mine, ""],
              "4.1.3's move that worked: kept")
        check(after(["cl.wireColors": "", "cl.wireColorsLight": "", "cl.wireColorsDark": ""]) == ["", ""],
              "defaults in 4.1.2: still the defaults")
        check(after(["cl.wireColors": mine, "cl.wireColorsLight": "", "cl.wireColorsDark": "", "cl.wireColorsMoved": true]) == ["", ""],
              "reset to defaults after the move: stays reset")
        check(after(["cl.wireColors": mine, "cl.wireColorsLight": "", "cl.wireColorsDark": ""], launches: 3) == [mine, ""],
              "launched again: the same")
        check(after([:]) == ["-", "-"], "a new install: nothing set")
        print(fails == 0 ? "wire colours check: all passed" : "wire colours check: \(fails) FAILED")
        return fails == 0
    }

    private static func canvas(_ doc: CoreDocument, sim: Bool, _ name: String, _ write: (NSBitmapImageRep, String) -> Void) {
        let prefs = Prefs.shared, w = 900.0, h = 560.0
        guard let b = doc.bounds(ofPage: 0), let ctx = CGContext(data: nil, width: Int(w * 2), height: Int(h * 2), bitsPerComponent: 8, bytesPerRow: 0,
                                                                 space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                                                 bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return }
        ctx.setFillColor(CLPalette(dark: prefs.dark, simView: sim).canvasCG)
        ctx.fill(CGRect(x: 0, y: 0, width: w * 2, height: h * 2))
        ctx.translateBy(x: 0, y: h * 2)
        ctx.scaleBy(x: 2, y: -2)
        let upp = max(b.width / (w - 40), b.height / (h - 40))
        var o = CLDrawOptions(dark: prefs.dark || sim, accent: Int32(prefs.accent), wireScale: prefs.wireScale, simView: sim,
                              thumbnail: false, showSelection: false, selectionFade: 1, ink: Int32(CL_INK_NEVER))
        cl_document_draw_ex(doc.handle, 0, ctx, 2, b.midX - w / 2 * upp, b.midY + h / 2 * upp, upp, &o)
        if let img = ctx.makeImage() { write(NSBitmapImageRep(cgImage: img), name) }
    }

    /// What Copy Image puts on the clipboard (a private one here, not yours),
    /// read back: every format's pixels, and how the picture looks pasted into
    /// a page at its real size.
    private static func copiedImages(_ doc: CoreDocument, _ write: (NSBitmapImageRep, String) -> Void) {
        let prefs = Prefs.shared
        let pb = NSPasteboard(name: NSPasteboard.Name("com.leviholliday.cedarlogic.rendercopy.\(getpid())"))
        defer { pb.releaseGlobally() }
        for look in ["light", "match-window-dark", "black-and-white"] {
            prefs.dark = look == "match-window-dark"
            let screen = prefs.dark ? ImageExport.windowTheme(prefs: prefs, look: LookStore.shared.settings) : nil
            guard let img = ImageExport.image(doc, page: 0, multiplier: 4, blackAndWhite: look == "black-and-white", grid: false, info: nil,
                                              screen: screen) else { continue }
            ImageExport.put(img, multiplier: 4, on: pb)
            for (type, ext) in [(NSPasteboard.PasteboardType.png, "png"), (.tiff, "tiff")] {
                guard let data = pb.data(forType: type), let rep = NSBitmapImageRep(data: data) else { print("no \(ext) for \(look)"); continue }
                print("copied \(look) \(ext): \(rep.pixelsWide)x\(rep.pixelsHigh) pixels, \(rep.size.width)x\(rep.size.height) points, alpha \(rep.hasAlpha)")
                if ext == "png" { write(rep, "copied-\(look)") }
                guard ext == "tiff", let ctx = CGContext(data: nil, width: Int(rep.size.width), height: Int(rep.size.height), bitsPerComponent: 8,
                                                         bytesPerRow: 0, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                                         bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue), let cg = rep.cgImage else { continue }
                ctx.interpolationQuality = .high
                ctx.draw(cg, in: CGRect(x: 0, y: 0, width: ctx.width, height: ctx.height))
                if let out = ctx.makeImage() { write(NSBitmapImageRep(cgImage: out), "pasted-\(look)") }
            }
        }
    }

    /// The first two of a type coloured, then a label and the rest, as a page
    /// of coloured parts; then the settings of one of them, and Help's words.
    private static func partColors(_ dir: URL, _ circuit: String) {
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let prefs = Prefs.shared
        let savedDark = prefs.dark
        defer { prefs.dark = savedDark }
        guard let data = try? Data(contentsOf: URL(fileURLWithPath: circuit)), let doc = try? CoreDocument(data: data) else { return }
        let canvas = CanvasController()
        canvas.drivesClock = false
        canvas.attach(doc)
        func write(_ img: CGImage?, _ name: String) {
            guard let img else { return }
            try? NSBitmapImageRep(cgImage: img).representation(using: .png, properties: [:])?.write(to: dir.appendingPathComponent(name + ".png"))
        }
        func snap<V: View>(_ name: String, _ view: V, width: CGFloat) {
            let host = NSHostingView(rootView: view.frame(width: width).background(Color(nsColor: .windowBackgroundColor)))
            host.appearance = NSAppearance(named: prefs.dark ? .darkAqua : .aqua)
            host.frame = NSRect(origin: .zero, size: NSSize(width: width, height: host.fittingSize.height))
            let win = NSWindow(contentRect: host.frame, styleMask: [.titled], backing: .buffered, defer: false)
            win.contentView = host
            host.layoutSubtreeIfNeeded()
            RunLoop.main.run(until: Date().addingTimeInterval(0.3))
            guard let rep = host.bitmapImageRepForCachingDisplay(in: host.bounds) else { return }
            host.cacheDisplay(in: host.bounds, to: rep)
            write(rep.cgImage, name)
        }
        doc.selectAll(page: 0)
        let ids = doc.selectedGateIDs(page: 0)
        // Black, white and yellow too: moved just far enough to be seen.
        let colours = PartColors.presets.map(\.color) + [NSColor.black, .white, NSColor(srgbRed: 1, green: 0.9, blue: 0, alpha: 1)]
        for (i, g) in ids.enumerated() where i % 4 != 3 {
            _ = cl_edit_select_gate(doc.handle, 0, g)
            _ = doc.colorSelection(page: 0, colours[i % colours.count])
        }
        doc.selectNone(page: 0)
        for dark in [false, true] {
            prefs.dark = dark
            let t = dark ? "dark" : "light"
            write(ImageExport.image(doc, page: 0, multiplier: 1, blackAndWhite: false, grid: true, info: nil,
                                    screen: dark ? ImageExport.windowTheme(prefs: prefs, look: LookStore.shared.settings) : nil), "canvas-\(t)")
            // A gate of a type with more on the page (Red), then a label with a colour of its own.
            if let g = ids.first(where: { doc.libraryName(ofGate: $0) != "AA_LABEL" && doc.sameTypeCount(page: 0, gate: $0) > 1 }) {
                _ = cl_edit_select_gate(doc.handle, 0, g)
                _ = doc.colorSelection(page: 0, PartColors.presets[0].color)
                canvas.selectionChanged()
                snap("settings-gate-\(t)", GateSettingsSheet(document: doc, controller: canvas) {}, width: 420)
            }
            if let g = ids.first(where: { doc.libraryName(ofGate: $0) == "AA_LABEL" }) {
                _ = cl_edit_select_gate(doc.handle, 0, g)
                _ = doc.colorSelection(page: 0, NSColor(srgbRed: 0.2, green: 0.7, blue: 0.9, alpha: 1))
                canvas.selectionChanged()
                snap("settings-label-\(t)", GateSettingsSheet(document: doc, controller: canvas) {}, width: 420)
            }
            doc.selectNone(page: 0)
        }
        prefs.dark = false
        write(ImageExport.image(doc, page: 0, multiplier: 1, blackAndWhite: true, grid: false, info: nil), "canvas-black-and-white")
        if let page = HelpBook.using.first(where: { $0.id == "wiring" }) { snap("help", HelpPageView(page: page), width: 720) }
        // Simulation View, drawn as its canvas is.
        var l = 0.0, b = 0.0, r = 0.0, t = 0.0
        if cl_document_page_bounds(doc.handle, 0, &l, &b, &r, &t),
           let ctx = CGContext(data: nil, width: 1600, height: 1000, bitsPerComponent: 8, bytesPerRow: 0,
                               space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) {
            ctx.setFillColor(CGColor(srgbRed: 0.03, green: 0.038, blue: 0.05, alpha: 1))
            ctx.fill(CGRect(x: 0, y: 0, width: 1600, height: 1000))
            ctx.translateBy(x: 0, y: 1000)
            ctx.scaleBy(x: 2, y: -2)
            let upp = max((r - l + 4) / 800, (t - b + 4) / 500)
            var o = CLDrawOptions()
            o.wireScale = 1
            o.simView = true
            o.selectionFade = 1
            cl_document_draw_ex(doc.handle, 0, ctx, 2, (l + r) / 2 - 400 * upp, (b + t) / 2 + 250 * upp, upp, &o)
            write(ctx.makeImage(), "canvas-simulation-view")
        }
    }

    static func runIfAsked() {
        let args = CommandLine.arguments
        // `--render-part-colors <dir> <circuit.cdl>`: its parts in colours of their
        // own (light, dark, Simulation View, Black & White), and the Colour setting.
        if let j = args.firstIndex(of: "--render-part-colors"), j + 2 < args.count {
            partColors(URL(fileURLWithPath: args[j + 1], isDirectory: true), args[j + 2])
            exit(0)
        }
        // `--render-privacy <dir>`: the consent, what's sent and Settings > Privacy (PrivacyRender).
        PrivacyRender.runIfAsked()
        // `--render-sync <dir>`: just Settings > Sync and its sheets (SyncRender).
        if let j = args.firstIndex(of: "--render-sync"), j + 1 < args.count {
            SyncRender.run(URL(fileURLWithPath: args[j + 1], isDirectory: true))
            exit(0)
        }
        // `--render-whatsnew <dir>`: What's New, as it opens and with the keyboard's ring.
        if let j = args.firstIndex(of: "--render-whatsnew"), j + 1 < args.count {
            let dir = URL(fileURLWithPath: args[j + 1], isDirectory: true)
            try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
            for (name, ring) in [("whatsnew", nil), ("whatsnew-ring-try", .tryIt(2)), ("whatsnew-ring-notes", .notes), ("whatsnew-ring-done", .done)]
                as [(String, WhatsNewView.Control?)] {
                let r = ImageRenderer(content: WhatsNewView(ring: ring))
                r.scale = 2
                guard let img = r.cgImage else { continue }
                try? NSBitmapImageRep(cgImage: img).representation(using: .png, properties: [:])?
                    .write(to: dir.appendingPathComponent(name + ".png"))
            }
            exit(0)
        }
        // `--render-wire-colors <dir> [circuit.cdl]`: Settings > Appearance, Help's
        // Wire colours, the canvases and an export, with the default colours,
        // some picked in dark mode and the colour-blind-friendly sets, light and
        // dark; and what Copy Image copies.
        if let j = args.firstIndex(of: "--render-wire-colors"), j + 1 < args.count {
            let moved = migrationChecks()
            wireColors(URL(fileURLWithPath: args[j + 1], isDirectory: true), j + 2 < args.count ? args[j + 2] : nil)
            exit(moved ? 0 : 1)
        }
        guard let i = args.firstIndex(of: "--render-ui"), i + 1 < args.count else { return }
        let dir = URL(fileURLWithPath: args[i + 1], isDirectory: true)
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let doc: CoreDocument
        if i + 2 < args.count, let data = try? Data(contentsOf: URL(fileURLWithPath: args[i + 2])),
           let d = try? CoreDocument(data: data) {
            doc = d
        } else {
            doc = CoreDocument()
        }
        let canvas = CanvasController()
        canvas.drivesClock = false
        canvas.attach(doc)
        TruthTableView.checksAtOnce = true   // drawn at once: no onAppear, no waiting
        let prefs = Prefs.shared
        let savedDark = prefs.dark, savedStyle = prefs.toolbarStyle, savedHidden = prefs.toolbarHidden

        func save<V: View>(_ name: String, _ view: V, width: CGFloat, height: CGFloat? = nil) {
            let r = ImageRenderer(content: view.frame(width: width, height: height)
                .environment(\.colorScheme, prefs.dark ? .dark : .light))
            r.scale = 2
            guard let img = r.cgImage else { return }
            let rep = NSBitmapImageRep(cgImage: img)
            try? rep.representation(using: .png, properties: [:])?.write(to: dir.appendingPathComponent(name + ".png"))
        }

        // With a circuit: run it a while, then its oscilloscope as a timing diagram.
        if i + 2 < args.count {
            for _ in 0..<120 { cl_document_step(doc.handle) }
            let signals = (0..<Int(cl_scope_signal_count(doc.handle))).map {
                TimingDiagram.Signal(index: $0, name: String(cString: cl_scope_signal(doc.handle, Int32($0))))
            }
            let length = Int(cl_scope_length(doc.handle))
            if let png = TimingDiagram.pngData(document: doc, signals: signals, range: 0..<length, title: "Lab 5", color: true) {
                try? png.write(to: dir.appendingPathComponent("timing.png"))
            }
            if let pdf = TimingDiagram.pdfData(document: doc, signals: signals, range: max(0, length - 40)..<length, title: "Lab 5", color: false) {
                try? pdf.write(to: dir.appendingPathComponent("timing.pdf"))
            }
            // The same as a worksheet: the first half of the signals left blank for students.
            let worksheet = signals.enumerated().map { TimingDiagram.Signal(index: $1.index, name: $1.name, blank: $0 < (signals.count + 1) / 2) }
            if let png = TimingDiagram.pngData(document: doc, signals: worksheet, range: 0..<length, title: "Lab 5", color: true) {
                try? png.write(to: dir.appendingPathComponent("timing-worksheet.png"))
            }
            if let pdf = TimingDiagram.pdfData(document: doc, signals: worksheet, range: max(0, length - 40)..<length, title: "Lab 5", color: false) {
                try? pdf.write(to: dir.appendingPathComponent("timing-worksheet.pdf"))
            }
        }
        // The built-in templates, as files and pictures (a flip-flop's running
        // clock choice as -running, its pulse button as -pulse).
        let builtIn = Templates.builtIn.map { (id: $0.id, text: $0.text) }
            + Templates.builtIn.compactMap { t in t.runningText.map { (id: t.id + "-running", text: $0) } }
            + Templates.builtIn.compactMap { t in t.pulseText.map { (id: t.id + "-pulse", text: $0) } }
        for t in builtIn {
            try? t.text.write(to: dir.appendingPathComponent("template-\(t.id).cdl"), atomically: true, encoding: .utf8)
            if let d = try? CoreDocument(data: Data(t.text.utf8)),
               let ctx = CGContext(data: nil, width: 1600, height: 1000, bitsPerComponent: 8, bytesPerRow: 0,
                                   space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) {
                ctx.setFillColor(.white); ctx.fill(CGRect(x: 0, y: 0, width: 1600, height: 1000))
                ctx.translateBy(x: 0, y: 1000); ctx.scaleBy(x: 2, y: -2)
                _ = cl_document_draw_fitted(d.handle, 0, ctx, 800, 500, 16, 2, Int32(CL_STYLE_LIGHT))
                if let img = ctx.makeImage() {
                    try? NSBitmapImageRep(cgImage: img).representation(using: .png, properties: [:])?
                        .write(to: dir.appendingPathComponent("template-\(t.id).png"))
                }
            }
        }
        // A saved part's tile: the counter template, selected and copied.
        if let d = try? CoreDocument(data: Data(Templates.builtIn[1].text.utf8)) {
            cl_edit_select_all(d.handle, 0)
            let text = d.copySelection(page: 0)
            let folder = FileManager.default.temporaryDirectory.appendingPathComponent("render-part", isDirectory: true)
            try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            try? text.write(to: folder.appendingPathComponent("part.txt"), atomically: true, encoding: .utf8)
            let part = SavedPart(id: "render", name: "Counter", folder: folder)
            if let ctx = CGContext(data: nil, width: 240, height: 192, bitsPerComponent: 8, bytesPerRow: 0,
                                   space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) {
                ctx.setFillColor(.white); ctx.fill(CGRect(x: 0, y: 0, width: 240, height: 192))
                ctx.translateBy(x: 0, y: 192); ctx.scaleBy(x: 4, y: -4)
                MyParts.draw(part, in: ctx, width: 60, height: 48, scale: 4, dark: false)
                if let img = ctx.makeImage() {
                    try? NSBitmapImageRep(cgImage: img).representation(using: .png, properties: [:])?
                        .write(to: dir.appendingPathComponent("part-tile.png"))
                }
            }
        }
        for dark in [false, true] {
            prefs.dark = dark
            let t = dark ? "dark" : "light"
            prefs.toolbarHidden = 0
            for style in ToolbarStyle.allCases {
                prefs.toolbarStyle = style
                save("toolbar-\(style.name.lowercased())-\(t)",
                     CLToolbar(document: doc, canvas: canvas, status: canvas.status, title: "counter", subtitle: "Page 1",
                               focusMode: .constant(false)), width: 1200, height: 52)
            }
            prefs.toolbarStyle = .seamless
            let split = SplitState()
            save("tabs-\(t)", CLTabStrip(document: doc, canvas: canvas, split: split, pane: 0, page: .constant(0), leftInset: 8),
                 width: 900, height: 36)
            save("status-\(t)", CLStatusBar(document: doc, canvas: canvas, status: canvas.status), width: 900, height: 22)
            save("sidepanel-\(t)", CLSidePanel(document: doc, canvas: canvas, page: 0), width: 220, height: 620)
            save("quickadd-\(t)", QuickAddView { _ in }, width: 520, height: 520)
            save("shortcuts-\(t)", ShortcutsSheet(canvas: canvas), width: 880, height: 620)
            save("simbar-\(t)", SimBar(document: doc, canvas: canvas, page: 0).padding(20).background(Color.black), width: 1100, height: 110)
            save("settings-general-\(t)", GeneralSettingsView().padding(28), width: 640)
            save("settings-appearance-\(t)", CLAppearanceSettings().padding(28), width: 640)
            save("settings-canvas-\(t)", CLCanvasSettings().padding(28), width: 640)
            save("settings-toolbar-\(t)", CLToolbarSettings().padding(28), width: 640)
            save("settings-shortcuts-\(t)", CLShortcutSettings().padding(28), width: 640, height: 520)
            if !dark {   // the welcome and tour are the brand look either way
                for pg in 0..<WelcomeView.pages { save("welcome-\(pg)", WelcomeView(page: pg), width: 780, height: 580) }
                save("whatsnew", WhatsNewView(), width: WhatsNewView.size.width, height: WhatsNewView.size.height)
                save("message", MessageView(message: MessageView.preview, animate: false), width: MessageView.size.width, height: MessageView.size.height)
                for st in [0, 8, 10] {
                    TourModel.shared.step = st
                    save("tour-\(st)", TourCard(canvas: canvas).padding(30).background(Color(white: 0.9)), width: 420)
                }
                TourModel.shared.step = 0
            }
            save("quit-\(t)", QuitConfirm.preview.padding(30).background(Color.gray), width: 480, height: 256)
            // A truth table with two lights, one with don't-cares.
            let f = try! FormulaParser.parse("F(A,B,C,D) = Σm(1,3,7,11,15) + d(0,2,5)\nG(A,B,C,D) = AB + AC + BC")
            let rows: [[Character]] = (0..<16).map { m in
                (0..<4).map { (m >> (3 - $0)) & 1 == 1 ? "1" : "0" } +
                f.functions.map { $0.values[m].map { $0 ? "1" : "0" } ?? "X" }
            }
            let table = TruthTable(names: ["A", "B", "C", "D", "F", "G"], inputs: 4, rows: rows)
            save("truthtable-\(t)", TruthTableView(table: table), width: 900, height: 700)
            // Wide: three inputs, six lights, some floating (the shape that overflowed).
            let wide: [[Character]] = (0..<8).map { m in
                (0..<3).map { (m >> (2 - $0)) & 1 == 1 ? "1" : "0" } + ["1", "1", "1", "Z", "1", "Z"].map { $0 == "1" && m < 2 ? "0" : $0 }
            }
            do {   // Each tab through a real view (scroll views don't draw in ImageRenderer).
                for tab in 0...2 {
                    UserDefaults.standard.set(tab, forKey: "cl.truthTab")
                    let host = NSHostingView(rootView: TruthTableView(table: TruthTable(names: ["A", "B", "C", "Y1", "Y2", "Y3", "Y4", "Y5", "Y6"], inputs: 3, rows: wide)))
                    host.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
                    host.frame = NSRect(origin: .zero, size: host.fittingSize)
                    host.layoutSubtreeIfNeeded()
                    print("truth table tab \(tab) \(t) size:", host.fittingSize)
                    if let rep = host.bitmapImageRepForCachingDisplay(in: host.bounds) {
                        host.cacheDisplay(in: host.bounds, to: rep)
                        try? rep.representation(using: .png, properties: [:])?.write(to: dir.appendingPathComponent("truthtable-tab\(tab)-\(t).png"))
                    }
                }
                UserDefaults.standard.removeObject(forKey: "cl.truthTab")
            }
            do {   // Check: a full adder whose carry is wrong on the last row.
                let adder: [[Character]] = (0..<8).map { m in
                    (0..<3).map { (m >> (2 - $0)) & 1 == 1 ? "1" : "0" } +
                    [m.nonzeroBitCount % 2 == 1 ? "1" : "0", m.nonzeroBitCount >= 2 && m != 7 ? "1" : "0"]
                }
                let floating: [[Character]] = adder.map { r in Array(r.prefix(4)) + [r[0] == "0" ? "Z" : r[4]] }
                let shots: [(String, Int, String, [[Character]])] = [
                    ("wrong", 0, "S = A ^ B ^ Cin\nCout = AB + Cin(A ^ B)", adder),
                    ("matches", 0, "S(A,B,Cin) = Σm(1,2,4,7)\nCout(A,B,Cin) = Σm(3,5,6) + d(7)", adder),
                    ("table", 1, "A B Cin | S Cout\n0 0 0 | 0 0\n0 0 1 | 1 0\n0 1 0 | 1 0\n0 1 1 | 0 1\n1 0 0 | 1 0\n1 0 1 | 0 1\n1 1 0 | 0 1\n1 1 1 | 1 1", adder),
                    ("missing", 0, "S = A ^ B ^ Ci + D\nCarry = AB", adder),
                    ("floating", 0, "S = A ^ B ^ Cin\nCout = AB + Cin(A ^ B)", floating),
                    ("empty", 0, "", adder),
                ]
                UserDefaults.standard.set(TruthTableView.checkTab, forKey: "cl.truthTab")
                for (name, kind, text, rows) in shots {
                    let key = "render-ui-check-\(name)"
                    CheckMemory.save(key, .init(kind: kind, text: text, names: [:]))
                    var table = TruthTable(names: ["A", "B", "Cin", "S", "Cout"], inputs: 3, rows: rows)
                    table.checkKey = key
                    let host = NSHostingView(rootView: TruthTableView(table: table))
                    host.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
                    host.frame = NSRect(origin: .zero, size: CGSize(width: 720, height: host.fittingSize.height))
                    host.layoutSubtreeIfNeeded()
                    if let rep = host.bitmapImageRepForCachingDisplay(in: host.bounds) {
                        host.cacheDisplay(in: host.bounds, to: rep)
                        try? rep.representation(using: .png, properties: [:])?.write(to: dir.appendingPathComponent("check-\(name)-\(t).png"))
                    }
                    CheckMemory.save(key, nil)
                }
                UserDefaults.standard.removeObject(forKey: "cl.truthTab")
            }
            do {   // Check, clock pulse by clock pulse: a 3-bit J-K counter with one wire wrong (T2 from Q1
                   // alone), which has no switches and so no truth table; and a timing table on it.
                let counter = sequentialCheckCircuit()
                let shots: [(String, String)] = [
                    ("count-wrong", "0, 1, 2, 3, 4, 5, 6, 7, repeat"),
                    ("timing-wrong", "Pulse | Q2 Q1 Q0\n1 | 0 0 1\n2 | 0 1 0\n3 | 0 1 1\n4 | 1 0 0"),
                    ("states-wrong", "Q2 Q1 Q0 | Q2+ Q1+ Q0+\n0 0 0 | 0 0 1\n0 0 1 | 0 1 0\n0 1 0 | 0 1 1\n0 1 1 | 1 0 0\n1 0 0 | 1 0 1\n1 0 1 | 1 1 0\n1 1 0 | 1 1 1\n1 1 1 | 0 0 0"),
                ]
                for (name, text) in shots {
                    let key = "render-ui-check-\(name)"
                    CheckMemory.save(key, .init(kind: 0, text: text, names: [:]))
                    var table = TruthTable(checkOnly: counter, page: 0, problem: "A truth table needs at least one switch (an input) and one light (an output) on this page.")
                    table.checkKey = key
                    let host = NSHostingView(rootView: TruthTableView(table: table))
                    host.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
                    host.frame = NSRect(origin: .zero, size: CGSize(width: 720, height: host.fittingSize.height))
                    host.layoutSubtreeIfNeeded()
                    if let rep = host.bitmapImageRepForCachingDisplay(in: host.bounds) {
                        host.cacheDisplay(in: host.bounds, to: rep)
                        try? rep.representation(using: .png, properties: [:])?.write(to: dir.appendingPathComponent("check-\(name)-\(t).png"))
                    }
                    CheckMemory.save(key, nil)
                }
            }
            save("truthtable-wide-\(t)", TruthTableView(table: TruthTable(names: ["A", "B", "C", "Y1", "Y2", "Y3", "Y4", "Y5", "Y6"], inputs: 3, rows: wide)),
                 width: 900)
            // New from Template on the J-K flip-flop, with its Clock line
            // (through a real view: the list and the Clock control are AppKit).
            let picker = NSHostingView(rootView: TemplatePicker(selection: "builtin-ff-jk"))
            picker.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
            picker.frame = NSRect(x: 0, y: 0, width: 940, height: 620)
            picker.layoutSubtreeIfNeeded()
            if let rep = picker.bitmapImageRepForCachingDisplay(in: picker.bounds) {
                picker.cacheDisplay(in: picker.bounds, to: rep)
                try? rep.representation(using: .png, properties: [:])?.write(to: dir.appendingPathComponent("templates-\(t).png"))
            }
            save("buildformula-\(t)", BuildFormulaView(text: "S = A ^ B ^ Cin\nCout = AB + Cin(A ^ B)", canvas: canvas), width: 560, height: 560)
            do {   // Export as Image, matching the window (its light or dark theme).
                let host = NSHostingView(rootView: ExportImageView(document: doc, page: 0, fileName: "Lab 5"))
                host.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
                host.frame = NSRect(origin: .zero, size: host.fittingSize)
                host.layoutSubtreeIfNeeded()
                if let rep = host.bitmapImageRepForCachingDisplay(in: host.bounds) {
                    host.cacheDisplay(in: host.bounds, to: rep)
                    try? rep.representation(using: .png, properties: [:])?.write(to: dir.appendingPathComponent("export-\(t).png"))
                }
            }
            do {   // The exported picture itself at two looks (export-image-a/b.png):
                   // light, Blue, dot grid; dark, Orange, line grid without the darker fifth.
                let saved = (prefs.accent, prefs.gridStyle, prefs.majorGrid, prefs.showGrid)
                prefs.accent = dark ? 3 : 0
                prefs.gridStyle = dark ? 0 : 1
                prefs.majorGrid = !dark
                prefs.showGrid = true
                let theme = ImageExport.windowTheme(prefs: prefs, look: LookStore.shared.settings)
                if let img = ImageExport.image(doc, page: 0, multiplier: 2, blackAndWhite: false, grid: true, info: nil, screen: theme) {
                    try? NSBitmapImageRep(cgImage: img).representation(using: .png, properties: [:])?
                        .write(to: dir.appendingPathComponent("export-image-\(dark ? "b" : "a").png"))
                }
                (prefs.accent, prefs.gridStyle, prefs.majorGrid, prefs.showGrid) = saved
            }
        }
        // The memory editor, on an 8x8 RAM with a few words in it (drawn
        // below, through a real view: its list is a scroll view).
        var ramShots: [(Bool, Int)] = []
        let ramDoc = CoreDocument()
        let ramCanvas = CanvasController()
        ramCanvas.drivesClock = false
        ramCanvas.attach(ramDoc)
        if let name = GateLibrary.categories.flatMap({ GateLibrary.gates(in: $0) }).first(where: { $0.caption == "8x8 RAM" })?.name,
           ramDoc.addGate(name, page: 0, at: .zero),
           let ram = (0..<50).first(where: { ramDoc.libraryName(ofGate: $0) == name }) {
            for a in 0..<20 { cl_ram_set(ramDoc.handle, ram, UInt(a), UInt(a * 7 % 256)) }
            for dark in [false, true] {
                prefs.dark = dark
                ramShots.append((dark, ram))
            }
        }
        // Your Circuits and a gate's settings sheet, through real views.
        func snap<V: View>(_ name: String, _ view: V, _ size: NSSize, dark: Bool) {
            let host = NSHostingView(rootView: view.frame(width: size.width, height: size.height))
            host.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
            host.frame = NSRect(origin: .zero, size: size)
            let win = NSWindow(contentRect: host.frame, styleMask: [.titled], backing: .buffered, defer: false)
            win.contentView = host
            host.layoutSubtreeIfNeeded()
            RunLoop.main.run(until: Date().addingTimeInterval(0.3))
            if let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: Int(size.width * 2), pixelsHigh: Int(size.height * 2),
                                          bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                                          colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0) {
                rep.size = size
                host.cacheDisplay(in: host.bounds, to: rep)
                try? rep.representation(using: .png, properties: [:])?.write(to: dir.appendingPathComponent(name + ".png"))
            }
        }
        for (dark, ram) in ramShots {
            prefs.dark = dark
            snap("ram-\(dark ? "dark" : "light")", RamEditorView(document: ramDoc, gate: ram, canvas: ramCanvas), NSSize(width: 700, height: 580), dark: dark)
        }
        for dark in [false, true] {
            prefs.dark = dark
            let t = dark ? "dark" : "light"
            snap("library-\(t)", LibraryView(), NSSize(width: 600, height: 540), dark: dark)
            for style in ToolbarStyle.allCases {
                prefs.toolbarStyle = style
                snap("bar-\(style.name.lowercased())-\(t)", CLToolbar(document: doc, canvas: canvas, status: canvas.status, title: "Untitled Circuit", subtitle: "Page 1",
                                                        focusMode: .constant(false)), NSSize(width: 1200, height: 52), dark: dark)
            }
            prefs.toolbarStyle = savedStyle
            if i + 2 < args.count, let id = (0..<2000).first(where: { doc.libraryName(ofGate: $0) == "AA_REGISTER4" }) {
                if let pg = (0..<doc.pageCount).first(where: { _ = cl_edit_select_gate(doc.handle, Int32($0), id); return doc.singleSelectedGate(page: $0) == id }) { canvas.page = pg }
                canvas.selectionChanged()
                snap("inspector-\(t)", GateSettingsSheet(document: doc, controller: canvas) {}, NSSize(width: 420, height: 440), dark: dark)
            }
        }
        // Drawing and notes: the drawing bar, the notes pane, a circuit with a
        // drawing on it (the canvas, as in the window), and the presentation.
        let ink = inkSample()
        let inkCanvas = CanvasController()
        inkCanvas.drivesClock = false
        inkCanvas.attach(ink)
        let savedTool = InkSettings.shared.tool
        for dark in [false, true] {
            prefs.dark = dark
            let t = dark ? "dark" : "light"
            for tool in [InkTool.pen, .highlighter, .eraser] {
                InkSettings.shared.tool = tool
                snap("drawingbar-\(tool.rawValue)-\(t)", DrawingBar(canvas: inkCanvas, forceShown: true).padding(12),
                     NSSize(width: 620, height: 72), dark: dark)
            }
            InkSettings.shared.tool = .pen
            snap("notes-\(t)", NotesPanel(canvas: inkCanvas, document: ink), NSSize(width: 280, height: 420), dark: dark)
            snap("ink-canvas-\(t)", CLCanvasHost(document: ink, page: 0, controller: inkCanvas)
                    .overlay(alignment: .bottom) { DrawingBar(canvas: inkCanvas, forceShown: true).padding(.bottom, 14) },
                 NSSize(width: 960, height: 600), dark: dark)
        }
        InkSettings.shared.tool = savedTool
        for (name, pw, ph) in [("presenter", 1280.0, 720.0), ("presenter-4x3", 1024.0, 768.0)] {
            guard let ctx = CGContext(data: nil, width: Int(pw * 2), height: Int(ph * 2), bitsPerComponent: 8, bytesPerRow: 0,
                                      space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { continue }
            ctx.translateBy(x: 0, y: CGFloat(ph * 2)); ctx.scaleBy(x: 2, y: -2)
            ctx.setFillColor(CLPalette(dark: true, simView: true).canvasCG)
            ctx.fill(CGRect(x: 0, y: 0, width: pw, height: ph))
            let box = (ink.fitBounds(ofPage: 0) ?? CGRect(x: -20, y: -15, width: 40, height: 30)).insetBy(dx: -3, dy: -3)
            let upp = max(box.width / pw, box.height / ph)
            PresenterView.drawPage(ctx, document: ink, controller: nil, page: 0,
                                   origin: CGPoint(x: box.midX - pw * upp / 2, y: box.midY + ph * upp / 2), upp: upp,
                                   size: CGSize(width: pw, height: ph), scale: 2)
            if let img = ctx.makeImage() {
                try? NSBitmapImageRep(cgImage: img).representation(using: .png, properties: [:])?
                    .write(to: dir.appendingPathComponent(name + ".png"))
            }
        }
        prefs.dark = savedDark
        prefs.toolbarStyle = savedStyle
        prefs.toolbarHidden = savedHidden
        // The Actions rail, in whole windows (RenderActions.swift).
        RenderActions.run(dir)
        SyncRender.run(dir)
        exit(0)
    }

    /// The 4-bit counter template with a drawing on it (a highlighter under
    /// the register, a pen circle and an arrow, a pressure stroke) and notes.
    static func inkSample() -> CoreDocument {
        let doc = (try? CoreDocument(data: Data(Templates.builtIn[1].text.utf8))) ?? CoreDocument()
        func stroke(_ tool: Int32, _ color: String, _ width: Double, _ pts: [(Double, Double, Double)]) {
            guard cl_ink_begin(doc.handle, 0, tool, color, width, 0.05) == Int32(CL_INK_OK) else { return }
            var arr = pts.map { CLInkPoint(x: $0.0, y: $0.1, pressure: $0.2) }
            cl_ink_add(doc.handle, &arr, Int32(arr.count))
            cl_ink_end(doc.handle)
        }
        var band: [(Double, Double, Double)] = []
        for k in 0...20 {
            let t: Double = Double(k)
            band.append((8 + t * 0.8, 6.5 + 0.08 * sin(t), -1))
        }
        stroke(Int32(CL_INK_HIGHLIGHTER), "yellow", 1.2, band)
        var ring: [(Double, Double, Double)] = []
        for k in 0...48 {
            let a: Double = Double(k) / 48 * 2 * Double.pi
            ring.append((32 + 7 * cos(a), 0.5 + 5.5 * sin(a), -1))
        }
        stroke(Int32(CL_INK_PEN), "red", 0.25, ring)
        var wave: [(Double, Double, Double)] = []
        for k in 0...30 {
            let t: Double = Double(k)
            let p: Double = 0.25 + 0.7 * abs(sin(t / 6))
            wave.append((40 + t * 0.4, 9 + 2 * sin(t / 4), p))
        }
        stroke(Int32(CL_INK_PEN), "blue", 0.25, wave)
        stroke(Int32(CL_INK_PEN), "ink", 0.25, [(46, 12, -1), (39.5, 5.5, -1), (41.5, 5.5, -1), (39.5, 5.5, -1), (39.5, 7.5, -1)])
        doc.notes = "Counts 0 to F, then wraps.\nThe clock drives the register's clock pin; enable and up are tied high.\n\nQuestion: what happens if count_up goes low?"
        return doc
    }

    /// A 3-bit up counter from J-K flip-flops, Q0 on top, with the AND gate
    /// for T2 left out (as tests/check-sequential's counter3-jk-wrong-wire).
    static func sequentialCheckCircuit() -> CoreDocument {
        let doc = CoreDocument()
        let parts: [(String, Double, Double, String?)] = [
            ("BB_CLOCK", 0, -24, nil), ("EE_VDD", 8, 24, nil),
            ("BE_JKFF_LOW", 24, 14, nil), ("BE_JKFF_LOW", 24, 0, nil), ("BE_JKFF_LOW", 24, -14, nil),
            ("GA_LED", 60, 10, nil), ("GA_LED", 60, 5, nil), ("GA_LED", 60, 0, nil),
            ("AA_LABEL", 63.2, 10, "Q0"), ("AA_LABEL", 63.2, 5, "Q1"), ("AA_LABEL", 63.2, 0, "Q2"),
        ]
        let links: [(Int, String, Int, String)] = [
            (0, "CLK", 2, "clock"), (0, "CLK", 3, "clock"), (0, "CLK", 4, "clock"),
            (1, "OUT_0", 2, "J"), (1, "OUT_0", 2, "K"), (2, "Q", 3, "J"), (2, "Q", 3, "K"),
            (3, "Q", 4, "J"), (3, "Q", 4, "K"),
            (2, "Q", 5, "N_in0"), (3, "Q", 6, "N_in0"), (4, "Q", 7, "N_in0"),
        ]
        var keep: [UnsafeMutablePointer<CChar>] = []
        func c(_ s: String) -> UnsafePointer<CChar> { let p = strdup(s)!; keep.append(p); return UnsafePointer(p) }
        let gates = parts.map { CLBuildGate(gate: c($0.0), x: $0.1, y: $0.2, label: $0.3.map(c), angle: 0) }
        let wires = links.map { CLBuildWire(from: Int32($0.0), fromPin: c($0.1), to: Int32($0.2), toPin: c($0.3)) }
        _ = cl_edit_build(doc.handle, 0, gates, Int32(gates.count), wires, Int32(wires.count), "Counter")
        keep.forEach { free($0) }
        return doc
    }
}
