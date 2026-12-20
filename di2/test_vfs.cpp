#include "vfs.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
static void log(const char*,...){}
static void check(bool ok){if(!ok)throw std::runtime_error("VFS assertion failed");}
int main(int argc,char** argv){try{
 check(argc==2);auto root=std::filesystem::absolute(argv[1]);std::filesystem::create_directories(root/"mods/a/assets/ui");std::filesystem::create_directories(root/"mods/b/assets/ui");
 std::ofstream(root/"mods/a/assets/ui/icon.mtb")<<"a";std::ofstream(root/"mods/b/assets/ui/icon.mtb")<<"b";
 Di2Mod a,b;a.id="a";a.root=root/"mods/a";b.id="b";b.root=root/"mods/b";
 Di2VfsIndex index;index.build(root,{a,b},log);
 check(index.entries().size()==1);check(index.entries().begin()->second.size()==2);
 check(index.resolve("assets/UI/ICON.MTB")->mod=="b");check(index.resolve(root/"assets/ui/icon.mtb")->mod=="b");
 check(index.resolve(".\\assets\\ui\\icon.mtb")->mod=="b");
 check(index.resolveAsset("ui/icon.mtb")->mod=="b");check(index.resolveAsset("assets/ui/icon.mtb")->mod=="b");
 check(!index.resolveAsset("../mods/a/assets/ui/icon.mtb"));check(!index.resolveAsset("C:/other/ui/icon.mtb"));
 for(auto path:{"ui/icon.mtb","assets/../save.dat","assets/ui/../../save.dat","assets/ui/icon.mtb:stream","assets//ui/icon.mtb","assets/ui/./icon.mtb","assets/ui/icon.mtb.","mods/b/assets/ui/icon.mtb","C:/other/assets/ui/icon.mtb","//server/assets/ui/icon.mtb"})check(!index.resolve(path));
 check(!index.resolve("assets/ui/missing.mtb"));
 index.build(root,{b,a},log);check(index.resolve("assets/ui/icon.mtb")->mod=="a");
 index.build(root,{a},log);check(index.entries().begin()->second.size()==1);
 index.build(root,{},log);check(!index.resolve("assets/ui/icon.mtb"));
 std::cout<<"PASS VFS normalization, containment, conflict order and rebuild tests\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
