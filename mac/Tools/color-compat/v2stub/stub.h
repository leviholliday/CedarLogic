#pragma once
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <sstream>
#include <fstream>
#include <iostream>
#include "logic_values.h"
#include "XMLParser.h"
using namespace std;
typedef float GLfloat;
#define DECLARE_APP(x) extern MainApp& wxGetApp();
#define wxID_ANY 0
#define wxDefaultPosition 0
#define wxDefaultSize 0
#define wxWANTS_CHARS 0
#define wxOK 0
#define wxICON_ASTERISK 0
inline void wxMessageBox(const char*a,const char*b="",int=0,void*p=0){printf("MESSAGE: %s\n",a);}
struct GLPoint2f{float x,y;GLPoint2f(float a=0,float b=0):x(a),y(b){}};
struct wireConnection{unsigned long gid;string connection;void*cGate;};
struct wireSegment{bool verticalSeg=false;long id=0;GLPoint2f begin,end;vector<wireConnection>connections;map<GLfloat,vector<long>>intersects;void calcBBox(){}bool isVertical(){return verticalSeg;}};
struct HS{bool isInverted=false,isInput=false;string name,logicEInput;};
struct LibraryGate{string logicType;struct DP{string type,name;bool isGui;};vector<DP>dlgParams;vector<HS>hotspots;};
struct Lib{string getGateLogicType(string){return "";}void getGate(string,LibraryGate&){}};
struct MainApp{map<string,map<string,LibraryGate>>libraries;map<string,string>gateNameToLibrary;Lib libParser;};
struct guiWire{vector<IDType>ids;map<long,wireSegment>segMap;IDType getID(){return ids[0];}vector<IDType>getIDs(){return ids;}void setIDs(vector<IDType>v){ids=v;}void setSegmentMap(map<long,wireSegment>m){segMap=m;}void saveWire(XMLParser*);void saveWireLegacy(XMLParser*){}};
struct guiGate{long gateID;string libGateName;float gx,gy;map<string,string>gparams,lparams;map<string,guiWire*>connections;map<string,bool>isInput;long getID(){return gateID;}void setGUIParam(string a,string b){gparams[a]=b;}void setLogicParam(string a,string b){lparams[a]=b;}void getGLcoords(float&x,float&y){x=gx;y=gy;}string getLibraryName(){return "";}string getLibraryGateName(){return libGateName;}void saveGateTypeSpecifics(XMLParser*){}void saveGate(XMLParser*);void saveGateLegacy(XMLParser*){}};
namespace klsMessage{enum{MT_CREATE_GATE,MT_SET_GATE_PARAM,MT_SET_GATE_INPUT_PARAM,MT_SET_GATE_OUTPUT_PARAM};struct Any{template<class...A>Any(A...){}};typedef Any Message_CREATE_GATE,Message_SET_GATE_PARAM,Message_SET_GATE_INPUT_PARAM,Message_SET_GATE_OUTPUT_PARAM;struct Message{Message(int,Any*){}};}
struct Osc{void UpdateMenu(){}};
struct GUICircuit{unordered_map<unsigned long,guiGate*>gates;unordered_map<unsigned long,guiWire*>wires;Osc o;Osc*getOscope(){return &o;}void sendMessageToCore(klsMessage::Message){}guiGate*createGate(string t,long id,bool){auto g=new guiGate;g->gateID=id;g->libGateName=t;g->gparams["angle"]="0.0";return gates[id]=g;}guiWire*createWire(vector<IDType>v){auto&w=wires[v[0]];if(!w){w=new guiWire;w->ids=v;}return w;}unordered_map<unsigned long,guiGate*>*getGates(){return &gates;}unordered_map<unsigned long,guiWire*>*getWires(){return &wires;}};
struct GUICanvas{GUICircuit*c;unordered_map<unsigned long,guiGate*>g;unordered_map<unsigned long,guiWire*>w;GUICanvas(GUICircuit*x=0):c(x){}GUICanvas(int,GUICircuit*x,int,int,int,int):c(x){}int GetParent(){return 0;}GUICircuit*getCircuit(){return c;}void setViewport(GLPoint2f,GLPoint2f){}void getViewport(GLPoint2f&,GLPoint2f&){}void insertGate(long id,guiGate*x,float a,float b){x->gx=a;x->gy=b;g[id]=x;}void insertWire(guiWire*x){w[x->getID()]=x;}unordered_map<unsigned long,guiGate*>*getGateList(){return &g;}unordered_map<unsigned long,guiWire*>*getWireList(){return &w;}void clearCircuit(){g.clear();w.clear();c->gates.clear();c->wires.clear();}};
struct cmdConnectWire{static void sendMessagesToConnect(GUICircuit*c,IDType w,long g,string n,bool){c->gates[g]->connections[n]=c->wires[w];c->gates[g]->isInput[n]=n.find("OUT")==string::npos;}};
