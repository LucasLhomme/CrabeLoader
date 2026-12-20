#include "mod_catalog.hpp"
#include <fstream>
#include <cstdio>
#include <cstdarg>
#include <windows.h>
static void logger(const char* format,...){va_list args;va_start(args,format);vprintf(format,args);va_end(args);puts("");}
static void write(const std::filesystem::path& dir,const std::string& json){std::filesystem::create_directories(dir);std::ofstream(dir/"mod.json")<<json;std::ofstream(dir/"main.lua")<<"return 'test'";}
int main(int argc,char** argv){
 if(argc!=2)return 1;
 auto root=std::filesystem::path(argv[1])/std::to_string(GetCurrentProcessId());
 std::filesystem::create_directories(root);
 write(root/"z",R"({"id":"a","name":"A","games":["di2"],"entry":"main.lua","audioAliases":[{"name":"TRN_Clu.fev","profile":"TRN_Sam.fev"}],"luaPatches":[{"file":"characters/a.lua","matchConstants":["ActorList"],"targets":["gamedb/core/avengers_actors.lua"]}]})");
 write(root/"a",R"({"id":"b","name":"B","games":["di2"],"entry":"main.lua","dependencies":["a"]})");
 write(root/"disabled",R"({"id":"off","name":"Off","games":["di2"],"entry":"main.lua","enabled":false})");
 write(root/"other",R"({"id":"di3","name":"DI3","games":["di3"],"entry":"main.lua"})");
 write(root/"escape",R"({"id":"escape","name":"Escape","games":["di2"],"entry":"../z/main.lua"})");
 write(root/"bad","{");
 write(root/"patch-escape",R"({"id":"patch.escape","name":"Patch escape","games":["di2"],"entry":"main.lua","luaPatches":[{"file":"../z/main.lua","matchConstants":["ActorList"]}]})");
 write(root/"cycle1",R"({"id":"c1","name":"C1","games":["di2"],"entry":"main.lua","loadAfter":["c2"]})");
 write(root/"cycle2",R"({"id":"c2","name":"C2","games":["di2"],"entry":"main.lua","loadAfter":["c1"]})");
 std::filesystem::create_directories(root/"z/characters");
 std::ofstream(root/"z/characters/b.lua")<<"return 'B'";
 std::ofstream(root/"z/characters/a.lua")<<"return 'A'";
 std::ofstream(root/"z/characters/ignored.txt")<<"not Lua";
 write(root/"audio-escape",R"({"id":"bad.audio","name":"Invalid audio","games":["di2"],"entry":"main.lua","audioAliases":[{"name":"../clu.fev","profile":"trn_sam.fev"}]})");
 write(root/"audio-format",R"({"id":"bad.format","name":"Invalid audio format","games":["di2"],"entry":"main.lua","audioAliases":[{"name":"clu.fev","profile":"samflynn.fsb"}]})");
 auto mods=discoverDi2Mods(root,logger);
 if(mods.size()!=2 || mods[0].id!="a" || mods[1].id!="b")return 2;
 if(mods[0].characters.size()!=2 || mods[0].characters[0].source!="return 'A'" || mods[0].characters[1].source!="return 'B'")return 5;
 if(mods[0].audioAliases.size()!=1 || mods[0].audioAliases[0].name!="trn_clu.fev" || mods[0].audioAliases[0].profile!="trn_sam.fev")return 7;
 if(mods[0].patches.size()!=1 || mods[0].patches[0].owner!="a" || mods[0].patches[0].source!="return 'A'" || mods[0].patches[0].constants[0]!="ActorList")return 6;
 write(root/"z",R"({"id":"a","name":"A","games":["di2"],"entry":"main.lua","enabled":false})");
 if(!discoverDi2Mods(root,logger).empty())return 3;
 write(root/"z",R"({"id":"a","name":"A","games":["di2"],"entry":"main.lua"})");
 write(root/"duplicate",R"({"id":"a","name":"Dup","games":["di2"],"entry":"main.lua"})");
 if(!discoverDi2Mods(root,logger).empty())return 4;
 puts("Mod discovery PASS: deterministic dependency order, disable, game filter, malformed manifest, path escape, cycles, missing dependency and duplicate IDs");return 0;
}
