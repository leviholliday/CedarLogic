// A .cdl file opened in the app. The circuit itself lives in the C++ engine
// (CedarCore); this holds the handle and closes it when the last reference goes.

import SwiftUI
import UniformTypeIdentifiers

extension UTType {
    /// CedarLogic circuits (.cdl). The wx app never declared a type, so this
    /// app declares it (Info.plist) for both.
    static let cedarLogicCircuit = UTType(importedAs: "edu.cedarville.cedarlogic.circuit", conformingTo: .data)
}

/// The engine's copy of an open circuit.
final class CoreDocument: ObservableObject {
    let handle: OpaquePointer
    /// Engine undo steps mirrored into the window's UndoManager (CanvasController).
    var mirroredUndo = 0
    /// The engine's count of steps made (cl_edit_steps_made) when they were
    /// last mirrored: at the full history, the only way to tell a new step.
    /// (First asked when the first step is mirrored: every step there is
    /// then is new, as `mirroredUndo` starting at 0 says.)
    lazy var stepsMirrored = Int(cl_edit_steps_made(handle)) - undoCount
    /// The page count the window last showed (see CanvasController).
    var shownPageCount = 1
    /// Which pages connect, as the tabs last showed it (cl_pages_link_signature).
    var shownLinks: UInt64 = 0
    /// Where each page was last looked at (centre, units per point), by page id.
    var cameras: [UInt64: (CGPoint, CGFloat)] = [:]
    /// For a new circuit made from a template (or a duplicate): its name
    /// when it joins Your Circuits.
    var libraryName: String?
    /// Whether any page has anything on it.
    var hasGates: Bool { (0..<pageCount).contains { cl_document_gate_count(handle, Int32($0)) > 0 } }
    /// Anything of the student's in it: a part, a drawing or notes.
    var hasContent: Bool { cl_document_has_content(handle) }

    init(data: Data) throws {
        var error = [CChar](repeating: 0, count: 512)
        let opened: OpaquePointer? = data.withUnsafeBytes { raw in
            let text = raw.bindMemory(to: CChar.self).baseAddress
            return cl_document_open_text(text, raw.count, &error, Int32(error.count))
        }
        guard let opened else {
            throw CocoaError(.fileReadCorruptFile, userInfo: [NSLocalizedDescriptionKey: String(cString: error)])
        }
        handle = opened
    }

    /// A new, empty circuit.
    init() { handle = cl_document_new() }

    deinit { cl_document_close(handle) }

    /// The circuit as .cdl text, for saving.
    func saveText() -> String { String(cString: cl_document_save_text(handle)) }
    /// The circuit for others (CL_SAVE_NO_NOTES, CL_SAVE_NO_INK): Share Link's
    /// text. Doesn't mark it saved.
    func shareText(flags: Int32) -> String { String(cString: cl_document_save_text_ex(handle, flags)) }

    // Pages.
    func addPage() -> Int { Int(cl_document_add_page(handle)) }
    func renamePage(_ page: Int, to name: String) { cl_document_rename_page(handle, Int32(page), name) }
    func deletePage(_ page: Int) { cl_document_delete_page(handle, Int32(page)) }
    var undoCount: Int { Int(cl_edit_undo_count(handle)) }

    var pageCount: Int { Int(cl_document_page_count(handle)) }
    /// A page's lasting identity (it survives pages moving, closing and
    /// reopening), and the page that has it now, if it's open.
    func pageID(_ page: Int) -> UInt64 { UInt64(cl_document_page_id(handle, Int32(page))) }
    func pageIndex(of id: UInt64) -> Int? {
        let i = Int(cl_document_page_index(handle, id))
        return i >= 0 ? i : nil
    }

    func pageName(_ page: Int) -> String {
        let name = String(cString: cl_document_page_name(handle, Int32(page)))
        return name.isEmpty ? "Page \(page + 1)" : name
    }

    // Simulation.
    /// Advance by wall time; returns whether anything changed and whether a
    /// part asked to pause.
    func tick(elapsedMs: Double) -> (changed: Bool, paused: Bool) {
        let f = Int(cl_document_tick(handle, elapsedMs))
        return (f & CL_TICK_CHANGED != 0, f & CL_TICK_PAUSED != 0)
    }
    var isRunning: Bool {
        get { cl_document_is_running(handle) }
        set { cl_document_set_running(handle, newValue) }
    }
    var stepMs: Int {
        get { Int(cl_document_step_ms(handle)) }
        set { cl_document_set_step_ms(handle, Int32(newValue)) }
    }
    func stepOnce() { cl_document_step(handle) }
    /// Clocks on a page set to "Only on Step Clock".
    func manualClockCount(page: Int) -> Int { Int(cl_document_manual_clock_count(handle, Int32(page))) }
    /// Step Clock: each of the page's manual clocks makes one full cycle.
    /// False when there are none.
    func clockStep(page: Int) -> Bool { cl_document_clock_step(handle, Int32(page)) }
    /// A click at a world point; true when a switch, keypad or the like took it.
    func click(page: Int, at p: CGPoint) -> Bool { cl_document_click(handle, Int32(page), p.x, p.y) }

    // Editing (every change goes on the engine's undo stack).
    struct Modifiers: OptionSet {
        let rawValue: Int32
        static let shift = Modifiers(rawValue: Int32(CL_MOD_SHIFT))
        static let command = Modifiers(rawValue: Int32(CL_MOD_COMMAND))
        static let option = Modifiers(rawValue: Int32(CL_MOD_OPTION))
    }
    enum Press { case nothing, part, box }

    func press(page: Int, at p: CGPoint, modifiers: Modifiers, unitsPerPoint: CGFloat) -> Press {
        switch Int(cl_edit_press(handle, Int32(page), p.x, p.y, modifiers.rawValue, unitsPerPoint)) {
        case CL_PRESS_PART: return .part
        case CL_PRESS_BOX: return .box
        default: return .nothing
        }
    }
    func drag(to p: CGPoint) { cl_edit_drag(handle, p.x, p.y) }
    func release(at p: CGPoint) { cl_edit_release(handle, p.x, p.y) }
    /// A release that says whether the click stepped a manual clock.
    /// `stepClock` false: a click on such a clock only selects it.
    @discardableResult
    func releaseSteppedClock(at p: CGPoint, stepClock: Bool = true) -> Bool {
        cl_edit_release_ex(handle, p.x, p.y, stepClock) == Int32(CL_CLICK_CLOCK_STEP)
    }
    func cancelGesture() { cl_edit_cancel(handle) }
    var selectionBox: CGRect? {
        var l = 0.0, b = 0.0, r = 0.0, t = 0.0
        guard cl_edit_box(handle, &l, &b, &r, &t) else { return nil }
        return CGRect(x: l, y: b, width: r - l, height: t - b)
    }

    func selectAll(page: Int) { cl_edit_select_all(handle, Int32(page)) }
    func selectNone(page: Int) { cl_edit_select_none(handle, Int32(page)) }
    func hasSelection(page: Int) -> Bool {
        cl_edit_selected_gate_count(handle, Int32(page)) + cl_edit_selected_wire_count(handle, Int32(page)) > 0
    }
    func hasGateSelection(page: Int) -> Bool { cl_edit_selected_gate_count(handle, Int32(page)) > 0 }
    func deleteSelection(page: Int) { cl_edit_delete(handle, Int32(page)) }
    func rotateSelection(page: Int) { cl_edit_rotate(handle, Int32(page)) }
    // Parts locked in place (CedarCore.h).
    func selectedLockedCount(page: Int, locked: Bool) -> Int { Int(cl_edit_selected_locked_count(handle, Int32(page), locked)) }
    @discardableResult
    func lockSelection(page: Int, lock: Bool) -> Int { Int(cl_edit_lock_selection(handle, Int32(page), lock)) }
    var lockedCount: Int { Int(cl_document_locked_count(handle)) }
    @discardableResult
    func unlockAll(page: Int) -> Int { Int(cl_edit_unlock_all(handle, Int32(page))) }
    func isLocked(gate: Int) -> Bool { cl_gate_is_locked(handle, gate) }
    // Part colours (CedarCore.h).
    func selectionColor(page: Int) -> PartColor {
        var r = 0.0, g = 0.0, b = 0.0
        switch Int(cl_edit_selection_color(handle, Int32(page), &r, &g, &b)) {
        case Int(CL_COLOR_DEFAULT): return .standard
        case Int(CL_COLOR_OWN): return .own(NSColor(srgbRed: r, green: g, blue: b, alpha: 1))
        case Int(CL_COLOR_MIXED): return .mixed
        default: return .none
        }
    }
    func selectedGateIDs(page: Int) -> [Int] {
        var ids = [Int](repeating: 0, count: Int(cl_edit_selected_gates(handle, Int32(page), nil, 0)))
        _ = cl_edit_selected_gates(handle, Int32(page), &ids, Int32(ids.count))
        return ids
    }
    /// nil: back to Default. How many parts changed.
    func colorSelection(page: Int, _ color: NSColor?) -> Int {
        let c = color?.usingColorSpace(.sRGB)
        return Int(cl_edit_color_selection(handle, Int32(page), c != nil,
                                           Double(c?.redComponent ?? 0), Double(c?.greenComponent ?? 0), Double(c?.blueComponent ?? 0)))
    }
    func sameTypeCount(page: Int, gate: Int) -> Int { Int(cl_document_count_same_type(handle, Int32(page), gate)) }
    /// Every part of the gate's type on the page gets its colour.
    func colorSameType(page: Int, gate: Int) -> Int {
        var r = 0.0, g = 0.0, b = 0.0
        let own = cl_gate_color(handle, gate, &r, &g, &b)
        return Int(cl_edit_color_same_type(handle, Int32(page), gate, own, r, g, b))
    }
    /// The last drag, nudge, delete or rotate left locked parts where they were.
    var lockedHeld: Bool { cl_edit_locked_held(handle) }
    func nudge(page: Int, dx: CGFloat, dy: CGFloat) { cl_edit_nudge(handle, Int32(page), dx, dy) }
    @discardableResult
    func addGate(_ name: String, page: Int, at p: CGPoint) -> Bool { cl_edit_add_gate(handle, Int32(page), name, p.x, p.y) }
    func copySelection(page: Int) -> String { String(cString: cl_edit_copy(handle, Int32(page))) }
    /// Paste CedarLogic clipboard text; returns text to put back on the
    /// clipboard (junction ids counting up), or nil if nothing was pasted.
    func paste(_ text: String, page: Int, at p: CGPoint, shift: Bool) -> String? {
        var back: UnsafePointer<CChar>? = nil
        guard cl_edit_paste(handle, Int32(page), text, p.x, p.y, shift, &back) else { return nil }
        return back.map { String(cString: $0) } ?? ""
    }

    func undo() -> Bool { cl_edit_undo(handle) }
    func redo() -> Bool { cl_edit_redo(handle) }
    var canUndo: Bool { cl_edit_can_undo(handle) }
    var canRedo: Bool { cl_edit_can_redo(handle) }
    var undoName: String { String(cString: cl_edit_undo_name(handle)) }
    var redoName: String { String(cString: cl_edit_redo_name(handle)) }
    var isEdited: Bool { cl_document_is_edited(handle) }

    // Wires.
    /// Pointer moved (no button): updates the pin highlight and a click-started
    /// connection's line. True when the canvas should redraw.
    func hover(page: Int, at p: CGPoint, unitsPerPoint: CGFloat) -> Bool {
        cl_edit_hover(handle, Int32(page), p.x, p.y, unitsPerPoint)
    }
    var isConnecting: Bool { cl_edit_is_connecting(handle) }
    enum ContextTarget { case nothing, pin, wire, gate }
    func contextTarget(page: Int, at p: CGPoint, unitsPerPoint: CGFloat) -> ContextTarget {
        switch Int(cl_edit_context(handle, Int32(page), p.x, p.y, unitsPerPoint)) {
        case CL_CONTEXT_PIN: return .pin
        case CL_CONTEXT_WIRE: return .wire
        case CL_CONTEXT_GATE: return .gate
        default: return .nothing
        }
    }
    func disconnectPin(page: Int, at p: CGPoint, unitsPerPoint: CGFloat) {
        cl_edit_disconnect_pin(handle, Int32(page), p.x, p.y, unitsPerPoint)
    }
    func straighten(page: Int) { cl_edit_straighten(handle, Int32(page)) }
    @discardableResult
    func beginTidy(page: Int, mode: Int) -> Bool { cl_edit_tidy_begin(handle, Int32(page), Int32(mode)) }
    func endTidy(keep: Bool) { cl_edit_tidy_end(handle, keep) }
    var tidyActive: Bool { cl_edit_tidy_active(handle) }
    /// The window showing a Tidy Up preview: keeps it as an undo step, as
    /// Return does (CanvasController sets it when the preview goes up).
    var keepTidyPreview: (() -> Void)?
    /// Whether the window's document was told the preview on show is an
    /// unsaved change (CanvasController.countTidyPreview), so a clean
    /// circuit with a preview up is edited, and Escape makes it clean again.
    var tidyCountedEdited = false
    /// Before any save: Tidy Up's preview on show is kept first, as any
    /// other key keeps it, so what's saved is an undo step and the file and
    /// the window agree. (Saved as a preview, autosave wrote the previewed
    /// spots with no undo step: Escape then put the parts back with the
    /// file saying otherwise. And a clean circuit's preview wasn't an edit,
    /// so closing the window dropped it.)
    func keepTidyForSave() {
        guard tidyActive else { return }
        keepTidyPreview?()
        if tidyActive { endTidy(keep: true) }   // no window to tell (the next edit mirrors the step)
    }
    var tidyMode: Int { Int(cl_edit_tidy_mode(handle)) }

    // The inspector.
    struct Setting: Identifiable {
        let label: String, name: String, type: String, value: String
        let min: Double, max: Double
        var id: String { name }
    }
    func singleSelectedGate(page: Int) -> Int? {
        let g = cl_edit_single_gate(handle, Int32(page))
        return g < 0 ? nil : g
    }
    func caption(ofGate gate: Int) -> String { String(cString: cl_gate_caption(handle, gate)) }
    func libraryName(ofGate gate: Int) -> String { String(cString: cl_gate_library_name(handle, gate)) }
    func settings(ofGate gate: Int) -> [Setting] {
        (0..<Int(cl_gate_setting_count(handle, gate))).compactMap { i in
            var s = CLGateSetting()
            guard cl_gate_setting(handle, gate, Int32(i), &s) else { return nil }
            return Setting(label: String(cString: s.label), name: String(cString: s.name),
                           type: String(cString: s.type), value: String(cString: s.value),
                           min: s.min, max: s.max)
        }
    }
    func setSetting(gate: Int, name: String, value: String) { cl_gate_set_setting(handle, gate, name, value) }

    /// What loading had to say, warnings flagged.
    var loadNotices: [(text: String, warning: Bool)] {
        (0..<Int(cl_document_notice_count(handle))).map {
            (String(cString: cl_document_notice(handle, Int32($0))), cl_document_notice_is_warning(handle, Int32($0)))
        }
    }

    /// World-space extent of a page, y up; nil when the page is empty.
    func bounds(ofPage page: Int) -> CGRect? {
        var l = 0.0, b = 0.0, r = 0.0, t = 0.0
        guard cl_document_page_bounds(handle, Int32(page), &l, &b, &r, &t) else { return nil }
        return CGRect(x: l, y: b, width: r - l, height: t - b)
    }

    /// The drawing's extent on a page (widths included), nil without one.
    func inkBounds(ofPage page: Int) -> CGRect? {
        var l = 0.0, b = 0.0, r = 0.0, t = 0.0
        guard cl_ink_bounds(handle, Int32(page), &l, &b, &r, &t) else { return nil }
        return CGRect(x: l, y: b, width: r - l, height: t - b)
    }

    /// What Zoom to Fit shows: the circuit and, while it's shown, the drawing.
    func fitBounds(ofPage page: Int) -> CGRect? {
        let circuit = bounds(ofPage: page)
        guard inkShown, let ink = inkBounds(ofPage: page) else { return circuit }
        return circuit.map { $0.union(ink) } ?? ink
    }

    // MARK: Drawing and notes

    var inkShown: Bool { cl_ink_shown(handle) }
    func setInkShown(_ shown: Bool) { cl_ink_set_shown(handle, shown) }
    var hasInk: Bool { cl_ink_any(handle) }
    func inkStrokeCount(page: Int) -> Int { Int(cl_ink_stroke_count(handle, Int32(page))) }
    /// The student's notes ("" for none).
    var notes: String {
        get { String(cString: cl_notes(handle)) }
        set { cl_notes_set(handle, newValue) }
    }
}

/// A circuit file. Opening builds the engine's copy; saving asks the engine
/// for the file text, written exactly as the wx app writes it. macOS's own
/// document handling supplies autosave, the edited dot and version history.
final class CircuitDocument: ReferenceFileDocument {
    typealias Snapshot = Data

    static var readableContentTypes: [UTType] { [.cedarLogicCircuit] }
    static var writableContentTypes: [UTType] { [.cedarLogicCircuit] }

    let core: CoreDocument

    /// A new, empty circuit.
    init() {
        // New from Template: the next new circuit starts as the template.
        if let text = Templates.pendingText, let doc = try? CoreDocument(data: Data(text.utf8)) {
            doc.libraryName = Templates.pendingName
            core = doc
        } else if !Templates.nextIsBlank, let text = Self.defaultTemplateText(), let doc = try? CoreDocument(data: Data(text.utf8)) {
            // Settings > General > New circuits.
            core = doc
        } else {
            core = CoreDocument()
        }
        Templates.pendingText = nil
        Templates.pendingName = nil
        Templates.nextIsBlank = false
    }

    /// The template new circuits start from, if one's chosen.
    private static func defaultTemplateText() -> String? {
        guard Thread.isMainThread, let id = UserDefaults.standard.string(forKey: "cl.newTemplate"), !id.isEmpty else { return nil }
        return MainActor.assumeIsolated { Templates.template(id: id)?.text }
    }

    init(configuration: ReadConfiguration) throws {
        guard let data = configuration.file.regularFileContents else {
            throw CocoaError(.fileReadCorruptFile)
        }
        core = try CoreDocument(data: data)
        // Read again because sync replaced it: where the window was looking.
        ReloadStore.apply(to: core)
    }

    func snapshot(contentType: UTType) throws -> Data {
        core.keepTidyForSave()   // any save: autosave, Save, Close, Sync
        return Data(core.saveText().utf8)
    }

    func fileWrapper(snapshot: Data, configuration: WriteConfiguration) throws -> FileWrapper {
        FileWrapper(regularFileWithContents: snapshot)
    }
}

/// The gate library, for the palette.
enum GateLibrary {
    struct Category: Identifiable, Hashable {
        let index: Int
        let name: String
        /// The library's names start with a sort prefix ("A - Basic Gates");
        /// the palette shows what follows it.
        var title: String {
            if let r = name.range(of: " - ") { return String(name[r.upperBound...]) }
            return name
        }
        var id: Int { index }
    }
    struct Gate: Identifiable, Hashable {
        let name: String
        let caption: String
        var id: String { name }
    }

    static var categories: [Category] {
        (0..<Int(cl_library_category_count())).map { Category(index: $0, name: String(cString: cl_library_category(Int32($0)))) }
    }

    static func gates(in category: Category) -> [Gate] {
        (0..<Int(cl_library_gate_count(Int32(category.index)))).map {
            let name = String(cString: cl_library_gate(Int32(category.index), Int32($0)))
            return Gate(name: name, caption: String(cString: cl_library_gate_caption(name)))
        }
    }

    /// A category's gates in the side panel's order (CL_PALETTE_SORT_),
    /// less those the panel's Parts hides (CL_PALETTE_PARTS_).
    static func gates(in category: Category, sort: Int, parts: Int = 0) -> [Gate] {
        let all = gates(in: category)
        guard sort != 0 || parts != 0 else { return all }
        var order = [Int32](repeating: 0, count: all.count)
        let n = Int(cl_library_palette_gates(Int32(category.index), Int32(sort), Int32(parts), &order, Int32(order.count)))
        guard n <= all.count else { return all }
        return order.prefix(n).map { all[Int($0)] }
    }

    /// Whether the panel offers a library gate under Parts (NAND only...).
    static func offered(_ name: String, parts: Int) -> Bool {
        parts == 0 || cl_library_gate_offered(name, Int32(parts))
    }

    /// The categories the panel lists: in your order, without those Parts
    /// leaves empty (NAND only shows three).
    static func categories(order saved: String, parts: Int) -> [Category] {
        let list = categories(order: saved)
        guard parts != 0 else { return list }
        return list.filter { cl_library_palette_gates(Int32($0.index), 0, Int32(parts), nil, 0) > 0 }
    }

    /// The categories in the order the side panel lists them: `saved` is
    /// their titles one per line (Prefs.paletteCategoryOrder).
    static func categories(order saved: String) -> [Category] {
        let all = categories
        guard !saved.isEmpty else { return all }
        var order = [Int32](repeating: 0, count: all.count)
        let n = Int(cl_library_category_order(saved, &order, Int32(order.count)))
        guard n == all.count else { return all }
        return order.map { all[Int($0)] }
    }

    /// `saved` with the category `index` moved one place up (-1) or down
    /// (+1); "" again when that's the library's order.
    static func moving(_ index: Int, by step: Int, in saved: String) -> String? {
        var list = categories(order: saved)
        guard let at = list.firstIndex(where: { $0.index == index }), list.indices.contains(at + step) else { return nil }
        list.swapAt(at, at + step)
        return orderText(list)
    }

    /// The text Prefs keeps for an order ("" for the library's own).
    static func orderText(_ list: [Category]) -> String {
        list.map(\.index) == categories.map(\.index) ? "" : list.map(\.title).joined(separator: "\n")
    }
}
