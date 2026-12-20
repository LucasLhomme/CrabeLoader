#include "audio_browser.hpp"
#include "audio_profiles.hpp"
#include <windows.h>
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <mutex>
#include <deque>
#include <fstream>
#include <set>
#include <algorithm>
namespace di2audio {namespace {
enum class Action {Refresh,Open,Play,Stop,Export};
struct Command {Action action;std::string path;int index{};float volume{0.5f};};
std::mutex mutex;std::deque<Command> commands;Snapshot visible;Backend backend;
std::set<std::string> observedFiles;
void* lastSystem=nullptr;ULONGLONG stopAt=0;bool busy=false;
std::filesystem::path gameRoot(){wchar_t path[MAX_PATH]{};GetModuleFileNameW(nullptr,path,MAX_PATH);return std::filesystem::path(path).parent_path();}
// Keep SEH in this trivial function, separate from objects requiring unwinding.
void* eventSystem(){
 __try {
  auto base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
  auto pe=reinterpret_cast<IMAGE_NT_HEADERS*>(base+dos->e_lfanew);
  if(pe->FileHeader.TimeDateStamp!=0x58544921||pe->OptionalHeader.SizeOfImage!=0x184d000)return nullptr;
  auto manager=base+(0x1ab6528-0x400000);
  if(!manager[0])return nullptr;
  return *reinterpret_cast<void**>(manager+0x20);
 }__except(EXCEPTION_EXECUTE_HANDLER){return nullptr;}
}
void enqueue(Command c){std::lock_guard guard(mutex);if(commands.size()<8)commands.push_back(std::move(c));}
std::vector<std::filesystem::path> backingFiles(const std::string& name){
 std::vector<std::filesystem::path> result;std::set<std::filesystem::path> unique;
 auto file=std::filesystem::path(name).filename();if(file.empty())return result;
 auto stem=file.stem().string();if(file.extension().empty())stem=file.string();
 std::vector<std::string> names={file.string(),stem+".fsb",stem+"_str.fsb",stem+"_tb.fsb",stem+"_ps.fsb",stem+"_se.fsb"};
 auto sound=gameRoot()/L"assets"/L"sound";
 for(auto& leaf:names)for(auto& dir:{sound,sound/L"dialog"/L"enu"}){auto p=dir/leaf;std::error_code ec;if(std::filesystem::is_regular_file(p,ec)&&unique.insert(p).second)result.push_back(p);}
 return result;
}
void exportSnapshot(const Snapshot& data){
 nlohmann::json j;j["scope"]="FMOD snapshot, plus separately opened preview sample list; not an ETW file-open log";
 for(auto& p:data.projects)j["projects"].push_back({{"name",p.name},{"eventCount",p.events}});
 for(auto& b:data.banks)j["bankReferences"].push_back({{"name",b.name},{"streamRefs",b.streamRefs},{"sampleRefs",b.sampleRefs},{"streams",b.streams},{"sampleMemory",b.sampleMemory},{"streamMemory",b.streamMemory}});
 j["previewFile"]=data.previewFile;
 {std::lock_guard guard(mutex);j["observedSoundFilesThisSession"]=observedFiles;}
 for(auto& s:data.samples)j["previewSamples"].push_back({{"index",s.index},{"name",s.name},{"milliseconds",s.milliseconds}});
 auto path=gameRoot()/L"audio-browser-snapshot.json";std::ofstream f(path);if(!f)throw std::runtime_error("Cannot write audio-browser-snapshot.json");f<<j.dump(2);if(!f)throw std::runtime_error("Snapshot write failed");
}
}
void observeFile(const std::filesystem::path& path){
 auto ext=path.extension().string();std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
 if(ext!=".fsb"&&ext!=".fev"&&ext!=".dlg"&&ext!=".name")return;
 std::error_code ec;auto absolute=std::filesystem::absolute(path,ec);if(ec)return;
 std::lock_guard guard(mutex);if(observedFiles.size()<4096)observedFiles.insert(absolute.string());
}
void tick(){
 static thread_local bool inTick=false;if(inTick)return;inTick=true;
 struct Reset{bool& flag;~Reset(){flag=false;}}reset{inTick};
 auto sys=eventSystem();if(sys!=lastSystem){backend.abandon();lastSystem=sys;stopAt=0;std::lock_guard guard(mutex);commands.clear();visible=backend.snapshot();busy=false;}
 if(stopAt&&GetTickCount64()>=stopAt){backend.stop();stopAt=0;}
 Command command;{std::lock_guard guard(mutex);if(commands.empty())return;command=std::move(commands.front());commands.pop_front();busy=true;}
 try {
  if(!sys){Snapshot next;next.status="Game audio system is unavailable. Enter a Toy Box, then Refresh.";std::lock_guard guard(mutex);visible=std::move(next);busy=false;return;}
  switch(command.action){
   case Action::Refresh:backend.refresh(sys);stopAt=0;break;
   case Action::Open:backend.openBank(sys,command.path);stopAt=0;break;
   case Action::Play:if(backend.play(sys,command.index,command.volume))stopAt=GetTickCount64()+15000;break;
   case Action::Stop:backend.stop();stopAt=0;break;
   case Action::Export:exportSnapshot(backend.snapshot());break;
  }
  std::lock_guard guard(mutex);visible=backend.snapshot();if(command.action==Action::Export)visible.status="Saved audio-browser-snapshot.json in the game folder.";busy=false;
 }catch(const std::exception& e){std::lock_guard guard(mutex);visible.status=e.what();busy=false;}
}
void draw(){
 drawDi2AudioProfiles();
 Snapshot data;bool waiting;std::vector<std::string> seen;{std::lock_guard guard(mutex);data=visible;waiting=busy||!commands.empty();seen.assign(observedFiles.begin(),observedFiles.end());}
 static int selectedBank=-1,selectedFile=0,selectedSample=-1;static float volume=.5f;static char filter[128]{};static std::string previousFile;
 if(ImGui::Button("Refresh loaded audio")){selectedBank=selectedSample=-1;enqueue({Action::Refresh});}ImGui::SameLine();
 if(ImGui::Button("Stop preview"))enqueue({Action::Stop});ImGui::SameLine();if(ImGui::Button("Export snapshot"))enqueue({Action::Export});
 ImGui::TextWrapped("%s",data.status.empty()?"Enter a Toy Box and refresh. Playback never starts automatically.":data.status.c_str());
 if(waiting)ImGui::TextUnformatted("Waiting for the gameplay script thread...");
 if(ImGui::TreeNode("Loaded FMOD projects")){for(auto& p:data.projects)ImGui::BulletText("%s (%d events)",p.name.c_str(),p.events);ImGui::TreePop();}
 ImGui::TextWrapped("Bank references are reported by FMOD. A reference can exist without resident sample data. Backing files below are resolved on disk for separate preview; English dialogue is searched in dialog/enu.");
 ImGui::InputText("Filter banks / samples",filter,sizeof(filter));
 auto matches=[&](const std::string& text){auto a=text,b=std::string(filter);std::transform(a.begin(),a.end(),a.begin(),[](unsigned char c){return char(std::tolower(c));});std::transform(b.begin(),b.end(),b.begin(),[](unsigned char c){return char(std::tolower(c));});return a.find(b)!=std::string::npos;};
 if(ImGui::TreeNode("Sound files opened this session")){
  ImGui::TextWrapped("Successful file opens observed by the VFS hook, including external dialogue banks. This is history, not proof of current residency. Select an FSB to preview it.");
  ImGui::BeginChild("ObservedAudioFiles",ImVec2(0,130),true);
  for(auto& path:seen){if(!matches(path))continue;bool fsb=std::filesystem::path(path).extension()==".fsb";if(ImGui::Selectable(path.c_str(),path==data.previewFile)&&fsb)enqueue({Action::Open,path});}
  ImGui::EndChild();ImGui::TreePop();
 }
 ImGui::BeginChild("AudioBanks",ImVec2(0,125),true);
 for(int i=0;i<int(data.banks.size());++i){auto& b=data.banks[i];if(!matches(b.name))continue;ImGui::PushID(i);if(ImGui::Selectable(b.name.c_str(),selectedBank==i)){selectedBank=i;selectedFile=0;}ImGui::SameLine();ImGui::TextDisabled("refs %d/%d, memory %u/%u",b.streamRefs,b.sampleRefs,b.streamMemory,b.sampleMemory);ImGui::PopID();}ImGui::EndChild();
 if(selectedBank>=0&&selectedBank<int(data.banks.size())){
  auto files=backingFiles(data.banks[selectedBank].name);if(files.empty())ImGui::TextWrapped("No backing FSB found in assets/sound or dialog/enu for this bank name. It may use another language, memory, VFS or a different alias.");
  for(int i=0;i<int(files.size());++i){ImGui::PushID(10000+i);ImGui::RadioButton(files[i].string().c_str(),&selectedFile,i);ImGui::PopID();}
  if(!files.empty()){selectedFile=std::clamp(selectedFile,0,int(files.size())-1);if(ImGui::Button("Open selected file for preview"))enqueue({Action::Open,files[selectedFile].string()});}
 }
 if(previousFile!=data.previewFile){previousFile=data.previewFile;selectedSample=-1;}
 ImGui::Separator();ImGui::TextWrapped("Preview: %s",data.previewFile.empty()?"none":data.previewFile.c_str());
 ImGui::SliderFloat("Preview volume",&volume,0.f,1.f,"%.2f");
 if(ImGui::Button("Play selected sample")&&selectedSample>=0&&selectedSample<int(data.samples.size()))enqueue({Action::Play,{},data.samples[selectedSample].index,volume});
 ImGui::SameLine();ImGui::TextDisabled("2D preview; stops after 15 seconds");
 ImGui::BeginChild("AudioSamples",ImVec2(0,160),true);
 for(int i=0;i<int(data.samples.size());++i){auto& s=data.samples[i];if(!matches(s.name))continue;ImGui::PushID(i);std::string label="#"+std::to_string(s.index+1)+"  "+s.name+"  ("+std::to_string(s.milliseconds)+" ms)";if(ImGui::Selectable(label.c_str(),selectedSample==i))selectedSample=i;ImGui::PopID();}ImGui::EndChild();
 ImGui::TextWrapped("Sample preview bypasses subtitles, event cooldowns and actor conditions. Only this browser's preview is stopped; world audio is left playing. Refresh after changing characters or worlds.");
}
}
