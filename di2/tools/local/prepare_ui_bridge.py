from pathlib import Path
import pefile
root=Path(__file__).resolve().parent
repo=Path(r'G:\GitHub\CrabeLoader')
base=Path(r'F:\Games\Disney Infinity - Gold Collection')
di2=pefile.PE(str(base/'Disney Infinity 2.0/DisneyInfinity2.exe')).get_memory_mapped_image()
di3=pefile.PE(str(base/'Disney Infinity 3.0/DisneyInfinity3.exe')).get_memory_mapped_image()
if di2[0x69b40:0x69b40+16]!=di3[0xf0d800:0xf0d800+16]:raise SystemExit('Selected lua_pushlstring entry differs from known 3.0 body')
for rel in ['include/presentation/draw_buffer.hpp','include/presentation/imgui_bindings.hpp','src/presentation/draw_buffer.cpp']:
 dest=root/'upstream'/rel;dest.parent.mkdir(parents=True,exist_ok=True);dest.write_bytes((repo/rel).read_bytes())
text=(repo/'src/presentation/imgui_bindings.cpp').read_text()
text=text.replace('#include "infrastructure/lua_call.hpp"','#include "di2_lua_bridge.hpp"').replace('#include "shared/logger.hpp"','')
text=text.replace('crabe::shared::Logger::getInstance().error("ImGuiBindings: failed to register ImGui.{}", entry.name);','lua.reportBindingError(entry.name);')
dest=root/'upstream/src/presentation/imgui_bindings.cpp';dest.parent.mkdir(parents=True,exist_ok=True);dest.write_text(text)
print('Prepared existing CrabeLoader draw buffer and ImGui bindings; attribution retained')
