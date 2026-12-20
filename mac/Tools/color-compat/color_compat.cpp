// color_compat lib plain.cdl coloured.cdl : opens both with this engine and compares
#include "CedarCore.h"
#include "DocumentImpl.h"
#include "guiWire.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <algorithm>
static std::string rd(const char*p){std::ifstream f(p,std::ios::binary);std::stringstream s;s<<f.rdbuf();return s.str();}
static std::string strip(const std::string&t){std::stringstream in(t);std::string l,o;while(std::getline(in,l)){if(l.find("\"COLOR\"")!=std::string::npos){/* keep the closing brackets of a last line */size_t n=std::count(l.begin(),l.end(),')')-std::count(l.begin(),l.end(),'(');o.erase(o.size()-1);o+=std::string(n,')')+"\n";continue;}o+=l+"\n";}return o;}
static std::string sorted(const std::string&t){std::vector<std::string>v;std::stringstream in(t);std::string l,o;while(std::getline(in,l)){while(!l.empty()&&l.back()==')')l.pop_back();v.push_back(l);}std::sort(v.begin(),v.end());for(auto&x:v)o+=x+"\n";return o;}
static int count(const std::string&t,const char*k){int n=0;for(size_t i=0;(i=t.find(k,i))!=std::string::npos;i++)n++;return n;}
static std::string sim(CLDocument*d){ // flip every switch in turn, writing down every wire after each
 std::string o;char b[64];for(int i=0;i<12;i++)cl_document_step(d);
 int flips=0;for(int p=0;p<cl_document_page_count(d);p++){std::vector<std::pair<long,guiGate*>>gs;for(auto&g:*d->page(p)->getGateList())gs.push_back({(long)g.first,g.second});std::sort(gs.begin(),gs.end());
 for(auto&g:gs)if(g.second->getLibraryGateName().find("TOGGLE")!=std::string::npos){float x,y;g.second->getGLcoords(x,y);flips+=cl_document_click(d,p,x,y);for(int i=0;i<12;i++)cl_document_step(d);
  for(int q=0;q<cl_document_page_count(d);q++){std::vector<std::pair<long,guiWire*>>ws;for(auto&w:*d->page(q)->getWireList())if(w.second)ws.push_back({(long)w.first,w.second});std::sort(ws.begin(),ws.end());for(auto&w:ws){for(auto s:w.second->getState())o+=char('0'+(int)s);o+=' ';}}}}
 snprintf(b,64,"flips %d ",flips);return b+o;}
int main(int c,char**v){if(!cl_library_load(v[1]))return 2;char e[512]="";
 CLDocument*a=cl_document_open(v[2],e,512),*d=cl_document_open(v[3],e,512);const std::string file=rd(v[3]);const char*nm=strrchr(v[3],'/')+1;
 if(!d){printf("%-18s REFUSED: %s\n",nm,e);return 1;}
 const std::string sa=cl_document_save_text(a),sd=cl_document_save_text(d);
 printf("%-18s opens; circuit %s; gate/label colours %d in file, %d saved; wire colours %d in file, %d saved",nm,strip(sa)==strip(sd)?"same":"DIFFERENT",count(file,"\"COLOR\""),count(sd,"\"COLOR\""),count(file,"(color")+count(file,"(wirecolor"),count(sd,"(color")+count(sd,"(wirecolor"));
 CLDocument*r=cl_document_open_text(sd.c_str(),(long)sd.size(),e,512);CLDocument*r0=cl_document_open_text(sa.c_str(),(long)sa.size(),e,512);const std::string s1=r?cl_document_save_text(r):"",s0=cl_document_save_text(r0);printf("; reopened %s, colours %d",strip(s1)==strip(s0)?"same":"DIFFERENT",count(s1,"\"COLOR\""));
 // copy everything, paste; delete everything, undo
 cl_edit_select_all(d,0);const char*t=cl_edit_copy(d,0);std::string clip=t?t:"";const char*out=0;cl_edit_paste(d,0,clip.c_str(),0,-200,false,&out);
 const std::string pd=cl_document_save_text(d);printf("; after copy/paste %d",count(pd,"\"COLOR\""));
 cl_edit_undo(d);printf("; undo paste %s",std::string(cl_document_save_text(d))==sd?"exact":"differs");
 cl_edit_select_all(d,0);cl_edit_delete(d,0);cl_edit_undo(d);const std::string ud=cl_document_save_text(d);printf("; delete+undo keeps %d",count(ud,"\"COLOR\""));
 CLDocument*f1=cl_document_open(v[2],e,512),*f2=cl_document_open(v[3],e,512);const std::string x=sim(f1),y=sim(f2);size_t k=0;while(k<x.size()&&k<y.size()&&x[k]==y[k])k++;
 std::ofstream("/tmp/color-compat-resaved.cdl")<<sd;CLDocument*f3=cl_document_open("/tmp/color-compat-resaved.cdl",e,512);const std::string z=sim(f3);CLDocument*f4=cl_document_open_text(sa.c_str(),(long)sa.size(),e,512);const std::string z0=sim(f4);
 printf("; simulates %s, after saving %s (%zu states, %s)\n",x==y&&x.size()>20?"same":"DIFFERENT",z==z0?"same":"DIFFERENT",x.size(),x.substr(0,9).c_str()); if(x!=y)printf("   at %zu: %s | %s\n",k,x.substr(k,20).c_str(),y.substr(k,20).c_str());}
