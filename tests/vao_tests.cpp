#include "vao/registry.hpp"
#include "vao/requests.hpp"
#include "engine/capabilities.hpp"
#include <iostream>
#include <stdexcept>
using namespace crabe::vao;
void check(bool b){if(!b) throw std::runtime_error("check failed");}
int main(int argc,char** argv){try {
 check(sha256({'a','b','c'})=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
 for(auto p:{"../x","C:/x","/x","a//b","a/../b","nul.txt"}) {bool bad=false;try{normalize(p);}catch(...){bad=true;}check(bad);}
 check(normalize("A\\B.ZIP")=="a/b.zip");
 Requests q; int x=0,y=0;
 check(q.begin(1,181179,205720,128));check(q.begin(2,42414,151881,127));
 check(!q.begin(1,1,1,1));check(!q.capacity(1,181179,127));
 check(q.capacity(1,181179,128)==205721);check(q.capacity(2,42414,127)==151882);
 check(q.record(1,&x,205721));check(q.record(2,&y,151882));
 check(!q.matches(1,&y,205721));check(q.matches(2,&y,151882));
 check(!q.capacity(1,181179,128));q.end(1);check(!q.matches(1,&x,205721));
 check(q.begin(1,100,50,127));check(q.capacity(1,100,127)==100);q.end(1);q.end(2);
 check(q.begin(3,7960,17800,0));check(!q.capacity(3,7960,127));
 check(q.capacity(3,7960,0)==17801);check(q.record(3,&x,17801));
 check(q.matches(3,&x,17801));q.end(3);check(!q.matches(3,&x,17801));
 for(unsigned i=1;i<=64;++i)check(q.begin(i,1,2,127));check(!q.begin(65,1,2,127));
 for(unsigned i=1;i<=64;++i)q.end(i);
 Registry r; check(!r.resolve("a.zip","b"));
 if(argc>1){r.load(argv[1],"catalyst",1);check(r.size()==17);auto a=r.resolve("assets/lang/main/main.zip","english_ntsc_win32.dct");auto b=r.resolve("assets/lang/tb/tb.zip","english_ntsc_win32.dct");check(a&&b&&a->bytes.size()!=b->bytes.size());r.load(argv[1],"higher",2);check(r.conflicts()==17);check(r.resolve("assets/lang/main/main.zip","english_ntsc_win32.dct")->mod=="higher");bool bad=false;try{r.load(argv[1],"higher",2);}catch(...){bad=true;}check(bad&&r.size()==17);}
 check(crabe::engine::capabilities(crabe::engine::GameVersion::di1).vaoNative==crabe::engine::Availability::unavailable);
 std::cout<<"VAO checks passed\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
