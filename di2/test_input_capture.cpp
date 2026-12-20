#include "input_capture_policy.hpp"
#include <cassert>
#include <array>
#include <cstdio>
struct Event{uint32_t offset,value,time,sequence;uintptr_t app;};
int main(){
 Di2CapturePolicy policy;
 std::array<unsigned char,20> mouse{};mouse[0]=15;mouse[4]=30;mouse[8]=1;mouse[12]=0x80;
 policy.state(true,true,mouse.data(),20);for(auto x:mouse)assert(x==0);
 mouse[0]=4;mouse[12]=0x80;policy.state(true,false,mouse.data(),20);assert(mouse[0]==4&&mouse[12]==0); // held click doesn't attack after closure
 mouse[12]=0;policy.state(true,false,mouse.data(),20);mouse[12]=0x80;policy.state(true,false,mouse.data(),20);assert(mouse[12]==0x80);
 std::array<unsigned char,256> keyboard{};keyboard[17]=0x80;policy.state(false,true,keyboard.data(),256);assert(keyboard[17]==0);
 keyboard[17]=0x80;policy.state(false,false,keyboard.data(),256);assert(keyboard[17]==0);
 keyboard[17]=0;policy.state(false,false,keyboard.data(),256);keyboard[17]=0x80;policy.state(false,false,keyboard.data(),256);assert(keyboard[17]==0x80);
 Event events[]={{12,0x80,0,0,0},{0,10,0,0,0}};unsigned count=2;policy.buffered(true,true,events,sizeof(Event),&count);assert(count==0);
 Event held[]={{12,0x80,0,0,0},{0,8,0,0,0}};count=2;policy.buffered(true,false,held,sizeof(Event),&count);assert(count==1&&held[0].offset==0);
 Event released[]={{12,0,0,0,0},{12,0x80,0,0,0}};count=2;policy.buffered(true,false,released,sizeof(Event),&count);assert(count==1&&released[0].value==0x80);
 count=1;policy.buffered(true,true,nullptr,sizeof(Event),&count);assert(count==1);
 std::array<unsigned char,80> other{};other.fill(123);policy.state(true,true,other.data(),80);for(auto x:other)assert(x==123);
 puts("PASS: captured mouse axes/buttons, keyboard, buffered events, release latches and unsupported layouts.");
}
