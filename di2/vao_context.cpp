#include "vao_context.hpp"
#include "engine/di2/addresses.hpp"
#include "hook_runtime.hpp"
#include <windows.h>
#include <intrin.h>
#include <atomic>
#include <cstring>
#include "vao/requests.hpp"
crabe::vao::Requests requests85;
thread_local unsigned di2VaoRequest=0;
namespace {
using Word=std::uintptr_t;
using InitA=unsigned char(__thiscall*)(void*,Word,const char*,Word,Word,Word);
using InitB=unsigned char(__thiscall*)(void*,Word,Word,Word,Word);
using Header=void(__thiscall*)(void*,void*,Word);
using Lookup=int(__thiscall*)(void*,const char*);
Lookup lookup=nullptr;
InitA initA=nullptr; InitB initB=nullptr; Header header=nullptr;
Di2ModLog logger=nullptr; std::atomic<unsigned> initACount{},initBCount{},headers{},lookups{};
unsigned rva(void* p){return unsigned(reinterpret_cast<Word>(p)-reinterpret_cast<Word>(GetModuleHandleW(nullptr)));}
bool copyName(const char* p,char* out) noexcept {
 __try {if(!p)return false;for(unsigned i=0;i<512;++i){char c=p[i];if(!c){out[i]=0;return true;}if(static_cast<unsigned char>(c)<32)return false;out[i]=c;}}__except(EXCEPTION_EXECUTE_HANDLER){}return false;
}
// DI2 Win32 only. The stack job is live until the synchronous submitter returns.
// No native pointers are retained after that return. No payload bytes are read.
struct Pending { void* job; unsigned id; };
SRWLOCK pendingLock=SRWLOCK_INIT;
Pending pending[128]{};
unsigned requestFor(void* job) {
 unsigned id=0;
 AcquireSRWLockShared(&pendingLock);
 for(auto& p:pending)if(p.job==job){id=p.id;break;}
 ReleaseSRWLockShared(&pendingLock);
 return id;
}
struct Link {
 Pending* slot=nullptr;
 Link()=default;
 Link(void* job,unsigned id){attach(job,id);}
 void attach(void* job,unsigned id) {
  if(slot||!job||!id)return;
  AcquireSRWLockExclusive(&pendingLock);
  for(auto& p:pending)if(!p.job){p={job,id};slot=&p;break;}
  ReleaseSRWLockExclusive(&pendingLock);
 }
 ~Link(){
  if(slot){AcquireSRWLockExclusive(&pendingLock);*slot={};ReleaseSRWLockExclusive(&pendingLock);}
 }
};
Word readWord(void* p,unsigned off=0) noexcept {
 if(!p)return 0;
 __try{return *reinterpret_cast<const Word*>(static_cast<const unsigned char*>(p)+off);}
 __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
void* ptr(void* p,unsigned off){return reinterpret_cast<void*>(readWord(p,off));}
bool relevant(const char* name){
 const char* dot=strrchr(name,'.');
 return dot&&(!_stricmp(dot,".lua")||!_stricmp(dot,".dnax")||!_stricmp(dot,".dct"));
}
bool archivePath(const char* name){
 return !_strnicmp(name,"assets/",7)&&_strnicmp(name+7,"textures/",9);
}
// Match only allocations originating in the DI2 member reader. The table
// contains metadata only. Never dereference a returned or released buffer.
struct Owner {
 void* buffer;
 unsigned request, bytes, tag, site, thread;
};
struct Bucket {
 SRWLOCK lock;
 Owner items[8];
};
std::atomic<bool> ownershipEnabled{false};
Bucket owners[1024]{};
std::atomic<unsigned> activeOwners{},ownerDrops{},ownerReuse{},releaseLogs{};
Bucket& bucketFor(void* p){
 auto n=reinterpret_cast<Word>(p);
 return owners[((n>>4)^(n>>14)^(n>>24))&1023];
}
void rememberOwner(void* p,Word bytes,Word tag,unsigned site){
 if(!ownershipEnabled||!p||!di2VaoRequest||(site!=0x1f410 && site!=0x1f2e7))return;
 auto& b=bucketFor(p);
 AcquireSRWLockExclusive(&b.lock);
 Owner* target=nullptr;
 for(auto& x:b.items){
  if(x.buffer==p){target=&x;break;}
  if(!x.buffer&&!target)target=&x;
 }
 if(target){
  if(target->buffer)++ownerReuse;else ++activeOwners;
  *target={p,di2VaoRequest,unsigned(bytes),unsigned(tag),site,GetCurrentThreadId()};
 }else ++ownerDrops;
 ReleaseSRWLockExclusive(&b.lock);
}
Owner takeOwner(void* p){
 Owner result{};
 if(!p||!activeOwners.load(std::memory_order_relaxed))return result;
 auto& b=bucketFor(p);
 AcquireSRWLockExclusive(&b.lock);
 for(auto& x:b.items)if(x.buffer==p){
  result=x;x={};--activeOwners;break;
 }
 ReleaseSRWLockExclusive(&b.lock);
 return result;
}
using ReleaseWrapper=Word(__cdecl*)(void*);
using PoolRelease=Word(__thiscall*)(void*,void*,Word);
ReleaseWrapper consumerFree=nullptr,ioFree=nullptr;
PoolRelease poolFree=nullptr;
struct Outcome {void* buffer;void* pool;Word mode,result;unsigned calls;};
thread_local Outcome* releaseScope=nullptr;
Word __fastcall observePool(void* pool,void*,void* buffer,Word mode){
 auto result=poolFree(pool,buffer,mode);
 if(releaseScope&&releaseScope->buffer==buffer){
  ++releaseScope->calls;
  if(result==1||releaseScope->result!=1){
   releaseScope->pool=pool;releaseScope->mode=mode;releaseScope->result=result;
  }
 }
 return result;
}
Word releaseThrough(ReleaseWrapper fn,void* buffer,unsigned caller,const char* via){
 auto before=GetLastError();
 auto owner=takeOwner(buffer);
 if(!owner.buffer){SetLastError(before);return fn(buffer);}
 Outcome outcome{buffer};
 auto previous=releaseScope;
 releaseScope=&outcome;
 SetLastError(before);
 auto result=fn(buffer);
 auto error=GetLastError();
 releaseScope=previous;
 if(releaseLogs.fetch_add(1)<20000)
  logger("VAO OWNER release req=%u buffer=%p bytes=%u tag=%u allocSite=%08X allocTid=%u tid=%lu via=%s caller=%08X pool=%p mode=%u calls=%u result=%u drops=%u reuse=%u",
   owner.request,buffer,owner.bytes,owner.tag,owner.site,owner.thread,GetCurrentThreadId(),via,caller,
   outcome.pool,unsigned(outcome.mode),outcome.calls,unsigned(outcome.result),ownerDrops.load(),ownerReuse.load());
 SetLastError(error);
 return result;
}
Word __cdecl observeConsumerFree(void* p){return releaseThrough(consumerFree,p,rva(_ReturnAddress()),"A0E0");}
Word __cdecl observeIoFree(void* p){return releaseThrough(ioFree,p,rva(_ReturnAddress()),"A060");}

struct Allocation {void* result; Word bytes,tag,caller;};
struct Window {Allocation records[64]{};unsigned count=0;};
thread_local Window* window=nullptr;
using Allocate=void*(__cdecl*)(Word,Word,Word,Word);
Allocate allocateFn=nullptr;
void* __cdecl observeAllocation(Word bytes,Word b,Word c,Word tag){
 // Grow only the original worker allocation. The ZIP reader still sees the stock length.
 unsigned capacity=0;
 if(window && ownershipEnabled && di2VaoRequest && rva(_ReturnAddress())==0x1f410)
  capacity=requests85.capacity(di2VaoRequest,unsigned(bytes),unsigned(tag));
 auto out=allocateFn(capacity?capacity:bytes,b,c,tag);
 if(capacity && out){
  bytes=capacity;
  requests85.record(di2VaoRequest,out,capacity);
 }else if(capacity)out=allocateFn(bytes,b,c,tag);
 // Metadata locks are bounded and never held across native allocator calls.
 if(window&&out){
  auto& item=window->records[window->count++%64];
  auto error=GetLastError();
  item={out,bytes,tag,rva(_ReturnAddress())};
  rememberOwner(out,bytes,tag,unsigned(item.caller));
  SetLastError(error);
 }
 return out;
}
using Submit=Word(__cdecl*)(void*);
using Execute=Word(__thiscall*)(void*);
Submit submitFn=nullptr;
Execute executeFn=nullptr,resetFn=nullptr,destroyFn=nullptr;
std::atomic<unsigned> jobs{},workers{},allocEvents{},resets{},destructs{};
Word __cdecl observeSubmit(void* job){
 char name[512]{};
 if(!di2VaoRequest || rva(_ReturnAddress())!=0x1e1b4 ||
    !copyName(static_cast<const char*>(ptr(job,0x1c)),name)||!relevant(name))return submitFn(job);
 Link activeJob(job,di2VaoRequest);
 bool trace=jobs.fetch_add(1)<16000;
 if(trace)logger("VAO FLOW submit tid=%lu req=%u job=%p path='%s' sizeptr=%p linked=%d",GetCurrentThreadId(),di2VaoRequest,job,name,ptr(job,0x20),int(activeJob.slot!=nullptr));
 auto result=submitFn(job);
 const DWORD error=GetLastError();
 if(trace)logger("VAO FLOW complete tid=%lu req=%u job=%p buffer=%p size=%u",GetCurrentThreadId(),di2VaoRequest,job,ptr(job,0x38),unsigned(readWord(ptr(job,0x20))));
 SetLastError(error);
 return result;
}
struct WorkerScope {
 unsigned previous=di2VaoRequest;
 Window* saved=window;
 WorkerScope(unsigned id,Window* current){di2VaoRequest=id;window=current;}
 ~WorkerScope(){di2VaoRequest=previous;window=saved;}
};
Word __fastcall observeExecute(void* job,void*){
 auto id=requestFor(job);
 if(!id){WorkerScope scope(0,nullptr);return executeFn(job);}
 Window current{};
 WorkerScope scope(id,&current);
 bool trace=workers.fetch_add(1)<16000;
 if(trace)logger("VAO FLOW worker tid=%lu req=%u job=%p sizeptr=%p",GetCurrentThreadId(),id,job,ptr(job,0x20));
 auto result=executeFn(job);
 const DWORD error=GetLastError();
 window=nullptr;
 auto buffer=ptr(job,0x38);
 if(trace)logger("VAO FLOW done tid=%lu req=%u job=%p buffer=%p size=%u allocations=%u",GetCurrentThreadId(),id,job,buffer,unsigned(readWord(ptr(job,0x20))),current.count);
 for(unsigned i=0;i<current.count && i<64;++i){
  const auto& a=current.records[(current.count-1-i)%64];
  if(a.result==buffer){
   if(allocEvents.fetch_add(1)<16000)logger("VAO FLOW allocation tid=%lu req=%u buffer=%p bytes=%u tag=%u caller=%08X",GetCurrentThreadId(),id,buffer,unsigned(a.bytes),unsigned(a.tag),unsigned(a.caller));
   break;
  }
 }
 SetLastError(error);
 return result;
}
Word __fastcall observeReset(void* obj,void*){
 if(readWord(obj,0x40)&&resets.fetch_add(1)<32768)logger("VAO LIFE reset tid=%lu object=%p caller=%08X",GetCurrentThreadId(),obj,rva(_ReturnAddress()));
 return resetFn(obj);
}
Word __fastcall observeDestroy(void* obj,void*){
 if(destructs.fetch_add(1)<32768)logger("VAO LIFE destroy tid=%lu object=%p caller=%08X",GetCurrentThreadId(),obj,rva(_ReturnAddress()));
 return destroyFn(obj);
}

using Seven=Word(__cdecl*)(Word,Word,Word,Word,Word,Word,Word);
Seven queueFn=nullptr,readFn=nullptr;
Submit ioFn=nullptr;
thread_local Link* ioLink=nullptr;
std::atomic<unsigned> ioQueueCount{},ioCount{},readCount{};
struct ReadScope {
 Link link;
 Link* previous=ioLink;
 ReadScope(){ioLink=&link;}
 ~ReadScope(){ioLink=previous;}
};
Word __cdecl observeRead(Word a,Word b,Word c,Word d,Word e,Word f,Word h){
 ReadScope scope;
 const auto result=readFn(a,b,c,d,e,f,h);
 const auto err=GetLastError();
 if(scope.link.slot&&readCount.fetch_add(1)<16000)
  logger("VAO FLOW readEnd tid=%lu req=%u buffer=%p sizeptr=%p size=%u",GetCurrentThreadId(),di2VaoRequest,reinterpret_cast<void*>(result),reinterpret_cast<void*>(b),unsigned(readWord(reinterpret_cast<void*>(b))));
 SetLastError(err);
 return result;
}
Word __cdecl observeQueue(Word a,Word b,Word c,Word d,Word e,Word f,Word h){
 char name[512]{};
 if(ioLink&&di2VaoRequest&&rva(_ReturnAddress())==0x1a02a&&copyName(reinterpret_cast<const char*>(a),name)&&relevant(name)){
  ioLink->attach(reinterpret_cast<void*>(c),di2VaoRequest);
  if(ioQueueCount.fetch_add(1)<16000)logger("VAO FLOW queue tid=%lu req=%u event=%p out=%p path='%s'",GetCurrentThreadId(),di2VaoRequest,reinterpret_cast<void*>(c),reinterpret_cast<void*>(b),name);
 }
 return queueFn(a,b,c,d,e,f,h);
}
Word __cdecl observeIO(void* work){
 auto event=ptr(work,0x18);
 auto out=ptr(work,0x14);
 auto id=requestFor(event);
 if(!id){WorkerScope inactive(0,nullptr);return ioFn(work);}
 Window current{};
 WorkerScope scope(id,&current);
 bool trace=ioCount.fetch_add(1)<16000;
 if(trace)logger("VAO FLOW ioStart tid=%lu req=%u event=%p out=%p",GetCurrentThreadId(),id,event,out);
 auto result=ioFn(work);
 DWORD error=GetLastError();
 window=nullptr;
 auto buffer=ptr(out,0);
 if(trace)logger("VAO FLOW ioEnd tid=%lu req=%u event=%p buffer=%p size=%u error=%u allocations=%u",GetCurrentThreadId(),id,event,buffer,unsigned(readWord(event,0x14)),unsigned(readWord(event,0x10)),current.count);
 for(unsigned i=0;i<current.count&&i<64;++i){
  auto& a=current.records[(current.count-1-i)%64];
  if(buffer==a.result){
   if(allocEvents.fetch_add(1)<16000)logger("VAO FLOW ioAlloc tid=%lu req=%u buffer=%p bytes=%u tag=%u caller=%08X",GetCurrentThreadId(),id,buffer,unsigned(a.bytes),unsigned(a.tag),unsigned(a.caller));
   break;
  }
 }
 SetLastError(error);
 return result;
}

unsigned char __fastcall onA(void* self,void*,Word a,const char* path,Word c,Word d,Word e){
 auto caller=rva(_ReturnAddress());char name[512]{};bool valid=copyName(path,name);
 auto result=initA(self,a,path,c,d,e);
 if(valid&&archivePath(name)&&initACount.fetch_add(1)<8192)logger("VAO CONTEXT initA tid=%lu req=%u object=%p caller=%08X name='%s' arg0=%08X ok=%u",GetCurrentThreadId(),di2VaoRequest,self,caller,valid?name:"unreadable",unsigned(a),unsigned(result));
 return result;
}
unsigned char __fastcall onB(void* self,void*,Word a,Word b,Word c,Word d){
 auto caller=rva(_ReturnAddress());char name[512]{};bool valid=copyName(reinterpret_cast<const char*>(a),name);
 auto result=initB(self,a,b,c,d);
 if(valid&&archivePath(name)&&initBCount.fetch_add(1)<8192)logger("VAO CONTEXT initB tid=%lu req=%u object=%p caller=%08X candidate='%s' arg0=%08X ok=%u",GetCurrentThreadId(),di2VaoRequest,self,caller,valid?name:"unreadable",unsigned(a),unsigned(result));
 return result;
}
void __fastcall onHeader(void* self,void*,void* entry,Word mode){
 if(di2VaoRequest&&headers.fetch_add(1)<24000)logger("VAO CONTEXT header tid=%lu req=%u object=%p entry=%p mode=%08X caller=%08X",GetCurrentThreadId(),di2VaoRequest,self,entry,unsigned(mode),rva(_ReturnAddress()));
 header(self,entry,mode);
}
int __fastcall onLookup(void* self,void*,const char* member){
 auto caller=rva(_ReturnAddress());char name[512]{};bool valid=copyName(member,name);
 auto result=lookup(self,member);
 if(valid&&relevant(name)&&lookups.fetch_add(1)<60000)logger("VAO CONTEXT lookup tid=%lu req=%u object=%p member='%s' index=%d caller=%08X",GetCurrentThreadId(),di2VaoRequest,self,valid?name:"unreadable",result,caller);
 return result;
}
template<size_t N> void install(unsigned char* base,unsigned offset,const unsigned char(&bytes)[N],void* detour,void** original){
 auto target=base+offset; const unsigned char sehTail[]={0x64,0xa1,0,0,0,0,0x50,0x64,0x89,0x25,0,0,0,0}; if(std::memcmp(target,bytes,N)!=0 || (N==9 && std::memcmp(target+13,sehTail,sizeof(sehTail))!=0)){logger("VAO CONTEXT fingerprint refused RVA=%08X",offset);return;}
 auto status=MH_CreateHook(target,detour,original);if(status==MH_OK){status=MH_EnableHook(target);if(status!=MH_OK)MH_RemoveHook(target);}
 logger("VAO CONTEXT hook RVA=%08X status=%d",offset,int(status));
}
}
void installDi2VaoContext(const std::filesystem::path& game,Di2ModLog log){
 if(!std::filesystem::exists(game/"crabe_probe_vao.txt")||!std::filesystem::exists(game/"crabe_probe_vao_context.txt"))return;
 logger=log;auto base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
 if(nt->FileHeader.TimeDateStamp!=0x58544921||nt->OptionalHeader.SizeOfImage!=0x184d000)return;
 MH_STATUS status;if(!initializeHookRuntime(status))return;
 using namespace crabe::engine::di2;
 install(base,archiveInitA,archiveInitABytes,reinterpret_cast<void*>(onA),reinterpret_cast<void**>(&initA));
 install(base,archiveInitB,archiveInitBBytes,reinterpret_cast<void*>(onB),reinterpret_cast<void**>(&initB));
 install(base,memberLookup,memberLookupBytes,reinterpret_cast<void*>(onLookup),reinterpret_cast<void**>(&lookup));
 install(base,localHeader,localHeaderBytes,reinterpret_cast<void*>(onHeader),reinterpret_cast<void**>(&header));

 constexpr unsigned char submitBytes[]={0x56,0xe8,0xca,0xed,0xff,0xff,0x8b,0x74,0x24,0x08};
 constexpr unsigned char execBytes[]={0x56,0x8b,0xf1,0x80,0x7e,0x18,0,0x74,0x1f,0x8b,0x4e,0x20};
 constexpr unsigned char resetBytes[]={0x53,0x56,0x8b,0xf1,0x33,0xdb,0x39,0x5e,0x40,0x74,0x79};
 constexpr unsigned char destroyBytes[]={0x6a,0xff,0x68};
 constexpr unsigned char destroyTail[]={0x64,0xa1,0,0,0,0,0x50,0x64,0x89,0x25,0,0,0,0};
 install(base,0x1df40,submitBytes,reinterpret_cast<void*>(observeSubmit),reinterpret_cast<void**>(&submitFn));
 install(base,0x1e0c0,execBytes,reinterpret_cast<void*>(observeExecute),reinterpret_cast<void**>(&executeFn));

 constexpr unsigned char allocBytes72[]={0x8b,0x44,0x24,0x0c,0x8b,0x4c,0x24,0x04,0x85,0xc0};
 constexpr unsigned char readBytes[]={0x64,0xa1,0,0,0,0,0x6a,0xff};
 constexpr unsigned char enqueueBytes[]={0xa1};
 constexpr unsigned char queueTail[]={0x83,0xec,0x10,0x85,0xc0,0x74,0x0a};
 constexpr unsigned char ioBytes[]={0x83,0xec,0x10,0x8b,0x44,0x24,0x14,0x83,0x78,0x1c,0x00};
 install(base,0xa0a0,allocBytes72,reinterpret_cast<void*>(observeAllocation),reinterpret_cast<void**>(&allocateFn));
 install(base,0x1f340,ioBytes,reinterpret_cast<void*>(observeIO),reinterpret_cast<void**>(&ioFn));
 if(readWord(base,0x1f861)==reinterpret_cast<Word>(base)+0x15905a4 && !memcmp(base+0x1f865,queueTail,sizeof queueTail))
  install(base,0x1f860,enqueueBytes,reinterpret_cast<void*>(observeQueue),reinterpret_cast<void**>(&queueFn));
 constexpr unsigned char readTail[]={0x50,0x64,0x89,0x25,0,0,0,0,0x83,0xec,0x24};
 if(base[0x19fc8]==0x68 && readWord(base,0x19fc9)==reinterpret_cast<Word>(base)+0x10c1308 && !memcmp(base+0x19fcd,readTail,sizeof readTail))
  install(base,0x19fc0,readBytes,reinterpret_cast<void*>(observeRead),reinterpret_cast<void**>(&readFn));
 else logger("VAO FLOW read relocation refused");
 install(base,0x519b0,resetBytes,reinterpret_cast<void*>(observeReset),reinterpret_cast<void**>(&resetFn));
 if(!memcmp(base+0x51a47,destroyTail,sizeof destroyTail))
  install(base,0x51a40,destroyBytes,reinterpret_cast<void*>(observeDestroy),reinterpret_cast<void**>(&destroyFn));

 // Phase 8.1 opt-in. Both wrappers and the inner allocator return unchanged.
 if(!std::filesystem::exists(game/"crabe_probe_vao_ownership.txt"))return;
 constexpr unsigned char consumerBytes[]={0x8b,0x44,0x24,0x04,0x6a,0x03,0x50,0x6a,0,0xe8,0x32,0xfc,0xff,0xff,0x8b,0xc8,0xe8,0x1b,0xbf,0xff,0xff};
 constexpr unsigned char ioFreeBytes[]={0x8b,0x44,0x24,0x04,0x6a,0x03,0x50,0xe8,0xb4,0xfc,0xff,0xff,0x8b,0xc8,0xe8,0x0d,0xbf,0xff,0xff};
 constexpr unsigned char poolStart[]={0x6a,0xff,0x68};
 constexpr unsigned char poolTail[]={0x64,0xa1,0,0,0,0,0x50,0x64,0x89,0x25,0,0,0,0,0x51,0x53};
 if(readWord(base,0x5ae3)!=reinterpret_cast<Word>(base)+0x1139c18 ||
    memcmp(base+0x5ae7,poolTail,sizeof poolTail)){
  logger("VAO OWNER pool fingerprint refused");return;
 }
 install(base,0x5ae0,poolStart,reinterpret_cast<void*>(observePool),reinterpret_cast<void**>(&poolFree));
 install(base,0xa0e0,consumerBytes,reinterpret_cast<void*>(observeConsumerFree),reinterpret_cast<void**>(&consumerFree));
 install(base,0xa060,ioFreeBytes,reinterpret_cast<void*>(observeIoFree),reinterpret_cast<void**>(&ioFree));
 ownershipEnabled=poolFree&&consumerFree&&ioFree;
}

bool verified84(void* p,unsigned id,unsigned bytes,unsigned tag){
 auto& b=bucketFor(p);
 AcquireSRWLockShared(&b.lock);
 bool ok=false;
 for(auto& x:b.items)if(x.buffer==p && x.request==id && x.bytes==bytes && x.tag==tag && x.site==0x1f410)ok=true;
 ReleaseSRWLockShared(&b.lock);
 return ok;
}
