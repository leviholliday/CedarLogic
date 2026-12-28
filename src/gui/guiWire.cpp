/*****************************************************************************
   Project: CEDAR Logic Simulator
   Copyright 2006 Cedarville University, Benjamin Sprague,
					 Matt Lewellyn, and David Knierim
   All rights reserved.
   For license information see license.txt included with distribution.

   guiWire: GUI representation of wire objects
*****************************************************************************/

#include <cassert>

#include "guiWire.h"
#include "PaletteDrag.h"
#include "RenderMode.h"
#include "render/Scene.h"
#include "render/RenderStyle.h"
#include "route/WireRoute.h"
#include "Settings.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <stack>
#include <utility>
#include "guiGate.h"
#include "GUICircuit.h"
#include "XMLParser.h"
#include "gl_defs.h"

#ifndef CL_NO_WX
class MainApp;
DECLARE_APP(MainApp)
#endif

// Returns distance from p1 to p2
float lineMagnitude(GLPoint2f p1, GLPoint2f p2) {
	return sqrt(pow(p1.x - p2.x, 2) + pow(p1.y - p2.y, 2));
}

// Returns distance from point p to line defined by l1 and l2
float distanceToLine(GLPoint2f p, GLPoint2f l1, GLPoint2f l2) {

	float lineMag = lineMagnitude(l1, l2);

	if (lineMag < EQUALRANGE) {
		return FLT_MAX;
	}

	float u = (((p.x - l1.x)*(l2.x - l1.x)) + ((p.y - l1.y)*(l2.y - l1.y)));

	u = u / pow(lineMag, 2);

	if (u < EQUALRANGE || u > 1) {
		return min(lineMagnitude(p, l1), lineMagnitude(p, l2));
	}
	else {
		return lineMagnitude(p, GLPoint2f(l1.x + u*(l2.x - l1.x), l1.y + u*(l2.y - l1.y)));
	}
}


guiWire::guiWire() : klsCollisionObject(COLL_WIRE) {
	selected = false;
	setVerticalBar = true;
	// Start segs at 1, since 0 is reserved for the base vertical segment
	nextSegID = 1;
	segMap[0].verticalSeg = true;
	segMap[0].id = 0;
	// Reset state of currentDragSeg is -1
	currentDragSegment = -1;
	headSegment = 0; // since the base vertical seg is 0
	
	// By default, wires have only one line.
	// Also by default, the state of this line is HI_Z.
	ids.resize(1);
	state.resize(1, HI_Z);
}

// TJD. 9/26/2016
// Added destructor to fix memory bug after transition from mingw to windows.
// The bug showed itself by segfaulting when copying a gate with a wire selected.
// The problem was that wireSegment-s that are owned by guiWire and destroyed
// implicitly by its default destructor were being referenced in klsCollisionObject's destructor.
// There is a call to insertSubObject() that passes pointers to guiWire's wireSegments into the base class.
// This problem did not show up in mingw because gcc is too lenient about deleted data.
// gcc leaves recently deleted stuff alone, windows overwrites it immediately with arbitrary data.
guiWire::~guiWire() {
	detachSubObjects();
	detachFromCollisions();
}

// Resolve a connection's gate id to its live guiGate* via the owning circuit.
guiGate* guiWire::gateOf(const wireConnection& c) const {
	guiGate *gate = gCircuit != nullptr ? gCircuit->getGate(c.gid) : nullptr;
	assert(gate != nullptr && "wire holds a connection to a gate that no longer exists");
	return gate;
}

// Add an input connection to the wire
void guiWire::addConnection(guiGate* iGate, string connection, bool openMode) {

	wireConnection temp;
	// Fill all necessary items - need a pointer to the gate, an id for copy/paste
	temp.gid = iGate->getID();
	temp.connection = connection;
	// A pin is held once. A damaged paste can connect the same pin twice; the
	// second record outlived the first's removal and named a pin left free.
	for (const wireConnection &c : connectPoints)
		if (c.gid == temp.gid && c.connection == temp.connection) return;
	connectPoints.push_back(temp);
	if (openMode) return; // On open, don't calc shape until the seg tree is explicity set
	if (connectPoints.size() < 3) { setVerticalBar = true; calcShape(); return; }
	this->detachSubObjects(); // prevent coll checker pointers from invalidating
	// Find the nearest segment
	GLPoint2f hsPoint;
	float minDistance = FLT_MAX; long closestSeg = headSegment;
	iGate->getHotspotCoords(connection, hsPoint.x, hsPoint.y);
	map < long, wireSegment >::iterator segWalk = segMap.begin();
	while (segWalk != segMap.end()) {
		float distance = distanceToLine(hsPoint, (segWalk->second).begin, (segWalk->second).end);
		if (distance < minDistance) {
			minDistance = distance;
			closestSeg = (segWalk->first);
		}
		segWalk++;
	}
	// closestSeg knows the nearest segment.  If it is vertical, then we just create a horizontal seg from it.
	//	But if it is horizontal, we need a vertical seg.
	//	When mergeSegments is called, extension of existing segments is accomplished.
	if (segMap[closestSeg].isHorizontal()) { // create the vertical seg
		if (segMap[closestSeg].begin == segMap[closestSeg].end) segMap[closestSeg].end.x += 1;
		segMap[nextSegID] = wireSegment(GLPoint2f(hsPoint.x, min(hsPoint.y, segMap[closestSeg].begin.y)), GLPoint2f(hsPoint.x, max(hsPoint.y, segMap[closestSeg].begin.y)), true, nextSegID);
		segMap[closestSeg].intersects[hsPoint.x].push_back(nextSegID);
		segMap[nextSegID].intersects[segMap[closestSeg].begin.y].push_back(closestSeg);
	}
	else { // create the horizontal seg
		if (segMap[closestSeg].begin == segMap[closestSeg].end) segMap[closestSeg].end.y += 1;
		segMap[nextSegID] = wireSegment(GLPoint2f(min(hsPoint.x, segMap[closestSeg].begin.x), hsPoint.y), GLPoint2f(max(hsPoint.x, segMap[closestSeg].begin.x), hsPoint.y), false, nextSegID);
		segMap[closestSeg].intersects[hsPoint.y].push_back(nextSegID);
		segMap[nextSegID].intersects[segMap[closestSeg].begin.x].push_back(closestSeg);
	}
	segMap[nextSegID].connections.push_back(temp);
	segMap[closestSeg].calcBBox();
	segMap[nextSegID].calcBBox();
	nextSegID++;
	// Now merge the segments just so's there's no complaints
	mergeSegments();
	this->calcBBox();
}

void guiWire::removeConnection(IDType gid, string connection) {
	// Find the connection I'm looking for and simply eradicate it
	for (unsigned int i = 0; i < connectPoints.size(); i++) {
		if (connectPoints[i].connection == connection && connectPoints[i].gid == gid) {
			connectPoints.erase(connectPoints.begin() + i);
			//calcShape();
			break;
		}
	}
	if (connectPoints.size() < 2) {
		// Too few ends left to reshape around, but no segment may go on
		// recording the pin: a save writes the records, and the reload would
		// join it again.
		this->detachSubObjects();
		for (auto &seg : segMap) {
			vector < wireConnection > &conns = seg.second.connections;
			for (auto c = conns.begin(); c != conns.end(); )
				c = (c->gid == gid && c->connection == connection) ? conns.erase(c) : c + 1;
		}
		calcBBox();
		return;
	}
	this->detachSubObjects(); // prevent coll checker pointers from invalidating
	// Now I need to find the segment with this thing and update the tree
	long segID = 0; bool found = false;
	map < long, wireSegment >::iterator segWalk = segMap.begin();
	while (segWalk != segMap.end() && !found) {
		for (unsigned int i = 0; i < (segWalk->second).connections.size(); i++) {
			if ((segWalk->second).connections[i].gid == gid && (segWalk->second).connections[i].connection == connection) {
				// We found the match, remove it
				segID = (segWalk->first); found = true;
				(segWalk->second).connections.erase((segWalk->second).connections.begin() + i);
				break;
			}
		}
		segWalk++;
	}

	// Now trim the segment if necessary and walk back through the tree.
	// Only from the segment that recorded the pin: when none did (a drawing
	// that had drifted from the pins), segID was 0 and the walk trimmed, or
	// made, a segment 0 that had nothing to do with it. And only along
	// crossings to segments that are there: segMap[] on a missing id makes one.
	while (found && segMap.count(segID) && segMap[segID].connections.size() == 0 && segMap[segID].intersects.size() == 1) {
		long oldSegID = segID;
		const vector < long > &across = segMap[oldSegID].intersects.begin()->second;
		if (across.empty() || across[0] == oldSegID || segMap.count(across[0]) == 0) break;
		segID = across[0];
		GLfloat mapKey = (segMap[segID].isVertical() ? segMap[oldSegID].begin.y : segMap[oldSegID].begin.x);
		for (unsigned int i = 0; i < segMap[segID].intersects[mapKey].size(); i++) {
			if (segMap[segID].intersects[mapKey][i] == oldSegID) segMap[segID].intersects[mapKey].erase(segMap[segID].intersects[mapKey].begin() + i);
		}
		segMap.erase(oldSegID);
		if (segMap[segID].intersects[mapKey].size() == 0) segMap[segID].intersects.erase(mapKey);
	}
	// Refresh the tree
	mergeSegments();
	calcBBox();
}

long guiWire::numConnections() {
	return connectPoints.size();
}

vector < wireConnection > guiWire::getConnections() {
	return connectPoints;
}

// Emit the wire's segments (state-colored) + connection dots into the Scene.
namespace {
	inline void wmixU(unsigned long long& h, unsigned long long v) {
		h = (h ^ v) * 1099511628211ULL;
	}
	inline void wmixF(unsigned long long& h, float f) {
		unsigned u; std::memcpy(&u, &f, sizeof u); wmixU(h, u);
	}
}

unsigned long long guiWire::geometryHash() const {
	unsigned long long h = 1469598103934665603ULL;
	for (const GLLine2f& seg : renderInfo.lineSegments) {
		wmixF(h, seg.begin.x); wmixF(h, seg.begin.y);
		wmixF(h, seg.end.x);   wmixF(h, seg.end.y);
	}
	return h;
}

unsigned long long guiWire::appearanceHash() const {
	unsigned long long h = geometryHash();
	wmixU(h, selected ? 1u : 0u);
	for (StateType s : state) wmixU(h, (unsigned)s);
	return h;
}

void guiWire::drawToScene(cl::render::Scene& scene,
                          const cl::render::RenderStyle& style) {
	using namespace cl::render;
	if (connectPoints.size() < 2) return;

	const bool isBus = ids.size() != 1;

	Stroke s;
	s.width = (isBus ? 4.0f : 1.0f) * style.wireScale * style.projectorWire();
	bool simLit = false;   // Simulation View: this wire is on, so it glows
	if (style.simView && style.coverOutputs) {
		// Predict, then reveal: no wire gives a light's answer away.
		s.color = style.simOff();
	} else if (!style.colorOutput || !style.showLiveState) {
		// Print/topology: black, weight carries bus vs net (state ignored).
		s = style.wire(WireState::Low, isBus);
	} else {
		// Screen: replicate draw()'s decimal-gradient state coloring.
		bool conflict = false, unknown = false, hiz = false;
		double redness = 0;
		for (int i = 0; i < (int)state.size(); i++) {
			switch (state[i]) {
				case ONE:      redness += pow(2.0, i); break;
				case HI_Z:     hiz = true; break;
				case UNKNOWN:  unknown = true; break;
				case CONFLICT: conflict = true; break;
				default:       break;
			}
		}
		double denom = pow(2.0, (double)state.size()) - 1;
		if (denom > 0) redness /= denom;
		if (style.simView) {
			// Neon when any bit is on, dim slate when off; problems stand out.
			if (conflict)            s.color = style.simError();
			else if (unknown || hiz) s.color = style.simWarn(unknown ? Signal::Unknown : Signal::HiZ);
			else if (redness > 0)    { s.color = style.simOn(); simLit = true; }
			else                     s.color = style.simOff();
		}
		else if (conflict) s.color = style.signal(Signal::Conflict);
		else if (unknown)  s.color = style.signal(Signal::Unknown);
		else if (hiz)      s.color = style.signal(Signal::HiZ);
		else               s.color = style.wireLevel((float)redness);   // by how many bits are high
	}
	const bool isSelectedNow = selected && style.showSelection;
	s.dashed = isSelectedNow;

	const std::vector<GLLine2f>& segs = renderInfo.lineSegments;
	if (!segs.empty()) {
		std::vector<Point> pts;
		pts.reserve(segs.size() * 2);
		for (size_t i = 0; i < segs.size(); i++) {
			pts.push_back(Point(segs[i].begin.x, segs[i].begin.y));
			pts.push_back(Point(segs[i].end.x, segs[i].end.y));
		}
		// A soft accent halo behind the dash -- unlike a gate outline, a wire's
		// stroke color carries real state meaning, so selection can't just
		// recolor it; the glow adds the same "this is selected" read as the
		// gate halo without losing that.
		// Simulation View: a soft neon glow under wires that are on.
		if (simLit) {
			const float k = style.projectorWire();
			scene.lines(&pts[0], pts.size(), Stroke(Color(s.color.r, s.color.g, s.color.b, 0.10f), s.width + 7.0f * k));
			scene.lines(&pts[0], pts.size(), Stroke(Color(s.color.r, s.color.g, s.color.b, 0.22f), s.width + 3.0f * k));
		}
		if (isSelectedNow) {
			const Color ac = style.accent();
			scene.lines(&pts[0], pts.size(), Stroke(Color(ac.r, ac.g, ac.b, 0.30f * style.selectionFade), s.width + 4.0f));
		}
		scene.lines(&pts[0], pts.size(), s);
	}

	const float r = (float)appConfig().appSettings.wireConnRadius;
	for (size_t i = 0; i < renderInfo.intersectPoints.size(); i++)
		scene.fillCircle(Point(renderInfo.intersectPoints[i].x,
		                       renderInfo.intersectPoints[i].y), r, s.color);
	if (appConfig().appSettings.wireConnVisible)
		for (size_t i = 0; i < renderInfo.vertexPoints.size(); i++)
			scene.fillCircle(Point(renderInfo.vertexPoints[i].x,
			                       renderInfo.vertexPoints[i].y), r, s.color);
}

bool guiWire::hover(float cx, float cy, float delta) {

	// Set up the mouse as a collision object:
	klsCollisionObject mouse(COLL_MOUSEBOX);
	klsBBox mBox = mouse.getBBox();
	mBox.addPoint(GLPoint2f(cx, cy));
	mBox.extendTop(delta);
	mBox.extendBottom(delta);
	mBox.extendLeft(delta);
	mBox.extendRight(delta);
	mouse.setBBox(mBox);

	// Check if any segments collide with the mouse:
	if (this->overlaps(&mouse)) {
		CollisionGroup cg = this->checkSubsToObj(&mouse);
		if (!cg.empty()) {
			return true;
		}
	}

	return false;
}

// Return the begin point of the initial vertical bar seg segMap[headSegment].  All other segs
//	hold a delta to this so we know where to move them when the 
//	user shifts the whole wire
GLPoint2f guiWire::getCenter(void) {
	return segMap[headSegment].begin;
}

void guiWire::move(GLPoint2f origin, GLPoint2f delta) {

	// Only move if all connections are selected, else just let the updateConnectionPos
	//		figure it all out as various connections are moved
	for (unsigned int i = 0; i < connectPoints.size(); i++) {
		if (!(gateOf(connectPoints[i])->isSelected())) return;
	}

	GLPoint2f realDelta = origin + delta - segMap[headSegment].begin;

	map < long, wireSegment >::iterator segWalk = segMap.begin();

	// Walk the list from second seg on out to move segs by differentials
	while (segWalk != segMap.end()) {
		(segWalk->second).begin += realDelta;
		(segWalk->second).end += realDelta;
		(segWalk->second).calcBBox();
		segWalk++;
	}
	// Make sure the intersection maps have the correct points (since they moved)
	refreshIntersections();

	this->calcBBox();
}

// Create the bbox for this wire, based on
// the bboxes of the wire segments. Also,
// add the wire segments into the subObjs list:
void guiWire::calcBBox() {
	this->detachSubObjects();

	map < long, wireSegment >::iterator segWalk = segMap.begin();
	while (segWalk != segMap.end()) {
		this->insertSubObject(&(segWalk->second));
		segWalk++;
	}

	this->resetBBox();
	this->makeValidBBox();
}

// Take existing segment connections and update their map keys, returns true if interesting segment is found
bool guiWire::refreshIntersections(bool removeBadSegs) {
	bool retVal = false;
	// Update the intersection maps for the new locations
	map < long, wireSegment >::iterator segWalk = segMap.begin();
	while (segWalk != segMap.end()) {
		map < GLfloat, vector < long > > refreshMap;
		map < GLfloat, vector < long > >::iterator isectWalk = (segWalk->second).intersects.begin();
		while (isectWalk != (segWalk->second).intersects.end()) {
			for (unsigned int j = 0; j < (isectWalk->second).size(); j++) {
				// Simply set value at new location...
				if (removeBadSegs && segMap.find((isectWalk->second)[j]) == segMap.end()) { /*wxGetApp().logfile << "returning true" << endl;*/ retVal = true; continue; }
				if ((segWalk->second).isVertical()) refreshMap[segMap[(isectWalk->second)[j]].begin.y].push_back((isectWalk->second)[j]);
				else refreshMap[segMap[(isectWalk->second)[j]].begin.x].push_back((isectWalk->second)[j]);
			}
			isectWalk++;
		}
		// ... and assign the new map
		(segWalk->second).intersects = refreshMap;
		segWalk++;
	}
	return retVal;
}

bool guiWire::isSelected(void) {
	return selected;
};

void guiWire::select(void) { selected = true; };

void guiWire::unselect(void) { selected = false; };

void guiWire::setID(IDType nid) {
	ids[0] = nid;
}

IDType guiWire::getID() const {
	return ids[0];
}

void guiWire::setIDs(const std::vector<IDType> &ids) {
	this->ids = ids;
	this->state.resize(ids.size(), HI_Z);
}

const std::vector<IDType> & guiWire::getIDs() const {
	return ids;
}

void guiWire::setState(vector<StateType> state) {
	this->state = state;
};

void guiWire::setSubState(IDType buslineId, StateType state) {
	for (int i = 0; i < (int)this->state.size(); i++) {
		if (ids[i] == buslineId) {
			this->state[i] = state;
		}
	}
}

const vector<StateType> & guiWire::getState() const {
	return state;
};

// Save segment tree and wire info
void guiWire::saveWire(XMLParser* xparse) {
	xparse->openTag("wire");
	// Save the IDs for the wire (of course)
	xparse->openTag("ID");
	ostringstream oss;
	for (IDType id : ids) {
		oss << id << ' ';
	}
	xparse->writeTag("ID", oss.str());
	xparse->closeTag("ID");
	// Save the tree
	xparse->openTag("shape");
	// Step through the map, save each seg's info
	map < long, wireSegment >::iterator segWalk = segMap.begin();
	while (segWalk != segMap.end()) {
		if ((segWalk->second).isVertical()) xparse->openTag("vsegment");
		else xparse->openTag("hsegment");
		// ID
		oss.str(""); oss.clear();
		oss << (segWalk->second).id;
		xparse->openTag("ID");
		xparse->writeTag("ID", oss.str());
		xparse->closeTag("ID");
		// position - begin/end points
		oss.str(""); oss.clear();
		oss << (segWalk->second).begin.x << "," << (segWalk->second).begin.y << "," << (segWalk->second).end.x << "," << (segWalk->second).end.y;
		xparse->openTag("points");
		xparse->writeTag("points", oss.str());
		xparse->closeTag("points");
		// connections - gid and connection string
		for (unsigned int i = 0; i < (segWalk->second).connections.size(); i++) {
			xparse->openTag("connection");
			oss.str(""); oss.clear();
			oss << (segWalk->second).connections[i].gid;
			xparse->openTag("GID");
			xparse->writeTag("GID", oss.str());
			xparse->closeTag("GID");
			oss.str(""); oss.clear();
			oss << (segWalk->second).connections[i].connection;
			xparse->openTag("name");
			xparse->writeTag("name", oss.str());
			xparse->closeTag("name");
			xparse->closeTag("connection");
		}
		// intersections - must store the intersection map
		map < GLfloat, vector < long > >::iterator isectWalk = (segWalk->second).intersects.begin();
		while (isectWalk != (segWalk->second).intersects.end()) {
			for (unsigned int j = 0; j < (isectWalk->second).size(); j++) {
				xparse->openTag("intersection");
				oss.str(""); oss.clear();
				oss << isectWalk->first << " " << (isectWalk->second)[j];
				xparse->writeTag("intersection", oss.str());
				xparse->closeTag("intersection");
			}
			isectWalk++;
		}
		if ((segWalk->second).isVertical()) xparse->closeTag("vsegment");
		else xparse->closeTag("hsegment");
		segWalk++;
	}
	xparse->closeTag("shape");

	xparse->closeTag("wire");
}

// Save in v1.x compatible format (single wire ID)
void guiWire::saveWireLegacy(XMLParser* xparse) {
	xparse->openTag("wire");
	// Save only the first/primary ID for v1.x compatibility
	xparse->openTag("ID");
	ostringstream oss;
	oss << getID();  // Use single ID
	xparse->writeTag("ID", oss.str());
	xparse->closeTag("ID");
	// Save the tree (same as modern format)
	xparse->openTag("shape");
	map < long, wireSegment >::iterator segWalk = segMap.begin();
	while (segWalk != segMap.end()) {
		if ((segWalk->second).isVertical()) xparse->openTag("vsegment");
		else xparse->openTag("hsegment");
		// ID
		oss.str(""); oss.clear();
		oss << (segWalk->second).id;
		xparse->openTag("ID");
		xparse->writeTag("ID", oss.str());
		xparse->closeTag("ID");
		// position - begin/end points
		oss.str(""); oss.clear();
		oss << (segWalk->second).begin.x << "," << (segWalk->second).begin.y << "," << (segWalk->second).end.x << "," << (segWalk->second).end.y;
		xparse->openTag("points");
		xparse->writeTag("points", oss.str());
		xparse->closeTag("points");
		// connections - gid and connection string
		for (unsigned int i = 0; i < (segWalk->second).connections.size(); i++) {
			xparse->openTag("connection");
			oss.str(""); oss.clear();
			oss << (segWalk->second).connections[i].gid;
			xparse->openTag("GID");
			xparse->writeTag("GID", oss.str());
			xparse->closeTag("GID");
			oss.str(""); oss.clear();
			oss << (segWalk->second).connections[i].connection;
			xparse->openTag("name");
			xparse->writeTag("name", oss.str());
			xparse->closeTag("name");
			xparse->closeTag("connection");
		}
		// intersections
		map < GLfloat, vector < long > >::iterator isectWalk = (segWalk->second).intersects.begin();
		while (isectWalk != (segWalk->second).intersects.end()) {
			for (unsigned int j = 0; j < (isectWalk->second).size(); j++) {
				xparse->openTag("intersection");
				oss.str(""); oss.clear();
				oss << isectWalk->first << " " << (isectWalk->second)[j];
				xparse->writeTag("intersection", oss.str());
				xparse->closeTag("intersection");
			}
			isectWalk++;
		}
		if ((segWalk->second).isVertical()) xparse->closeTag("vsegment");
		else xparse->closeTag("hsegment");
		segWalk++;
	}
	xparse->closeTag("shape");
	xparse->closeTag("wire");
}

map < long, wireSegment > guiWire::getSegmentMap(void) { return segMap; };

// Atomically swap in a new segment tree: detach the collision sub-objects (raw
// pointers into the segMap values we're about to destroy), move the new map in,
// then rebuild the sub-object registration via calcBBox. Every wholesale segMap
// replacement routes through here so a reassignment can never leave the collision
// checker holding a dangling pointer into a freed wireSegment.
void guiWire::commitSegMap(map < long, wireSegment > newSegMap) {
	this->detachSubObjects();
	segMap = std::move(newSegMap);
	this->calcBBox();
}

void guiWire::setSegmentMap(map < long, wireSegment > newSegMap) {
	// An empty shape has no head segment to read (begin() and rbegin() below
	// would be undefined): keep whatever routing the wire already has.
	if (newSegMap.empty()) return;
	commitSegMap(std::move(newSegMap));
	headSegment = ((segMap.begin())->first);
	// (An id of LONG_MAX, from damaged text, has no next.)
	const long last = (segMap.rbegin())->first;
	nextSegID = last < LONG_MAX ? last + 1 : last;
	endSegDrag();
};

map < long, wireSegment > guiWire::getOldSegmentMap(void) { return oldSegMap; };

// How close a pin or a touching run must be to count (the shapes a drag
// leaves are a little off the grid).
static const float kSoundSlack = 0.05f;

bool guiWire::isSoundShape(const map < long, wireSegment > &shape, std::string *why) {
	const char *flaw = nullptr;
	if (connectPoints.size() >= 2 && shape.empty()) flaw = "it has no shape";
	if (flaw == nullptr) flaw = segmentFlaw(shape);
	if (flaw == nullptr) flaw = pinFlaw(shape);
	if (flaw == nullptr) flaw = layoutFlaw(shape);
	if (flaw != nullptr && why != nullptr) *why = flaw;
	return flaw == nullptr;
}

const char *guiWire::segmentFlaw(const map < long, wireSegment > &shape) {
	for (const auto &entry : shape) {
		const wireSegment &s = entry.second;
		// The loader renumbers ids past the limit, so one here (a paste) saved differently.
		if (entry.first < 0 || entry.first > MAX_SEGMENT_ID) return "a segment's id is out of range";
		if (!std::isfinite(s.begin.x) || !std::isfinite(s.begin.y) || !std::isfinite(s.end.x) || !std::isfinite(s.end.y))
			return "a segment has an end that isn't a number";
		if (s.isVertical() ? std::fabs(s.begin.x - s.end.x) > kSoundSlack : std::fabs(s.begin.y - s.end.y) > kSoundSlack)
			return "a segment runs across its own direction";
		for (const auto &x : s.intersects) {
			if (!std::isfinite(x.first)) return "a crossing isn't at a number";
			for (long other : x.second) {
				if (other == entry.first || shape.count(other) == 0) return "a crossing names a segment that isn't there";
				// Recorded on both runs: a one-sided crossing is lost or redrawn on
				// the next load.
				bool back = false;
				for (const auto &y : shape.at(other).intersects)
					for (long id : y.second) back = back || id == entry.first;
				if (!back) return "a crossing is recorded on one run only";
			}
		}
		// Two straight runs cross once at most.
		std::vector<long> crossed;
		for (const auto &x : s.intersects) crossed.insert(crossed.end(), x.second.begin(), x.second.end());
		std::sort(crossed.begin(), crossed.end());
		if (std::adjacent_find(crossed.begin(), crossed.end()) != crossed.end()) return "a crossing is recorded twice";
		// A run of no length among others is merged away by the next load.
		if (shape.size() > 1 && std::fabs(s.begin.x - s.end.x) <= EQUALRANGE && std::fabs(s.begin.y - s.end.y) <= EQUALRANGE)
			return "a segment has no length";
	}
	return nullptr;
}

// Each held pin recorded once, on a segment reaching it; nothing else recorded.
const char *guiWire::pinFlaw(const map < long, wireSegment > &shape) {
	std::vector<bool> recorded(connectPoints.size(), false);
	for (const auto &entry : shape) {
		const wireSegment &s = entry.second;
		for (const wireConnection &c : s.connections) {
			size_t i = 0;
			while (i < connectPoints.size() && !(connectPoints[i].gid == c.gid && connectPoints[i].connection == c.connection)) i++;
			if (i == connectPoints.size()) return "it records a pin it doesn't hold";
			if (recorded[i]) return "it records a pin twice";
			recorded[i] = true;
			guiGate *g = gCircuit != nullptr ? gCircuit->getGate(c.gid) : nullptr;
			if (g == nullptr) return "it records a pin of a gate that isn't there";
			float px = 0, py = 0;
			g->getHotspotCoords(c.connection, px, py);
			if (px < (std::min)(s.begin.x, s.end.x) - kSoundSlack || px > (std::max)(s.begin.x, s.end.x) + kSoundSlack ||
			    py < (std::min)(s.begin.y, s.end.y) - kSoundSlack || py > (std::max)(s.begin.y, s.end.y) + kSoundSlack)
				return "a segment records a pin it doesn't reach";
		}
	}
	for (size_t i = 0; i < connectPoints.size(); i++)
		if (!recorded[i] && !shape.empty()) return "a pin it holds is on no segment";
	return nullptr;
}

const char *guiWire::layoutFlaw(const map < long, wireSegment > &shape) {
	// No dead end: a segment with no pin joins at least two others (a run left
	// where a pin was refused leads nowhere, and the next load trims it).
	if (shape.size() > 1)
		for (const auto &entry : shape) {
			size_t joins = 0;
			for (const auto &x : entry.second.intersects) joins += x.second.size();
			if (entry.second.connections.empty() && joins < 2) return "a segment leads nowhere";
		}
	// One piece: segments that touch are joined (union-find over the pairs).
	std::vector<const wireSegment *> segs;
	for (const auto &entry : shape) segs.push_back(&entry.second);
	std::vector<size_t> up(segs.size());
	for (size_t i = 0; i < up.size(); i++) up[i] = i;
	auto root = [&up](size_t i) {
		while (up[i] != i) i = up[i] = up[up[i]];
		return i;
	};
	for (size_t i = 0; i < segs.size(); i++)
		for (size_t j = i + 1; j < segs.size(); j++) {
			const wireSegment &a = *segs[i], &b = *segs[j];
			const bool touch =
				(std::min)((std::max)(a.begin.x, a.end.x), (std::max)(b.begin.x, b.end.x)) + kSoundSlack >= (std::max)((std::min)(a.begin.x, a.end.x), (std::min)(b.begin.x, b.end.x)) &&
				(std::min)((std::max)(a.begin.y, a.end.y), (std::max)(b.begin.y, b.end.y)) + kSoundSlack >= (std::max)((std::min)(a.begin.y, a.end.y), (std::min)(b.begin.y, b.end.y));
			if (touch) up[root(i)] = root(j);
		}
	for (size_t i = 1; i < segs.size(); i++)
		if (root(i) != root(0)) return "it is in pieces";
	// Two runs along one line that meet are one run: the merge a load does
	// joins them.
	for (size_t i = 0; i < segs.size(); i++)
		for (size_t j = i + 1; j < segs.size(); j++) {
			const wireSegment &a = *segs[i], &b = *segs[j];
			if (a.isVertical() != b.isVertical()) continue;
			const bool v = a.isVertical();
			if (std::fabs(v ? a.begin.x - b.begin.x : a.begin.y - b.begin.y) > EQUALRANGE) continue;
			const float alo = v ? (std::min)(a.begin.y, a.end.y) : (std::min)(a.begin.x, a.end.x);
			const float ahi = v ? (std::max)(a.begin.y, a.end.y) : (std::max)(a.begin.x, a.end.x);
			const float blo = v ? (std::min)(b.begin.y, b.end.y) : (std::min)(b.begin.x, b.end.x);
			const float bhi = v ? (std::max)(b.begin.y, b.end.y) : (std::max)(b.begin.x, b.end.x);
			if (alo <= bhi + EQUALRANGE && blo <= ahi + EQUALRANGE) return "two runs lie along one line";
		}
	return nullptr;
}

// Calculates a default three-segment shape for the wire, from source to destination, squared halfway
void guiWire::calcShape() {
	this->detachSubObjects(); // prevent coll checker pointers from invalidating

	// Get rid of the old shape
	segMap.clear();
	// The shape is new, so its numbering may start again: an id far out of
	// range (a damaged paste) would otherwise be carried on into it.
	if (nextSegID < 1 || nextSegID > MAX_SEGMENT_ID) nextSegID = 1;

	// If there are less than 2 connect points then there is no reason to create a shape
	if (connectPoints.size() < 2) return;
	// Gather the pins for the router: each connection's hotspot coordinate and
	// whether that hotspot faces vertically. Pin index i maps back to
	// connectPoints[i].
	cl::route::RouteInput in;
	in.pins.reserve(connectPoints.size());
	for (const wireConnection &c : connectPoints) {
		cl::route::Pin p;
		gateOf(c)->getHotspotCoords(c.connection, p.x, p.y);
		p.verticalHotspot = gateOf(c)->isVerticalHotspot(c.connection);
		in.pins.push_back(p);
	}
	// addConnection always sets setVerticalBar before calling calcShape, so this
	// is effectively always a snap; trunkPos is only consulted when it isn't.
	in.snapTrunk = setVerticalBar;
	in.trunkPos = trunkHint;
	in.nextId = nextSegID;

	cl::route::RouteResult routed = cl::route::TrunkRouter().route(in);

	// Record the trunk for straightenRoute's overlap avoidance, mirroring the
	// router's cases: an L-bend (pins facing different ways) has none; two
	// up/down pins at different heights get a horizontal trunk; otherwise it's
	// vertical.
	{
		float minx = FLT_MAX, maxx = -FLT_MAX, miny = FLT_MAX, maxy = -FLT_MAX;
		for (const cl::route::Pin &p : in.pins) {
			// Parenthesized: windows.h defines min and max as macros.
			minx = (std::min)(minx, p.x); maxx = (std::max)(maxx, p.x);
			miny = (std::min)(miny, p.y); maxy = (std::max)(maxy, p.y);
		}
		const bool v0 = in.pins[0].verticalHotspot, v1 = in.pins[1].verticalHotspot;
		hasTrunk = (v0 == v1) || in.pins.size() > 2;   // mixed with 3+ pins: a vertical trunk (TrunkRouter case A)
		const bool horizontalTrunk = v0 && v1 && miny != maxy;
		lastTrunk = routed.trunkPos;
		trunkLo = horizontalTrunk ? miny : minx;
		trunkHi = horizontalTrunk ? maxy : maxx;
	}

	// Make sure the vertical bar is not reset unless I want it to be
	setVerticalBar = false;
	buildFromRoute(routed);
}

void guiWire::adoptRoute(const cl::route::RouteResult &routed) {
	this->detachSubObjects(); // prevent coll checker pointers from invalidating
	segMap.clear();
	// A shape from the page-wide router has no single trunk to slide.
	hasTrunk = false;
	setVerticalBar = false;
	buildFromRoute(routed);
}

// Translate a routed topology into the segment map: one wireSegment per routed
// segment, its connections resolved from pin indices and its junctions copied
// into the intersects map.
void guiWire::buildFromRoute(const cl::route::RouteResult &routed) {
	for (const cl::route::Segment &rs : routed.segments) {
		wireSegment ws(GLPoint2f(rs.bx, rs.by), GLPoint2f(rs.ex, rs.ey), rs.vertical, rs.id);
		for (int pinIdx : rs.pins)
			if (pinIdx >= 0 && pinIdx < (int)connectPoints.size()) ws.connections.push_back(connectPoints[pinIdx]);
		for (const std::pair<float, long> &cr : rs.crossings)
			ws.intersects[cr.first].push_back(cr.second);
		ws.calcBBox();
		segMap[rs.id] = ws;
	}
	nextSegID = routed.nextId;

	// Create the bounding box for collision checking
	mergeSegments();
	calcBBox();
}

//	Takes a mouse pointer and finds the segment in question, initializing the segment drag operation
bool guiWire::startSegDrag(klsCollisionObject* mouse) {
	oldSegMap = segMap; // store the initial mapping of the segment tree
	// We should only reach this if we are hovering, so find the segment in question
	CollisionGroup cg = this->checkSubsToObj(mouse);
	// If there are no segments then we shouldn't drag one
	if (cg.size() == 0) return false;
	this->detachSubObjects(); // prevent coll checker pointers from invalidating	
	// Take the segment nearest the pointer (ties: the lowest id), and fix the
	// connection points with new segments. (The hits come in a set ordered by
	// address: taking the first of them, at a corner where two runs meet,
	// dragged one or the other at random, run to run.)
	const GLPoint2f at((mouse->getBBox().getLeft() + mouse->getBBox().getRight()) / 2,
	                   (mouse->getBBox().getBottom() + mouse->getBBox().getTop()) / 2);
	auto distanceTo = [&at](const wireSegment* s) {
		const float cx = (std::max)((std::min)(s->begin.x, s->end.x), (std::min)(at.x, (std::max)(s->begin.x, s->end.x)));
		const float cy = (std::max)((std::min)(s->begin.y, s->end.y), (std::min)(at.y, (std::max)(s->begin.y, s->end.y)));
		return (cx - at.x) * (cx - at.x) + (cy - at.y) * (cy - at.y);
	};
	CollisionGroup::iterator cgWalk = cg.begin();
	for (CollisionGroup::iterator it = cg.begin(); it != cg.end(); ++it) {
		const wireSegment *a = (wireSegment*)(*it), *b = (wireSegment*)(*cgWalk);
		const float da = distanceTo(a), db = distanceTo(b);
		if (da < db || (da == db && a->id < b->id)) cgWalk = it;
	}
	GLPoint2f vertex;
	// Don't mess up the pointers; just add to this vector until we don't need the pointer anymore
	vector < wireSegment > segsToAddWhenFound;
	// Check connections on the current seg, if we need to extend segments to connections then do it
	for (unsigned int i = 0; i < ((wireSegment*)(*cgWalk))->connections.size(); i++) {
		gateOf(((wireSegment*)(*cgWalk))->connections[i])->getHotspotCoords(((wireSegment*)(*cgWalk))->connections[i].connection, vertex.x, vertex.y);
		if (((wireSegment*)(*cgWalk))->isVertical()) {
			segsToAddWhenFound.push_back(wireSegment(vertex, vertex, false, nextSegID++));
			segsToAddWhenFound[segsToAddWhenFound.size() - 1].intersects[vertex.x].push_back(((wireSegment*)(*cgWalk))->id);

			segsToAddWhenFound[segsToAddWhenFound.size() - 1].connections.push_back(((wireSegment*)(*cgWalk))->connections[i]);
			((wireSegment*)(*cgWalk))->intersects[vertex.y].push_back(segsToAddWhenFound[segsToAddWhenFound.size() - 1].id);
		}
		else { // just horizontal
			segsToAddWhenFound.push_back(wireSegment(vertex, vertex, true, nextSegID++));
			segsToAddWhenFound[segsToAddWhenFound.size() - 1].intersects[vertex.y].push_back(((wireSegment*)(*cgWalk))->id);

			segsToAddWhenFound[segsToAddWhenFound.size() - 1].connections.push_back(((wireSegment*)(*cgWalk))->connections[i]);
			((wireSegment*)(*cgWalk))->intersects[vertex.x].push_back(segsToAddWhenFound[segsToAddWhenFound.size() - 1].id);
		}
	}
	((wireSegment*)(*cgWalk))->connections.clear();
	currentDragSegment = ((wireSegment*)(*cgWalk))->id;
	for (unsigned int i = 0; i < segsToAddWhenFound.size(); i++) {
		segMap[segsToAddWhenFound[i].id] = segsToAddWhenFound[i];
	}
	mouseCoords = mouse->getBBox();
	return true;
}

//	The current dragging segment is moved to a new position
//	while the associated segments are added/modified to keep
//	our drag segment connected in the tree
void guiWire::updateSegDrag(klsCollisionObject* mouse) {
	if (currentDragSegment == -1) return; // break out on error, seg not set
	klsBBox newMouseCoords = mouse->getBBox();
	wireSegment oldSegmentPos = segMap[currentDragSegment];
	if (segMap[currentDragSegment].isVertical()) {
		float diff = newMouseCoords.getLeft() - mouseCoords.getLeft();
		segMap[currentDragSegment].begin.x += diff;
		segMap[currentDragSegment].end.x += diff;
	}
	else {
		float diff = newMouseCoords.getTop() - mouseCoords.getTop();
		segMap[currentDragSegment].begin.y += diff;
		segMap[currentDragSegment].end.y += diff;
	}
	segMap[currentDragSegment].calcBBox();
	refreshIntersections();
	// Update the other segments by extending/shrinking
	map < GLfloat, vector < long > >::iterator isectWalk = segMap[currentDragSegment].intersects.begin();
	while (isectWalk != segMap[currentDragSegment].intersects.end()) {
		// Cases here are if intersection is on endpoint or if intersection is in middle
		// 	if on endpoint, then shrink or grow intersected segment as necessary
		// As well, since the key to the map is x coord for horizontal segs and y coord for vertical segs...
		for (unsigned int z = 0; z < (isectWalk->second).size(); z++) {
			wireSegment* ws = &(segMap[(isectWalk->second)[z]]);
			float hsMin = FLT_MAX, hsMax = -FLT_MAX;
			// For endpoints on an intersected segment, there are three options:
			//		the dragged seg, the extreme hotspot, or the extreme intersection
			//		As always, begin is min, end is max
			if (segMap[currentDragSegment].isVertical()) {
				// Extend/shrink the endpoints if necessary, if in the middle then no mod necessary
				for (unsigned int i = 0; i < ws->connections.size(); i++) {
					GLPoint2f hsPoint;
					gateOf(ws->connections[i])->getHotspotCoords(ws->connections[i].connection, hsPoint.x, hsPoint.y);
					hsMin = min(hsMin, hsPoint.x);
					hsMax = max(hsMax, hsPoint.x);
				}
				map < GLfloat, vector < long > >::iterator wsLeft = ws->intersects.begin();
				float isectLeft = (wsLeft != ws->intersects.end() ? wsLeft->first : FLT_MAX);
				map < GLfloat, vector < long > >::reverse_iterator wsRight = ws->intersects.rbegin();
				float isectRight = (wsRight != ws->intersects.rend() ? wsRight->first : -FLT_MAX);
				ws->begin.x = min(segMap[currentDragSegment].begin.x, hsMin);
				ws->begin.x = min(ws->begin.x, isectLeft);
				ws->end.x = max(segMap[currentDragSegment].begin.x, hsMax);
				ws->end.x = max(ws->end.x, isectRight);
				ws->calcBBox();
			}
			else {
				// Extend/shrink the endpoints if necessary, if in the middle then no mod necessary
				for (unsigned int i = 0; i < ws->connections.size(); i++) {
					GLPoint2f hsPoint;
					gateOf(ws->connections[i])->getHotspotCoords(ws->connections[i].connection, hsPoint.x, hsPoint.y);
					hsMin = min(hsMin, hsPoint.y);
					hsMax = max(hsMax, hsPoint.y);
				}
				map < GLfloat, vector < long > >::iterator wsBottom = ws->intersects.begin();
				float isectBottom = (wsBottom != ws->intersects.end() ? wsBottom->first : FLT_MAX);
				map < GLfloat, vector < long > >::reverse_iterator wsTop = ws->intersects.rbegin();
				float isectTop = (wsTop != ws->intersects.rend() ? wsTop->first : -FLT_MAX);
				ws->begin.y = min(segMap[currentDragSegment].begin.y, hsMin);
				ws->begin.y = min(ws->begin.y, isectBottom);
				ws->end.y = max(segMap[currentDragSegment].begin.y, hsMax);
				ws->end.y = max(ws->end.y, isectTop);
				ws->calcBBox();
			}
		}
		isectWalk++;
	}

	refreshIntersections();

	this->calcBBox();
	mouseCoords = mouse->getBBox();

	generateRenderInfo();
}

//	The current dragging segment is dropped, clean up
void guiWire::endSegDrag() {
	this->detachSubObjects(); // prevent coll checker pointers from invalidating
	// Reset the drag segment var
	currentDragSegment = -1;
	// merge segments to get rid of messiness
	mergeSegments();
	this->calcBBox();
}

// Update the placement of a connection by extending/moving its
//	segment.  Will set up a mouse coord from the current position
//	and another one from the new position to pass to updateSegDrag
void guiWire::updateConnectionPos(unsigned long gid, string connection) {
	bool foundit = false;
	GLPoint2f newLocation;
	unsigned int connID = 0;
	map < long, wireSegment >::iterator segWalk = segMap.begin();

	while (segWalk != segMap.end() && !foundit) {
		for (unsigned int j = 0; j < (segWalk->second).connections.size() && !foundit; j++) {
			if ((segWalk->second).connections[j].gid == gid && (segWalk->second).connections[j].connection == connection) {
				gateOf((segWalk->second).connections[j])->getHotspotCoords(connection, newLocation.x, newLocation.y);
				foundit = true;
				currentDragSegment = (segWalk->first);
				connID = j;
				break;
			}
		}
		segWalk++;
	}
	if (!foundit) return;
	this->detachSubObjects(); // prevent coll checker pointers from invalidating
	klsBBox origin;
	if (!(gateOf(segMap[currentDragSegment].connections[connID])->isVerticalHotspot(segMap[currentDragSegment].connections[connID].connection))) {
		// We found the segment we're looking for
		if (segMap[currentDragSegment].isVertical()) {
			// If the seg is vertical then create a horizontal seg to handle the connection and remove the connection from the vertical seg
			segMap[nextSegID] = wireSegment(newLocation, GLPoint2f(segMap[currentDragSegment].begin.x, newLocation.y), false, nextSegID);
			segMap[nextSegID].intersects[segMap[currentDragSegment].begin.x].push_back(currentDragSegment);
			segMap[nextSegID].connections.push_back(segMap[currentDragSegment].connections[connID]);
			segMap[currentDragSegment].intersects[newLocation.y].push_back(nextSegID);
			segMap[currentDragSegment].connections.erase(segMap[currentDragSegment].connections.begin() + connID);
			// Now we'll handle the horizontal seg
			currentDragSegment = nextSegID;
			nextSegID++;
			connID = 0;
		}
		// make new segs for other connections on my selected segment
		for (unsigned int j = 0; j < segMap[currentDragSegment].connections.size(); j++) {
			if (j != connID) {
				GLPoint2f connPoint;
				gateOf(segMap[currentDragSegment].connections[j])->getHotspotCoords(segMap[currentDragSegment].connections[j].connection, connPoint.x, connPoint.y);
				segMap[nextSegID] = wireSegment(connPoint, connPoint, true, nextSegID);
				segMap[nextSegID].intersects[connPoint.y].push_back(currentDragSegment);
				segMap[nextSegID].connections.push_back(segMap[currentDragSegment].connections[j]);
				segMap[currentDragSegment].intersects[connPoint.x].push_back(nextSegID);
				nextSegID++;
			}
		}
		// Reseat the connection on this horizontal seg
		wireConnection wc = segMap[currentDragSegment].connections[connID];
		segMap[currentDragSegment].connections.clear();
		segMap[currentDragSegment].connections.push_back(wc);
		// Extend/shrink the endpoints if necessary, if in the middle then no mod necessary
		GLPoint2f hsPoint;
		map < GLfloat, vector < long > >::iterator wsLeft = segMap[currentDragSegment].intersects.begin();
		float isectLeft = (wsLeft != segMap[currentDragSegment].intersects.end() ? wsLeft->first : FLT_MAX);
		map < GLfloat, vector < long > >::reverse_iterator wsRight = segMap[currentDragSegment].intersects.rbegin();
		float isectRight = (wsRight != segMap[currentDragSegment].intersects.rend() ? wsRight->first : -FLT_MAX);
		origin.addPoint(GLPoint2f(0, segMap[currentDragSegment].begin.y));
		mouseCoords = origin;
		segMap[currentDragSegment].begin.x = min(newLocation.x, isectLeft);
		segMap[currentDragSegment].end.x = max(newLocation.x, isectRight);
		origin.reset();
		origin.addPoint(GLPoint2f(0, newLocation.y));
	}
	else {
		// We found the segment we're looking for
		if (segMap[currentDragSegment].isHorizontal()) {
			// If the seg is horizontal then create a vertical seg to handle the connection and remove the connection from the horizontal seg
			segMap[nextSegID] = wireSegment(newLocation, GLPoint2f(newLocation.x, segMap[currentDragSegment].begin.y), true, nextSegID);
			segMap[nextSegID].intersects[segMap[currentDragSegment].begin.y].push_back(currentDragSegment);
			segMap[nextSegID].connections.push_back(segMap[currentDragSegment].connections[connID]);
			segMap[currentDragSegment].intersects[newLocation.x].push_back(nextSegID);
			segMap[currentDragSegment].connections.erase(segMap[currentDragSegment].connections.begin() + connID);
			// Now we'll handle the horizontal seg
			currentDragSegment = nextSegID;
			nextSegID++;
			connID = 0;
		}
		// make new segs for other connections on my selected segment
		for (unsigned int j = 0; j < segMap[currentDragSegment].connections.size(); j++) {
			if (j != connID) {
				GLPoint2f connPoint;
				gateOf(segMap[currentDragSegment].connections[j])->getHotspotCoords(segMap[currentDragSegment].connections[j].connection, connPoint.x, connPoint.y);
				segMap[nextSegID] = wireSegment(connPoint, connPoint, false, nextSegID);
				segMap[nextSegID].intersects[connPoint.x].push_back(currentDragSegment);
				segMap[nextSegID].connections.push_back(segMap[currentDragSegment].connections[j]);
				segMap[currentDragSegment].intersects[connPoint.y].push_back(nextSegID);
				nextSegID++;
			}
		}
		// Reseat the connection on this vertical seg
		wireConnection wc = segMap[currentDragSegment].connections[connID];
		segMap[currentDragSegment].connections.clear();
		segMap[currentDragSegment].connections.push_back(wc);
		// Extend/shrink the endpoints if necessary, if in the middle then no mod necessary
		GLPoint2f hsPoint;
		map < GLfloat, vector < long > >::iterator wsBottom = segMap[currentDragSegment].intersects.begin();
		float isectBottom = (wsBottom != segMap[currentDragSegment].intersects.end() ? wsBottom->first : FLT_MAX);
		map < GLfloat, vector < long > >::reverse_iterator wsTop = segMap[currentDragSegment].intersects.rbegin();
		float isectTop = (wsTop != segMap[currentDragSegment].intersects.rend() ? wsTop->first : -FLT_MAX);
		origin.addPoint(GLPoint2f(segMap[currentDragSegment].begin.x, 0));
		mouseCoords = origin;
		segMap[currentDragSegment].begin.y = min(newLocation.y, isectBottom);
		segMap[currentDragSegment].end.y = max(newLocation.y, isectTop);
		origin.reset();
		origin.addPoint(GLPoint2f(newLocation.x, 0));
	}
	klsCollisionObject shiftLocation(COLL_MOUSEBOX);
	shiftLocation.setBBox(origin);
	segMap[currentDragSegment].calcBBox();
	refreshIntersections();
	// Let updateSegDrag figure out other segments for us
	updateSegDrag(&shiftLocation);
}

// Take existing segments and merge concurrent segments
void guiWire::mergeSegments() {
	// NOTE: In removing a connection, we may have only one seg left,
	//	but endpoints need to be trimmed.  In this case, the code is
	//	already here, and a single pass through the loop is a small
	//	price.  After the main loop, the trip loop will finish it.
//	if (segMap.size() == 1) return; // If there's only one seg, whom will I merge with?

	removeZeroLengthSegments(); // To return from H-E-double-hockeysticks
	map < long, wireSegment > newSegMap; // holds the new segment map that contains merged segments
	map < long, long > mapIDs; // maps old ids to new ids

	// Two runs along one line that touch become one run covering both. The
	// run kept used to be stretched only to its pins and crossings, which is
	// the same thing while every run ends on one. A run between two jogs ends
	// on neither once the jogs are gone: dragged onto the line of the runs
	// either side of it, the jogs have no length, are removed just above, and
	// leave it with no crossing at all (runs the same way record none with
	// each other). Merged, it then added nothing; the runs either side stayed
	// apart, were trimmed back to a dot each, and the wire was in two pieces.

	map < long, wireSegment >::iterator segWalk = segMap.begin();

	while (segWalk != segMap.end()) {
		wireSegment* cSeg = &(segWalk->second);
		bool found = false;

		// Walk the list of new segments to see if we need to merge with any of them
		//	We'll walk the whole list but at most two merges will be performed on
		//	any segment (one on either side)
		// Once cSeg is merged with one seg in the map, setting this flag will enable
		//	merging with a seg on the other side (internal to the new seg map).
		bool mergingInMap = false;
		map < long, wireSegment >::iterator walkNewSegs = newSegMap.begin();
		while (walkNewSegs != newSegMap.end()) {
			wireSegment* nSeg = &(walkNewSegs->second);
			// Only merge with segs of same orientation
			if (cSeg->isVertical() != nSeg->isVertical()) { walkNewSegs++; continue; }
			// Now check channel, if not the same then don't bother. "The same" within
			// EQUALRANGE, as removeZeroLengthSegments judges length: a rotated part's
			// pins can sit a few millionths off the grid, and a jog that short was
			// removed there as zero length while the two runs either side of it,
			// told apart here by those millionths, were never joined -- leaving
			// the wire in two pieces (each trimmed to a dot on its pin).
			if (cSeg->isVertical() && std::fabs(cSeg->begin.x - nSeg->begin.x) > EQUALRANGE) { walkNewSegs++; continue; }
			if (cSeg->isHorizontal() && std::fabs(cSeg->begin.y - nSeg->begin.y) > EQUALRANGE) { walkNewSegs++; continue; }
			// Now a valid check can be made on endpoints.  Consider that for horizontal
			//	segments, begin's x is always less than end's x (same for y's in vertical)
			if (cSeg->isVertical() && ((cSeg->begin.y >= nSeg->begin.y - EQUALRANGE && cSeg->begin.y <= nSeg->end.y + EQUALRANGE) ||
				(cSeg->end.y >= nSeg->begin.y - EQUALRANGE && cSeg->end.y <= nSeg->end.y + EQUALRANGE) ||
				(nSeg->begin.y >= cSeg->begin.y - EQUALRANGE && nSeg->begin.y <= cSeg->end.y + EQUALRANGE) ||
				(nSeg->end.y >= cSeg->begin.y - EQUALRANGE && nSeg->end.y <= cSeg->end.y + EQUALRANGE))) {
				// Bounds are checked and the segments need merged.  Always merge to the segment
				//	already in the new seg list.  Begin point becomes min of the begin points,
				//	end point becomes max of the end points, connections are pushed on the vector
				//	and intersects are merged (ids are checked by the id map later)
				for (unsigned int i = 0; i < cSeg->connections.size(); i++)
					nSeg->connections.push_back(cSeg->connections[i]);
				map < GLfloat, vector< long > >::iterator isectWalk = cSeg->intersects.begin();
				while (isectWalk != cSeg->intersects.end()) {
					for (unsigned int i = 0; i < (isectWalk->second).size(); i++) {
						nSeg->intersects[isectWalk->first].push_back((isectWalk->second)[i]);
					}
					isectWalk++;
				}
				GLPoint2f hsPoint; float hsMin = FLT_MAX, hsMax = -FLT_MAX;
				for (unsigned int i = 0; i < nSeg->connections.size(); i++) {
					gateOf(nSeg->connections[i])->getHotspotCoords(nSeg->connections[i].connection, hsPoint.x, hsPoint.y);
					hsMin = min(hsMin, hsPoint.y);
					hsMax = max(hsMax, hsPoint.y);
				}
				// We'd better not trim endpoints here because future segments might merge on them!!
				nSeg->begin.y = min(hsMin, nSeg->begin.y);
				nSeg->begin.y = min(nSeg->begin.y, (nSeg->intersects.size() > 0 ? nSeg->intersects.begin()->first : FLT_MAX));
				nSeg->end.y = max(hsMax, nSeg->end.y);
				nSeg->end.y = max(nSeg->end.y, (nSeg->intersects.size() > 0 ? nSeg->intersects.rbegin()->first : -FLT_MAX));
				// And the run merged in, end to end (see the note above the loop).
				nSeg->begin.y = min(nSeg->begin.y, min(cSeg->begin.y, cSeg->end.y));
				nSeg->end.y = max(nSeg->end.y, max(cSeg->begin.y, cSeg->end.y));
				mapIDs[cSeg->id] = nSeg->id;
				if (mergingInMap) {
					// We're merging internally within the map, so get rid of the other seg
					newSegMap.erase(cSeg->id);
					break; // merged twice, so surely positively done this seg.
				}
				cSeg = nSeg;
				found = mergingInMap = true;
			}
			else if (cSeg->isHorizontal() && ((cSeg->begin.x >= nSeg->begin.x - EQUALRANGE && cSeg->begin.x <= nSeg->end.x + EQUALRANGE) ||
				(cSeg->end.x >= nSeg->begin.x - EQUALRANGE && cSeg->end.x <= nSeg->end.x + EQUALRANGE) ||
				(nSeg->begin.x >= cSeg->begin.x - EQUALRANGE && nSeg->begin.x <= cSeg->end.x + EQUALRANGE) ||
				(nSeg->end.x >= cSeg->begin.x - EQUALRANGE && nSeg->end.x <= cSeg->end.x + EQUALRANGE))) {
				// Bounds are checked and the segments need merged.  Always merge to the segment
				//	already in the new seg list.  Begin point becomes min of the begin points,
				//	end point becomes max of the end points, connections are pushed on the vector
				//	and intersects are merged (ids are checked by the id map later)
				for (unsigned int i = 0; i < cSeg->connections.size(); i++)
					nSeg->connections.push_back(cSeg->connections[i]);
				map < GLfloat, vector< long > >::iterator isectWalk = cSeg->intersects.begin();
				while (isectWalk != cSeg->intersects.end()) {
					for (unsigned int i = 0; i < (isectWalk->second).size(); i++) {
						nSeg->intersects[isectWalk->first].push_back((isectWalk->second)[i]);
					}
					isectWalk++;
				}
				GLPoint2f hsPoint; float hsMin = FLT_MAX, hsMax = -FLT_MAX;
				for (unsigned int i = 0; i < nSeg->connections.size(); i++) {
					gateOf(nSeg->connections[i])->getHotspotCoords(nSeg->connections[i].connection, hsPoint.x, hsPoint.y);
					hsMin = min(hsMin, hsPoint.x);
					hsMax = max(hsMax, hsPoint.x);
				}
				// We'd better not trim endpoints here because future segments might merge on them!!
				nSeg->begin.x = min(hsMin, nSeg->begin.x);
				nSeg->begin.x = min(nSeg->begin.x, (nSeg->intersects.size() > 0 ? nSeg->intersects.begin()->first : FLT_MAX));
				nSeg->end.x = max(hsMax, nSeg->end.x);
				nSeg->end.x = max(nSeg->end.x, (nSeg->intersects.size() > 0 ? nSeg->intersects.rbegin()->first : -FLT_MAX));
				// And the run merged in, end to end (see the note above the loop).
				nSeg->begin.x = min(nSeg->begin.x, min(cSeg->begin.x, cSeg->end.x));
				nSeg->end.x = max(nSeg->end.x, max(cSeg->begin.x, cSeg->end.x));
				mapIDs[cSeg->id] = nSeg->id;
				if (mergingInMap) {
					// We're merging internally within the map, so get rid of the other seg
					newSegMap.erase(cSeg->id);
					break; // merged twice, so surely positively done this seg.
				}
				cSeg = nSeg;
				found = mergingInMap = true;
			}

			walkNewSegs++;
		}
		if (!found) {
			// We haven't found a merge, so add it raw
			mapIDs[segWalk->first] = segWalk->first;
			newSegMap[segWalk->first] = *cSeg;
		}

		segWalk++;
	}
	// Iron out the segment ids for intersections, and trim endpoints if necessary
	segWalk = newSegMap.begin();
	headSegment = (segWalk->first);
	while (segWalk != newSegMap.end()) {
		wireSegment* nSeg = &(segWalk->second);
		// Set the intersects first, then trim to the ones that are left. Trimmed
		// first, a crossing about to be dropped here (with itself, with a run
		// the same way, with a run that isn't there: damaged text) still held
		// an end out past the last real junction. The tail saved that way leads
		// nowhere, and the next load trimmed it: the file changed on Save and
		// Reopen (libFuzzer on the loader, PR #82's CI).
		map < GLfloat, vector< long > >::iterator isectWalk = (segWalk->second).intersects.begin();
		while (isectWalk != (segWalk->second).intersects.end()) {
			set < long > isectSegIDs;
			isectSegIDs.insert((isectWalk->second).begin(), (isectWalk->second).end());
			(isectWalk->second).clear();
			(isectWalk->second).insert((isectWalk->second).begin(), isectSegIDs.begin(), isectSegIDs.end());
			vector < long > newIsectVector;
			for (unsigned int i = 0; i < (isectWalk->second).size(); i++) {
				// Resolve without inventing. Both of these are maps, so indexing
				// with an id the wire does not have would add a zero to mapIDs
				// and then a blank segment to newSegMap, quietly attaching the
				// crossing to a segment of no length, which then gets written
				// back out on the next save.
				// A run merged into one that was then merged into another (and
				// taken out of the new map) is followed on to the run kept.
				map< long, long >::iterator mapped = mapIDs.find((isectWalk->second)[i]);
				if (mapped == mapIDs.end()) continue;
				map< long, wireSegment >::iterator target = newSegMap.find(mapped->second);
				for (int hops = 0; target == newSegMap.end() && hops < 64; hops++) {
					map< long, long >::iterator on = mapIDs.find(mapped->second);
					if (on == mapIDs.end() || on->second == mapped->second) break;
					mapped = on;
					target = newSegMap.find(mapped->second);
				}
				if (target == newSegMap.end()) continue;
				// Two old segments merged into one map to the same id: keep it once,
				// or the crossing is saved twice and a reload drops the copy.
				if (target->second.isVertical() != (segWalk->second).isVertical() &&
					std::find(newIsectVector.begin(), newIsectVector.end(), mapped->second) == newIsectVector.end())
					newIsectVector.push_back(mapped->second);
			}
			// A crossing with nothing left at it goes: it isn't a junction to trim to.
			if (newIsectVector.empty()) { isectWalk = (segWalk->second).intersects.erase(isectWalk); continue; }
			(isectWalk->second) = newIsectVector;
			isectWalk++;
		}

		// Now trim the endpoints, to the pins and the crossings kept.
		GLPoint2f hsPoint; float hsMin = FLT_MAX, hsMax = -FLT_MAX;
		for (unsigned int i = 0; i < nSeg->connections.size(); i++) {
			gateOf(nSeg->connections[i])->getHotspotCoords(nSeg->connections[i].connection, hsPoint.x, hsPoint.y);
			if (nSeg->isHorizontal()) { hsMin = min(hsMin, hsPoint.x); hsMax = max(hsMax, hsPoint.x); }
			else { hsMin = min(hsMin, hsPoint.y); hsMax = max(hsMax, hsPoint.y); }
		}
		if (nSeg->intersects.size() > 0) { hsMin = min(hsMin, nSeg->intersects.begin()->first); hsMax = max(hsMax, nSeg->intersects.rbegin()->first); }
		// A segment with no pin and no junction has nothing to trim to; trimming
		// anyway threw it to +/-FLT_MAX, where it still carried the signal but
		// never drew. Leave its ends where they are.
		if (hsMin <= hsMax) {
			if (nSeg->isVertical()) { nSeg->begin.y = hsMin; nSeg->end.y = hsMax; }
			else { nSeg->begin.x = hsMin; nSeg->end.x = hsMax; }
		}

		(segWalk->second).calcBBox();
		segWalk++;
	}

	canonicalCrossings(newSegMap);
	commitSegMap(std::move(newSegMap));  // Assign the new tree

	// Trimming above can shrink a segment to a point (a branch whose junction
	// is on its pin), and zero-length segments are only cleared at the start.
	// Left in, the next merge -- the one a reload does -- removes it, so the
	// wire saved differently after Save and Reopen. One more pass clears it
	// (or, for a wire that is all one point, settles it as segment 0).
	static thread_local bool secondPass = false;
	if (!secondPass) {
		bool dot = false;
		for (const auto &s : segMap) if (s.second.begin == s.second.end) dot = true;
		if (dot) {
			secondPass = true;
			mergeSegments();
			secondPass = false;
			return;
		}
	}

	generateRenderInfo();
}

// Each crossing kept once, at the place the run it crosses fixes (that run's
// x, or its y). Moves and merges leave the number beside a crossing slightly
// off, and the same crossing then landed under two numbers -- saved twice, and
// once after a reload. A crossing with a run that isn't there, or one the same
// way, is left where it is: the merge deals with those.
void guiWire::canonicalCrossings(map < long, wireSegment > &segs) {
	for (auto &entry : segs) {
		wireSegment &s = entry.second;
		map < GLfloat, vector < long > > fresh;
		set < long > kept;
		for (const auto &x : s.intersects)
			for (long id : x.second) {
				map < long, wireSegment >::const_iterator other = segs.find(id);
				const bool across = other != segs.end() && other->second.isVertical() != s.isVertical();
				if (across && !kept.insert(id).second) continue;
				const GLfloat at = !across ? x.first : s.isVertical() ? other->second.begin.y : other->second.begin.x;
				fresh[at].push_back(id);
			}
		s.intersects = fresh;
	}
}

// A segment of no length can be the only thing joining two runs: a run
// across meeting a run up at one point, each recording a crossing with the
// dot and not with each other (moving a part whose pins are all on one
// wire, with two of them on one gate, leaves this: each pin moved reshapes
// the wire in turn). Removing the dot then left the two runs touching but
// unjoined, and the trim that follows pulled each back to its own pins --
// one wire drawn as two pieces. Before a dot goes, the runs it joins at
// its point (through any other dots there) record a crossing with each
// other. Runs the same way are left to the merge, which joins them.
void guiWire::bridgeAround(map < long, wireSegment > &segs, const wireSegment &dot) {
	const GLPoint2f at = dot.begin;
	auto onIt = [&](const wireSegment &s) {
		const float l = min(s.begin.x, s.end.x), r = max(s.begin.x, s.end.x);
		const float b = min(s.begin.y, s.end.y), t = max(s.begin.y, s.end.y);
		return at.x >= l - EQUALRANGE && at.x <= r + EQUALRANGE && at.y >= b - EQUALRANGE && at.y <= t + EQUALRANGE;
	};
	vector < long > runs, todo;
	set < long > seen;
	for (const auto &x : dot.intersects) todo.insert(todo.end(), x.second.begin(), x.second.end());
	seen.insert(dot.id);
	while (!todo.empty()) {
		const long id = todo.back();
		todo.pop_back();
		if (!seen.insert(id).second) continue;
		map < long, wireSegment >::iterator s = segs.find(id);
		if (s == segs.end() || !onIt(s->second)) continue;
		if (s->second.begin == s->second.end) {
			for (const auto &x : s->second.intersects) todo.insert(todo.end(), x.second.begin(), x.second.end());
		}
		else runs.push_back(id);
	}
	for (size_t i = 0; i < runs.size(); i++)
		for (size_t j = i + 1; j < runs.size(); j++) {
			wireSegment &a = segs[runs[i]], &b = segs[runs[j]];
			if (a.isVertical() == b.isVertical()) continue;
			vector < long > &ab = a.intersects[a.isVertical() ? at.y : at.x];
			if (find(ab.begin(), ab.end(), b.id) == ab.end()) ab.push_back(b.id);
			vector < long > &ba = b.intersects[b.isVertical() ? at.y : at.x];
			if (find(ba.begin(), ba.end(), a.id) == ba.end()) ba.push_back(a.id);
		}
}

// Take out the flaring segments of length zero.  They are so annoying that I am dedicating (as you can see) a function to
//	their ultimate horrible deaths.
void guiWire::removeZeroLengthSegments() {
	map < long, wireSegment > newSegMap = segMap; // Start with a copy of the segment map; I really don't trust these buggers
	map < long, wireSegment >::iterator segWalk = newSegMap.begin();
	vector < long > eraseIDs; // hold a list of IDs we need to bomb
	// One special case is that all the stupid segments could be zero length...
	bool allZeroLength = true;
	while (segWalk != newSegMap.end() && allZeroLength) {
		allZeroLength = ((segWalk->second).begin == (segWalk->second).end);
		segWalk++;
	}
	if (allZeroLength) {
		// headSegment can name a segment of the shape before this one: a fresh
		// route (straightenRoute) numbers its own segments without resetting it.
		// Indexing the map with it then made a default segment at (0, 0) and
		// handed it every pin, so two pins on one spot (a part's output touching
		// the next part's input) got a wire that reached neither.
		auto head = newSegMap.find(headSegment);
		wireSegment base = head != newSegMap.end() ? head->second
		                   : newSegMap.empty() ? wireSegment() : newSegMap.begin()->second;
		newSegMap.clear();
		base.id = headSegment = 0; // reset head pointer id
		base.intersects.clear(); // no intersects
		base.connections = this->connectPoints; // and all connections
		newSegMap[headSegment] = base;
		newSegMap[headSegment].calcBBox();
		nextSegID = 1; // reset the new seg id
		commitSegMap(std::move(newSegMap));
		return;
	}

	segWalk = newSegMap.begin();
	bool foundOne = false;
	while (segWalk != newSegMap.end()) {
		// We can ignore segments of length greater than zero (yeah, really)
		if (!((segWalk->second).begin == (segWalk->second).end)) { segWalk++; continue; }
		if (newSegMap.size() == 2 && foundOne) break;
		foundOne = true;
		// Otherwise make it go away
		eraseIDs.push_back(segWalk->first);
		map < GLfloat, vector < long > >::iterator isect = (segWalk->second).intersects.begin(); // Get the intersection
		bool connectionsDone = false;
		// A zero-length segment touching nothing (a paste or a drop can leave
		// one) has nowhere to hand its connections: keep it rather than walk
		// off the end of an empty map.
		if (isect == (segWalk->second).intersects.end() || isect->second.empty()) {
			eraseIDs.pop_back();
			segWalk++;
			continue;
		}
		// Just hook up the connections to the first one we see...
		//	THAT ISN'T ANOTHER STUPID ZERO-LENGTH SECTOR THAT DESERVES TO DIE
		int hops = 0;
		while (!connectionsDone) {
			for (unsigned int i = 0; i < (isect->second).size() && !connectionsDone; i++) {
				if (!connectionsDone && !(newSegMap[(isect->second)[i]].begin == newSegMap[(isect->second)[i]].end)) {
					newSegMap[(isect->second)[i]].connections.insert(newSegMap[(isect->second)[i]].connections.begin(), (segWalk->second).connections.begin(), (segWalk->second).connections.end());
					connectionsDone = true;
				}
			}
			if (connectionsDone) break;
			// Follow on to the next segment, if it touches anything (and not
			// round in circles).
			auto& next = segMap[(isect->second)[0]].intersects;
			if (next.empty() || next.begin()->second.empty() || ++hops > 64) break;
			isect = next.begin();
		}
		if (!connectionsDone) eraseIDs.pop_back();   // nowhere to hand them: keep it
		else bridgeAround(newSegMap, segWalk->second);
		segWalk++;
	}
	// DIE A HORRIBLE AND REVOLTING DEATH IN THE DIGITAL DUSTBIN!!!
	for (unsigned int i = 0; i < eraseIDs.size(); i++) newSegMap.erase(eraseIDs[i]);
	commitSegMap(std::move(newSegMap));
	// Now make sure the intersection maps do not refer to the woebegone segments
	refreshIntersections(true);
	// Maybe we removed the head?
	headSegment = segMap.begin()->first;
}

// fill out some info to avoid loss of cycles in render loop
void guiWire::generateRenderInfo() {
	float x, y;
	GLLine2f glLine;

	// clear out the old information.  this function is only called when
	//	the wire shape has changed.
	renderInfo.vertexPoints.clear();
	renderInfo.intersectPoints.clear();
	renderInfo.lineSegments.clear();

	// gate connection points
	for (unsigned int i = 0; i < connectPoints.size(); i++) {
		gateOf(connectPoints[i])->getHotspotCoords(connectPoints[i].connection, x, y);
		renderInfo.vertexPoints.push_back(GLPoint2f(x, y));
	}

	// lines and segment intersections
	map < long, wireSegment >::iterator segWalk = segMap.begin();
	while (segWalk != segMap.end()) {
		glLine.begin = GLPoint2f((segWalk->second).begin.x, (segWalk->second).begin.y);
		glLine.end = GLPoint2f((segWalk->second).end.x, (segWalk->second).end.y);

		renderInfo.lineSegments.push_back(glLine);

		// Save the intersection points for non-elbows:
		map < GLfloat, vector< long > >::iterator isectWalk = (segWalk->second).intersects.begin();
		while (isectWalk != (segWalk->second).intersects.end()) {
			if ((segWalk->second).isVertical()) {
				if (isectWalk->first == (segWalk->second).begin.y || isectWalk->first == (segWalk->second).end.y) { isectWalk++; continue; }
			}
			else {
				if (isectWalk->first == (segWalk->second).begin.x || isectWalk->first == (segWalk->second).end.x) { isectWalk++; continue; }
			}
			for (unsigned int i = 0; i < (isectWalk->second).size(); i++) {
				x = ((segWalk->second).isVertical() ? (segWalk->second).begin.x : isectWalk->first);
				y = ((segWalk->second).isVertical() ? isectWalk->first : (segWalk->second).begin.y);
				renderInfo.intersectPoints.push_back(GLPoint2f(x, y));
			}
			isectWalk++;
		}
		segWalk++;
	}
}
