#pragma once
#include <array>
#include <mutex>
#include <algorithm>
namespace crabe::vao {
// Bounded, allocation-free request metadata. No lock is held across native calls.
class Requests {
 struct Slot { unsigned id=0, stock=0, capacity=0, tag=0; void* buffer=nullptr; };
 std::array<Slot,64> slots{};
 std::mutex lock;
public:
 bool begin(unsigned id,unsigned stock,unsigned modified,unsigned tag){
  if(!id||!stock||!modified||modified>64u*1024*1024||stock>64u*1024*1024)return false;
  std::lock_guard<std::mutex> guard(lock);
  for(auto& s:slots)if(s.id==id)return false;
  for(auto& s:slots)if(!s.id){s={id,stock,std::max(stock,modified+1),tag,nullptr};return true;}
  return false;
 }
 unsigned capacity(unsigned id,unsigned stock,unsigned tag){
  std::lock_guard<std::mutex> guard(lock);
  for(auto& s:slots)if(id&&s.id==id&&s.stock==stock&&s.tag==tag&&!s.buffer)return s.capacity;
  return 0;
 }
 bool record(unsigned id,void* buffer,unsigned capacity){
  std::lock_guard<std::mutex> guard(lock);
  for(auto& s:slots)if(id&&s.id==id&&!s.buffer&&buffer&&s.capacity==capacity){s.buffer=buffer;return true;}
  return false;
 }
 bool matches(unsigned id,void* buffer,unsigned capacity){
  std::lock_guard<std::mutex> guard(lock);
  for(auto& s:slots)if(id&&s.id==id&&buffer&&s.buffer==buffer&&s.capacity==capacity)return true;
  return false;
 }
 void end(unsigned id){std::lock_guard<std::mutex> guard(lock);for(auto& s:slots)if(id&&s.id==id)s={};}
};
}
