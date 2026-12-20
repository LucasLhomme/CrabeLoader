#include "di2_lua_bridge.hpp"
#include "presentation/imgui_bindings.hpp"
#include "presentation/draw_buffer.hpp"
#include "ui_runtime.h"
#include <imgui.h>
#include <cstdio>
#include <cstdarg>
#include <thread>
extern "C" {
void* luaL_newstate();void luaL_openlibs(void*);void lua_close(void*);
int lua_gettop(void*);void lua_settop(void*,int);const char* lua_tolstring(void*,int,size_t*);
int lua_isnumber(void*,int);double lua_tonumber(void*,int);int lua_toboolean(void*,int);
void lua_pushnumber(void*,double);void lua_pushboolean(void*,int);void lua_pushlstring(void*,const char*,size_t);
void lua_pushcclosure(void*,int(__cdecl*)(void*),int);void lua_getfield(void*,int,const char*);void lua_rawset(void*,int);
int luaL_loadbuffer(void*,const char*,size_t,const char*);int lua_pcall(void*,int,int,int);
}
static void logger(const char* format,...){va_list args;va_start(args,format);vprintf(format,args);va_end(args);puts("");}
static void render() {
    auto context=ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize=ImVec2(800,600);io.DeltaTime=1.0f/60;
    unsigned char* pixels;int width,height;io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
    ImGui::NewFrame();crabe::presentation::DrawBuffer::get().replay();ImGui::Render();ImGui::DestroyContext(context);
}
int main() {
    using crabe::infrastructure::LuaCall;
    auto& lua=LuaCall::get();lua.api={lua_gettop,lua_settop,lua_tolstring,lua_isnumber,lua_tonumber,lua_toboolean,lua_pushnumber,lua_pushboolean,lua_pushlstring,lua_pushcclosure,lua_getfield,lua_rawset,luaL_loadbuffer,lua_pcall,logger};
    auto L=luaL_newstate();luaL_openlibs(L);
    crabe::presentation::ImGuiBindings::registerBindings(L);
    if(!lua.runSnippet(L,uiRuntime))return 1;
    if(!lua.runSnippet(L,"assert(Crabe.ImGui==ImGui); assert(type(ImGui.InputText)=='function'); Crabe.Mod.register({name='test',onDraw=function() if ImGui.Begin('Lua test') then ImGui.Text('Cross-thread recording'); assert(ImGui.Button('Test')==false); assert(ImGui.SliderFloat('Value',2,0,10)==2) end ImGui.End() end})"))return 2;
    auto& buffer=crabe::presentation::DrawBuffer::get();
    buffer.beginFrame();if(!lua.runSnippet(L,"assert(Crabe._di2Draw()=='')"))return 3;buffer.endFrame();
    std::thread thread(render);thread.join();
    buffer.beginFrame();
    if(lua.runSnippet(L,"ImGui.Begin('Interrupted window'); ImGui.BeginChild('child'); error('intentional mid-draw error')"))return 4;
    buffer.endFrame();std::thread recovery(render);recovery.join();
    if(lua_gettop(L)!=0)return 5;
    lua_close(L);puts("Lua UI bridge PASS: native registration, lifecycle, widget values, cross-thread replay, interrupted scopes and stack restoration");return 0;
}
