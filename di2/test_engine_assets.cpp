#include "engine_assets.hpp"
#include "engine_asset_profile.hpp"
#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
namespace {
unsigned calls=0,allocations=0;bool failAlloc=false,empty=false,throwRead=false,missing=false,material=false,reenter=false;
std::uint32_t allocated=0;std::array<std::uintptr_t,4> flags{};int fallback;
void check(bool ok){if(!ok)throw std::runtime_error("Engine asset assertion failed");}
void* __cdecl original(const char*,std::uint32_t* size,std::uintptr_t a,std::uintptr_t b,std::uintptr_t c,std::uintptr_t d){calls++;flags={a,b,c,d};if(size)*size=777;return &fallback;}
void* __cdecl allocate(std::uint32_t size){allocations++;allocated=size;return failAlloc?nullptr:std::malloc(size);}
std::optional<std::vector<unsigned char>> read(const char*,bool isMaterial){
 material=isMaterial;if(throwRead)throw std::runtime_error("simulated read failure");if(missing)return {};
 if(reenter){std::uint32_t size=0;check(dispatchDi2Asset("nested.mtb",&size,1,2,3,4,original,allocate,read,nullptr)==&fallback);}
 return empty?std::vector<unsigned char>{}:std::vector<unsigned char>{0x12,0x34,0x56};
}
}
int main(){try{
 auto load=std::vector<unsigned char>(std::begin(di2_asset_profile::loadBytes),std::end(di2_asset_profile::loadBytes));
 auto alloc=std::vector<unsigned char>(std::begin(di2_asset_profile::allocBytes),std::end(di2_asset_profile::allocBytes));
 check(matchDi2AssetCode(load.data(),alloc.data()));load[9]^=0x55;check(matchDi2AssetCode(load.data(),alloc.data()));
 load[40]^=1;check(!matchDi2AssetCode(load.data(),alloc.data()));load[40]^=1;alloc[0]^=1;check(!matchDi2AssetCode(load.data(),alloc.data()));check(!matchDi2AssetCode(nullptr,nullptr));
 std::uint32_t size=0;
 void* result=dispatchDi2Asset("UI/Icons/Clu.MTB",&size,10,20,30,40,original,allocate,read,nullptr);
 check(result!=&fallback&&size==3&&allocated==4&&calls==0&&material);
 check(std::memcmp(result,"\x12\x34\x56\0",4)==0);std::free(result);
 result=dispatchDi2Asset("textures/0123456789abcdef.tbody",nullptr,10,20,30,40,original,allocate,read,nullptr);check(!material&&result!=&fallback);std::free(result);
 auto n=allocations;check(dispatchDi2Asset("character.oct",&size,10,20,30,40,original,allocate,read,nullptr)==&fallback);check(allocations==n&&flags==std::array<std::uintptr_t,4>{10,20,30,40});
 missing=true;check(dispatchDi2Asset("missing.mtb",&size,1,2,3,4,original,allocate,read,nullptr)==&fallback);missing=false;
 empty=true;check(dispatchDi2Asset("empty.mtb",&size,1,2,3,4,original,allocate,read,nullptr)==&fallback);empty=false;
 throwRead=true;check(dispatchDi2Asset("bad.mtb",&size,1,2,3,4,original,allocate,read,nullptr)==&fallback);throwRead=false;
 failAlloc=true;check(dispatchDi2Asset("oom.mtb",&size,1,2,3,4,original,allocate,read,nullptr)==&fallback&&size==777);failAlloc=false;
 reenter=true;result=dispatchDi2Asset("reentrant.mtb",&size,1,2,3,4,original,allocate,read,nullptr);check(result!=&fallback);std::free(result);reenter=false;
 check(dispatchDi2Asset(nullptr,&size,1,2,3,4,original,allocate,read,nullptr)==&fallback);
 std::string longPath(300,'x');check(dispatchDi2Asset(longPath.c_str(),&size,1,2,3,4,original,allocate,read,nullptr)==&fallback);
 std::cout<<"PASS full function fingerprints, relocated SEH pointer, engine allocation/ownership, NUL padding, size, extension gate, fallback, exception, flags and recursion tests\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
