#pragma once
#include <array>
#include <atomic>
#include <cstring>
#include <cstdint>
// Gamepads are never passed to this policy. Latch held menu buttons/keys until
// release so closing the overlay while clicking does not fire an attack.
class Di2CapturePolicy {
 std::array<std::atomic<bool>,256> keys{};
 std::array<std::atomic<bool>,8> buttons{};
public:
 void state(bool mouse,bool captured,void* data,unsigned size){
  if(!data)return;auto bytes=static_cast<unsigned char*>(data);
  if(mouse){if(size!=16&&size!=20)return;for(unsigned i=0;i<size-12;++i){bool down=(bytes[12+i]&0x80)!=0;if(captured){buttons[i]=down;bytes[12+i]=0;}else if(buttons[i]){if(!down)buttons[i]=false;else bytes[12+i]=0;}}if(captured)std::memset(bytes,0,size);}
  else if(size==256){for(unsigned i=0;i<256;++i){bool down=(bytes[i]&0x80)!=0;if(captured){keys[i]=down;bytes[i]=0;}else if(keys[i]){if(!down)keys[i]=false;else bytes[i]=0;}}}
 }
 void buffered(bool mouse,bool captured,void* data,unsigned stride,unsigned* count){
  if(!data||!count||stride<8)return;auto bytes=static_cast<unsigned char*>(data);unsigned kept=0;
  for(unsigned i=0;i<*count;++i){auto event=bytes+size_t(i)*stride;uint32_t offset,value;std::memcpy(&offset,event,4);std::memcpy(&value,event+4,4);bool down=(value&0x80)!=0;bool drop=captured;
   if(mouse){if(offset>=12&&offset<20){auto& latch=buttons[offset-12];if(captured)latch=down;else if(latch){drop=true;if(!down)latch=false;}}}
   else if(offset<256){auto& latch=keys[offset];if(captured)latch=down;else if(latch){drop=true;if(!down)latch=false;}}
   if(!drop){if(kept!=i)std::memmove(bytes+size_t(kept)*stride,event,stride);++kept;}
  }*count=kept;
 }
};
