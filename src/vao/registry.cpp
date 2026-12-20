#include "vao/registry.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <algorithm>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/sha.h>
#endif
namespace crabe::vao {
namespace fs=std::filesystem;
std::string normalize(std::string p) {
 for(auto& c:p) { if(c=='\\') c='/'; if(c>='A'&&c<='Z') c+=32; if(static_cast<unsigned char>(c)<32 || c==':' || c=='*'||c=='?'||c=='"'||c=='<'||c=='>'||c=='|') throw std::runtime_error("invalid path"); }
 if(p.empty()) throw std::runtime_error("empty path");
 size_t start=0; for(;;) { auto end=p.find('/',start); auto s=p.substr(start,end-start); if(s.empty()||s=="."||s==".."||s.back()=='.'||s.back()==' ') throw std::runtime_error("invalid component"); auto stem=s.substr(0,s.find('.')); if(stem=="con"||stem=="prn"||stem=="aux"||stem=="nul"||(stem.size()==4&&(stem.substr(0,3)=="com"||stem.substr(0,3)=="lpt")&&stem[3]>='0'&&stem[3]<='9')) throw std::runtime_error("device path"); if(end==std::string::npos) break; start=end+1; } return p;
}
std::string sha256(const std::vector<unsigned char>& b) {
 unsigned char digest[32]{};
#ifdef _WIN32
 BCRYPT_ALG_HANDLE alg{}; BCRYPT_HASH_HANDLE hash{};
 if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0) throw std::runtime_error("SHA provider");
 auto status=BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0);
 if(status>=0 && !b.empty()) status=BCryptHashData(hash,const_cast<PUCHAR>(b.data()),static_cast<ULONG>(b.size()),0);
 if(status>=0) status=BCryptFinishHash(hash,digest,32,0);
 if(hash) BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(alg,0);
 if(status<0) throw std::runtime_error("SHA failure");
#else
 SHA256(b.data(),b.size(),digest);
#endif
 std::string out; for(auto c:digest){out+="0123456789abcdef"[c>>4];out+="0123456789abcdef"[c&15];} return out;
}
void Registry::load(const fs::path& root,const std::string& mod,int priority){
 if(mod.empty()) throw std::runtime_error("empty mod id");
 auto base=fs::canonical(root); std::ifstream f(base/"vao.json"); auto j=nlohmann::json::parse(f); if(j.at("schema")!=1 || !j.at("entries").is_array()) throw std::runtime_error("schema");
 auto next=entries_; size_t total=0;
 for(const auto& x:j.at("entries")) {
  Entry e{normalize(x.at("archive").get<std::string>()),normalize(x.at("member").get<std::string>()),mod,x.at("sha256").get<std::string>(),priority,{}};
  if(e.archive.size()<4||e.archive.substr(e.archive.size()-4)!=".zip") throw std::runtime_error("archive extension");
  auto rel=x.at("file").get<std::string>(); normalize(rel); std::replace(rel.begin(),rel.end(),'\\','/'); auto path=fs::canonical(base/fs::u8path(rel)); auto relative=path.lexically_relative(base); if(relative.empty()||relative.is_absolute()||*relative.begin()==".."||!fs::is_regular_file(path)) throw std::runtime_error("outside root");
  auto n=fs::file_size(path); if(n>64*1024*1024 || total+n>256*1024*1024) throw std::runtime_error("size limit"); total+=static_cast<size_t>(n); e.bytes.resize(static_cast<size_t>(n)); std::ifstream in(path,std::ios::binary); if(!in || !in.read(reinterpret_cast<char*>(e.bytes.data()),e.bytes.size()) || in.peek()!=EOF || sha256(e.bytes)!=e.hash) throw std::runtime_error("payload integrity");
  auto& list=next[{e.archive,e.member}]; for(auto& old:list) if(old.mod==mod) throw std::runtime_error("duplicate member"); list.push_back(std::move(e)); std::sort(list.begin(),list.end(),[](auto& a,auto& b){return a.priority!=b.priority?a.priority>b.priority:a.mod<b.mod;});
 } entries_.swap(next);
}
const Entry* Registry::resolve(const std::string& a,const std::string& m) const {try {auto i=entries_.find({normalize(a),normalize(m)});return i==entries_.end()?nullptr:&i->second.front();}catch(const std::runtime_error&){return nullptr;}}
size_t Registry::conflicts() const {size_t n=0;for(auto& p:entries_) if(p.second.size()>1) ++n;return n;}
}
