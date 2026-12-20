#pragma once
namespace crabe::presentation::d3d9 {
using Log = void (*)(const char*, ...);
using Draw = void (*)();
// Call outside DllMain after d3d9.dll is loaded. Rendering invokes Draw on the game render thread.
bool initialize(Log logger, Draw draw);
// Shut down only after rendering has stopped; never call from DllMain.
void shutdown();
bool visible();
bool mouseInteractive();
bool gameInputCaptured();
}
