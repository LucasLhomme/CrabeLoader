#include "vfs.hpp"
#include <windows.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
static void log(const char*,...){}
static int observedCount=0;
static void observe(const std::filesystem::path&){++observedCount;}
static void check(bool ok){if(!ok)throw std::runtime_error("VFS hook assertion failed");}
static std::string read(HANDLE h){check(h!=INVALID_HANDLE_VALUE);char b[32]={};DWORD n=0;check(ReadFile(h,b,32,&n,nullptr)!=0);CloseHandle(h);return {b,n};}
int main(int argc,char** argv){try{
 check(argc==2);auto root=std::filesystem::absolute(argv[1]);
 std::filesystem::create_directories(root/"assets/ui");std::filesystem::create_directories(root/"mods/a/assets/ui");
 std::ofstream(root/"assets/ui/icon.mtb")<<"base";std::ofstream(root/"mods/a/assets/ui/icon.mtb")<<"override";
 std::ofstream(root/"mods/a/assets/ui/new.mtb")<<"new";
 std::filesystem::create_directories(root/"mods/b/assets/ui");std::ofstream(root/"mods/b/assets/ui/blocked.mtb")<<"blocked";
 Di2Mod a;a.id="a";a.root=root/"mods/a";a.allowLooseMaterials=true;
 Di2Mod b;b.id="b";b.root=root/"mods/b";setDi2FileObserver(observe);check(installDi2Vfs(root,{a,b},log));
 auto bytes=readDi2AssetOverride("ui/icon.mtb",true);check(bytes&&std::string(bytes->begin(),bytes->end())=="override");
 check(!readDi2AssetOverride("../mods/a/assets/ui/icon.mtb",true));
 check(!readDi2AssetOverride("ui/blocked.mtb",true));
 auto p=root/"assets/ui/icon.mtb";
 check(read(CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr))=="override");
 check(read(CreateFileA(p.string().c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr))=="override");
 check(observedCount>=2);
 WIN32_FILE_ATTRIBUTE_DATA info{};check(GetFileAttributesExW(p.c_str(),GetFileExInfoStandard,&info)!=0);check(info.nFileSizeLow==8);
 check(GetFileAttributesExA(p.string().c_str(),GetFileExInfoStandard,&info)!=0);check(info.nFileSizeLow==8);
 auto added=root/"assets/ui/new.mtb";
 check(GetFileAttributesW(added.c_str())!=INVALID_FILE_ATTRIBUTES);check(GetFileAttributesA(added.string().c_str())!=INVALID_FILE_ATTRIBUTES);
 check(read(CreateFileW(p.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr))=="base");
 auto bypass=root/"mods/a/assets/ui/icon.mtb";check(read(CreateFileW(bypass.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr))=="override");
 auto previousCount=observedCount;
 check(CreateFileW((root/"assets/missing").c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr)==INVALID_HANDLE_VALUE);
 check(GetLastError()==ERROR_FILE_NOT_FOUND);
 check(observedCount==previousCount);
 std::cout<<"PASS live Win32 ANSI/Unicode hooks, attributes, missing files, reentrancy and write passthrough\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
