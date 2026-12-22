# 2D & 3D Drawing Primitives & Dear ImGui Overlays

A comprehensive developer guide to rendering custom in-game 2D HUD elements, zero-lag 3D world-space wireframes, debug overlays, and interactive menus in **Disney Infinity 3.0** using **CrabeLoader's DrawBuffer** and **Dear ImGui** (`onDraw` & `Crabe.ImGui`).

---

## 1. Overview & Architecture

Calling Direct3D 11 draw functions directly from Lua is illegal and leads to immediate thread races or engine crashes:
* The game's script engine runs on the **main game thread**.
* Direct3D 11 rendering occurs on the **render thread**.

### The Decoupled DrawBuffer Solution:
CrabeLoader implements a thread-safe, double-buffered command queue (`crabe::presentation::DrawBuffer`):
1. During the frame, Lua scripts record drawing instructions (`DrawOp`) into an isolated thread-local buffer via `onDraw`.
2. When the render thread executes the hooked `IDXGISwapChain::Present`, the buffer is swapped and replayed with 100% thread safety at full framerate.

```mermaid
flowchart LR
    subgraph SCRIPT["Script Thread (Lua)"]
        MOD["mod.onDraw()"]
        CMD["DrawOp Queue<br/>(Text, Rect, Slider, Button)"]
    end

    subgraph BUFFER["CrabeLoader DrawBuffer"]
        SWAP["Atomic Buffer Swap<br/>(std::mutex / double-buffering)"]
    end

    subgraph RENDER["Render Thread (DirectX 11)"]
        HOOK["hkPresent Hook"]
        IMGUI["Dear ImGui Render Pipeline"]
        D3D["DirectX 11 Framebuffer"]
    end

    MOD --> CMD --> SWAP
    HOOK --> SWAP --> IMGUI --> D3D
```

---

## 2. Rendering Custom ImGui Windows (`onDraw`)

Mods create UI windows by registering an `onDraw` callback inside `Crabe.Mod.register`.

### 2.1. Basic Window Example:
```lua
Crabe = Crabe or {}

local showWindow = true
local playerSpeed = 1.0
local unkillable = false

Crabe.Mod.register({
    name = "MyCustomHudMod",

    onDraw = function()
        if not showWindow then return end

        local ImGui = Crabe.ImGui
        if not ImGui then return end

        -- Set initial window size and position
        ImGui.SetNextWindowSize(300, 220, "FirstUseEver")

        if ImGui.Begin("Hero Controller & HUD", true) then
            ImGui.TextColored(0.2, 0.8, 1.0, 1.0, "★ Hero Control Panel")
            ImGui.Separator()

            -- Toggle Checkbox
            local clicked, newValue = ImGui.Checkbox("Cannot be defeated", unkillable)
            if clicked then
                unkillable = newValue
                Game.SetActorState(Game.GetAvatarHandle(), "Unkillable", unkillable)
            end

            -- Slider
            local changed, newSpeed = ImGui.SliderFloat("Move Speed", playerSpeed, 0.5, 3.0)
            if changed then
                playerSpeed = newSpeed
                Game.SetActorSpeedScale(Game.GetAvatarHandle(), playerSpeed)
            end

            -- Action Button
            if ImGui.Button("Add 1,000 Sparks") then
                Game.AddToInventory("Items.money", 1000)
            end

            ImGui.End()
        end
    end
})
```

---

## 3. Supported ImGui Widgets (`Crabe.ImGui`)

| Function | Parameters | Description |
| :--- | :--- | :--- |
| `Begin(title, closable)` | `title` (str), `open` (bool) | Starts a new draggable window. |
| `End()` | None | Closes the current window scope. |
| `Text(text)` | `text` (str) | Renders standard text. |
| `TextColored(r, g, b, a, text)`| `r, g, b, a` (0.0-1.0), `text` | Renders colored text. |
| `Button(label)` | `label` (str) | Renders a clickable button. Returns `bool clicked`. |
| `Checkbox(label, state)` | `label` (str), `state` (bool) | Checkbox toggle. Returns `bool clicked, bool newState`. |
| `SliderFloat(label, val, min, max)`| `label`, `val`, `min`, `max` | Floating-point slider. Returns `bool changed, float newVal`. |
| `SliderInt(label, val, min, max)` | `label`, `val`, `min`, `max` | Integer slider. Returns `bool changed, int newVal`. |
| `InputText(label, text, maxLen)` | `label`, `text`, `maxLen` | Interactive text field. Returns `bool changed, str newText`. |
| `SameLine()` | None | Keeps the next widget on the same horizontal line. |
| `Separator()` | None | Horizontal divider rule. |

---

## 4. 2D Drawing Primitives (`ImGui.Draw*`)

CrabeLoader also exposes 2D shape drawing primitives directly on `ImGui` / `Crabe.ImGui` (`DrawRect`, `DrawGradient`, `DrawLine`, `DrawCircle`, `DrawText`, `DrawImage`, and `GetDisplaySize`):

```lua
-- Draws a custom stamina or health bar on screen
Crabe.Mod.register({
    name = "HealthBarMod",
    onDraw = function()
        local ImGui = Crabe.ImGui
        if not ImGui then return end

        local x, y, w, h = 50, 50, 200, 20
        local healthPct = 0.75 -- 75% health

        -- Background (Dark Grey, ABGR packed color)
        ImGui.DrawRect(x, y, x + w, y + h, 0x80202020, 0, 1)

        -- Health Fill (Green)
        ImGui.DrawRect(x, y, x + w * healthPct, y + h, 0xFF00FF00, 0, 1)

        -- Text Label
        ImGui.DrawText(x + 10, y + 2, "HP: 75 / 100", 0xFFFFFFFF)
    end
})
```

### 4.1. Present-Time 3D World-Space Primitives (`ImGui.Draw*3D`)

Projecting 3D coordinates on the Lua script thread introduces a 1-frame camera lag while the camera rotates rapidly. To eliminate that lag, `DrawBuffer` records 3D world-space primitives (`DrawLine3D`, `DrawMarker3D`, `DrawSphere3D`, `DrawBox3D`) and projects/clips them against the live camera `ViewProj` matrix directly inside `DrawBuffer::replay()` during `IDXGISwapChain::Present`:

| Function | Parameters | Description |
| :--- | :--- | :--- |
| `DrawLine3D` | `(x1, y1, z1, x2, y2, z2, color [, thickness [, playerId]])` | Near-plane clipped 3D line segment. |
| `DrawMarker3D` | `(x, y, z, label, color [, size [, font [, shadow [, playerId]]]])` | 3D world anchor marker with screen-space text label. |
| `DrawSphere3D` | `(cx, cy, cz, radius, color [, segments [, label [, thickness [, playerId]]]])` | 3-axis 3D wireframe sphere with optional center label. |
| `DrawBox3D` | `(cx, cy, cz, hx, hy, hz, color [, label [, thickness [, playerId]]])` | Axis-aligned 3D wireframe bounding box (`hx, hy, hz` half-extents). |

---

## 5. The Built-in ImGui Developer Overlay (`Insert`)

CrabeLoader includes a pre-built interactive overlay:
* Press **`Insert`** (or configured toggle key in `crabe.toml`) anywhere in game to open the **CrabeLoader Control Panel**.
* **Live Console**: Inspect stdout, script errors, and warnings in real-time.
* **Mod Manager**: View all loaded mods, their execution times, and quarantine status.
* **Memory & VFS Inspector**: Inspect active VFS texture intercepts and memory usage.
