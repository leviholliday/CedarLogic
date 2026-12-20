#include "CircuitParse.h"
MainApp& wxGetApp(){static MainApp a;return a;}
int main(int c,char**v){wxGetApp().libraries[""];GUICircuit k;GUICanvas*g=new GUICanvas(&k);CircuitParse p(v[1],{g});auto cs=p.parseFile();size_t n=0,w=0;for(auto x:cs){n+=x->g.size();w+=x->w.size();}printf("opened: %zu gates, %zu wires, %zu pages\n",n,w,cs.size());size_t segs=0;for(auto x:cs)for(auto&y:x->w)segs+=y.second->segMap.size();printf("segments %zu\n",segs);CircuitParse(g).saveCircuit(v[2],cs,0);}
