#pragma once
#include <filesystem>
#include <fstream>
#include <vector>
#include <string>
#include <cstring>
#include <cstdint>
// Read only the bounded FSB5 v1 name table, never the audio payload.
inline std::vector<std::string> readDi2FsbNames(const std::filesystem::path& path){
 std::ifstream file(path,std::ios::binary|std::ios::ate);if(!file)return {};
 auto length=file.tellg();if(length<60)return {};file.seekg(0);
 unsigned char header[60]{};if(!file.read(reinterpret_cast<char*>(header),60))return {};
 auto u32=[](const unsigned char* p){uint32_t v;std::memcpy(&v,p,4);return v;};
 if(std::memcmp(header,"FSB5",4)||u32(header+4)!=1)return {};
 auto count=u32(header+8),headers=u32(header+12),names=u32(header+16),data=u32(header+20);
 if(!count||count>32768||names<count*4||names>8*1024*1024)return {};
 uint64_t start=60ull+headers;if(start+names+data>uint64_t(length))return {};
 std::vector<unsigned char> block(names);file.seekg(std::streamoff(start));if(!file.read(reinterpret_cast<char*>(block.data()),names))return {};
 std::vector<std::string> result;result.reserve(count);
 for(uint32_t i=0;i<count;++i){auto offset=u32(block.data()+4*i);if(offset<count*4||offset>=names)return {};
  std::string name;for(uint32_t p=offset;p<names&&name.size()<511;++p){if(!block[p])break;if(block[p]<32)return {};name.push_back(char(block[p]));}
  if(name.empty()||offset+name.size()>=names||block[offset+name.size()]!=0)return {};
  result.push_back(std::move(name));
 }return result;
}
