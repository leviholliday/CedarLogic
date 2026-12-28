// Editing a page in the native Mac front end. Each edit is made with the same
// command classes the wx canvas uses (src/gui/command), submitted to the
// circuit's undo stack, so an edit -- and its undo -- does exactly what it does
// in the wx app. The gesture logic follows GUICanvas::mouseLeftDown /
// OnMouseMove / OnMouseUp for the parts it covers.

#include "DocumentImpl.h"
#include <set>
#include "GateLibrary.h"
#include "guiGate.h"
#include "guiWire.h"
#include "klsClipboard.h"
#include "NativeScene.h"
#include "CircuitEdits.h"
#include "render/Scene.h"
#include "command/cmdCreateGate.h"
#include "command/cmdInk.h"
#include "command/cmdDeleteWire.h"
#include "command/cmdConnectWire.h"
#include "command/cmdCreateWire.h"
#include "command/cmdDisconnectWire.h"
#include "command/cmdTidy.h"
#include "command/cmdWireSegDrag.h"
#include "command/cmdDeleteSelection.h"
#include "command/cmdMoveGate.h"
#include "command/cmdMoveSelection.h"
#include "command/cmdMoveWire.h"
#include "command/cmdPasteBlock.h"
#include "command/cmdSetParams.h"

#include <algorithm>
#include <map>
#include <cfloat>
#include <cstdlib>
#include <cmath>
#include <sstream>
#include "ApiGuard.h"

namespace {

const float kGrid = 0.5f;                 // gates snap to half a grid square
const float kHoverPoints = 5.0f;          // how near a wire counts (WIRE_HOVER_SCREEN_DELTA)
const float kDragPoints = 6.0f;           // how far before a press is a drag (DRAG_START_SCREEN_DELTA)
const float kPinPoints = 5.0f;            // how near a pin counts (HOTSPOT_SCREEN_DELTA)
const float kPinBoxPoints = 3.0f;         // the pin highlight's half-size (HOTSPOT_SCREEN_RADIUS)

GLPoint2f snap(GLPoint2f p) {
	return GLPoint2f(kGrid * std::floor(p.x / kGrid + 0.5f), kGrid * std::floor(p.y / kGrid + 0.5f));
}

// Tag a command with its page, then run it and put it on the undo stack (what
// GUICanvas::submitCommand does).
void submit(CLDocument* doc, GUICanvas* page, klsCommand* cmd) {
	cmd->setCanvas(page);
	doc->circuit.GetCommandProcessor()->Submit(cmd);
	doc->edited = true;
}

// The gate whose body is under a point; the smallest one when several overlap
// (a gate drawn inside another).
guiGate* gateAt(GUICanvas* page, float x, float y) {
	guiGate* best = nullptr;
	float bestArea = FLT_MAX;
	for (auto& g : *page->getGateList()) {
		if (!g.second) continue;
		klsBBox b = g.second->getSelectionBBox();
		if (b.empty()) b = g.second->getBBox();
		if (!b.contains(GLPoint2f(x, y))) continue;
		const float area = (b.getRight() - b.getLeft()) * (b.getTop() - b.getBottom());
		if (area < bestArea) { bestArea = area; best = g.second; }
	}
	return best;
}

guiWire* wireAt(GUICanvas* page, float x, float y, float delta) {
	for (auto& w : *page->getWireList())
		if (w.second && w.second->hover(x, y, delta)) return w.second;
	return nullptr;
}

void selectedIds(GUICanvas* page, std::vector<unsigned long>& gates, std::vector<unsigned long>& wires) {
	for (auto& g : *page->getGateList()) if (g.second && g.second->isSelected()) gates.push_back(g.first);
	for (auto& w : *page->getWireList()) if (w.second && w.second->isSelected()) wires.push_back(w.first);
	std::sort(gates.begin(), gates.end());
	std::sort(wires.begin(), wires.end());
}

// The pins a wire holds, or a saved shape of it records, sorted.
std::vector<std::pair<unsigned long, std::string>> pinsOf(const SegmentMap& m) {
	std::vector<std::pair<unsigned long, std::string>> out;
	for (const auto& s : m) for (const wireConnection& c : s.second.connections) out.emplace_back(c.gid, c.connection);
	std::sort(out.begin(), out.end());
	return out;
}
std::vector<std::pair<unsigned long, std::string>> pinsOf(guiWire* w) {
	std::vector<std::pair<unsigned long, std::string>> out;
	for (const wireConnection& c : w->getConnections()) out.emplace_back(c.gid, c.connection);
	std::sort(out.begin(), out.end());
	return out;
}

// A move of the selection, as one undo step, that also gives every wire the
// move reshaped (the ones moved whole and the ones that only end on a moving
// part) its exact shape back: Undo the one from before the move, Redo the one
// it was dropped with. Moving the parts back reshapes those wires on its
// own, which isn't the shape they had (the bends a student dragged in went
// elsewhere). A shape is only put back on a wire still holding exactly the
// pins it records; any other wire is left as the parts' move leaves it.
class MoveCommand : public klsCommand {
public:
	struct Place { unsigned long id; float fromX, fromY, toX, toY; };
	MoveCommand(GUICircuit* circuit, cmdMoveSelection* move, std::vector<Place> places,
	            std::map<unsigned long, SegmentMap> before, std::map<unsigned long, SegmentMap> after)
		: klsCommand(true, "Move Selection"), move(move), places(std::move(places)), before(std::move(before)),
		  after(std::move(after)) { gCircuit = circuit; }
	bool Do() override {
		if (applied) { applied = false; return true; }   // the drop already did it
		move->Do();
		// Exactly where they were dropped (moving by -d then +d leaves float
		// noise: a part a millionth off the grid).
		for (const Place& p : places) if (guiGate* g = gCircuit->getGate(p.id)) g->setGLcoords(p.toX, p.toY, true);
		put(after);
		return true;
	}
	bool Undo() override {
		move->Undo();
		for (const Place& p : places) if (guiGate* g = gCircuit->getGate(p.id)) g->setGLcoords(p.fromX, p.fromY, true);
		put(before);
		return true;
	}
private:
	void put(const std::map<unsigned long, SegmentMap>& shapes) {
		for (const auto& e : shapes) {
			guiWire* w = gCircuit->getWire(e.first);
			if (w != nullptr && !e.second.empty() && pinsOf(e.second) == pinsOf(w)) w->setSegmentMap(e.second);
		}
	}
	std::unique_ptr<cmdMoveSelection> move;
	std::vector<Place> places;
	std::map<unsigned long, SegmentMap> before, after;
	bool applied = true;
};

// The wires that end on one of these gates but aren't among `whole` (moved
// whole): they reshape as the gates move. Their shapes now.
std::vector<WireState> attachedWires(CLDocument* doc, const std::vector<GateState>& gates, const std::vector<WireState>& whole) {
	std::set<unsigned long> seen;
	for (auto& ws : whole) seen.insert(ws.id);
	std::vector<WireState> out;
	for (auto& gs : gates) {
		guiGate* gt = doc->circuit.getGate(gs.id);
		if (gt == nullptr) continue;
		for (auto& hs : gt->getHotspotList()) {
			if (!gt->isConnected(hs.first)) continue;
			guiWire* w = gt->getConnection(hs.first);
			if (w == nullptr || !seen.insert(w->getID()).second) continue;
			out.emplace_back((unsigned int)w->getID(), GLPoint2f(), w->getSegmentMap());
		}
	}
	return out;
}

// Record a move of the selection by `delta`, already made, as one undo step
// (attached: the shapes before the move of the wires that end on the moving
// parts).
void commitMove(CLDocument* doc, GUICanvas* page, std::vector<GateState>& moved,
                std::vector<WireState>& movedWires, const std::vector<WireState>& attached, GLPoint2f delta) {
	if (moved.empty()) return;
	for (auto& gs : moved) if (guiGate* g = doc->circuit.getGate(gs.id)) g->updateConnectionMerges();
	std::map<unsigned long, SegmentMap> before, after;
	for (auto& ws : movedWires) before[ws.id] = ws.oldWireTree;
	for (auto& ws : attached) before.emplace(ws.id, ws.oldWireTree);
	// The wires stretch with the parts, a pin at a time, and the merge after
	// tidies them. Now and then (several pins of one part on one wire, runs
	// left lying along each other) that left a wire in two pieces, or a pin
	// off its end, until Save and Reopen. Such a wire is routed fresh from its
	// pins instead -- the pins are what it means -- as part of this step.
	for (auto& e : before)
		if (guiWire* w = doc->circuit.getWire(e.first))
			if (!w->isSoundShape()) w->straightenRoute();
	for (auto& e : before) if (guiWire* w = doc->circuit.getWire(e.first)) after[e.first] = w->getSegmentMap();
	std::vector<MoveCommand::Place> places;
	for (auto& gs : moved) {
		float x = gs.x + delta.x, y = gs.y + delta.y;
		if (guiGate* g = doc->circuit.getGate(gs.id)) g->getGLcoords(x, y);
		places.push_back({ gs.id, gs.x, gs.y, x, y });
	}
	cmdMoveSelection* mc = new cmdMoveSelection(&doc->circuit, moved, movedWires,
		moved[0].x, moved[0].y, moved[0].x + delta.x, moved[0].y + delta.y);
	submit(doc, page, new MoveCommand(&doc->circuit, mc, std::move(places), std::move(before), std::move(after)));
	page->collisionUpdate();
}

// A wire with an end on a part locked in place: it isn't carried along whole
// (that would pull it off the locked pin); a moving gate drags its own end.
bool touchesLocked(CLDocument* doc, guiWire* w) {
	for (const wireConnection& c : w->getConnections())
		if (guiGate* g = doc->circuit.getGate(c.gid)) if (g->isLocked()) return true;
	return false;
}

// What a move takes along: the selection, less the parts locked in place
// (noted in doc->lockedHeld) and the wires on them.
void snapshotSelection(CLDocument* doc, GUICanvas* page, std::vector<GateState>& gates, std::vector<WireState>& wires) {
	for (auto& g : *page->getGateList()) {
		if (!g.second || !g.second->isSelected()) continue;
		if (g.second->isLocked()) { doc->lockedHeld = true; continue; }
		float x, y;
		g.second->getGLcoords(x, y);
		gates.push_back(GateState(g.first, x, y, true));
	}
	for (auto& w : *page->getWireList())
		if (w.second && w.second->isSelected() && !touchesLocked(doc, w.second))
			wires.push_back(WireState(w.first, w.second->getCenter(), w.second->getSegmentMap()));
}

std::string scratch;   // backs returned strings until the next call

// A pin within `delta` of a point: the gate and pin name, or false.
bool pinAt(GUICanvas* page, float x, float y, float delta, unsigned long& gate, std::string& pin) {
	for (auto& g : *page->getGateList()) {
		if (!g.second) continue;
		klsBBox b = g.second->getBBox();
		b.extendTop(delta); b.extendBottom(delta); b.extendLeft(delta); b.extendRight(delta);
		if (!b.contains(GLPoint2f(x, y))) continue;
		const std::string hs = g.second->checkHotspots(x, y, delta);
		if (!hs.empty()) { gate = g.first; pin = hs; return true; }
	}
	return false;
}

// A pinned-down point for the wire code's segment hit tests (the wx canvas's
// snapMouse).
struct PointObject : klsCollisionObject {
	explicit PointObject(GLPoint2f p) : klsCollisionObject(COLL_MOUSEBOX) {
		klsBBox b; b.addPoint(p); setBBox(b);
	}
};

// Any edit keeps a Tidy Up on show, as it does in the wx app.
void settleTidy(CLDocument* doc) {
	if (doc && doc->tidy.active) cl_edit_tidy_end(doc, true);
}

// Finish a connection at a point: to a pin there, or to a wire. Returns
// whether one was made.
bool finishConnection(CLDocument* doc, GUICanvas* page, float x, float y) {
	EditGesture& g = doc->gesture;
	klsCommand* cmd = nullptr;
	unsigned long gate = 0;
	std::string pin;
	if (pinAt(page, x, y, g.hoverDelta, gate, pin) && !(gate == g.srcGate && pin == g.srcPin)) {
		cmd = edits::gateConnection(&doc->circuit, page, g.srcGate, g.srcPin, gate, pin);
	} else if (guiWire* w = wireAt(page, x, y, g.hoverDelta)) {
		cmd = edits::gateWireConnection(&doc->circuit, page, g.srcGate, g.srcPin, w->getID());
	}
	if (cmd == nullptr) return false;
	submit(doc, page, cmd);
	page->collisionUpdate();
	return true;
}

// Runs a group of commands as one undo step.
class CommandGroup : public klsCommand {
public:
	explicit CommandGroup(const char* name) : klsCommand(true, name) {}
	std::vector<std::unique_ptr<klsCommand>> parts;
	bool done = true;   // the parts arrive already applied
	// The shapes of the wires the parts made or joined, as they are once the
	// group is recorded. Redoing a connection routes its wire afresh from where
	// the pins are now, which needn't be the shape it had: a connection made
	// mid-move (C) was routed where the part was then and stretched as the part
	// moved on. Redo puts these back, on a wire still holding exactly those pins.
	std::map<unsigned long, SegmentMap> shapes;
	void recordShapes(GUICircuit* circuit) {
		for (auto& c : parts) {
			unsigned long id = 0;
			if (auto* cw = dynamic_cast<cmdCreateWire*>(c.get())) { if (!cw->getWireIds().empty()) id = cw->getWireIds()[0]; }
			else if (auto* cc = dynamic_cast<cmdConnectWire*>(c.get())) id = cc->getWireId();
			if (guiWire* w = id ? circuit->getWire(id) : nullptr) shapes[w->getID()] = w->getSegmentMap();
		}
		gCircuit = circuit;
	}
	bool Do() override {
		if (!done) {
			for (auto& c : parts) c->Do();
			for (const auto& e : shapes) {
				guiWire* w = gCircuit ? gCircuit->getWire(e.first) : nullptr;
				if (w != nullptr && !e.second.empty() && pinsOf(e.second) == pinsOf(w)) w->setSegmentMap(e.second);
			}
		}
		done = true;
		return true;
	}
	bool Undo() override {
		for (auto it = parts.rbegin(); it != parts.rend(); ++it) (*it)->Undo();
		done = false;
		return true;
	}
};

// Lock in Place, Unlock and Unlock All Parts: sets or takes off each part's
// LOCKED (guiGate::setLocked). Holds only the parts it changes, so its undo
// is the opposite. Not sent to the simulator: it's the editor's, not the
// circuit's.
class LockCommand : public klsCommand {
public:
	LockCommand(GUICircuit* circuit, std::vector<unsigned long> ids, bool lock, const char* name)
		: klsCommand(true, name), ids(std::move(ids)), lock(lock) { gCircuit = circuit; }
	bool Do() override { apply(lock); return true; }
	bool Undo() override { apply(!lock); return true; }
private:
	std::vector<unsigned long> ids;
	bool lock;
	void apply(bool on) {
		for (unsigned long id : ids) if (guiGate* g = gCircuit->getGate(id)) g->setLocked(on);
	}
};

// GUICanvas::findNearbyConnections: each free pin of a selected gate that has
// exactly one clearly-closest free pin on a gate that isn't moving, within
// 20 points. Near ties connect nothing.
struct Nearby { unsigned long srcGate; std::string srcPin; unsigned long dstGate; std::string dstPin; float dist; };
// Mid-move (`moving`), a selected part locked in place isn't moving: it can be
// connected to, not from.
std::vector<Nearby> findNearby(GUICanvas* page, float radius, bool moving) {
	const float tie = 1.1f;
	auto isMoving = [moving](guiGate* g) { return g->isSelected() && !(moving && g->isLocked()); };

	// The free pins that could be connected to, each placed once, in the order
	// the page lists them; then a grid of cells twice the radius across, so
	// each moving pin looks only at the 3 x 3 cells around it. (Every pin
	// against every pin took minutes with a few thousand parts on a page.)
	// A pin outside the cells is more than the radius away, and the pins in
	// them are tried in the page's order, so the result is the same as trying
	// them all: ties go the same way.
	struct Pin { guiGate* gate; std::string name; float x, y; };   // (getHotspotList is a copy)
	std::vector<Pin> targets;
	for (auto& de : *page->getGateList()) {
		guiGate* dst = de.second;
		if (dst == nullptr || isMoving(dst)) continue;
		for (auto& dhs : dst->getHotspotList()) {
			if (dst->isConnected(dhs.first)) continue;
			Pin p{ dst, dhs.first, 0, 0 };
			dst->getHotspotCoords(dhs.first, p.x, p.y);
			targets.push_back(p);
		}
	}
	const double cell = (std::max)(2.0 * (double)radius, 1e-3);
	// A cell's key; false for a place too far out (or not a number) for one.
	auto cellOf = [cell](float x, float y, long long& cx, long long& cy) {
		const double fx = std::floor(x / cell), fy = std::floor(y / cell);
		if (!(std::fabs(fx) < 1e15 && std::fabs(fy) < 1e15)) return false;
		cx = (long long)fx;
		cy = (long long)fy;
		return true;
	};
	auto key = [](long long cx, long long cy) { return std::make_pair(cx, cy); };
	std::map<std::pair<long long, long long>, std::vector<size_t>> grid;
	std::vector<size_t> anywhere;   // pins with no cell: tried by every pin
	for (size_t i = 0; i < targets.size(); i++) {
		long long cx, cy;
		if (cellOf(targets[i].x, targets[i].y, cx, cy)) grid[key(cx, cy)].push_back(i);
		else anywhere.push_back(i);
	}

	std::vector<Nearby> cands;
	std::vector<size_t> pool;
	for (auto& se : *page->getGateList()) {
		guiGate* src = se.second;
		if (src == nullptr || !isMoving(src)) continue;
		for (auto& shs : src->getHotspotList()) {
			if (src->isConnected(shs.first)) continue;
			float sx, sy;
			src->getHotspotCoords(shs.first, sx, sy);
			pool = anywhere;
			long long cx, cy;
			if (cellOf(sx, sy, cx, cy)) {
				for (long long gx = cx - 1; gx <= cx + 1; gx++)
					for (long long gy = cy - 1; gy <= cy + 1; gy++) {
						auto it = grid.find(key(gx, gy));
						if (it != grid.end()) pool.insert(pool.end(), it->second.begin(), it->second.end());
					}
			} else {
				pool.resize(targets.size());
				for (size_t i = 0; i < pool.size(); i++) pool[i] = i;
			}
			std::sort(pool.begin(), pool.end());
			pool.erase(std::unique(pool.begin(), pool.end()), pool.end());
			guiGate* best = nullptr;
			std::string bestPin;
			float bestDist = -1, second = -1;
			for (size_t i : pool) {
				const Pin& t = targets[i];
				const float d = std::sqrt((t.x - sx) * (t.x - sx) + (t.y - sy) * (t.y - sy));
				if (d > radius) continue;
				if (bestDist < 0 || d < bestDist) { second = bestDist; bestDist = d; best = t.gate; bestPin = t.name; }
				else if (second < 0 || d < second) second = d;
			}
			if (best == nullptr) continue;
			if (second >= 0 && second < bestDist * tie) continue;
			cands.push_back({ src->getID(), shs.first, best->getID(), bestPin, bestDist });
		}
	}
	std::vector<Nearby> out;
	for (size_t i = 0; i < cands.size(); i++) {
		bool keep = true;
		for (size_t j = 0; j < cands.size() && keep; j++) {
			if (i == j || cands[j].dstGate != cands[i].dstGate || cands[j].dstPin != cands[i].dstPin) continue;
			if (cands[j].dist * tie > cands[i].dist && cands[i].dist * tie > cands[j].dist) keep = false;
			else if (cands[j].dist < cands[i].dist) keep = false;
		}
		if (keep) out.push_back(cands[i]);
	}
	return out;
}

// Make those connections as one undo step. Returns how many.
int connectNearby(CLDocument* doc, GUICanvas* page, float unitsPerPoint, bool moving) {
	page->collisionUpdate();
	std::vector<Nearby> found = findNearby(page, 20.0f * unitsPerPoint, moving);
	if (found.empty()) return 0;
	CommandGroup* group = new CommandGroup("Connect");
	for (const Nearby& n : found) {
		klsCommand* cmd = edits::gateConnection(&doc->circuit, page, n.srcGate, n.srcPin, n.dstGate, n.dstPin);
		if (cmd == nullptr) continue;
		cmd->setCanvas(page);
		cmd->Do();
		group->parts.emplace_back(cmd);
	}
	const int made = (int)group->parts.size();
	if (made == 0) { delete group; return 0; }
	group->recordShapes(&doc->circuit);
	submit(doc, page, group);
	page->collisionUpdate();
	return made;
}

// Mid-move C connections, onto the undo stack as one step (above the move,
// so the first undo takes back just the connection).
void flushPendingConnects(CLDocument* doc, GUICanvas* page, EditGesture& g) {
	if (g.pendingConnects.empty()) return;
	CommandGroup* group = new CommandGroup("Connect");
	for (klsCommand* c : g.pendingConnects) group->parts.emplace_back(c);
	g.pendingConnects.clear();
	group->recordShapes(&doc->circuit);
	submit(doc, page, group);
}

// Take them back, newest first (Escape, or the whole move cancelled).
int discardPendingConnects(CLDocument* doc, EditGesture& g) {
	const int n = (int)g.pendingConnects.size();
	for (auto it = g.pendingConnects.rbegin(); it != g.pendingConnects.rend(); ++it) {
		(*it)->Undo();
		delete *it;
	}
	g.pendingConnects.clear();
	if (n > 0) if (GUICanvas* p = doc->page(g.page)) p->collisionUpdate();
	return n;
}

// Drop what's being moved: record the move, then connect what landed next
// to a free pin (the wx canvas's forgiving connect on drop).
void finishMove(CLDocument* doc, GUICanvas* page, EditGesture& g) {
	if (g.lastDelta.x == 0 && g.lastDelta.y == 0) {
		// Dropped where it started (dragged away and back, or a paste dropped
		// where it began to float): no move to record, so nothing tidied the
		// wires on the parts, which were stretched on the way and kept a jog of
		// no length where they bent. The next open merges that away, so Save,
		// Open, Save changed the file. The parts are where they were, so those
		// wires get the shapes they had (on a wire still holding those pins);
		// one joined to them since (C mid-move) is merged, as a drop elsewhere
		// merges it (commitMove).
		std::set<unsigned long> known;
		auto put = [&](const std::vector<WireState>& shapes) {
			for (auto& ws : shapes) {
				known.insert(ws.id);
				if (guiWire* w = doc->circuit.getWire(ws.id))
					if (!ws.oldWireTree.empty() && pinsOf(ws.oldWireTree) == pinsOf(w)) w->setSegmentMap(ws.oldWireTree);
			}
		};
		put(g.preMoveWire);
		put(g.preMoveAttached);
		for (auto& gs : g.preMove) {
			guiGate* gt = doc->circuit.getGate(gs.id);
			if (gt == nullptr) continue;
			for (auto& hs : gt->getHotspotList()) {
				if (!gt->isConnected(hs.first)) continue;
				guiWire* w = gt->getConnection(hs.first);
				if (w != nullptr && known.insert(w->getID()).second) w->endSegDrag();
			}
		}
	}
	if (g.lastDelta.x != 0 || g.lastDelta.y != 0 || g.floating) {
		if (g.lastDelta.x != 0 || g.lastDelta.y != 0)
			commitMove(doc, page, g.preMove, g.preMoveWire, g.preMoveAttached, g.lastDelta);
		connectNearby(doc, page, g.unitsPerPoint, true);
	}
	flushPendingConnects(doc, page, g);
}


// Colour, Default and Apply to All: each part's COLOR before and after
// (guiGate::setOwnColor; "" is none). Not sent to the simulator: it's how a
// part looks, not what it does.
class ColorCommand : public klsCommand {
public:
	struct Change { unsigned long id; std::string before, after; };
	ColorCommand(GUICircuit* circuit, std::vector<Change> changes, const char* name)
		: klsCommand(true, name), changes(std::move(changes)) { gCircuit = circuit; }
	bool Do() override { for (auto& c : changes) set(c.id, c.after); return true; }
	bool Undo() override { for (auto& c : changes) set(c.id, c.before); return true; }
private:
	std::vector<Change> changes;
	void set(unsigned long id, const std::string& v) {
		guiGate* g = gCircuit->getGate(id);
		if (g == nullptr) return;
		if (v.empty()) g->getAllGUIParams()->erase("COLOR");
		else (*g->getAllGUIParams())["COLOR"] = v;
	}
};

}  // namespace

// Something else is about to change the circuit while a gesture is still under
// way: a key pressed mid-drag, a paste or new part still following the
// pointer, a press whose drag never got its release. Finish the gesture first
// (`keep`: what it moved goes on the undo stack, as its release would have
// done), or put it back (Undo and Redo). Left as it was, the gesture would
// later record a move of parts the edit removed or renumbered, and the
// connections C made mid-move would stay applied with no undo step.
void clEndGesture(CLDocument* doc, bool keep) {
	if (doc == nullptr) return;
	EditGesture& g = doc->gesture;
	if (g.mode == EditGesture::None) return;
	GUICanvas* page = doc->page(g.page);
	if (!keep || page == nullptr) { cl_edit_cancel(doc); return; }
	if (g.mode == EditGesture::Moving) {
		finishMove(doc, page, g);
	} else if (g.mode == EditGesture::WireSeg) {
		if (guiWire* w = doc->circuit.getWire(g.wire)) {
			if (g.moved) {
				w->endSegDrag();
				submit(doc, page, new cmdWireSegDrag(&doc->circuit, page, g.wire));
			} else {
				w->setSegmentMap(w->getOldSegmentMap());
			}
		}
	}
	discardPendingConnects(doc, g);   // none left after a move; a stray set otherwise
	page->collisionUpdate();
	g = EditGesture();
}

namespace {
// Any edit first finishes a gesture still under way (see clEndGesture).
void settleGesture(CLDocument* doc) { clEndGesture(doc, true); }
}  // namespace

extern "C" {

int cl_edit_press(CLDocument* doc, int pageIndex, double x, double y, int modifiers, double unitsPerPoint) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return CL_PRESS_NOTHING;
	EditGesture& g = doc->gesture;
	doc->lockedHeld = false;
	// The click that ends a click-started connection: connect to what's
	// there, or cancel on nothing.
	// A gesture belongs to its page. In a split view the other side is
	// another page whose points mean nothing to it: a click there leaves a
	// floating gate where it was, drops an unfinished wire, and then acts on
	// that side as usual.
	// A drag whose release never came (the window lost the mouse-up) is
	// finished as its release would have finished it.
	if (g.page != pageIndex || !((g.mode == EditGesture::Moving && g.floating) || (g.mode == EditGesture::Connect && g.sticky)))
		clEndGesture(doc, true);
	if (g.mode == EditGesture::Connect && g.sticky) {
		if (GUICanvas* p = doc->page(g.page)) finishConnection(doc, p, (float)x, (float)y);
		g = EditGesture();
		return CL_PRESS_PART;
	}
	// The click that drops a floating paste or gate.
	if (g.mode == EditGesture::Moving && g.floating) {
		cl_edit_drag(doc, x, y);
		if (GUICanvas* p = doc->page(g.page)) { finishMove(doc, p, g); p->collisionUpdate(); }
		g = EditGesture();
		return CL_PRESS_PART;
	}
	settleTidy(doc);
	g = EditGesture();
	g.page = pageIndex;
	g.start = GLPoint2f((float)x, (float)y);
	g.dragSlop = (float)(kDragPoints * unitsPerPoint);
	g.hoverDelta = (float)(kPinPoints * unitsPerPoint);
	g.unitsPerPoint = (float)unitsPerPoint;
	g.current = g.start;
	const bool shift = modifiers & CL_MOD_SHIFT;

	// A pin: start a wire from it.
	{
		unsigned long gate = 0;
		std::string pin;
		if (!shift && pinAt(page, (float)x, (float)y, g.hoverDelta, gate, pin)) {
			page->unselectAllGates();
			page->unselectAllWires();
			g.mode = EditGesture::Connect;
			g.srcGate = gate;
			g.srcPin = pin;
			return CL_PRESS_PART;
		}
	}

	if (guiGate* gate = gateAt(page, (float)x, (float)y)) {
		g.onGate = true;
		g.gate = gate->getID();
		if (shift) {
			if (gate->isSelected()) { gate->unselect(); g.toggledOff = true; }
			else gate->select();
		} else if (!gate->isSelected()) {
			page->unselectAllGates();
			page->unselectAllWires();
			gate->select();
		}
		g.mode = g.toggledOff ? EditGesture::None : EditGesture::Pressed;
		return CL_PRESS_PART;
	}
	if (guiWire* wire = wireAt(page, (float)x, (float)y, (float)(kHoverPoints * unitsPerPoint))) {
		if (shift) {
			if (wire->isSelected()) { wire->unselect(); g.toggledOff = true; }
			else wire->select();
			g.mode = g.toggledOff ? EditGesture::None : EditGesture::Pressed;
			return CL_PRESS_PART;
		}
		// Part of a bigger selection: a drag moves all of it. Otherwise the
		// press picks the wire, and a drag reshapes the segment under it.
		int selected = 0;
		for (auto& e : *page->getGateList()) if (e.second && e.second->isSelected()) selected++;
		for (auto& e : *page->getWireList()) if (e.second && e.second->isSelected()) selected++;
		if (wire->isSelected() && selected > 1) {
			g.mode = EditGesture::Pressed;
			return CL_PRESS_PART;
		}
		page->unselectAllGates();
		page->unselectAllWires();
		wire->select();
		PointObject at(snap(g.start));
		if (wire->startSegDrag(&at)) {
			g.mode = EditGesture::WireSeg;
			g.wire = wire->getID();
		} else {
			g.mode = EditGesture::Pressed;
		}
		return CL_PRESS_PART;
	}
	if (!shift) {
		page->unselectAllGates();
		page->unselectAllWires();
	}
	g.mode = EditGesture::BoxSelect;
	g.box.reset();
	return CL_PRESS_BOX;
} CL_API_CATCH

void cl_edit_drag(CLDocument* doc, double x, double y) try {
	if (doc == nullptr) return;
	EditGesture& g = doc->gesture;
	GUICanvas* page = doc->page(g.page);
	if (page == nullptr) return;
	const GLPoint2f m((float)x, (float)y);
	g.current = m;

	if (g.mode == EditGesture::Connect) {
		// The overlay draws the line; the box shows the pin it would join.
		unsigned long gate = 0;
		std::string pin;
		const float upp = g.unitsPerPoint > 0 ? g.unitsPerPoint : 0.05f;
		const bool onPin = pinAt(page, m.x, m.y, kPinPoints * upp, gate, pin) &&
		                   !(gate == g.srcGate && pin == g.srcPin);
		doc->hoverPin = onPin;
		doc->hoverPage = g.page;
		if (onPin) doc->circuit.getGate(gate)->getHotspotCoords(pin, doc->hoverPinAt.x, doc->hoverPinAt.y);
		return;
	}
	if (g.mode == EditGesture::WireSeg) {
		if (!g.moved && std::fabs(m.x - g.start.x) < g.dragSlop && std::fabs(m.y - g.start.y) < g.dragSlop) return;
		if (guiWire* w = doc->circuit.getWire(g.wire)) {
			PointObject at(snap(m));
			w->updateSegDrag(&at);
			g.moved = true;
		}
		return;
	}

	if (g.mode == EditGesture::Pressed) {
		if (std::fabs(m.x - g.start.x) < g.dragSlop && std::fabs(m.y - g.start.y) < g.dragSlop) return;
		g.preMove.clear();
		g.preMoveWire.clear();
		g.preMoveAttached.clear();
		snapshotSelection(doc, page, g.preMove, g.preMoveWire);
		// The wires that end on a moving part but aren't moving whole: remember their
		// shape, so Escape (and Undo) can put them back with the part.
		g.preMoveAttached = attachedWires(doc, g.preMove, g.preMoveWire);
		// A drag that started on a lone wire waits for stage 3 (segment drags).
		g.mode = g.preMove.empty() ? EditGesture::None : EditGesture::Moving;
	}
	if (g.mode == EditGesture::Moving) {
		// Both ends snapped, so the selection moves in whole grid steps and
		// keeps its offset from the pointer.
		const GLPoint2f a = snap(g.start), b = snap(m);
		const GLPoint2f d(b.x - a.x, b.y - a.y);
		for (auto& ws : g.preMoveWire) if (guiWire* w = doc->circuit.getWire(ws.id)) w->move(ws.point, d);
		for (auto& gs : g.preMove) if (guiGate* gt = doc->circuit.getGate(gs.id)) gt->setGLcoords(gs.x + d.x, gs.y + d.y);
		g.lastDelta = d;
		return;
	}
	if (g.mode == EditGesture::BoxSelect) {
		g.box.reset();
		g.box.addPoint(g.start);
		g.box.addPoint(m);
		// Touching is enough (as the wx canvas does it): anything the box
		// overlaps is selected.
		for (auto& e : *page->getGateList()) {
			if (!e.second) continue;
			klsBBox b = e.second->getSelectionBBox();
			if (b.empty()) b = e.second->getBBox();
			if (g.box.overlaps(b)) e.second->select(); else e.second->unselect();
		}
		for (auto& e : *page->getWireList()) {
			if (!e.second) continue;
			if (g.box.overlaps(e.second->getBBox())) e.second->select(); else e.second->unselect();
		}
	}
} CL_API_CATCH_VOID

void cl_edit_release(CLDocument* doc, double x, double y) try { cl_edit_release_ex(doc, x, y, true); } CL_API_CATCH_VOID

int cl_edit_release_ex(CLDocument* doc, double x, double y, bool stepClock) try {
	if (doc == nullptr) return CL_CLICK_NONE;
	int clicked = CL_CLICK_NONE;
	EditGesture& g = doc->gesture;
	GUICanvas* page = doc->page(g.page);
	if (page != nullptr) {
		if (g.mode == EditGesture::Connect) {
			const bool barelyMoved = std::fabs((float)x - g.start.x) < g.dragSlop &&
			                         std::fabs((float)y - g.start.y) < g.dragSlop;
			if (finishConnection(doc, page, (float)x, (float)y) || !barelyMoved) { g = EditGesture(); return CL_CLICK_NONE; }
			// Pressed and let go on the pin: the line follows the pointer
			// until the next click.
			g.sticky = true;
			g.current = GLPoint2f((float)x, (float)y);
			return CL_CLICK_NONE;
		}
		if (g.mode == EditGesture::WireSeg) {
			if (guiWire* w = doc->circuit.getWire(g.wire)) {
				if (g.moved) {
					w->endSegDrag();
					w->select();
					submit(doc, page, new cmdWireSegDrag(&doc->circuit, page, g.wire));
				} else {
					w->setSegmentMap(w->getOldSegmentMap());   // a click, not a reshape
				}
			}
			page->collisionUpdate();
			g = EditGesture();
			return CL_CLICK_NONE;
		}
		if (g.mode == EditGesture::Moving) {
			if (g.floating) return CL_CLICK_NONE;   // it drops on the next click
			finishMove(doc, page, g);
		} else if (g.mode == EditGesture::Pressed && g.onGate) {
			// Pressed and let go in place: a switch or keypad gets the click,
			// and a clock on "Only on Step Clock" steps (as Step Clock does).
			if (guiGate* gate = doc->circuit.getGate(g.gate)) {
				if (klsMessage::Message_SET_GATE_PARAM* msg = gate->checkClick((float)x, (float)y)) {
					doc->circuit.sendMessageToCore(klsMessage::Message(klsMessage::MT_SET_GATE_PARAM, msg));
					doc->circuit.sendMessageToCore(klsMessage::Message(klsMessage::MT_UPDATE_GATES));
					clicked = CL_CLICK_PART;
				} else if (stepClock && !g.toggledOff && isManualClock(gate) && cl_document_clock_step(doc, g.page)) {
					clicked = CL_CLICK_CLOCK_STEP;
				}
			}
		}
		page->collisionUpdate();
	}
	g = EditGesture();
	return clicked;
} CL_API_CATCH

void cl_edit_cancel(CLDocument* doc) try {
	if (doc == nullptr) return;
	EditGesture& g = doc->gesture;
	discardPendingConnects(doc, g);
	if (g.mode == EditGesture::WireSeg)
		if (guiWire* w = doc->circuit.getWire(g.wire)) w->setSegmentMap(w->getOldSegmentMap());
	if (g.mode == EditGesture::Moving) {
		// Put everything back where it was: gates first, then each wire's old
		// shape, so it's trimmed to where its pins really are.
		for (auto& gs : g.preMove) if (guiGate* gt = doc->circuit.getGate(gs.id)) gt->setGLcoords(gs.x, gs.y, true);
		for (auto& ws : g.preMoveWire) if (guiWire* w = doc->circuit.getWire(ws.id)) w->setSegmentMap(ws.oldWireTree);
		for (auto& ws : g.preMoveAttached) if (guiWire* w = doc->circuit.getWire(ws.id)) w->setSegmentMap(ws.oldWireTree);
	}
	if (GUICanvas* page = doc->page(g.page)) page->collisionUpdate();
	g = EditGesture();
} CL_API_CATCH_VOID

bool cl_edit_box(const CLDocument* doc, double* left, double* bottom, double* right, double* top) try {
	if (doc == nullptr || doc->gesture.mode != EditGesture::BoxSelect) return false;
	klsBBox b = doc->gesture.box;
	if (b.empty()) return false;
	*left = b.getLeft(); *right = b.getRight(); *bottom = b.getBottom(); *top = b.getTop();
	return true;
} CL_API_CATCH

void cl_edit_select_all(CLDocument* doc, int pageIndex) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return;
	for (auto& g : *page->getGateList()) if (g.second) g.second->select();
	for (auto& w : *page->getWireList()) if (w.second) w.second->select();
} CL_API_CATCH_VOID

void cl_edit_select_none(CLDocument* doc, int pageIndex) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return;
	page->unselectAllGates();
	page->unselectAllWires();
} CL_API_CATCH_VOID

int cl_edit_selected_gate_count(const CLDocument* doc, int pageIndex) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return 0;
	int n = 0;
	for (auto& g : *page->getGateList()) if (g.second && g.second->isSelected()) n++;
	return n;
} CL_API_CATCH

int cl_edit_selected_wire_count(const CLDocument* doc, int pageIndex) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return 0;
	int n = 0;
	for (auto& w : *page->getWireList()) if (w.second && w.second->isSelected()) n++;
	return n;
} CL_API_CATCH

void cl_edit_delete(CLDocument* doc, int pageIndex) try {
	settleGesture(doc);
	settleTidy(doc);
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return;
	std::vector<unsigned long> gates, wires;
	selectedIds(page, gates, wires);
	// Parts locked in place stay (their wires can still go).
	doc->lockedHeld = false;
	gates.erase(std::remove_if(gates.begin(), gates.end(), [&](unsigned long id) {
		guiGate* g = doc->circuit.getGate(id);
		if (g == nullptr || !g->isLocked()) return false;
		doc->lockedHeld = true;
		return true;
	}), gates.end());
	if (gates.empty() && wires.empty()) return;
	submit(doc, page, new cmdDeleteSelection(&doc->circuit, page, gates, wires));
	page->collisionUpdate();
} CL_API_CATCH_VOID

void cl_edit_rotate(CLDocument* doc, int pageIndex) try {
	settleGesture(doc);
	settleTidy(doc);
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return;
	std::vector<klsCommand*> steps;
	doc->lockedHeld = false;
	for (auto& e : *page->getGateList()) {
		guiGate* gate = e.second;
		if (!gate || !gate->isSelected()) continue;
		if (gate->isLocked()) { doc->lockedHeld = true; continue; }
		bool wired = false;
		for (auto& hs : gate->getHotspotList()) if (gate->isConnected(hs.first)) { wired = true; break; }
		if (wired) continue;
		std::istringstream iss(gate->getGUIParam("angle"));
		float angle = 0;
		iss >> angle;
		std::ostringstream oss;
		oss << std::fmod(angle - 90.0f + 360.0f, 360.0f);
		ParameterMap gui;
		gui["angle"] = oss.str();
		klsCommand* cmd = new cmdSetParams(&doc->circuit, e.first, paramSet(&gui, nullptr));
		cmd->setCanvas(page);
		cmd->Do();
		steps.push_back(cmd);
	}
	if (steps.empty()) return;
	// Applied above; the block's first Do is a no-op, so this only records it.
	submit(doc, page, new cmdPasteBlock(steps, "Rotate"));
	page->collisionUpdate();
} CL_API_CATCH_VOID

void cl_edit_nudge(CLDocument* doc, int pageIndex, double dx, double dy) try {
	settleGesture(doc);
	settleTidy(doc);
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return;
	std::vector<GateState> moved;
	std::vector<WireState> movedWires;
	doc->lockedHeld = false;
	snapshotSelection(doc, page, moved, movedWires);
	if (moved.empty()) return;
	const std::vector<WireState> attached = attachedWires(doc, moved, movedWires);
	const GLPoint2f d((float)dx, (float)dy);
	for (auto& ws : movedWires) if (guiWire* w = doc->circuit.getWire(ws.id)) w->move(ws.point, d);
	for (auto& gs : moved) if (guiGate* g = doc->circuit.getGate(gs.id)) g->setGLcoords(gs.x + d.x, gs.y + d.y);
	commitMove(doc, page, moved, movedWires, attached, d);
} CL_API_CATCH_VOID

bool cl_edit_add_gate(CLDocument* doc, int pageIndex, const char* libGateName, double x, double y) try {
	settleGesture(doc);
	settleTidy(doc);
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr || libGateName == nullptr) return false;
	const GLPoint2f at = snap(GLPoint2f((float)x, (float)y));
	const unsigned long id = doc->circuit.getNextAvailableGateID();
	submit(doc, page, new cmdCreateGate(page, &doc->circuit, id, libGateName, at.x, at.y));
	guiGate* created = doc->circuit.getGate(id);
	if (created == nullptr) return false;
	// Send the library's settings to the simulator, as a drop on the wx canvas
	// does (not an undo step of its own).
	cmdSetParams params(&doc->circuit, id, paramSet(created->getAllGUIParams(), created->getAllLogicParams()));
	params.Do();
	page->unselectAllGates();
	page->unselectAllWires();
	created->select();
	page->collisionUpdate();
	return true;
} CL_API_CATCH

const char* cl_edit_copy(CLDocument* doc, int pageIndex) try {
	scratch.clear();
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return "";
	std::vector<unsigned long> gates, wires;
	selectedIds(page, gates, wires);
	if (gates.empty()) return "";
	klsClipboard cb;
	scratch = cb.serializeBlock(&doc->circuit, page, gates, wires);
	return scratch.c_str();
} CL_API_CATCH

bool cl_edit_paste(CLDocument* doc, int pageIndex, const char* text, double x, double y, bool shift,
                   const char** clipboardOut) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (clipboardOut) *clipboardOut = "";
	if (page == nullptr || text == nullptr) return false;
	settleGesture(doc);
	settleTidy(doc);
	klsClipboard::shiftHeld = shift;
	klsClipboard::rewrittenText.clear();
	klsClipboard cb;
	cmdPasteBlock* block = cb.pasteText(&doc->circuit, page, text, true);
	klsClipboard::shiftHeld = false;
	if (block == nullptr) return false;

	// The pasted things are selected. Put the top-left gate on the point, as
	// the wx canvas's paste does once it's dropped.
	std::vector<GateState> gates;
	std::vector<WireState> wires;
	snapshotSelection(doc, page, gates, wires);
	float minX = FLT_MAX, maxY = -FLT_MAX;
	for (auto& gs : gates) { minX = std::min(minX, gs.x); maxY = std::max(maxY, gs.y); }
	const GLPoint2f target = snap(GLPoint2f((float)x, (float)y));
	const GLPoint2f d = gates.empty() ? GLPoint2f(0, 0) : GLPoint2f(target.x - minX, target.y - maxY);
	for (auto& gs : gates) {
		cmdMoveGate* mg = new cmdMoveGate(&doc->circuit, gs.id, gs.x, gs.y, gs.x + d.x, gs.y + d.y, true);
		mg->Do();
		block->addCommand(mg);
	}
	for (auto& ws : wires) {
		cmdMoveWire* mw = new cmdMoveWire(&doc->circuit, ws.id, ws.oldWireTree, d);
		mw->Do();
		block->addCommand(mw);
	}
	// A wire the move didn't carry whole (one on a part locked in place, which
	// stays) is left stretched between a part that moved and one that didn't;
	// one whose shape that broke is routed fresh from its pins, in the paste.
	{
		std::set<unsigned long> seen;
		for (auto& gs : gates) {
			guiGate* gt = doc->circuit.getGate(gs.id);
			if (gt == nullptr) continue;
			for (auto& hs : gt->getHotspotList()) {
				guiWire* w = gt->isConnected(hs.first) ? gt->getConnection(hs.first) : nullptr;
				if (w == nullptr || !seen.insert(w->getID()).second || w->isSoundShape()) continue;
				const SegmentMap shape = w->getSegmentMap();
				w->straightenRoute();
				block->addCommand(new cmdMoveWire(&doc->circuit, w->getID(), shape, w->getSegmentMap()));
			}
		}
	}
	submit(doc, page, block);
	page->collisionUpdate();
	scratch = klsClipboard::rewrittenText;
	if (clipboardOut) *clipboardOut = scratch.c_str();
	return true;
} CL_API_CATCH

int cl_edit_undo_count(const CLDocument* doc) try {
	return doc ? (int)const_cast<GUICircuit&>(doc->circuit).GetCommandProcessor()->UndoCount() : 0;
} CL_API_CATCH

long cl_edit_steps_made(const CLDocument* doc) try {
	return doc ? (long)const_cast<GUICircuit&>(doc->circuit).GetCommandProcessor()->StepsMade() : 0;
} CL_API_CATCH

// The page a drawing step was on, after it's undone or redone, for the
// window to show (other steps: -1).
static void noteInkHistory(CLDocument* doc, wxCommand* done) {
	doc->inkHistoryPage = -1;
	klsCommand* c = dynamic_cast<klsCommand*>(done);
	if (!dynamic_cast<cmdInkAdd*>(c) && !dynamic_cast<cmdInkErase*>(c) && !dynamic_cast<cmdInkClear*>(c)) return;
	for (size_t i = 0; i < doc->pages.size(); i++)
		if (doc->pages[i].get() == c->getCanvas()) doc->inkHistoryPage = (int)i;
}

bool cl_edit_undo(CLDocument* doc) try {
	if (doc == nullptr) return false;
	clEndGesture(doc, false);   // a paste still on the pointer is put back, then taken back
	settleTidy(doc);
	const bool ok = doc->circuit.GetCommandProcessor()->Undo();
	noteInkHistory(doc, ok ? doc->circuit.GetCommandProcessor()->GetRedoCommand() : nullptr);
	if (ok) doc->edited = true;
	for (auto& p : doc->pages) p->collisionUpdate();
	return ok;
} CL_API_CATCH

bool cl_edit_redo(CLDocument* doc) try {
	if (doc == nullptr) return false;
	clEndGesture(doc, false);
	settleTidy(doc);
	const bool ok = doc->circuit.GetCommandProcessor()->Redo();
	noteInkHistory(doc, ok ? doc->circuit.GetCommandProcessor()->GetUndoCommand() : nullptr);
	if (ok) doc->edited = true;
	for (auto& p : doc->pages) p->collisionUpdate();
	return ok;
} CL_API_CATCH

bool cl_edit_take_back_float(CLDocument* doc) try {
	if (doc == nullptr || !cl_edit_is_floating(doc)) return false;
	cl_edit_cancel(doc);
	if (!cl_edit_undo(doc)) return false;
	doc->circuit.GetCommandProcessor()->DropRedo();
	return true;
} CL_API_CATCH

bool cl_edit_can_undo(const CLDocument* doc) try {
	return doc && const_cast<GUICircuit&>(doc->circuit).GetCommandProcessor()->CanUndo();
} CL_API_CATCH

bool cl_edit_can_redo(const CLDocument* doc) try {
	return doc && const_cast<GUICircuit&>(doc->circuit).GetCommandProcessor()->CanRedo();
} CL_API_CATCH

const char* cl_edit_undo_name(const CLDocument* doc) try {
	scratch = doc ? const_cast<GUICircuit&>(doc->circuit).GetCommandProcessor()->GetUndoName() : "";
	return scratch.c_str();
} CL_API_CATCH

const char* cl_edit_redo_name(const CLDocument* doc) try {
	scratch = doc ? const_cast<GUICircuit&>(doc->circuit).GetCommandProcessor()->GetRedoName() : "";
	return scratch.c_str();
} CL_API_CATCH

bool cl_document_is_edited(const CLDocument* doc) try { return doc && doc->edited; } CL_API_CATCH

// ---- Gate settings ---------------------------------------------------------

long cl_edit_single_gate(const CLDocument* doc, int pageIndex) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return -1;
	long found = -1;
	for (auto& g : *page->getGateList()) {
		if (!g.second || !g.second->isSelected()) continue;
		if (found != -1) return -1;
		found = (long)g.first;
	}
	return found;
} CL_API_CATCH_RETURN(-1)

static const LibraryGate* libraryGateOf(const CLDocument* doc, long gate) {
	guiGate* g = doc ? doc->circuit.getGate((unsigned long)gate) : nullptr;
	if (g == nullptr) return nullptr;
	auto lib = gateLibrary().libraries.find(g->getLibraryName());
	if (lib == gateLibrary().libraries.end()) return nullptr;
	auto def = lib->second.find(g->getLibraryGateName());
	return def == lib->second.end() ? nullptr : &def->second;
}

const char* cl_gate_caption(const CLDocument* doc, long gate) try {
	const LibraryGate* lg = libraryGateOf(doc, gate);
	scratch = lg ? (lg->caption.empty() ? lg->gateName : lg->caption) : "";
	return scratch.c_str();
} CL_API_CATCH

const char* cl_gate_library_name(const CLDocument* doc, long gate) try {
	const LibraryGate* lg = libraryGateOf(doc, gate);
	scratch = lg ? lg->gateName : "";
	return scratch.c_str();
} CL_API_CATCH

bool cl_gate_position(const CLDocument* doc, long gate, double* x, double* y) try {
	guiGate* g = doc && gate >= 0 ? doc->circuit.getGate((unsigned long)gate) : nullptr;
	if (g == nullptr) return false;
	float gx = 0, gy = 0;
	g->getGLcoords(gx, gy);
	if (x) *x = gx;
	if (y) *y = gy;
	return true;
} CL_API_CATCH

int cl_gate_setting_count(const CLDocument* doc, long gate) try {
	const LibraryGate* lg = libraryGateOf(doc, gate);
	return lg ? (int)lg->dlgParams.size() : 0;
} CL_API_CATCH

bool cl_gate_setting(const CLDocument* doc, long gate, int index, CLGateSetting* out) try {
	static std::string label, name, type, value;
	const LibraryGate* lg = libraryGateOf(doc, gate);
	if (lg == nullptr || out == nullptr || index < 0 || index >= (int)lg->dlgParams.size()) return false;
	const lgDlgParam& p = lg->dlgParams[index];
	guiGate* g = doc->circuit.getGate((unsigned long)gate);
	label = p.textLabel; name = p.name; type = p.type;
	value = p.isGui ? g->getGUIParam(p.name) : g->getLogicParam(p.name);
	out->label = label.c_str();
	out->name = name.c_str();
	out->type = type.c_str();
	out->value = value.c_str();
	out->min = p.Rmin;
	out->max = p.Rmax;
	return true;
} CL_API_CATCH

bool cl_gate_set_setting(CLDocument* doc, long gate, const char* name, const char* value) try {
	const LibraryGate* lg = libraryGateOf(doc, gate);
	if (lg == nullptr || name == nullptr || value == nullptr) return false;
	for (const lgDlgParam& p : lg->dlgParams) {
		if (p.name != name) continue;
		settleGesture(doc);
		settleTidy(doc);
		ParameterMap m;
		m[name] = value;
		klsCommand* cmd = p.isGui
			? new cmdSetParams(&doc->circuit, (unsigned long)gate, paramSet(&m, nullptr))
			: new cmdSetParams(&doc->circuit, (unsigned long)gate, paramSet(nullptr, &m));
		// The page the gate is on, so undo can say where it happened.
		GUICanvas* page = nullptr;
		for (auto& pg : doc->pages) if (pg->getGateList()->count((unsigned long)gate)) page = pg.get();
		submit(doc, page, cmd);
		return true;
	}
	return false;
} CL_API_CATCH

// ---- Wires -------------------------------------------------------------------

bool cl_edit_hover(CLDocument* doc, int pageIndex, double x, double y, double unitsPerPoint) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return false;
	EditGesture& g = doc->gesture;
	bool redraw = false;
	// Floating gates and click-started wires follow the pointer only over
	// their own page (not over the other side of a split).
	if ((g.mode == EditGesture::Moving && g.floating) || (g.mode == EditGesture::Connect && g.sticky)) {
		if (g.page != pageIndex) return false;
	}
	if (g.mode == EditGesture::Moving && g.floating) {
		g.unitsPerPoint = (float)unitsPerPoint;
		cl_edit_drag(doc, x, y);
		return true;
	}
	if (g.mode == EditGesture::Connect && g.sticky) {
		g.current = GLPoint2f((float)x, (float)y);
		redraw = true;
	}
	unsigned long gate = 0;
	std::string pin;
	const bool onPin = pinAt(page, (float)x, (float)y, (float)(kPinPoints * unitsPerPoint), gate, pin);
	GLPoint2f at;
	if (onPin) doc->circuit.getGate(gate)->getHotspotCoords(pin, at.x, at.y);
	if (onPin != doc->hoverPin || (onPin && (at.x != doc->hoverPinAt.x || at.y != doc->hoverPinAt.y))) redraw = true;
	if (doc->hoverPage != pageIndex) redraw = true;
	doc->hoverPin = onPin;
	doc->hoverPinAt = at;
	doc->hoverPage = pageIndex;
	// Over a wire (not a pin, and not mid-gesture): light all of it.
	if (g.mode == EditGesture::None && !onPin) redraw |= cl_edit_hover_wire(doc, pageIndex, x, y, unitsPerPoint);
	else if (doc->hoverWire) { doc->hoverWire = 0; redraw = true; }
	return redraw;
} CL_API_CATCH

bool cl_edit_hover_wire(CLDocument* doc, int pageIndex, double x, double y, double unitsPerPoint) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return false;
	guiWire* w = wireAt(page, (float)x, (float)y, (float)(kHoverPoints * unitsPerPoint));
	const unsigned long id = w ? w->getID() : 0;
	const bool changed = id != doc->hoverWire || (id && doc->hoverWirePage != pageIndex);
	doc->hoverWire = id;
	doc->hoverWirePage = pageIndex;
	return changed;
} CL_API_CATCH

bool cl_edit_hover_clear(CLDocument* doc) try {
	if (doc == nullptr) return false;
	const bool had = doc->hoverWire != 0 || doc->hoverPin;
	doc->hoverWire = 0;
	doc->hoverPin = false;
	return had;
} CL_API_CATCH

int cl_edit_hover_wire_state(const CLDocument* doc, int pageIndex, char* out, int len) try {
	if (doc == nullptr || out == nullptr || len < 2 || !doc->hoverWire || doc->hoverWirePage != pageIndex) return 0;
	guiWire* w = const_cast<CLDocument*>(doc)->circuit.getWire(doc->hoverWire);
	if (w == nullptr) return 0;
	const std::vector<StateType>& st = w->getState();
	const int bits = std::min((int)st.size(), len - 1);
	// The highest bit first, as a bus is read.
	for (int i = 0; i < bits; i++) {
		switch (st[(size_t)(bits - 1 - i)]) {
			case ONE: out[i] = '1'; break;
			case ZERO: out[i] = '0'; break;
			case HI_Z: out[i] = 'Z'; break;
			case CONFLICT: out[i] = '!'; break;
			default: out[i] = 'X'; break;
		}
	}
	out[bits] = 0;
	return bits;
} CL_API_CATCH

bool cl_edit_float_begin(CLDocument* doc, int pageIndex, double x, double y) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return false;
	EditGesture& g = doc->gesture;
	const float upp = g.unitsPerPoint > 0 ? g.unitsPerPoint : 0.05f;
	settleGesture(doc);
	// Before the move remembers where things are: a Tidy Up still on show was
	// kept only by a later edit, after this move's step, so its Undo ran
	// first and this move's Undo then put the wires on the moved parts back
	// in their tidied shapes, with the parts at their other ends back where
	// they were before the Tidy.
	settleTidy(doc);
	g = EditGesture();
	g.page = pageIndex;
	g.start = g.current = GLPoint2f((float)x, (float)y);
	g.unitsPerPoint = upp;
	snapshotSelection(doc, page, g.preMove, g.preMoveWire);
	if (g.preMove.empty()) return false;
	g.preMoveAttached = attachedWires(doc, g.preMove, g.preMoveWire);
	g.mode = EditGesture::Moving;
	g.floating = true;
	return true;
} CL_API_CATCH

bool cl_edit_is_floating(const CLDocument* doc) try {
	return doc && doc->gesture.mode == EditGesture::Moving && doc->gesture.floating;
} CL_API_CATCH

int cl_edit_connect_while_moving(CLDocument* doc, int pageIndex, double unitsPerPoint) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	EditGesture* g = doc ? &doc->gesture : nullptr;
	if (page == nullptr || g->mode != EditGesture::Moving || g->page != pageIndex) return -1;
	page->collisionUpdate();
	int made = 0;
	for (const Nearby& n : findNearby(page, 20.0f * (float)unitsPerPoint, true)) {
		klsCommand* cmd = edits::gateConnection(&doc->circuit, page, n.srcGate, n.srcPin, n.dstGate, n.dstPin);
		if (cmd == nullptr) continue;
		cmd->setCanvas(page);
		cmd->Do();
		g->pendingConnects.push_back(cmd);
		made++;
	}
	if (made > 0) page->collisionUpdate();
	return made;
} CL_API_CATCH_RETURN(-1)

int cl_edit_take_back_connects(CLDocument* doc) try {
	return doc ? discardPendingConnects(doc, doc->gesture) : 0;
} CL_API_CATCH

int cl_edit_connect_nearby(CLDocument* doc, int pageIndex, double unitsPerPoint) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return 0;
	settleGesture(doc);
	settleTidy(doc);
	return connectNearby(doc, page, (float)unitsPerPoint, false);
} CL_API_CATCH

// ---- Parts locked in place ---------------------------------------------------

bool cl_gate_is_locked(const CLDocument* doc, long gate) try {
	guiGate* g = doc ? const_cast<CLDocument*>(doc)->circuit.getGate((unsigned long)gate) : nullptr;
	return g && g->isLocked();
} CL_API_CATCH

int cl_edit_selected_locked_count(const CLDocument* doc, int pageIndex, bool locked) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return 0;
	int n = 0;
	for (auto& g : *page->getGateList()) if (g.second && g.second->isSelected() && g.second->isLocked() == locked) n++;
	return n;
} CL_API_CATCH

int cl_edit_lock_selection(CLDocument* doc, int pageIndex, bool lock) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return 0;
	settleGesture(doc);
	settleTidy(doc);
	std::vector<unsigned long> ids;
	for (auto& g : *page->getGateList())
		if (g.second && g.second->isSelected() && g.second->isLocked() != lock) ids.push_back(g.first);
	if (ids.empty()) return 0;
	std::sort(ids.begin(), ids.end());
	const int n = (int)ids.size();
	submit(doc, page, new LockCommand(&doc->circuit, std::move(ids), lock, lock ? "Lock in Place" : (n == 1 ? "Unlock Part" : "Unlock Parts")));
	return n;
} CL_API_CATCH

int cl_document_locked_count(const CLDocument* doc) try {
	if (doc == nullptr) return 0;
	int n = 0;
	for (auto& p : doc->pages)
		for (auto& g : *p->getGateList()) if (g.second && g.second->isLocked()) n++;
	return n;
} CL_API_CATCH

int cl_edit_unlock_all(CLDocument* doc, int pageIndex) try {
	if (doc == nullptr) return 0;
	settleGesture(doc);
	settleTidy(doc);
	std::vector<unsigned long> ids;
	for (auto& p : doc->pages)
		for (auto& g : *p->getGateList()) if (g.second && g.second->isLocked()) ids.push_back(g.first);
	if (ids.empty()) return 0;
	std::sort(ids.begin(), ids.end());
	const int n = (int)ids.size();
	submit(doc, doc->page(pageIndex), new LockCommand(&doc->circuit, std::move(ids), false, "Unlock All Parts"));
	return n;
} CL_API_CATCH

int cl_edit_deselect_locked(CLDocument* doc, int pageIndex) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return 0;
	int n = 0;
	for (auto& g : *page->getGateList())
		if (g.second && g.second->isSelected() && g.second->isLocked()) { g.second->unselect(); n++; }
	// And the wires on them, which a cut would otherwise take off them.
	if (n > 0)
		for (auto& w : *page->getWireList())
			if (w.second && w.second->isSelected() && touchesLocked(doc, w.second)) w.second->unselect();
	return n;
} CL_API_CATCH

bool cl_edit_locked_held(const CLDocument* doc) try { return doc && doc->lockedHeld; } CL_API_CATCH

bool cl_edit_is_connecting(const CLDocument* doc) try {
	return doc && doc->gesture.mode == EditGesture::Connect && doc->gesture.sticky;
} CL_API_CATCH

int cl_edit_context(CLDocument* doc, int pageIndex, double x, double y, double unitsPerPoint) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return CL_CONTEXT_NOTHING;
	settleGesture(doc);
	settleTidy(doc);
	unsigned long gate = 0;
	std::string pin;
	if (pinAt(page, (float)x, (float)y, (float)(kPinPoints * unitsPerPoint), gate, pin)) {
		guiGate* g = doc->circuit.getGate(gate);
		if (g->isConnected(pin)) return CL_CONTEXT_PIN;
	}
	auto pick = [&](bool selected, auto select) {
		// Right-clicking something already in the selection keeps the
		// selection, so its menu acts on all of it.
		if (!selected) { page->unselectAllGates(); page->unselectAllWires(); select(); }
	};
	if (guiWire* w = wireAt(page, (float)x, (float)y, (float)(kHoverPoints * unitsPerPoint))) {
		pick(w->isSelected(), [&] { w->select(); });
		return CL_CONTEXT_WIRE;
	}
	if (guiGate* g = gateAt(page, (float)x, (float)y)) {
		pick(g->isSelected(), [&] { g->select(); });
		return CL_CONTEXT_GATE;
	}
	return CL_CONTEXT_NOTHING;
} CL_API_CATCH

void cl_edit_disconnect_pin(CLDocument* doc, int pageIndex, double x, double y, double unitsPerPoint) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return;
	unsigned long gate = 0;
	std::string pin;
	if (!pinAt(page, (float)x, (float)y, (float)(kPinPoints * unitsPerPoint), gate, pin)) return;
	settleGesture(doc);
	settleTidy(doc);
	guiGate* g = doc->circuit.getGate(gate);
	if (!g->isConnected(pin)) return;
	guiWire* w = g->getConnection(pin);
	// As the wx canvas does it: off the pin, or the whole wire when this was
	// one of its only two ends. A pin sharing its spot (a RAM's DATA_IN_n and
	// DATA_OUT_n) comes off with it, so it counts too: a wire left holding one
	// pin joined nothing, and its shape still recorded the pins taken off.
	long leaving = 1;
	const std::string pal = g->getHotspotPal(pin);
	if (!pal.empty() && g->isConnected(pal) && g->getConnection(pal) == w) leaving++;
	if (w->numConnections() - leaving >= 2) submit(doc, page, new cmdDisconnectWire(&doc->circuit, w->getID(), gate, pin));
	else submit(doc, page, new cmdDeleteWire(&doc->circuit, page, w->getID()));
	page->collisionUpdate();
} CL_API_CATCH_VOID

void cl_edit_straighten(CLDocument* doc, int pageIndex) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return;
	settleGesture(doc);
	settleTidy(doc);
	std::vector<unsigned long> ids;
	for (auto& w : *page->getWireList()) if (w.second && w.second->isSelected()) ids.push_back(w.first);
	if (ids.empty()) {
		std::set<unsigned long> fromGates;
		for (auto& g : *page->getGateList()) {
			if (!g.second || !g.second->isSelected()) continue;
			for (const auto& c : g.second->getConnections()) if (c.second) fromGates.insert(c.second->getID());
		}
		ids.assign(fromGates.begin(), fromGates.end());
	}
	std::sort(ids.begin(), ids.end());
	std::vector<klsCommand*> steps;
	for (WireReshape& w : edits::rerouteWires(page, ids))
		steps.push_back(new cmdWireSegDrag(&doc->circuit, page, w.id, w.before, w.after));
	if (steps.size() == 1) submit(doc, page, steps[0]);
	else if (!steps.empty()) submit(doc, page, new cmdPasteBlock(steps, "Straighten Wires"));
	page->collisionUpdate();
} CL_API_CATCH_VOID

bool cl_edit_tidy_begin(CLDocument* doc, int pageIndex, int mode) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return false;
	if (doc->tidy.active) cl_edit_tidy_end(doc, false);
	settleGesture(doc);
	edits::TidyPlan plan = edits::applyTidy(page, mode);
	page->collisionUpdate();
	if (plan.empty()) return false;
	doc->tidy.active = true;
	doc->tidy.mode = mode;
	doc->tidy.page = pageIndex;
	doc->tidy.plan = std::move(plan);
	return true;
} CL_API_CATCH

void cl_edit_tidy_end(CLDocument* doc, bool keep) try {
	if (doc == nullptr || !doc->tidy.active) return;
	GUICanvas* page = doc->page(doc->tidy.page);
	edits::TidyPlan plan = std::move(doc->tidy.plan);
	doc->tidy = CLDocument::TidyPreview();
	if (keep) submit(doc, page, new cmdTidy(&doc->circuit, page, plan.moves, plan.wires));
	else edits::revertTidy(&doc->circuit, plan);
	if (page) page->collisionUpdate();
} CL_API_CATCH_VOID

bool cl_edit_tidy_active(const CLDocument* doc) try { return doc && doc->tidy.active; } CL_API_CATCH
int cl_edit_tidy_mode(const CLDocument* doc) try { return doc ? doc->tidy.mode : 0; } CL_API_CATCH

void cl_edit_draw_overlay(CLDocument* doc, int pageIndex, CLContext ctx, double backingScale,
                          double originX, double originY, double unitsPerPoint,
                          double ar, double ag, double ab) try {
	if (doc == nullptr || ctx == nullptr || unitsPerPoint <= 0) return;
	using cl::render::Color;
	using cl::render::Point;
	using cl::render::Stroke;
	cl::native::DevicePixels device(ctx, backingScale);
	const float scale = (float)(backingScale / unitsPerPoint);
	cl::render::Transform t;
	t.a = scale; t.d = -scale;
	t.e = (float)(-originX * scale); t.f = (float)(originY * scale);
	cl::native::PlatformScene scene(ctx);
	scene.setViewport(t);
	const float px = (float)backingScale;   // one point, in the device pixels strokes use

	// Tidy Up: where things were, faintly.
	if (doc->tidy.active && doc->tidy.page == pageIndex) {
		const Color ghost((float)ar, (float)ag, (float)ab, 0.35f);
		const std::vector<float>& r = doc->tidy.plan.ghostRects;
		for (size_t i = 0; i + 3 < r.size(); i += 4) {
			Point pts[4] = { Point(r[i], r[i + 1]), Point(r[i], r[i + 3]), Point(r[i + 2], r[i + 3]), Point(r[i + 2], r[i + 1]) };
			scene.polyline(pts, 4, Stroke(ghost, px), true);
		}
		std::vector<Point> segs;
		const std::vector<float>& l = doc->tidy.plan.ghostLines;
		for (size_t i = 0; i + 3 < l.size(); i += 4) { segs.push_back(Point(l[i], l[i + 1])); segs.push_back(Point(l[i + 2], l[i + 3])); }
		if (!segs.empty()) scene.lines(&segs[0], segs.size(), Stroke(Color((float)ar, (float)ag, (float)ab, 0.22f), px));
	}

	// A connection being made: a line from its pin to the pointer.
	const EditGesture& g = doc->gesture;
	if (g.mode == EditGesture::Connect && g.page == pageIndex) {
		if (guiGate* src = doc->circuit.getGate(g.srcGate)) {
			float sx, sy;
			src->getHotspotCoords(g.srcPin, sx, sy);
			Point ln[2] = { Point(sx, sy), Point(g.current.x, g.current.y) };
			scene.lines(ln, 2, Stroke(Color(0.0f, 0.72f, 0.0f, 1.0f), 1.5f * px));
		}
	}

	// The wire under the pointer, every branch of it: a soft accent band.
	if (doc->hoverWire && doc->hoverWirePage == pageIndex && g.mode == EditGesture::None) {
		if (guiWire* w = doc->circuit.getWire(doc->hoverWire)) {
			std::vector<Point> segs;
			for (auto& s : w->getSegmentMap()) {
				segs.push_back(Point(s.second.begin.x, s.second.begin.y));
				segs.push_back(Point(s.second.end.x, s.second.end.y));
			}
			if (!segs.empty()) {
				scene.lines(&segs[0], segs.size(), Stroke(Color((float)ar, (float)ag, (float)ab, 0.30f), 6.0f * px));
				scene.lines(&segs[0], segs.size(), Stroke(Color((float)ar, (float)ag, (float)ab, 0.85f), 1.6f * px));
			}
		}
	}

	// The pin under the pointer: the red box you drag a wire out of.
	if (doc->hoverPin && doc->hoverPage == pageIndex) {
		const float r = (float)(kPinBoxPoints * unitsPerPoint);
		const GLPoint2f c = doc->hoverPinAt;
		Point pts[4] = { Point(c.x - r, c.y + r), Point(c.x + r, c.y + r), Point(c.x + r, c.y - r), Point(c.x - r, c.y - r) };
		scene.polyline(pts, 4, Stroke(Color(1.0f, 0.0f, 0.0f, 1.0f), px), true);
	}
} CL_API_CATCH_VOID

// ---- Part colours (CedarCore.h) ---------------------------------------------------

static std::string rawColor(guiGate* g) {
	auto it = g->getAllGUIParams()->find("COLOR");
	return it == g->getAllGUIParams()->end() ? std::string() : it->second;
}

// Set `hex` ("" for Default) on these gates as one undo step; how many changed.
static int colorGates(CLDocument* doc, GUICanvas* page, const std::vector<guiGate*>& gates, const std::string& hex,
                      const char* name) {
	std::vector<ColorCommand::Change> changes;
	for (guiGate* g : gates) {
		const std::string before = rawColor(g);
		if (before == hex) continue;
		changes.push_back({ g->getID(), before, hex });
	}
	if (changes.empty()) return 0;
	std::sort(changes.begin(), changes.end(), [](const ColorCommand::Change& a, const ColorCommand::Change& b) { return a.id < b.id; });
	const int n = (int)changes.size();
	submit(doc, page, new ColorCommand(&doc->circuit, std::move(changes), name));
	return n;
}

static std::string hexOf(bool own, double r, double g, double b) { return own ? guiGate::colorHex(r, g, b) : std::string(); }

bool cl_gate_color(const CLDocument* doc, long gate, double* r, double* g, double* b) try {
	guiGate* p = doc && gate >= 0 ? doc->circuit.getGate((unsigned long)gate) : nullptr;
	float x, y, z;
	if (p == nullptr || !p->ownColor(x, y, z)) return false;
	if (r) *r = x;
	if (g) *g = y;
	if (b) *b = z;
	return true;
} CL_API_CATCH

int cl_edit_selection_color(const CLDocument* doc, int pageIndex, double* r, double* g, double* b) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return CL_COLOR_NONE;
	bool any = false, mixed = false;
	std::string first;
	for (auto& e : *page->getGateList()) {
		if (!e.second || !e.second->isSelected()) continue;
		float x, y, z;
		const std::string v = e.second->ownColor(x, y, z) ? guiGate::colorHex(x, y, z) : std::string();
		if (!any) { first = v; any = true; }
		else if (v != first) mixed = true;
	}
	if (!any) return CL_COLOR_NONE;
	if (mixed) return CL_COLOR_MIXED;
	if (first.empty()) return CL_COLOR_DEFAULT;
	const long v = std::strtol(first.c_str(), nullptr, 16);
	if (r) *r = ((v >> 16) & 255) / 255.0;
	if (g) *g = ((v >> 8) & 255) / 255.0;
	if (b) *b = (v & 255) / 255.0;
	return CL_COLOR_OWN;
} CL_API_CATCH

int cl_edit_selected_gates(const CLDocument* doc, int pageIndex, long* out, int max) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return 0;
	std::vector<long> ids;
	for (auto& e : *page->getGateList()) if (e.second && e.second->isSelected()) ids.push_back((long)e.first);
	std::sort(ids.begin(), ids.end());
	for (int i = 0; out != nullptr && i < max && i < (int)ids.size(); i++) out[i] = ids[i];
	return (int)ids.size();
} CL_API_CATCH

int cl_edit_color_selection(CLDocument* doc, int pageIndex, bool own, double r, double g, double b) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return 0;
	settleGesture(doc);
	settleTidy(doc);
	std::vector<guiGate*> gates;
	for (auto& e : *page->getGateList()) if (e.second && e.second->isSelected()) gates.push_back(e.second);
	const char* name = own ? (gates.size() == 1 ? "Colour Part" : "Colour Parts") : (gates.size() == 1 ? "Default Colour" : "Default Colours");
	return colorGates(doc, page, gates, hexOf(own, r, g, b), name);
} CL_API_CATCH

// Every part on the page of the gate's type (its library name).
static std::vector<guiGate*> sameType(const CLDocument* doc, GUICanvas* page, long gate) {
	std::vector<guiGate*> out;
	guiGate* ref = doc && gate >= 0 ? doc->circuit.getGate((unsigned long)gate) : nullptr;
	if (ref == nullptr || page == nullptr) return out;
	for (auto& e : *page->getGateList())
		if (e.second && e.second->getLibraryGateName() == ref->getLibraryGateName()) out.push_back(e.second);
	return out;
}

int cl_document_count_same_type(const CLDocument* doc, int pageIndex, long gate) try {
	return (int)sameType(doc, doc ? doc->page(pageIndex) : nullptr, gate).size();
} CL_API_CATCH

int cl_edit_color_same_type(CLDocument* doc, int pageIndex, long gate, bool own, double r, double g, double b) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr) return 0;
	settleGesture(doc);
	settleTidy(doc);
	const std::vector<guiGate*> gates = sameType(doc, page, gate);
	if (gates.empty()) return 0;
	const LibraryGate* lg = libraryGateOf(doc, gate);
	static std::string name;
	name = std::string(own ? "Colour All " : "Default Colour for All ") + (lg ? (lg->caption.empty() ? lg->gateName : lg->caption) : std::string("Parts"));
	return colorGates(doc, page, gates, hexOf(own, r, g, b), name.c_str());
} CL_API_CATCH

// Ten colours that read on the light canvas, the dark one and Simulation View
// alike (3:1 or better against each, so partColor draws them as they are).
static const struct { const char* name; const char* hex; } kPartColors[] = {
	{ "Red", "E03131" }, { "Orange", "E8590C" }, { "Amber", "B88300" }, { "Green", "2F9E44" }, { "Teal", "0C9488" },
	{ "Blue", "3B6FE0" }, { "Purple", "8B5CF6" }, { "Pink", "D6336C" }, { "Brown", "A0662E" }, { "Grey", "808890" },
};

int cl_part_color_count(void) try { return (int)(sizeof kPartColors / sizeof kPartColors[0]); } CL_API_CATCH

const char* cl_part_color(int index, double* r, double* g, double* b) try {
	if (index < 0 || index >= cl_part_color_count()) return "";
	const long v = std::strtol(kPartColors[index].hex, nullptr, 16);
	if (r) *r = ((v >> 16) & 255) / 255.0;
	if (g) *g = ((v >> 8) & 255) / 255.0;
	if (b) *b = (v & 255) / 255.0;
	return kPartColors[index].name;
} CL_API_CATCH

}  // extern "C"


// Gates and the wires between them, made in one go (Build from Formula): each
// gate created and given its settings, the wires joined, then all the new
// wires routed together. One undo step takes the lot back. The new gates are
// left selected.
int cl_edit_build(CLDocument* doc, int pageIndex, const CLBuildGate* gates, int gateCount,
                  const CLBuildWire* wires, int wireCount, const char* undoName) try {
	GUICanvas* page = doc ? doc->page(pageIndex) : nullptr;
	if (page == nullptr || gates == nullptr || gateCount <= 0) return -1;
	settleGesture(doc);
	settleTidy(doc);
	std::vector<klsCommand*> steps;
	auto run = [&](klsCommand* c) { c->setCanvas(page); c->Do(); steps.push_back(c); };

	std::vector<unsigned long> ids((size_t)gateCount, 0);
	for (int i = 0; i < gateCount; i++) {
		if (gates[i].gate == nullptr) continue;
		const GLPoint2f at = snap(GLPoint2f((float)gates[i].x, (float)gates[i].y));
		const unsigned long id = doc->circuit.getNextAvailableGateID();
		run(new cmdCreateGate(page, &doc->circuit, id, gates[i].gate, at.x, at.y));
		guiGate* g = doc->circuit.getGate(id);
		if (g == nullptr) continue;
		ids[(size_t)i] = id;
		ParameterMap gui = *g->getAllGUIParams();
		ParameterMap logic = *g->getAllLogicParams();
		if (gates[i].label != nullptr) gui["LABEL_TEXT"] = gates[i].label;
		// Turned before it's wired, so its wires meet the pins where they are.
		const double turn = std::fmod(std::fmod(gates[i].angle, 360.0) + 360.0, 360.0);
		if (turn != 0) {
			std::ostringstream oss;
			oss << turn;
			gui["angle"] = oss.str();
		}
		run(new cmdSetParams(&doc->circuit, id, paramSet(&gui, &logic)));
	}
	for (int i = 0; i < wireCount; i++) {
		const CLBuildWire& w = wires[i];
		if (w.from < 0 || w.from >= gateCount || w.to < 0 || w.to >= gateCount || !w.fromPin || !w.toPin) continue;
		if (!ids[(size_t)w.from] || !ids[(size_t)w.to]) continue;
		klsCommand* c = edits::gateConnection(&doc->circuit, page, ids[(size_t)w.from], w.fromPin,
		                                      ids[(size_t)w.to], w.toPin);
		if (c) run(c);
	}
	page->collisionUpdate();

	// Route the new wires together, around everything else on the page.
	std::set<unsigned long> newWires;
	for (unsigned long id : ids) {
		guiGate* g = id ? doc->circuit.getGate(id) : nullptr;
		if (!g) continue;
		for (const auto& c : g->getConnections()) if (c.second) newWires.insert(c.second->getID());
	}
	std::vector<unsigned long> wireIds(newWires.begin(), newWires.end());
	for (WireReshape& r : edits::rerouteWires(page, wireIds))
		steps.push_back(new cmdWireSegDrag(&doc->circuit, page, r.id, r.before, r.after));
	if (steps.empty()) return 0;
	for (klsCommand* c : steps) c->setCanvas(page);
	submit(doc, page, new cmdPasteBlock(steps, undoName ? undoName : "Build"));

	page->unselectAllGates();
	page->unselectAllWires();
	int made = 0;
	for (unsigned long id : ids)
		if (guiGate* g = id ? doc->circuit.getGate(id) : nullptr) { g->select(); made++; }
	page->collisionUpdate();
	return made;
} CL_API_CATCH_RETURN(-1)
