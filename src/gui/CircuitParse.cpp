/*****************************************************************************
   Project: CEDAR Logic Simulator
   Copyright 2006 Cedarville University, Benjamin Sprague,
                     Matt Lewellyn, and David Knierim
   All rights reserved.
   For license information see license.txt included with distribution.   

   CircuitParse: uses XMLParser to load and save user circuit files.
*****************************************************************************/

#if defined(CL_NO_WX) && defined(_WIN32)
// Before anything that says `using namespace std`: the Windows headers'
// `byte` would otherwise clash with std::byte.
#include <windows.h>
#endif
#include "CircuitParse.h"
#include "PaletteDrag.h"
#include "RenderMode.h"
#include "GateLibrary.h"
#ifndef CL_NO_WX
#include "OscopeFrame.h"
#include "MainApp.h"
#include "MainFrame.h"
#include <wx/file.h>
#elif !defined(_WIN32)
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#endif
#include <fstream>
#include <sstream>
#include <cerrno>
#include <cstring>

// Windows doesn't define EDQUOT (disk quota exceeded) - define it for compatibility
#ifndef EDQUOT
#define EDQUOT 122  // POSIX standard value for disk quota exceeded
#endif

#include "XMLParser.h"
#include "guiGate.h"
#include "guiWire.h"
#include "GUICircuit.h"
#include "GUICanvas.h"
#include "command/cmdSetParams.h"
#include "command/cmdConnectWire.h"
#include "command/cmdDeleteWire.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <unordered_map>
#include <cstdlib>
#include "../version.h"
#include "migrate.hpp"          // cl::loadCircuit: format detection + migration notices
#include "circuit_file_io.hpp"  // cl::writeCircuitFile: the v3 serializer

#ifndef CL_NO_WX
DECLARE_APP(MainApp)
#endif

CircuitParse::CircuitParse(GUICanvas* glc) {
	// this constructor did not initialiize all its data members, I corrected that
	// note:  gCanvases and fileName are initialized by base class default constructors   KAS
	mParse = nullptr;
	gCanvas = glc;
}

CircuitParse::CircuitParse(vector< GUICanvas* > glc) {
	mParse = nullptr;
	gCanvases = glc;
	gCanvas = glc.empty() ? nullptr : glc[0];
}

CircuitParse::CircuitParse(string fileName, vector< GUICanvas* > glc) {
	gCanvases = glc;
	gCanvas = glc[0];

	fstream x(fileName.c_str(), ios::in);
	mParse = new XMLParser(&x, false);
	this->fileName = fileName;
}

CircuitParse::~CircuitParse() {
	delete mParse;
}

void CircuitParse::loadFile(string fileName) {
	fstream x(fileName.c_str(), ios::in);
	mParse = new XMLParser(&x, false);
	this->fileName = fileName;
}

// Helper function to check if file has a breaking (major) version change
// Returns true if fileVersion has a newer major version than currentVersion
static bool hasBreakingVersion(const string& fileVersion, const string& currentVersion) {
	// Extract just the version numbers (before the " | " timestamp separator)
	size_t fileSep = fileVersion.find(" | ");
	size_t currSep = currentVersion.find(" | ");

	string fileVer = (fileSep != string::npos) ? fileVersion.substr(0, fileSep) : fileVersion;
	string currVer = (currSep != string::npos) ? currentVersion.substr(0, currSep) : currentVersion;

	// Parse version components (major.minor.patch)
	istringstream fileStream(fileVer);
	istringstream currStream(currVer);

	int fileMajor = 0, fileMinor = 0, filePatch = 0;
	int currMajor = 0, currMinor = 0, currPatch = 0;
	char dot;

	fileStream >> fileMajor >> dot >> fileMinor >> dot >> filePatch;
	currStream >> currMajor >> dot >> currMinor >> dot >> currPatch;

	// Only block if major version is newer (breaking changes)
	return fileMajor > currMajor;
}

// Present the migration notices (gate renames, the decoder-width fix) from a
// load in one dialog, instead of a modal popup per affected gate.
static void showMigrationNotices(const std::vector<cl::MigrationNotice> &notices) {
#ifdef CL_NO_WX
	(void)notices;   // the native front end shows loadNotices itself
#else
	if (notices.empty()) return;

	bool anyWarning = false;
	wxString msg;
	for (const cl::MigrationNotice &n : notices) {
		if (n.severity == cl::Severity::Warning) anyWarning = true;
		if (n.severity == cl::Severity::Warning) msg << wxT("Warning: ");
		msg << wxString::FromUTF8(n.summary.c_str()) << wxT("\n");
		if (!n.detail.empty())
			msg << wxT("    ") << wxString::FromUTF8(n.detail.c_str()) << wxT("\n");
		msg << wxT("\n");
	}
	wxMessageBox(msg, wxT("Circuit Updated"),
	             wxOK | (anyWarning ? wxICON_EXCLAMATION : wxICON_INFORMATION));
#endif
}

// The application version written into a v2 export: the last release whose Save
// default was v2, so the file names the format it is in rather than the build
// that produced it.
static const char *LAST_V2_VERSION_STRING = "2.4.3";

// Pull the <version> value out of a legacy document (if present) for the
// newer-major-version guard. Returns "" when there is no version tag.
static string extractVersion(const string &text) {
	const string open = "<version>", close = "</version>";
	size_t a = text.find(open);
	if (a == string::npos) return "";
	a += open.size();
	size_t b = text.find(close, a);
	if (b == string::npos) return "";
	return text.substr(a, b - a);
}

bool CircuitParse::readCircuit(const string &path, cl::LoadResult &out, string &error) {
	// Read the whole file; the format library detects v1/v2/v3, skips the v2
	// decoy, runs migrations, and hands back a plain circuit model plus notices.
	ifstream in(path.c_str(), ios::in | ios::binary);
	ostringstream buf;
	buf << in.rdbuf();
	return readCircuitText(buf.str(), out, error);
}

bool CircuitParse::readCircuitText(const string &text, cl::LoadResult &out, string &error) {
	// Keep old builds of Cedar Logic from opening newer, incompatible files.
	string version = extractVersion(text);
	if (!version.empty() && hasBreakingVersion(version, VERSION_NUMBER_STRING()) &&
	    !renderMode().headlessRender) {
		error = "This file was made with a newer version of Cedar Logic.\n\n"
		        "Go to 'Help\\Download Latest Version...' to open it.";
		return false;
	}

	try {
		out = cl::loadCircuit(text);
	} catch (const std::exception &e) {
		error = string("Could not read this circuit file:\n\n") + e.what();
		return false;
	} catch (...) {
		// Belt and braces. A bad file must never take the app down, and the
		// typed handler above is not enough on its own: in the app binary a
		// std::exception thrown inside libCircuitFile does not match it, so
		// without this the throw unwinds past OnInit and wx terminates.
		error = "Could not read this circuit file: it is malformed or truncated.";
		return false;
	}
	return true;
}

vector<GUICanvas*> CircuitParse::applyLoaded(const cl::LoadResult &loaded) {
	switch (loaded.source) {
	case cl::SourceFormat::XmlV1: loadedFormatCode = 1; break;
	case cl::SourceFormat::XmlV2: loadedFormatCode = 2; break;
	case cl::SourceFormat::SexprV3: loadedFormatCode = 3; break;
	default: loadedFormatCode = 0; break;
	}

	applyCircuitFile(loaded.file);
	std::vector<cl::MigrationNotice> all = loaded.notices;
	all.insert(all.end(), applyNotices.begin(), applyNotices.end());
	loadNotices = all;
	if (renderMode().headlessRender) {
		// A one-shot render has no one to show a dialog to, but the notices are
		// the only record that the file lost something on the way in. Print them
		// where a script can see them instead of dropping them.
		for (const cl::MigrationNotice &n : all)
			cerr << (n.severity == cl::Severity::Warning ? "warning: " : "note: ")
			     << n.summary << endl;
	} else {
		showMigrationNotices(all);
	}

	gCanvas->getCircuit()->oscopeSignalsChanged();
	return gCanvases;
}

// How far from the origin a loaded part or wire may be (gl_defs.h).
static const double kMaxCoordinate = WORLD_LIMIT;

// A notice about the file just opened, for the person opening it.
static cl::MigrationNotice loadNotice(cl::Severity severity, const string &summary, const string &detail = string(),
                                      const string &gateUuid = string(), const string &libName = string()) {
	cl::MigrationNotice n;
	n.severity = severity;
	n.summary = summary;
	n.detail = detail;
	n.gateUuid = gateUuid;
	n.libName = libName;
	return n;
}

// An id as the engine holds it, or false for one it can't: past kMaxId
// (a damaged file; real ids count up from 1), where reading it into the
// engine's integer types wrapped round to another id. (Some paths read a
// gate id as a long, 32 bits on Windows.)
static const IDType kMaxId = 2147483647ULL;
static bool idOf(const string &text, IDType &out) {
	errno = 0;
	char *end = nullptr;
	const unsigned long long v = strtoull(text.c_str(), &end, 10);
	if (text.empty() || end == text.c_str() || *end != 0 || errno == ERANGE || v > kMaxId) return false;
	out = v;
	return true;
}

// A page's gates and wires minus any whose id can't be used: out of range,
// or given out already (on this page or one before). Pins on a wire left out
// are free; connections naming a gate left out are dropped later, as for any
// gate that isn't on the page. Ids are written back in their plain form, so
// "007" and "7" are the same gate.
static cl::Page withoutDuplicateIds(const cl::Page &page, std::set<IDType> &gateIds, std::set<IDType> &wireIds,
                                    std::vector<cl::MigrationNotice> &notices) {
	auto note = [&notices](const string &summary) {
		notices.push_back(loadNotice(cl::Severity::Warning, summary, "It was left out. The rest of the circuit loaded normally."));
	};
	cl::Page pg = page;
	pg.gates.clear();
	pg.wires.clear();
	for (cl::GateInstance g : page.gates) {
		IDType id = 0;
		if (!idOf(g.uuid, id)) { note("Gate " + g.uuid + " has an id that can't be used."); continue; }
		if (!gateIds.insert(id).second) { note("A second gate with id " + g.uuid + " was found."); continue; }
		g.uuid = to_string(id);
		pg.gates.push_back(std::move(g));
	}
	for (cl::WireInstance w : page.wires) {
		vector<IDType> ids;
		bool usable = !w.ids.empty();
		for (const string &text : w.ids) {
			IDType id = 0;
			usable = usable && idOf(text, id) && wireIds.count(id) == 0 &&
			         std::find(ids.begin(), ids.end(), id) == ids.end();
			ids.push_back(id);
		}
		if (!usable) {
			// No id at all is reported where the wire is laid in (applyWireShape).
			if (w.ids.empty()) { pg.wires.push_back(std::move(w)); continue; }
			note("Wire " + w.ids.front() + " has an id that can't be used, or one another wire has.");
			continue;
		}
		wireIds.insert(ids.begin(), ids.end());
		for (size_t i = 0; i < ids.size(); i++) w.ids[i] = to_string(ids[i]);
		for (cl::WireSegment &seg : w.segments)
			for (cl::WireConn &c : seg.connects) {
				IDType gid = 0;
				if (idOf(c.gateUuid, gid)) c.gateUuid = to_string(gid);
			}
		pg.wires.push_back(std::move(w));
	}
	return pg;
}

// Build the GUI from a parsed circuit model: one canvas per page, every gate
// (which in turn creates and connects its wires), then each wire's routed shape.
void CircuitParse::applyCircuitFile(const cl::CircuitFile &cf) {
	// If no library was loaded, then we can't make gates from one.
	if (gateLibrary().libraries.size() == 0) return;
	if (gCanvas != nullptr) {
		gCanvas->getCircuit()->circuitNotes = cf.notes;
		gCanvas->getCircuit()->inkHidden = cf.inkHidden;
	}

	// A page index is an index into the canvas vector. A negative one reads out
	// of bounds, and an enormous one would have us allocate a canvas per step to
	// reach it, so both are refused. Files never carry either; a corrupt or
	// hand-edited one can.
	const int kMaxPageIndex = 255;

	// Ids already given out, across every page: a gate or wire is one object,
	// so a second with the same id (a damaged file, or two pages pasted
	// together by hand) is left out rather than merged into the first.
	std::set<IDType> gateIdsTaken, wireIdsTaken;

	for (const cl::Page &page : cf.pages) {
		if (page.index < 0 || page.index > kMaxPageIndex) continue;
		cl::Page pg = withoutDuplicateIds(page, gateIdsTaken, wireIdsTaken, applyNotices);

		// Grow the set until this index exists, then use it. Growing one canvas
		// at a time regardless of the index put page 5 of a {0,5} file onto page
		// 1: the content silently moved. Honor what the file says instead.
		while (pg.index > (int)(gCanvases.size() - 1)) {
#ifdef CL_NO_WX
			gCanvases.push_back(new GUICanvas(gCanvases[0]->getCircuit()));
#else
			gCanvases.push_back(new GUICanvas(gCanvases[0]->GetParent(),
			                                  gCanvases[0]->getCircuit(), wxID_ANY,
			                                  wxDefaultPosition, wxDefaultSize, wxWANTS_CHARS));
#endif
		}
		gCanvas = gCanvases[pg.index];
		// The page's drawing (the website's DRAWING-NOTES.md): kept on the page,
		// so it moves, closes and reopens with it. The wx app has no drawing
		// tools yet, but keeps it and writes it back.
		gCanvas->ink = pg.ink;
		// Which pages its TO/FROM links reach (docs/PAGE-LINKS.md).
		gCanvas->linkGroup = pg.linkGroup;
#ifdef CL_NO_WX
		gCanvas->name = pg.name;
#else
		if (!pg.name.empty() && wxGetApp().mainframe)
			wxGetApp().mainframe->SetTabName(gCanvas, wxString::FromUTF8(pg.name.c_str()));
#endif

		// A gate's pin connections live on the wires; collect them per gate so a
		// gate is created with the same (pin -> wire ids) list the old gate-side
		// <input>/<output> blocks carried. Direction is irrelevant here — the old
		// loader handled inputs and outputs identically.
		std::unordered_map<string, vector<gateConnector>> connectorsByGate;
		for (const cl::WireInstance &w : pg.wires) {
			vector<IDType> wireIds;
			for (const string &id : w.ids) wireIds.push_back(strtoull(id.c_str(), nullptr, 10));
			// A wire with no id (a damaged file: "(id" for "(ids") can't be made;
			// connecting its pins created a wire from an empty id list and read
			// past it. It is left out, and applyWireShape says so.
			if (wireIds.empty()) continue;
			std::set<std::pair<string, string>> seen; // distinct (gate, pin) endpoints
			for (const cl::WireSegment &s : w.segments) {
				for (const cl::WireConn &c : s.connects) {
					if (!seen.insert(std::make_pair(c.gateUuid, c.pin)).second) continue;
					gateConnector gc;
					gc.connectionID = c.pin;
					gc.wireIds = wireIds;
					connectorsByGate[c.gateUuid].push_back(gc);
				}
			}
		}

		// A type the library does not have still becomes a gate, but one with no
		// shape and no pins: invisible on the canvas and unclickable. Say so,
		// rather than leaving the user to wonder where the gate went.
		for (const cl::GateInstance &g : pg.gates) {
			const auto &owner = gateLibrary().gateNameToLibrary;
			auto known = owner.find(g.libName);
			if (known != owner.end() && !known->second.empty()) continue;
			applyNotices.push_back(loadNotice(cl::Severity::Warning,
			                                  "Unknown gate type: " + (g.libName.empty() ? string("(none)") : g.libName),
			                                  "No gate of this type is in the loaded library, so it cannot be drawn "
			                                  "or simulated. It is kept in the circuit and written back out on save.",
			                                  g.uuid, g.libName));
		}

		// Create every gate (and, through its connectors, its wires).
		for (const cl::GateInstance &g0 : pg.gates) {
			// A part far outside any page (a damaged or hand-edited file) is
			// brought in to the edge: geometry that far out loses its precision
			// as a float, and the routers and the collision grid can't hold it.
			cl::GateInstance g = g0;
			g.at.x = savedPrecision(g.at.x);
			g.at.y = savedPrecision(g.at.y);
			if (std::fabs(g.at.x) > kMaxCoordinate || std::fabs(g.at.y) > kMaxCoordinate) {
				g.at.x = (std::max)(-kMaxCoordinate, (std::min)(kMaxCoordinate, g.at.x));
				g.at.y = (std::max)(-kMaxCoordinate, (std::min)(kMaxCoordinate, g.at.y));
				applyNotices.push_back(loadNotice(cl::Severity::Warning,
				                                  "Gate " + g.uuid + " was far outside the page and was moved to its edge.",
				                                  string(), g.uuid, g.libName));
			}
			vector<parameter> params;
			for (const cl::Param &p : g.params) params.push_back(parameter(p.name, p.value, p.gui));
			ostringstream angle;
			angle << g.angle;
			params.push_back(parameter("angle", angle.str(), true)); // model lifts angle out of params

			ostringstream position;
			position.precision(12); // don't lose coordinate precision in the double->text hop
			position << g.at.x << "," << g.at.y;

			vector<gateConnector> outputs; // everything passed as inputs; see note above
			parseGateToSend(g.libName, g.uuid, position.str(),
			                connectorsByGate[g.uuid], outputs, params);
		}

		// Lay in each wire's routed shape now that its gates and wire exist.
		for (const cl::WireInstance &w : pg.wires) applyWireShape(w);

		// A shape that doesn't match the pins its wire holds (a damaged or
		// hand-edited file: a segment that misses its pin, a pin no segment
		// records, a crossing with nothing) is only a drawing, and a wrong one:
		// a pin no segment records was lost on the next save. The pins are what
		// the file means, so such a wire is routed fresh from them.
		// A wire left holding fewer than two pins (its other gates are missing
		// or lack the pins it names) joins nothing, and goes.
		int redrawn = 0;
		vector<IDType> joinsNothing;
		for (auto &entry : *gCanvas->getWireList()) {
			guiWire *wire = entry.second;
			if (wire == nullptr) continue;
			if (wire->numConnections() < 2) { joinsNothing.push_back(entry.first); continue; }
			if (wire->isSoundShape()) continue;
			wire->straightenRoute();
			redrawn++;
		}
		for (IDType id : joinsNothing) {
			cmdDeleteWire(gCanvas->getCircuit(), gCanvas, id).Do();
			applyNotices.push_back(loadNotice(cl::Severity::Warning,
			                                  "Wire " + to_string(id) + " was removed, because it connected fewer than two pins."));
		}
		if (redrawn > 0) {
			const bool one = redrawn == 1;
			applyNotices.push_back(loadNotice(cl::Severity::Info,
			                                  to_string(redrawn) + (one ? " wire was" : " wires were") +
			                                      " redrawn, because the routing saved for " + (one ? "it" : "them") +
			                                      " didn't match " + (one ? "its" : "their") + " connections.",
			                                  "The connections are as saved; only the wires' paths changed."));
		}
	}
}

// Rebuild one wire's segment tree from the model and set it on the guiWire,
// mirroring what the old per-wire XML walk did (minus the parsing).
// Why a wire in the document never reached the canvas. Wires are created while
// walking the gates, so one that names no gate we created is never made at all.
static string wireDropReason(const cl::WireInstance &w) {
	if (w.ids.empty()) return "it carries no id";
	for (const cl::WireSegment &s : w.segments)
		if (!s.connects.empty())
			return "the gates it connects to are not on this page";
	return "it connects to nothing";
}

void CircuitParse::applyWireShape(const cl::WireInstance &w) {
	vector<IDType> ids;
	for (const string &id : w.ids) ids.push_back(strtoull(id.c_str(), nullptr, 10));

	GUICircuit *gCircuit = gCanvas->getCircuit();
	const bool made = !ids.empty() && gCircuit->getWire(ids.front()) != nullptr;
	if (!made) {
		applyNotices.push_back(loadNotice(cl::Severity::Warning,
		                                  "Wire " + (w.ids.empty() ? string("(no id)") : w.ids.front()) +
		                                      " could not be loaded, because " + wireDropReason(w),
		                                  "The wire and its routing are not in the circuit. Redraw it, or fix the "
		                                  "file so that every connection names a gate on the same page."));
		return;
	}

	// Segment ids are the wire's own small numbers. One far out of range (a
	// damaged file) overflowed the next id the wire gives out, so then all are
	// numbered afresh in order, and the crossings follow them.
	std::map<long, long> renumber;
	bool fresh = false;
	for (const cl::WireSegment &ms : w.segments) {
		const long id = strtol(ms.id.c_str(), nullptr, 10);
		if (id < 0 || id > guiWire::MAX_SEGMENT_ID) fresh = true;
		renumber.emplace(id, (long)renumber.size());
	}
	auto segId = [&](const string &text) {
		const long id = strtol(text.c_str(), nullptr, 10);
		if (!fresh) return id;
		auto it = renumber.find(id);
		return it == renumber.end() ? -1L : it->second;
	};

	// A segment end, held to twice as far as a part may be: a part at the edge
	// has pins beyond it, and a wire must still reach them. (Only a float's
	// range matters here; a segment that misses its pin is redrawn later.)
	auto inBounds = [](double v) {
		return (float)savedPrecision((std::max)(-2 * kMaxCoordinate, (std::min)(2 * kMaxCoordinate, v)));
	};

	map<long, wireSegment> shape;
	for (const cl::WireSegment &ms : w.segments) {
		wireSegment seg;
		seg.verticalSeg = ms.vertical;
		seg.id = segId(ms.id);
		seg.begin = GLPoint2f(inBounds(ms.begin.x), inBounds(ms.begin.y));
		seg.end = GLPoint2f(inBounds(ms.end.x), inBounds(ms.end.y));
		seg.calcBBox();
		for (const cl::WireConn &c : ms.connects) {
			wireConnection nwc;
			nwc.gid = strtoul(c.gateUuid.c_str(), nullptr, 10);
			// This shape is walked later by routing code that resolves each of
			// these gates and uses the result without checking. A file naming a
			// gate that is not on this page crashed there, a long way from here,
			// so drop the connection now and say so.
			if (gCircuit->getGate(nwc.gid) == nullptr) {
				applyNotices.push_back(loadNotice(cl::Severity::Warning,
				                                  "A connection on wire " + (w.ids.empty() ? string("(no id)") : w.ids.front()) +
				                                      " names gate " + c.gateUuid + ", which is not on this page.",
				                                  "That connection was dropped. The rest of the wire loaded normally."));
				continue;
			}
			nwc.connection = c.pin;
			seg.connections.push_back(nwc);
		}
		for (const cl::Intersection &x : ms.intersections)
			seg.intersects[(GLfloat)x.at].push_back(segId(x.segment));
		shape[seg.id] = seg;
	}

	guiWire *wire = gCircuit->getWire(ids.front());
	// An empty shape leaves setSegmentMap dereferencing begin() and rbegin() on
	// an empty map, so keep whatever routing the wire already has.
	if (shape.empty()) return;
	wire->setIDs(ids);
	wire->setSegmentMap(shape);
}

void CircuitParse::parseGateToSend(string type, string ID, string position, vector < gateConnector > &inputs, vector < gateConnector > &outputs, vector < parameter > &params) {
	// If no library was loaded, then don't try to make a gate from one
	if (gateLibrary().libraries.size() == 0) return;
	ostringstream oss;
	// Check the gate ID to see if it is taken
	long id;
	float x, y;
	istringstream issb(ID);
	issb >> id;
	
	string logicType = gateLibrary().libParser.getGateLogicType( type );
	if ( logicType.size() > 0 )
		gCanvas->getCircuit()->sendMessageToCore(klsMessage::Message(klsMessage::MT_CREATE_GATE, new klsMessage::Message_CREATE_GATE(gateLibrary().libraries[gateLibrary().gateNameToLibrary[type]][type].logicType, id)));
	// Create gate for GUI
	istringstream issa(position.substr(0,position.find(",")+1));
	issa >> x;
	issa.str(position.substr(position.find(",")+1,position.size()-position.find(",")-1));
	issa >> y;
	guiGate* newGate = gCanvas->getCircuit()->createGate( type, id, true );
	if (newGate == NULL) return; // IN CASE OF ERROR
	gCanvas->insertGate(id, newGate, x, y);

	// Push the library's logic_params into the core first, the way cmdCreateGate
	// does when a gate is placed by hand. createGate only records them on the GUI
	// gate; without this the core keeps its constructor defaults for anything the
	// file doesn't happen to name. That is how a loaded D flip-flop came up with
	// synchronous set/clear: Gate_REGISTER defaults SYNC_SET/SYNC_CLEAR to true,
	// and only the library says otherwise. The file's own params follow below and
	// still win.
	cmdSetParams libparams(gCanvas->getCircuit(), id,
		paramSet(newGate->getAllGUIParams(), newGate->getAllLogicParams()), true);
	libparams.Do();

	// Every circuit saved before this filter existed carries the library's hit
	// boxes and draw boxes baked in, because save used to echo the whole GUI
	// param set back out. Letting those win would freeze a gate's boxes at
	// whatever the library shipped the day the file was written, so retuning a
	// gate could never reach an existing circuit: the keypad would draw its new
	// digit grid while every click still landed on the old one. The library's
	// values, already applied at createGate, stay put.
	LibraryGate libGateParams;
	gateLibrary().libParser.getGate(type, libGateParams);

	// A keypad's width and value are read as numbers to pick the key to light
	// (guiGateKEYPAD::setLogicParam): "OUTPUT_BITS 2147483647" asked for a
	// position past the value's 8 digits and ended the app. Such a setting is
	// the library's own instead, said so.
	if (libGateParams.guiType == "KEYPAD") {
		for (unsigned int i = 0; i < params.size(); i++) {
			if (params[i].isGUI) continue;
			if (params[i].paramName != "OUTPUT_BITS" && params[i].paramName != "OUTPUT_NUM") continue;
			if (guiGateKEYPAD::isUsableParam(params[i].paramName, params[i].paramValue)) continue;
			auto def = libGateParams.logicParams.find(params[i].paramName);
			const string fixed = (def != libGateParams.logicParams.end()) ? def->second
				: (params[i].paramName == "OUTPUT_BITS" ? string("4") : string("0"));
			applyNotices.push_back(loadNotice(cl::Severity::Warning,
			                                  "Gate " + ID + " has a " + params[i].paramName + " of \"" +
			                                      (params[i].paramValue.size() > 40 ? params[i].paramValue.substr(0, 40) + "..." : params[i].paramValue) +
			                                      "\", which a keypad can't use. It was set to " + fixed + ".",
			                                  string(), ID, type));
			params[i].paramValue = fixed;
		}
	}

	for (unsigned int i = 0; i < params.size(); i++) {
		if (!(params[i].isGUI)) {
			// A memory's READ_FILE and WRITE_FILE are actions, taken when the
			// user picks a file, not settings: sent from a file, they had the
			// engine read or overwrite whatever path the file named, on open.
			if (params[i].paramName == "READ_FILE" || params[i].paramName == "WRITE_FILE") continue;
			newGate->setLogicParam( params[i].paramName, params[i].paramValue );
			gCanvas->getCircuit()->sendMessageToCore(klsMessage::Message(klsMessage::MT_SET_GATE_PARAM, new klsMessage::Message_SET_GATE_PARAM(id, params[i].paramName, params[i].paramValue)));
		} else if (!libGateParams.ownsGUIParam( params[i].paramName )) {
			newGate->setGUIParam( params[i].paramName, params[i].paramValue );
		}
	}
	if( logicType.size() > 0 ) {
		// Loop through the hotspots and pass logic core hotspot settings:
		LibraryGate libGate;
		gateLibrary().libParser.getGate(type, libGate);
		for( unsigned int i = 0; i < libGate.hotspots.size(); i++ ) {

			// Send the isInverted message:
			if( libGate.hotspots[i].isInverted ) {
				if ( libGate.hotspots[i].isInput ) {
					gCanvas->getCircuit()->sendMessageToCore(klsMessage::Message(klsMessage::MT_SET_GATE_INPUT_PARAM, new klsMessage::Message_SET_GATE_INPUT_PARAM(id, libGate.hotspots[i].name, "INVERTED", "TRUE")));
				} else {
					gCanvas->getCircuit()->sendMessageToCore(klsMessage::Message(klsMessage::MT_SET_GATE_OUTPUT_PARAM, new klsMessage::Message_SET_GATE_OUTPUT_PARAM(id, libGate.hotspots[i].name, "INVERTED", "TRUE")));
				}
			}

			// Send the logicEInput message:
			if( libGate.hotspots[i].logicEInput != "" ) {
				if ( libGate.hotspots[i].isInput ) {
					gCanvas->getCircuit()->sendMessageToCore(klsMessage::Message(klsMessage::MT_SET_GATE_INPUT_PARAM, new klsMessage::Message_SET_GATE_INPUT_PARAM(id, libGate.hotspots[i].name, "E_INPUT", libGate.hotspots[i].logicEInput)));
				} else {
					gCanvas->getCircuit()->sendMessageToCore(klsMessage::Message(klsMessage::MT_SET_GATE_OUTPUT_PARAM, new klsMessage::Message_SET_GATE_OUTPUT_PARAM(id, libGate.hotspots[i].name, "E_INPUT", libGate.hotspots[i].logicEInput)));
				}
			}
		} // for( loop through the hotspots )
	} // if( logic type is non-null )


	// Connect inputs and outputs.
	GUICircuit *gCircuit = gCanvas->getCircuit();
	for (unsigned int i = 0; i < inputs.size(); i++) {

		if (inputs[i].wireIds.empty()) continue;   // no wire to make (see applyCircuitFile)
		guiWire *wire = gCircuit->createWire(inputs[i].wireIds);

		cmdConnectWire::sendMessagesToConnect(gCircuit, wire->getID(),
			newGate->getID(), inputs[i].connectionID, true);

		gCanvas->insertWire(wire);
	}
	for (unsigned int i = 0; i < outputs.size(); i++) {

		if (outputs[i].wireIds.empty()) continue;   // no wire to make (see applyCircuitFile)
		guiWire *wire = gCircuit->createWire(outputs[i].wireIds);

		cmdConnectWire::sendMessagesToConnect(gCircuit, wire->getID(),
			newGate->getID(), outputs[i].connectionID, true);

		gCanvas->insertWire(wire);
	}
}

// ----------------------------------------------------------- v3 writer ------
// The inverse of applyCircuitFile: read the GUI back into a plain circuit model
// so the format library can serialize it. Mirrors what saveGate/saveWire persist.

// Positions are saved to a ten-thousandth of a grid unit (savedPrecision,
// gl_defs.h). A rotated part's pins sit a few millionths off the grid, and a
// reopen trims a wire's end to the pin, so the digits past that differed
// between a save and the save after reopening it (18 one time, 17.99999428
// the next).

static cl::GateInstance buildGate(guiGate *g) {
	cl::GateInstance gi;
	gi.uuid = to_string(g->getID());
	gi.libName = g->getLibraryGateName();
	float x, y;
	g->getGLcoords(x, y);
	gi.at = { savedPrecision(x), savedPrecision(y) };

	LibraryGate lg = gateLibrary().definition(g->getLibraryName(), g->getLibraryGateName());

	// angle is a first-class field in the model, not a GUI param.
	for (const auto &p : *g->getAllGUIParams()) {
		if (p.first == "angle") { gi.angle = atof(p.second.c_str()); continue; }
		// Hit boxes and draw boxes are the library's, not the circuit's.
		if (lg.ownsGUIParam(p.first)) continue;
		gi.params.push_back({ p.first, p.second, true });
	}
	// Logic params, skipping FILE_IN/FILE_OUT (runtime paths, as saveGate does)
	// and a clock's MANUAL when off (LibraryGate::skipsLogicParam).
	for (const auto &p : *g->getAllLogicParams()) {
		bool isFile = false;
		for (size_t i = 0; i < lg.dlgParams.size() && !isFile; i++)
			if (!lg.dlgParams[i].isGui &&
			    (lg.dlgParams[i].type == "FILE_IN" || lg.dlgParams[i].type == "FILE_OUT") &&
			    lg.dlgParams[i].name == p.first)
				isFile = true;
		if (!isFile && !lg.skipsLogicParam(p.first, p.second)) gi.params.push_back({ p.first, p.second, false });
	}
	// Gate-type-specific params (e.g. RAM memory contents).
	vector< pair<string, string> > extra;
	g->getTypeSpecificParams(extra);
	for (const auto &p : extra) gi.params.push_back({ p.first, p.second, false });
	return gi;
}

static cl::WireInstance buildWire(guiWire *w) {
	cl::WireInstance wi;
	for (IDType id : w->getIDs()) wi.ids.push_back(to_string(id));
	map<long, wireSegment> segMap = w->getSegmentMap();
	for (const auto &entry : segMap) {
		const wireSegment &s = entry.second;
		cl::WireSegment ws;
		ws.id = to_string(s.id);
		ws.vertical = s.verticalSeg;
		ws.begin = { savedPrecision(s.begin.x), savedPrecision(s.begin.y) };
		ws.end = { savedPrecision(s.end.x), savedPrecision(s.end.y) };
		// In a fixed order (gate id, then pin): the engine keeps a segment's
		// pins in the order they were joined, which a reroute and a reload
		// needn't agree on, and two saves of one circuit should be the same.
		vector<wireConnection> pins = s.connections;
		std::sort(pins.begin(), pins.end(), [](const wireConnection &a, const wireConnection &b) {
			return a.gid != b.gid ? a.gid < b.gid : a.connection < b.connection;
		});
		for (const wireConnection &c : pins)
			ws.connects.push_back({ to_string(c.gid), c.connection });
		// Where a crossing is comes from the run it crosses (its x, or its y),
		// not the number kept beside it, which can carry float noise a reload
		// then drops (-34.50000381 saved, -34.5 the next time).
		for (const auto &isect : s.intersects)
			for (long segId : isect.second) {
				double at = isect.first;
				auto other = segMap.find(segId);
				if (other != segMap.end() && other->second.verticalSeg != s.verticalSeg)
					at = s.verticalSeg ? other->second.begin.y : other->second.begin.x;
				ws.intersections.push_back({ savedPrecision(at), to_string(segId) });
			}
		wi.segments.push_back(ws);
	}
	return wi;
}

static cl::CircuitFile buildCircuitFile(vector<GUICanvas*> &glc) {
	cl::CircuitFile cf;
	cf.formatVersion = 3;
	cf.generator = string("CedarLogic ") + VERSION_NUMBER_STRING();
	if (!glc.empty() && glc[0] != nullptr) {
		cf.notes = glc[0]->getCircuit()->circuitNotes;
		cf.inkHidden = glc[0]->getCircuit()->inkHidden;
	}
	for (unsigned int i = 0; i < glc.size(); i++) {
		cl::Page pg;
		pg.index = (int)i;
		// Carry the tab's name, if the user gave it one.
#ifdef CL_NO_WX
		pg.name = glc[i]->name;
#else
		if (wxGetApp().mainframe)
			pg.name = wxGetApp().mainframe->SavedTabName(glc[i]).ToStdString();
#endif
		pg.ink = glc[i]->ink;
		for (const auto &entry : *glc[i]->getGateList())
			pg.gates.push_back(buildGate(entry.second));
		for (const auto &entry : *glc[i]->getWireList()) {
			// The loader makes a wire from the pins its segments record, so a
			// wire with none recorded can't be read back, and writing one made
			// the next save differ. (Only damaged input leaves one: a wire with
			// no pins, or one pin and no shape. It carries no connection.)
			if (entry.second == nullptr) continue;
			guiWire *wire = entry.second;
			// The pins are what a wire means; the drawing is what's written, and
			// the loader joins a wire to the pins its drawing records. A drawing
			// that has drifted from the pins (one no segment records any more)
			// saved a wire that, reopened, had let go of that pin while it was
			// still connected on screen. Such a wire is written as it would be
			// routed from its pins, as opening a file redraws one; the circuit
			// on screen is left alone. (A copy routes it: a save changes nothing.)
			std::unique_ptr<guiWire> routed;
			if (wire->numConnections() >= 2 && !wire->isSoundShape()) {
				routed = std::make_unique<guiWire>();
				routed->setCircuit(glc[i]->getCircuit());
				routed->setIDs(wire->getIDs());
				for (const wireConnection &c : wire->getConnections())
					if (guiGate *g = glc[i]->getCircuit()->getGate(c.gid)) routed->addConnection(g, c.connection, true);
				routed->straightenRoute();
				if (routed->numConnections() == wire->numConnections() && routed->isSoundShape()) wire = routed.get();
			}
			bool records = false;
			for (const auto &seg : wire->getSegmentMap()) records = records || !seg.second.connections.empty();
			if (!records) continue;
			pg.wires.push_back(buildWire(wire));
		}

		// Both lists come out of unordered_map iteration, so without this two
		// saves of an unchanged circuit reshuffle and every .cdl diff is noise.
		// Order carries no meaning in the format, so sorting by id is free.
		auto byNumericId = [](const string &a, const string &b) {
			const unsigned long long x = strtoull(a.c_str(), nullptr, 10);
			const unsigned long long y = strtoull(b.c_str(), nullptr, 10);
			return x != y ? x < y : a < b;
		};
		std::sort(pg.gates.begin(), pg.gates.end(),
		          [&](const cl::GateInstance &a, const cl::GateInstance &b) {
			          return byNumericId(a.uuid, b.uuid);
		          });
		std::sort(pg.wires.begin(), pg.wires.end(),
		          [&](const cl::WireInstance &a, const cl::WireInstance &b) {
			          const string x = a.ids.empty() ? string() : a.ids.front();
			          const string y = b.ids.empty() ? string() : b.ids.front();
			          return byNumericId(x, y);
		          });
		cf.pages.push_back(std::move(pg));
	}
	// Link groups (docs/PAGE-LINKS.md), numbered as written: the first page's
	// group is 0 (not written), the next group met is 1, and so on. All pages
	// in one group then write nothing, byte for byte what older apps wrote.
	std::map<int, int> canonical;
	for (unsigned int i = 0; i < glc.size(); i++) {
		const int g = glc[i]->linkGroup;
		if (!canonical.count(g)) {
			const int next = (int)canonical.size();
			canonical[g] = next;
		}
		cf.pages[i].linkGroup = canonical[g];
	}
	return cf;
}

bool CircuitParse::saveCircuitV3(string filename, vector< GUICanvas* > glc, unsigned int currPage) {
	return writeToFile(filename, textV3(glc));
}

string CircuitParse::textV3(vector< GUICanvas* > glc) {
	return cl::writeCircuitFile(buildCircuitFile(glc));
}

string CircuitParse::textV3(vector< GUICanvas* > glc, bool withNotes, bool withInk) {
	cl::CircuitFile cf = buildCircuitFile(glc);
	if (!withNotes) cf.notes.clear();
	if (!withInk) {
		for (cl::Page &pg : cf.pages) pg.ink = cl::PageInk();
		cf.inkHidden = false;
	}
	return cl::writeCircuitFile(cf);
}

bool CircuitParse::saveCircuit(string filename, vector< GUICanvas* > glc, unsigned int currPage) {
	const std::unique_ptr<ostringstream> ossCircuit(new ostringstream());

	// This is a sentinal circuit definition that is ignored by Cedar Logic 2.0 and newer.
	// Older versions of Cedar Logic will read this instead of the actual Circuit data.
	// This circuit decribes two labels with error messages.
	// The second label has a link to the download for the latest version of Cedar Logic.
	// I acknowledge that this is a hack...
	// Versions of Cedar Logic 2.0 and newer have a <version> tag.
	*ossCircuit << R"===(
<circuit>
<CurrentPage>0</CurrentPage>
<page 0>
<PageViewport>-32.95,39.6893,61.95,-63.2229</PageViewport>
<gate>
<ID>2</ID>
<type>AA_LABEL</type>
<position>14.5,-13</position>
<gparam>LABEL_TEXT Go to https://cedar.to/vjyQw7 to download the latest version!</gparam>
<gparam>TEXT_HEIGHT 2</gparam>
<gparam>angle 0.0</gparam></gate>
<gate>
<ID>3</ID>
<type>AA_LABEL</type>
<position>14.5,-9.5</position>
<gparam>LABEL_TEXT Error: This file was made with a newer version of Cedar Logic!</gparam>
<gparam>TEXT_HEIGHT 2</gparam>
<gparam>angle 0.0</gparam></gate></page 0>
</circuit>
<throw_away></throw_away>

	)===";

	mParse = new XMLParser(ossCircuit.get());

	// The tag records the format's lineage, not which binary wrote the file, and
	// readers compare only its major component. Writing our own version here
	// made the export useless: every CedarLogic 2.x refuses a file claiming 3.x,
	// and 1.x never reads this far -- it stops at the decoy above.
	mParse->openTag("version");
	mParse->writeTag("version", LAST_V2_VERSION_STRING);
	mParse->closeTag("version");

	mParse->openTag("circuit");
	unordered_map < unsigned long, guiGate* >* gateList;
	unordered_map < unsigned long, guiWire* >* wireList;

	// Save which page was current:
	//	NOTE: currently this tag is not implemented
	mParse->openTag("CurrentPage");
	ostringstream oss;
	oss << currPage;
	mParse->writeTag("CurrentPage", oss.str());
	mParse->closeTag("CurrentPage");

	for (unsigned int i = 0; i < glc.size(); i++) {
		ostringstream oss;
		oss << "page " << i;
		string pageNumber = oss.str();
		mParse->openTag(pageNumber);

		// Save the page's last viewport
		mParse->openTag("PageViewport");
		oss.str("");
		oss.clear();
		GLPoint2f topLeft, bottomRight;
		glc[i]->getViewport(topLeft, bottomRight);
		oss << topLeft.x << "," << topLeft.y << "," << bottomRight.x << "," << bottomRight.y;
		mParse->writeTag("PageViewport", oss.str());
		mParse->closeTag("PageViewport");

		gateList = glc[i]->getGateList();
		wireList = glc[i]->getWireList();
		unordered_map< unsigned long, guiGate* >::iterator thisGate = gateList->begin();
		while (thisGate != gateList->end()) {
			(thisGate->second)->saveGate(mParse);
			thisGate++;
		}
		
		unordered_map< unsigned long, guiWire* >::iterator thisWire = wireList->begin();
		while (thisWire != wireList->end()) {
			(thisWire->second)->saveWire(mParse);
			thisWire++;
		}
		
		mParse->closeTag(pageNumber);
	}
	
	mParse->closeTag("circuit");

	// Clear any previous error
	lastError = "";

	// Attempt to open file for writing
	errno = 0;  // Clear errno before operation
	ofstream outfile(filename.c_str());
	if (!outfile.good()) {
		int errnum = errno;
		if (errnum == EACCES || errnum == EPERM) {
			lastError = "Permission denied. You don't have write access to this location.";
		} else if (errnum == ENOSPC) {
			lastError = "Disk full. Free up space and try again.";
		} else if (errnum == EROFS) {
			lastError = "Read-only filesystem. Choose a different location.";
		} else if (errnum == ENOENT) {
			lastError = "Directory doesn't exist. Check the file path.";
		} else if (errnum != 0) {
			lastError = string("Cannot open file: ") + strerror(errnum);
		} else {
			lastError = "Cannot open file for writing.";
		}
		return false;
	}

	// Write the circuit data
	errno = 0;
	outfile << ossCircuit->str();
	if (outfile.fail()) {
		int errnum = errno;
		outfile.close();
		if (errnum == ENOSPC) {
			lastError = "Disk full while writing. The file may be incomplete.";
		} else if (errnum == EIO) {
			lastError = "I/O error while writing. Check your disk or network connection.";
		} else if (errnum != 0) {
			lastError = string("Write failed: ") + strerror(errnum);
		} else {
			lastError = "Write operation failed.";
		}
		return false;
	}

	// Close the file (this flushes buffers and may reveal errors)
	errno = 0;
	outfile.close();
	if (outfile.fail()) {
		int errnum = errno;
		if (errnum == ENOSPC) {
			lastError = "Disk full while closing file. The file may be incomplete.";
		} else if (errnum == EIO) {
			lastError = "I/O error while closing file. Data may not be saved correctly.";
		} else if (errnum == EDQUOT) {
			lastError = "Disk quota exceeded. Free up space or request more quota.";
		} else if (errnum != 0) {
			lastError = string("Error closing file: ") + strerror(errnum);
		} else {
			lastError = "Failed to close file properly. Data may not be saved.";
		}
		return false;
	}

	return true;
}

// Save in v1.x compatible format (no version tag, no sentinel, single wire IDs)
// Returns false if circuit uses bus features that can't be fully represented
bool CircuitParse::saveCircuitLegacy(string filename, vector< GUICanvas* > glc, unsigned int currPage) {
	bool hasBusFeatures = false;

	// Check if any wire has multiple IDs (bus feature)
	for (unsigned int i = 0; i < glc.size(); i++) {
		unordered_map< unsigned long, guiWire* >* wireList = glc[i]->getWireList();
		unordered_map< unsigned long, guiWire* >::iterator thisWire = wireList->begin();
		while (thisWire != wireList->end()) {
			if (thisWire->second->getIDs().size() > 1) {
				hasBusFeatures = true;
				break;
			}
			thisWire++;
		}
		if (hasBusFeatures) break;
	}

	ostringstream* ossCircuit = new ostringstream();
	mParse = new XMLParser(ossCircuit);

	// v1.x format: no version tag, no sentinel - just circuit directly
	mParse->openTag("circuit");
	unordered_map < unsigned long, guiGate* >* gateList;
	unordered_map < unsigned long, guiWire* >* wireList;

	// Save which page was current
	mParse->openTag("CurrentPage");
	ostringstream oss;
	oss << currPage;
	mParse->writeTag("CurrentPage", oss.str());
	mParse->closeTag("CurrentPage");

	for (unsigned int i = 0; i < glc.size(); i++) {
		ostringstream oss;
		oss << "page " << i;
		string pageNumber = oss.str();
		mParse->openTag(pageNumber);

		// Save the page's last viewport
		mParse->openTag("PageViewport");
		oss.str("");
		oss.clear();
		GLPoint2f topLeft, bottomRight;
		glc[i]->getViewport(topLeft, bottomRight);
		oss << topLeft.x << "," << topLeft.y << "," << bottomRight.x << "," << bottomRight.y;
		mParse->writeTag("PageViewport", oss.str());
		mParse->closeTag("PageViewport");

		gateList = glc[i]->getGateList();
		wireList = glc[i]->getWireList();
		unordered_map< unsigned long, guiGate* >::iterator thisGate = gateList->begin();
		while (thisGate != gateList->end()) {
			// Use legacy save method (single wire IDs)
			(thisGate->second)->saveGateLegacy(mParse);
			thisGate++;
		}

		unordered_map< unsigned long, guiWire* >::iterator thisWire = wireList->begin();
		while (thisWire != wireList->end()) {
			// Use legacy save method (single wire ID)
			(thisWire->second)->saveWireLegacy(mParse);
			thisWire++;
		}

		mParse->closeTag(pageNumber);
	}

	mParse->closeTag("circuit");

	// Clear any previous error
	lastError = "";

	// Attempt to open file for writing
	errno = 0;  // Clear errno before operation
	ofstream outfile(filename.c_str());
	if (!outfile.good()) {
		int errnum = errno;
		if (errnum == EACCES || errnum == EPERM) {
			lastError = "Permission denied. You don't have write access to this location.";
		} else if (errnum == ENOSPC) {
			lastError = "Disk full. Free up space and try again.";
		} else if (errnum == EROFS) {
			lastError = "Read-only filesystem. Choose a different location.";
		} else if (errnum == ENOENT) {
			lastError = "Directory doesn't exist. Check the file path.";
		} else if (errnum != 0) {
			lastError = string("Cannot open file: ") + strerror(errnum);
		} else {
			lastError = "Cannot open file for writing.";
		}
		delete mParse;
		mParse = nullptr;
		delete ossCircuit;
		return false;
	}

	// Write the circuit data
	errno = 0;
	outfile << ossCircuit->str();
	if (outfile.fail()) {
		int errnum = errno;
		outfile.close();
		if (errnum == ENOSPC) {
			lastError = "Disk full while writing. The file may be incomplete.";
		} else if (errnum == EIO) {
			lastError = "I/O error while writing. Check your disk or network connection.";
		} else if (errnum != 0) {
			lastError = string("Write failed: ") + strerror(errnum);
		} else {
			lastError = "Write operation failed.";
		}
		delete mParse;
		mParse = nullptr;
		delete ossCircuit;
		return false;
	}

	// Close the file (this flushes buffers and may reveal errors)
	errno = 0;
	outfile.close();
	if (outfile.fail()) {
		int errnum = errno;
		if (errnum == ENOSPC) {
			lastError = "Disk full while closing file. The file may be incomplete.";
		} else if (errnum == EIO) {
			lastError = "I/O error while closing file. Data may not be saved correctly.";
		} else if (errnum == EDQUOT) {
			lastError = "Disk quota exceeded. Free up space or request more quota.";
		} else if (errnum != 0) {
			lastError = string("Error closing file: ") + strerror(errnum);
		} else {
			lastError = "Failed to close file properly. Data may not be saved.";
		}
		delete mParse;
		mParse = nullptr;
		delete ossCircuit;
		return false;
	}

	delete mParse;
	mParse = nullptr;
	delete ossCircuit;

	// If we got here, file was saved successfully
	// Return false only if there are bus features (backward compatibility warning)
	if (hasBusFeatures) {
		lastError = "Warning: Circuit uses bus features that cannot be represented in v1.x format.";
	}
	return !hasBusFeatures;
}

// Write text to disk, translating errno into a friendly lastError on failure.
//
// The write is atomic: the text goes to a temporary file beside the target and
// is renamed over it only once it is safely on disk. Truncating the target and
// streaming into it -- what this used to do -- means a crash, a full disk or a
// pulled USB stick partway through destroys the file the user already had, with
// no copy anywhere. With a rename the save either happens completely or leaves
// the previous file exactly as it was.
//
// wxTempFile does the fiddly parts: the temporary lands in the SAME directory
// (so the rename cannot cross filesystems and fall back to a copy), it inherits
// the original's permissions on Unix, Flush() is fsync(), and Commit() is
// rename()/MoveFileEx().
bool CircuitParse::writeToFile(const string &filename, const string &text) {
	lastError = "";

	// Translate errno into something a student can act on. Shared by every step
	// below; `stage` names what failed when errno has nothing useful to add.
	auto describe = [this](int errnum, const char* stage) {
		if (errnum == EACCES || errnum == EPERM) {
			lastError = "Permission denied. You don't have write access to this location.";
		} else if (errnum == ENOSPC) {
			lastError = "Disk full. Free up space and try again.";
		} else if (errnum == EDQUOT) {
			lastError = "Disk quota exceeded. Free up space or request more quota.";
		} else if (errnum == EROFS) {
			lastError = "Read-only filesystem. Choose a different location.";
		} else if (errnum == ENOENT) {
			lastError = "Directory doesn't exist. Check the file path.";
		} else if (errnum == EIO) {
			lastError = "I/O error. Check your disk or network connection.";
		} else if (errnum != 0) {
			lastError = string(stage) + ": " + strerror(errnum);
		} else {
			lastError = stage;
		}
	};

#if defined(CL_NO_WX) && defined(_WIN32)
	// The same atomic write with Win32 calls (what wxTempFile does there): a
	// temporary beside the target, flushed to disk, then moved over it.
	auto widen = [](const string& s) {
		std::wstring w;
		const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
		if (n > 0) {
			w.resize((size_t)n);
			MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
			w.resize((size_t)n - 1);
		}
		return w;
	};
	auto fail = [&](const char* stage) {
		const DWORD e = GetLastError();
		int errnum = 0;
		switch (e) {
		case ERROR_ACCESS_DENIED: case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: errnum = EACCES; break;
		case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: errnum = ENOSPC; break;
		case ERROR_WRITE_PROTECT: errnum = EROFS; break;
		case ERROR_PATH_NOT_FOUND: case ERROR_FILE_NOT_FOUND: case ERROR_INVALID_DRIVE: errnum = ENOENT; break;
		default: break;
		}
		if (errnum != 0) describe(errnum, stage);
		else lastError = string(stage) + " (Windows error " + std::to_string((unsigned long)e) + ").";
		return false;
	};
	const std::wstring target = widen(filename);
	const std::wstring tmp = target + L".saving-" + std::to_wstring((unsigned long)GetCurrentProcessId()) + L"-" +
	                         std::to_wstring((unsigned long long)GetTickCount64());
	HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return fail("Cannot open file for writing");
	const char* p = text.data();
	size_t left = text.size();
	while (left > 0) {
		const DWORD chunk = (DWORD)std::min<size_t>(left, 1u << 30);
		DWORD wrote = 0;
		if (!WriteFile(h, p, chunk, &wrote, nullptr) || wrote == 0) {
			fail("Write operation failed");
			CloseHandle(h); DeleteFileW(tmp.c_str());
			return false;
		}
		p += wrote; left -= wrote;
	}
	if (!FlushFileBuffers(h)) {
		fail("Could not flush the file to disk");
		CloseHandle(h); DeleteFileW(tmp.c_str());
		return false;
	}
	CloseHandle(h);
	if (!MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		fail("Could not replace the existing file");
		DeleteFileW(tmp.c_str());
		return false;
	}
	return true;
#elif defined(CL_NO_WX)
	// The same atomic write with POSIX calls: a temporary beside the target,
	// fsync, then rename over it.
	const string tmp = filename + ".saving-XXXXXX";
	std::vector<char> tmpl(tmp.begin(), tmp.end());
	tmpl.push_back(0);
	errno = 0;
	const int fd = mkstemp(tmpl.data());
	if (fd < 0) { describe(errno, "Cannot open file for writing"); return false; }
	struct stat st;
	if (stat(filename.c_str(), &st) == 0) fchmod(fd, st.st_mode & 07777);   // keep the original's permissions
	else fchmod(fd, 0644);
	const char* p = text.data();
	size_t left = text.size();
	while (left > 0) {
		errno = 0;
		const ssize_t n = write(fd, p, left);
		if (n < 0) {
			if (errno == EINTR) continue;
			describe(errno, "Write operation failed");
			close(fd); unlink(tmpl.data());
			return false;
		}
		p += n; left -= (size_t)n;
	}
	errno = 0;
	if (fsync(fd) != 0) {
		describe(errno, "Could not flush the file to disk");
		close(fd); unlink(tmpl.data());
		return false;
	}
	close(fd);
	errno = 0;
	if (rename(tmpl.data(), filename.c_str()) != 0) {
		describe(errno, "Could not replace the existing file");
		unlink(tmpl.data());
		return false;
	}
	return true;
#else
	errno = 0;
	wxTempFile out;
	if (!out.Open(filename)) {
		describe(errno, "Cannot open file for writing");
		return false;
	}

	// Raw bytes, not the wxString overload: that one re-encodes through the
	// current locale, and a label with a non-ASCII character in it would not
	// survive the round trip byte for byte.
	errno = 0;
	if (!out.Write(text.data(), text.size())) {
		describe(errno, "Write operation failed");
		out.Discard();          // leave the original untouched
		return false;
	}

	// fsync before the rename: without it the rename can land while the new
	// file's contents are still only in the page cache, which after a power cut
	// leaves an intact-looking file full of nothing.
	errno = 0;
	if (!out.Flush()) {
		describe(errno, "Could not flush the file to disk");
		out.Discard();
		return false;
	}

	errno = 0;
	if (!out.Commit()) {
		describe(errno, "Could not replace the existing file");
		return false;   // Commit() cleans up its own temporary
	}

	return true;
#endif
}
