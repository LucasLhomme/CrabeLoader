# Presentation Layer (`src/presentation/`)

Rendering hooks, Dear ImGui overlay, draw-buffer primitives, texture caching, and input capture/remapping. Public headers mirror this layout under `include/presentation/`.

| Subdirectory | Responsibility |
| --- | --- |
| `render/` | DX11 `Present`/`ResizeBuffers` hook (`render_hook`), ImGui overlay (`overlay`), thread-safe 2D/3D draw buffer (`draw_buffer`), Lua ImGui bindings (`imgui_bindings`), and GPU texture cache (`texture_cache`). |
| `input/` | DirectInput hook (`dinput_hook`), keyboard/mouse/window input hook (`input_hook`), input remapping rules (`input_remap`) and Lua natives (`input_remap_natives`), gamepad state snapshot (`pad_state`), and header-only scroll wheel counter (`wheel_counter.hpp`). |

Notes:
- `input/input_remap_natives.cpp` has no matching header in `include/presentation/input/`.
- `include/presentation/input/wheel_counter.hpp` is header-only.
