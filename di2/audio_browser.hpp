#pragma once
#include <filesystem>
#include <string>
#include <vector>
namespace di2audio {
struct Bank {std::string name;int streamRefs{},sampleRefs{},streams{};unsigned streamMemory{},sampleMemory{};};
struct Project {std::string name;int events{};};
struct Sample {int index{};std::string name;unsigned milliseconds{};};
struct Snapshot {std::vector<Bank> banks;std::vector<Project> projects;std::vector<Sample> samples;std::string status;std::string previewFile;};
class Backend {
public:
 bool bind();
 bool refresh(void* eventSystem);
 bool openBank(void* eventSystem,const std::filesystem::path& path);
 bool play(void* eventSystem,int index,float volume);
 void stop();
 void close();
 void abandon(); // system already destroyed: never dereference old handles
 const Snapshot& snapshot()const{return data;}
private:
 Snapshot data;void* system{},*bank{},*channel{};
};
void tick(); // called only on the existing game/Lua thread
void observeFile(const std::filesystem::path& path);
void draw(); // queues commands, never calls FMOD from the renderer
}
