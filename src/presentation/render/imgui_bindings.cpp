/*
** CrabeLoader
** File description:
** Registers the ImGui and Crabe.ImGui tables, every entry recording into the draw buffer.
** A widget result is whatever the render thread measured last frame, so a new widget reads false.
** Calls no ImGui function here -- the replay happens inside Present.
**
** Authors: @LucasLhomme
*/

#include "presentation/render/imgui_bindings.hpp"
#include "presentation/render/draw_buffer.hpp"
#include "infrastructure/scripting/lua_call.hpp"
#include "shared/logger.hpp"
#include "imgui/imgui.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace crabe::presentation {

namespace {

using crabe::presentation::DrawBuffer;
using crabe::presentation::DrawCommand;
using crabe::presentation::DrawOp;
using crabe::presentation::WidgetResult;

// Records `command` and reports what the render thread measured for it on the
// previous frame, leaving `out` untouched when the widget is new.
bool recordAndRead(DrawCommand command, WidgetResult& out)
{
    std::uint32_t id = DrawBuffer::get().record(std::move(command));
    return DrawBuffer::get().tryResult(id, out);
}

// Records a one-shot clickable widget and consumes its true flag on the first read.
bool recordAndConsumeFlag(DrawCommand command, WidgetResult& out)
{
    std::uint32_t id = DrawBuffer::get().record(std::move(command));
    return DrawBuffer::get().tryConsumeFlag(id, out);
}

// Records `command` without reading any state back.
void recordOnly(DrawCommand command)
{
    DrawBuffer::get().record(std::move(command));
}

// Reads argument `idx` as a string, or an empty string when absent.
std::string argText(void* L, int idx)
{
    const char* value = crabe::infrastructure::LuaCall::get().argToString(L, idx);
    return value ? std::string(value) : std::string();
}

// Reads argument `idx` as a packed 0xAABBGGRR colour, the layout ImGui uses.
std::uint32_t argColor(void* L, int idx)
{
    const double value = crabe::infrastructure::LuaCall::get().argToNumber(L, idx, 0.0);
    if (value <= 0.0)
        return 0;
    if (value >= 4294967295.0)
        return 0xFFFFFFFFu;
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(value));
}

// Reads argument `idx` as a float number, or returns fallback.
float argFloat(void* L, int idx, double fallback = 0.0)
{
    return static_cast<float>(crabe::infrastructure::LuaCall::get().argToNumber(L, idx, fallback));
}

// Reads argument `idx` as an int number, or returns fallback.
int argInt(void* L, int idx, double fallback = 0.0)
{
    return static_cast<int>(crabe::infrastructure::LuaCall::get().argToNumber(L, idx, fallback));
}

// Queues a zero-argument DrawOp with no return value.
template <DrawOp Op>
int __cdecl luaSimpleOp(void* L)
{
    (void)L;
    DrawCommand command;
    command.op = Op;
    recordOnly(std::move(command));
    return 0;
}

// Queues a single-text-argument DrawOp (`Text` / `TextDisabled`).
template <DrawOp Op>
int __cdecl luaTextOp(void* L)
{
    DrawCommand command;
    command.op = Op;
    command.text = argText(L, 1);
    recordOnly(std::move(command));
    return 0;
}

// Queues a tab bar or tab item scope and pushes its previous-frame open/selected state.
template <DrawOp Op, bool Fallback>
int __cdecl luaTabScopeOp(void* L)
{
    DrawCommand command;
    command.op = Op;
    command.label = argText(L, 1);
    command.i0 = argInt(L, 2, 0.0);
    crabe::infrastructure::LuaCall::get().pushBoolean(
        L, DrawBuffer::get().recordScope(std::move(command), Fallback));
    return 1;
}

// Queues a `(x, y [, cond])` window placement command (`SetNextWindowPos` / `SetNextWindowSize`).
template <DrawOp Op>
int __cdecl luaVec2CondOp(void* L)
{
    DrawCommand command;
    command.op = Op;
    command.f0 = argFloat(L, 1, 0.0);
    command.f1 = argFloat(L, 2, 0.0);
    command.i0 = argInt(L, 3, 0.0);
    recordOnly(std::move(command));
    return 0;
}

// Queues a float or integer slider and pushes its current value.
template <DrawOp Op, bool AsInt>
int __cdecl luaSliderOp(void* L)
{
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    const double value = lua.argToNumber(L, 2, 0.0);

    DrawCommand command;
    command.op = Op;
    command.label = argText(L, 1);
    if constexpr (AsInt)
        command.i0 = static_cast<int>(value);
    else
        command.f0 = static_cast<float>(value);
    command.f1 = argFloat(L, 3, 0.0);
    command.f2 = argFloat(L, 4, AsInt ? 100.0 : 1.0);

    WidgetResult result;
    result.number = value;
    recordAndRead(std::move(command), result);
    lua.pushNumber(L, result.number);
    return 1;
}

DrawCommand makeQuadShapeCmd(DrawOp op, void* L)
{
    DrawCommand command;
    command.op = op;
    command.f0 = argFloat(L, 1);
    command.f1 = argFloat(L, 2);
    command.f2 = argFloat(L, 3);
    command.f3 = argFloat(L, 4);
    command.c0 = argColor(L, 5);
    return command;
}

DrawCommand makeWorld3DCmd(DrawOp op, void* L)
{
    DrawCommand command;
    command.op = op;
    command.f0 = argFloat(L, 1);
    command.f1 = argFloat(L, 2);
    command.f2 = argFloat(L, 3);
    return command;
}

// Queues an ImGui window and pushes its visibility and close-button state.
int __cdecl luaBegin(void* L)
{
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    DrawCommand command;
    command.op = DrawOp::Begin;
    command.label = argText(L, 1);

    const int top = lua.getTop(L);
    if (top >= 3) {
        command.b0 = lua.argToBoolean(L, 2, true);
        command.i0 = argInt(L, 3, 0.0);
    } else if (top == 2) {
        if (lua.isNumber(L, 2))
            command.i0 = argInt(L, 2, 0.0);
        else
            command.b0 = lua.argToBoolean(L, 2, true);
    }

    WidgetResult result;
    result.flag = true;
    recordAndRead(std::move(command), result);
    lua.pushBoolean(L, result.flag);
    lua.pushBoolean(L, result.open);
    return 2;
}

// Queues colored text using RGBA float components.
int __cdecl luaTextColored(void* L)
{
    DrawCommand command;
    command.op = DrawOp::TextColored;
    command.f0 = argFloat(L, 1, 1.0);
    command.f1 = argFloat(L, 2, 1.0);
    command.f2 = argFloat(L, 3, 1.0);
    command.f3 = argFloat(L, 4, 1.0);
    command.text = argText(L, 5);
    recordOnly(std::move(command));
    return 0;
}

// Queues a selectable row and pushes whether it was clicked.
int __cdecl luaSelectable(void* L)
{
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    DrawCommand command;
    command.op = DrawOp::Selectable;
    command.label = argText(L, 1);
    command.b0 = lua.argToBoolean(L, 2, false);
    command.i0 = argInt(L, 3, 0.0);

    WidgetResult result;
    recordAndConsumeFlag(std::move(command), result);
    lua.pushBoolean(L, result.flag);
    return 1;
}

// Queues a scroll so that the previous row is brought into view.
int __cdecl luaSetScrollHereY(void* L)
{
    DrawCommand command;
    command.op = DrawOp::SetScrollHereY;
    command.f0 = argFloat(L, 1, 0.5);
    recordOnly(std::move(command));
    return 0;
}

// Queues a button and pushes whether it was clicked on the previous frame.
int __cdecl luaButton(void* L)
{
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    DrawCommand command;
    command.op = DrawOp::Button;
    command.label = argText(L, 1);
    command.f0 = argFloat(L, 2, 0.0);
    command.f1 = argFloat(L, 3, 0.0);

    WidgetResult result;
    recordAndConsumeFlag(std::move(command), result);
    lua.pushBoolean(L, result.flag);
    return 1;
}

// Queues a checkbox and pushes its state, defaulting to the supplied value.
int __cdecl luaCheckbox(void* L)
{
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    const bool value = lua.argToBoolean(L, 2, false);

    DrawCommand command;
    command.op = DrawOp::Checkbox;
    command.label = argText(L, 1);
    command.b0 = value;

    WidgetResult result;
    result.flag = value;
    recordAndRead(std::move(command), result);
    lua.pushBoolean(L, result.flag);
    return 1;
}

// Queues a text input and pushes its buffer plus a changed flag.
int __cdecl luaInputText(void* L)
{
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    const std::string value = argText(L, 2);

    auto maxLen = static_cast<std::size_t>(lua.argToNumber(L, 3, 256.0));
    if (maxLen < 1)
        maxLen = 256;
    else if (maxLen > 65536)
        maxLen = 65536;

    DrawCommand command;
    command.op = DrawOp::InputText;
    command.label = argText(L, 1);
    command.text = value;
    command.i0 = static_cast<int>(maxLen);

    WidgetResult result;
    result.text = value;
    recordAndRead(std::move(command), result);
    lua.pushString(L, result.text);
    lua.pushBoolean(L, result.flag);
    return 2;
}

// Queues placement of the next widget on the current line.
int __cdecl luaSameLine(void* L)
{
    DrawCommand command;
    command.op = DrawOp::SameLine;
    command.f0 = argFloat(L, 1, 0.0);
    command.f1 = argFloat(L, 2, -1.0);
    recordOnly(std::move(command));
    return 0;
}

// Queues a scrolling child region and pushes its visibility.
int __cdecl luaBeginChild(void* L)
{
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    DrawCommand command;
    command.op = DrawOp::BeginChild;
    command.label = argText(L, 1);
    command.f0 = argFloat(L, 2, 0.0);
    command.f1 = argFloat(L, 3, 0.0);
    command.b0 = lua.argToBoolean(L, 4, false);
    command.i0 = argInt(L, 5, 0.0);

    WidgetResult result;
    result.flag = true;
    recordAndRead(std::move(command), result);
    lua.pushBoolean(L, result.flag);
    return 1;
}

// Queues a click test against the previously queued widget.
int __cdecl luaIsItemClicked(void* L)
{
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    DrawCommand command;
    command.op = DrawOp::IsItemClicked;
    command.i0 = argInt(L, 1, 0.0);

    WidgetResult result;
    recordAndConsumeFlag(std::move(command), result);
    lua.pushBoolean(L, result.flag);
    return 1;
}

// Queues keyboard focus for the next widget, or `offset` widgets further on.
int __cdecl luaSetKeyboardFocusHere(void* L)
{
    DrawCommand command;
    command.op = DrawOp::SetKeyboardFocusHere;
    command.i0 = argInt(L, 1);
    recordOnly(std::move(command));
    return 0;
}

// DrawRect(x, y, w, h, color [, rounding [, thickness]]).
int __cdecl luaDrawRect(void* L)
{
    DrawCommand command = makeQuadShapeCmd(DrawOp::ShapeRect, L);
    command.f4 = argFloat(L, 6);
    command.i0 = argInt(L, 7);
    recordOnly(std::move(command));
    return 0;
}

// DrawGradient(x, y, w, h, colorA, colorB [, horizontal]).
int __cdecl luaDrawGradient(void* L)
{
    DrawCommand command = makeQuadShapeCmd(DrawOp::ShapeGradient, L);
    command.c1 = argColor(L, 6);
    command.b0 = crabe::infrastructure::LuaCall::get().argToBoolean(L, 7, false);
    recordOnly(std::move(command));
    return 0;
}

// DrawLine(x1, y1, x2, y2, color [, thickness]).
int __cdecl luaDrawLine(void* L)
{
    DrawCommand command = makeQuadShapeCmd(DrawOp::ShapeLine, L);
    command.f4 = argFloat(L, 6, 1.0);
    recordOnly(std::move(command));
    return 0;
}

// DrawCircle(x, y, radius, color [, thickness]): filled unless thickness > 0.
int __cdecl luaDrawCircle(void* L)
{
    DrawCommand command = makeWorld3DCmd(DrawOp::ShapeCircle, L);
    command.c0 = argColor(L, 4);
    command.f4 = argFloat(L, 5);
    recordOnly(std::move(command));
    return 0;
}

// DrawText(x, y, text, color [, size [, font [, align [, width [, shadow]]]]]).
int __cdecl luaDrawText(void* L)
{
    DrawCommand command;
    command.op = DrawOp::ShapeText;
    command.f0 = argFloat(L, 1);
    command.f1 = argFloat(L, 2);
    command.text = argText(L, 3);
    command.c0 = argColor(L, 4);
    command.f3 = argFloat(L, 5);
    command.i1 = argInt(L, 6);
    command.i0 = argInt(L, 7);
    command.f2 = argFloat(L, 8);
    command.c1 = argColor(L, 9);
    recordOnly(std::move(command));
    return 0;
}

// DrawImage(path, x, y, w, h [, tint]).
int __cdecl luaDrawImage(void* L)
{
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    DrawCommand command;
    command.op = DrawOp::ShapeImage;
    command.text = argText(L, 1);
    command.f0 = argFloat(L, 2);
    command.f1 = argFloat(L, 3);
    command.f2 = argFloat(L, 4);
    command.f3 = argFloat(L, 5);
    command.c0 = lua.getTop(L) >= 6 ? argColor(L, 6) : 0xFFFFFFFFu;
    recordOnly(std::move(command));
    return 0;
}

// DrawLine3D(x1, y1, z1, x2, y2, z2, color [, thickness [, playerId]]).
int __cdecl luaDrawLine3D(void* L)
{
    DrawCommand command = makeWorld3DCmd(DrawOp::ShapeLine3D, L);
    command.f3 = argFloat(L, 4);
    command.f4 = argFloat(L, 5);
    command.f5 = argFloat(L, 6);
    command.c0 = argColor(L, 7);
    command.f6 = argFloat(L, 8, 1.5);
    command.i0 = argInt(L, 9, 0.0);
    recordOnly(std::move(command));
    return 0;
}

// DrawMarker3D(x, y, z, label, color [, size [, font [, shadow [, playerId]]]]).
int __cdecl luaDrawMarker3D(void* L)
{
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    DrawCommand command = makeWorld3DCmd(DrawOp::ShapeMarker3D, L);
    command.text = argText(L, 4);
    command.c0 = argColor(L, 5);
    command.f3 = argFloat(L, 6, 16.0);
    command.i1 = argInt(L, 7, 1.0);
    command.c1 = lua.getTop(L) >= 8 ? argColor(L, 8) : 0xEE000000u;
    command.i0 = argInt(L, 9, 0.0);
    recordOnly(std::move(command));
    return 0;
}

// DrawSphere3D(cx, cy, cz, radius, color [, segments [, label [, thickness [, playerId]]]]).
int __cdecl luaDrawSphere3D(void* L)
{
    DrawCommand command = makeWorld3DCmd(DrawOp::ShapeSphere3D, L);
    command.f3 = argFloat(L, 4, 1.0);
    command.c0 = argColor(L, 5);
    command.i1 = argInt(L, 6, 16.0);
    command.text = argText(L, 7);
    command.f4 = argFloat(L, 8, 1.2);
    command.i0 = argInt(L, 9, 0.0);
    recordOnly(std::move(command));
    return 0;
}

// DrawBox3D(cx, cy, cz, hx, hy, hz, color [, label [, thickness [, playerId]]]).
int __cdecl luaDrawBox3D(void* L)
{
    DrawCommand command = makeWorld3DCmd(DrawOp::ShapeBox3D, L);
    command.f3 = argFloat(L, 4);
    command.f4 = argFloat(L, 5);
    command.f5 = argFloat(L, 6);
    command.c0 = argColor(L, 7);
    command.text = argText(L, 8);
    command.f6 = argFloat(L, 9, 1.2);
    command.i0 = argInt(L, 10, 0.0);
    recordOnly(std::move(command));
    return 0;
}

// Pushes the width and height the render thread saw last frame (0, 0 before it ran).
int __cdecl luaGetDisplaySize(void* L)
{
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    float width = 0.0f;
    float height = 0.0f;
    DrawBuffer::get().displaySize(width, height);
    lua.pushNumber(L, width);
    lua.pushNumber(L, height);
    return 2;
}

}

// Registers all ImGui bindings to global ImGui and Crabe.ImGui tables.
void ImGuiBindings::registerBindings(void* L)
{
    if (!L)
        return;
    crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
    lua.runSnippet(L, "ImGui = ImGui or {}; Crabe = Crabe or {}; Crabe.ImGui = ImGui;");

    struct Entry {
        const char* name;
        crabe::infrastructure::LuaCall::t_lua_cfunction fn;
    };

    static constexpr Entry kEntries[] = {
        { "Begin", &luaBegin },
        { "End", &luaSimpleOp<DrawOp::End> },
        { "Text", &luaTextOp<DrawOp::Text> },
        { "TextColored", &luaTextColored },
        { "TextDisabled", &luaTextOp<DrawOp::TextDisabled> },
        { "Button", &luaButton },
        { "Selectable", &luaSelectable },
        { "SetScrollHereY", &luaSetScrollHereY },
        { "Checkbox", &luaCheckbox },
        { "SliderFloat", &luaSliderOp<DrawOp::SliderFloat, false> },
        { "SliderInt", &luaSliderOp<DrawOp::SliderInt, true> },
        { "InputText", &luaInputText },
        { "SameLine", &luaSameLine },
        { "Separator", &luaSimpleOp<DrawOp::Separator> },
        { "Spacing", &luaSimpleOp<DrawOp::Spacing> },
        { "BeginChild", &luaBeginChild },
        { "EndChild", &luaSimpleOp<DrawOp::EndChild> },
        { "BeginTabBar", &luaTabScopeOp<DrawOp::BeginTabBar, true> },
        { "EndTabBar", &luaSimpleOp<DrawOp::EndTabBar> },
        { "BeginTabItem", &luaTabScopeOp<DrawOp::BeginTabItem, false> },
        { "EndTabItem", &luaSimpleOp<DrawOp::EndTabItem> },
        { "SetNextWindowPos", &luaVec2CondOp<DrawOp::SetNextWindowPos> },
        { "SetNextWindowSize", &luaVec2CondOp<DrawOp::SetNextWindowSize> },
        { "IsItemClicked", &luaIsItemClicked },
        { "SetKeyboardFocusHere", &luaSetKeyboardFocusHere },
        { "DrawRect", &luaDrawRect },
        { "DrawGradient", &luaDrawGradient },
        { "DrawLine", &luaDrawLine },
        { "DrawCircle", &luaDrawCircle },
        { "DrawText", &luaDrawText },
        { "DrawImage", &luaDrawImage },
        { "DrawLine3D", &luaDrawLine3D },
        { "DrawMarker3D", &luaDrawMarker3D },
        { "DrawSphere3D", &luaDrawSphere3D },
        { "DrawBox3D", &luaDrawBox3D },
        { "GetDisplaySize", &luaGetDisplaySize }
    };

    for (const auto& entry : kEntries) {
        if (!lua.registerNativeFunction(L, "ImGui", entry.name, entry.fn)) {
            crabe::shared::Logger::getInstance().error("ImGuiBindings: failed to register ImGui.{}", entry.name);
        }
    }
    lua.runSnippet(L, "Crabe.ImGui = ImGui;");
}

} // namespace crabe::presentation

