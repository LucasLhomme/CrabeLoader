#include "fsb_sample_names.hpp"
#include <cassert>
#include <iostream>
int main(int argc,char**argv){
 assert(argc==3);auto names=readDi2FsbNames(argv[1]);assert(names.size()==189&&names[53]=="TRS0100");
 auto path=std::filesystem::path(argv[2]);std::vector<unsigned char> bad(68,0);std::memcpy(bad.data(),"FSB5",4);
 auto set=[&](int offset,uint32_t n){std::memcpy(bad.data()+offset,&n,4);};set(4,1);set(8,1);set(16,8);set(60,100000);
 {std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<char*>(bad.data()),bad.size());}assert(readDi2FsbNames(path).empty());
 set(60,4);bad[64]='A';bad[65]='B';bad[66]='C';bad[67]='D';
 {std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<char*>(bad.data()),bad.size());}assert(readDi2FsbNames(path).empty());
 bad[67]=0;{std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<char*>(bad.data()),bad.size());}assert(readDi2FsbNames(path)==std::vector<std::string>{"ABC"});
 std::cout<<"PASS real FSB sample names, invalid offsets, missing terminator and bounded table parsing\n";
}
