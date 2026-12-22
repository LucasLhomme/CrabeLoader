/*
** CrabeLoader
** File description:
** Records a frame of mod ImGui calls on the script thread and replays it on the render thread.
** A scope is closed only if its Begin was accepted, which is why needsEnd is tracked per command.
** Registers no Lua binding; that is src/presentation/render/imgui_bindings.cpp.
**
** Authors: @LucasLhomme
*/

#include "presentation/render/draw_buffer.hpp"
#include "imgui/imgui.h"
#include "shared/text_utils.hpp"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <unordered_set>
#include <utility>

namespace crabe::presentation {

namespace {

    enum class ScopeKind : std::uint8_t {
        Window,
        Child,
        TabBar,
        TabItem,
    };

    struct Scope {
        ScopeKind kind = ScopeKind::Window;
        bool needsEnd = false;
    };

    bool opensScope(DrawOp op)
    {
        switch (op) {
            case DrawOp::Begin:
            case DrawOp::End:
            case DrawOp::BeginChild:
            case DrawOp::EndChild:
            case DrawOp::BeginTabBar:
            case DrawOp::EndTabBar:
            case DrawOp::BeginTabItem:
            case DrawOp::EndTabItem:
                return true;
            default:
                return false;
        }
    }

    void closeScope(const Scope& scope)
    {
        if (!scope.needsEnd)
            return;

        switch (scope.kind) {
            case ScopeKind::Window:  ImGui::End(); break;
            case ScopeKind::Child:   ImGui::EndChild(); break;
            case ScopeKind::TabBar:  ImGui::EndTabBar(); break;
            case ScopeKind::TabItem: ImGui::EndTabItem(); break;
        }
    }

    ImFont* fontFor(int index)
    {
        ImFontAtlas* atlas = ImGui::GetIO().Fonts;
        if (index > 0 && index < atlas->Fonts.Size)
            return atlas->Fonts[index];
        return atlas->Fonts.Size > 0 ? atlas->Fonts[0] : ImGui::GetFont();
    }

    void popCodepoint(std::string& text)
    {
        while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80)
            text.pop_back();
        if (!text.empty())
            text.pop_back();
    }

    // Text in the box that starts at (f0, f1) and is f2 wide, aligned left (0),
    // centred (1) or right (2). Text wider than the box is cut with "...", and
    // a non-zero c1 draws a one-pixel drop shadow in that colour first.
    void drawShapeText(const DrawCommand& command)
    {
        ImFont* font = fontFor(command.i1);
        const float size = command.f3 > 0.0f ? command.f3 : font->FontSize;
        const float boxWidth = command.f2;

        std::string text = command.text;
        float width = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x;
        if (boxWidth > 0.0f && width > boxWidth) {
            const float ellipsis = font->CalcTextSizeA(size, FLT_MAX, 0.0f, "...").x;
            while (!text.empty() && width + ellipsis > boxWidth) {
                popCodepoint(text);
                width = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x;
            }
            text += "...";
            width += ellipsis;
        }

        float x = command.f0;
        if (boxWidth > 0.0f && command.i0 == 1)
            x += (boxWidth - width) * 0.5f;
        else if (boxWidth > 0.0f && command.i0 == 2)
            x += boxWidth - width;
        const ImVec2 position(std::floor(x), std::floor(command.f1));

        ImDrawList* list = ImGui::GetBackgroundDrawList();
        if (command.c1 != 0)
            list->AddText(font, size, ImVec2(position.x + 1.0f, position.y + 1.0f), command.c1, text.c_str());
        list->AddText(font, size, position, command.c0, text.c_str());
    }

    void drawShapeRect(const DrawCommand& command)
    {
        const ImVec2 from(command.f0, command.f1);
        const ImVec2 to(command.f0 + command.f2, command.f1 + command.f3);
        ImDrawList* list = ImGui::GetBackgroundDrawList();

        if (command.i0 > 0)
            list->AddRect(from, to, command.c0, command.f4, 0, static_cast<float>(command.i0));
        else
            list->AddRectFilled(from, to, command.c0, command.f4);
    }

    // c0 is the top (or left, when b0 is set) colour and c1 the opposite edge.
    void drawShapeGradient(const DrawCommand& command)
    {
        const ImVec2 from(command.f0, command.f1);
        const ImVec2 to(command.f0 + command.f2, command.f1 + command.f3);
        const ImU32 topRight = command.b0 ? command.c1 : command.c0;
        const ImU32 bottomLeft = command.b0 ? command.c0 : command.c1;
        ImGui::GetBackgroundDrawList()->AddRectFilledMultiColor(from, to, command.c0, topRight,
                                                                command.c1, bottomLeft);
    }

    void drawShapeCircle(const DrawCommand& command)
    {
        const ImVec2 centre(command.f0, command.f1);
        ImDrawList* list = ImGui::GetBackgroundDrawList();

        if (command.f4 > 0.0f)
            list->AddCircle(centre, command.f2, command.c0, 0, command.f4);
        else
            list->AddCircleFilled(centre, command.f2, command.c0);
    }

    std::atomic<ImageResolver> g_imageResolver{ nullptr };
    std::atomic<ViewProjResolver> g_viewProjResolver{ nullptr };
    std::atomic<WorldLineSink> g_worldLineSink{ nullptr };

    constexpr float kNearClipW = 0.05f;
    constexpr float kPi = 3.14159265358979323846f;

    struct ClipVec4 {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float w = 0.0f;
    };

    // Per-frame cache so all 3D primitives inside one Present call share the exact
    // same ViewProjection matrix for each playerId without re-reading engine memory.
    struct FrameViewProjCache {
        bool valid = false;
        int playerId = -1;
        float displayW = 0.0f;
        float displayH = 0.0f;
        float aspectX = 1.0f;
        bool linesInWorldPass = false;
        ViewProjMatrix matrix{};

        const ViewProjMatrix* get(int requestedPlayerId)
        {
            if (valid && playerId == requestedPlayerId)
                return &matrix;
            const ViewProjResolver resolver = g_viewProjResolver.load(std::memory_order_acquire);
            if (!resolver)
                return nullptr;
            ViewProjMatrix fetched{};
            if (!resolver(requestedPlayerId, fetched))
                return nullptr;
            for (const float v : fetched) {
                if (!std::isfinite(v))
                    return nullptr;
            }
            valid = true;
            playerId = requestedPlayerId;
            matrix = fetched;
            return &matrix;
        }
    };

    // Matches Camera::ToScreen (RVA 0x14B02A0): m_worldToScreen omits viewport.aspectX (h / w).
    ClipVec4 transformToClip(const ViewProjMatrix& m, float x, float y, float z, float aspectX) noexcept
    {
        return ClipVec4{
            (x * m[0] + y * m[4] + z * m[8] + m[12]) * aspectX,
            x * m[1] + y * m[5] + z * m[9] + m[13],
            x * m[2] + y * m[6] + z * m[10] + m[14],
            x * m[3] + y * m[7] + z * m[11] + m[15],
        };
    }

    ImVec2 clipToScreen(const ClipVec4& c, float displayW, float displayH) noexcept
    {
        const float invW = 1.0f / c.w;
        const float ndcX = c.x * invW;
        const float ndcY = c.y * invW;
        return ImVec2((ndcX * 0.5f + 0.5f) * displayW, (0.5f - ndcY * 0.5f) * displayH);
    }

    bool projectPoint3D(const ViewProjMatrix& m, float x, float y, float z,
                        float displayW, float displayH, float aspectX, ImVec2& out) noexcept
    {
        const ClipVec4 c = transformToClip(m, x, y, z, aspectX);
        if (c.w <= kNearClipW)
            return false;
        if (c.z < 0.0f || c.z > c.w || c.x < -c.w || c.x > c.w || c.y < -c.w || c.y > c.w)
            return false;
        out = clipToScreen(c, displayW, displayH);
        return std::isfinite(out.x) && std::isfinite(out.y);
    }

    bool projectClippedSegment3D(const ViewProjMatrix& m,
                                 float x1, float y1, float z1,
                                 float x2, float y2, float z2,
                                 float displayW, float displayH, float aspectX,
                                 ImVec2& outA, ImVec2& outB) noexcept
    {
        ClipVec4 ca = transformToClip(m, x1, y1, z1, aspectX);
        ClipVec4 cb = transformToClip(m, x2, y2, z2, aspectX);

        const float da = ca.w - kNearClipW;
        const float db = cb.w - kNearClipW;
        if (da < 0.0f && db < 0.0f)
            return false;

        const auto lerpClip = [](const ClipVec4& u, const ClipVec4& v, float t) noexcept -> ClipVec4 {
            return ClipVec4{
                u.x + (v.x - u.x) * t,
                u.y + (v.y - u.y) * t,
                u.z + (v.z - u.z) * t,
                u.w + (v.w - u.w) * t,
            };
        };

        if (da < 0.0f) {
            const float denom = da - db;
            if (std::fabs(denom) < 1e-6f)
                return false;
            ca = lerpClip(ca, cb, da / denom);
        } else if (db < 0.0f) {
            const float denom = db - da;
            if (std::fabs(denom) < 1e-6f)
                return false;
            cb = lerpClip(cb, ca, db / denom);
        }

        if (ca.w <= 1e-4f || cb.w <= 1e-4f)
            return false;

        outA = clipToScreen(ca, displayW, displayH);
        outB = clipToScreen(cb, displayW, displayH);

        // Coarse off-frustum reject so geometry far outside the screen adds no draw calls.
        const float minX = std::min(outA.x, outB.x);
        const float maxX = std::max(outA.x, outB.x);
        const float minY = std::min(outA.y, outB.y);
        const float maxY = std::max(outA.y, outB.y);
        if (maxX < -displayW * 0.5f || minX > displayW * 1.5f
            || maxY < -displayH * 0.5f || minY > displayH * 1.5f)
            return false;

        return std::isfinite(outA.x) && std::isfinite(outA.y)
            && std::isfinite(outB.x) && std::isfinite(outB.y);
    }

    void drawMarkerScreen(const ImVec2& pos, const std::string& label,
                          ImU32 color, ImU32 shadowColor, float size, int fontIndex)
    {
        ImDrawList* list = ImGui::GetBackgroundDrawList();
        list->AddCircle(pos, 4.0f, color, 12, 1.5f);
        if (label.empty())
            return;

        ImFont* font = fontFor(fontIndex);
        const float fontSize = size > 0.0f ? size : 16.0f;
        const ImVec2 textSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label.c_str());
        const ImVec2 textPos(std::floor(pos.x + 8.0f), std::floor(pos.y - textSize.y * 0.5f));

        // Subtle dark pill behind the label keeps text legible on both bright snow and dark maps.
        list->AddRectFilled(
            ImVec2(textPos.x - 4.0f, textPos.y - 2.0f),
            ImVec2(textPos.x + textSize.x + 4.0f, textPos.y + textSize.y + 2.0f),
            IM_COL32(10, 12, 16, 175), 3.0f);
        if (shadowColor != 0)
            list->AddText(font, fontSize, ImVec2(textPos.x + 1.0f, textPos.y + 1.0f), shadowColor, label.c_str());
        list->AddText(font, fontSize, textPos, color, label.c_str());
    }

    void drawLine3D(const ViewProjMatrix& m, float x1, float y1, float z1,
                    float x2, float y2, float z2, ImU32 color, float thickness,
                    const FrameViewProjCache& cache)
    {
        ImVec2 a, b;
        if (!projectClippedSegment3D(m, x1, y1, z1, x2, y2, z2, cache.displayW, cache.displayH, cache.aspectX, a, b))
            return;
        ImGui::GetBackgroundDrawList()->AddLine(a, b, color, thickness > 0.0f ? thickness : 1.5f);
    }

    void appendSphereLines(const DrawCommand& command, std::vector<WorldLineSegment>& out)
    {
        const float cx = command.f0;
        const float cy = command.f1;
        const float cz = command.f2;
        const float r = command.f3 > 0.0f ? command.f3 : 1.0f;
        const int segs = command.i1 > 2 ? std::min(command.i1, 64) : 16;
        const float step = (2.0f * kPi) / static_cast<float>(segs);

        for (int i = 0; i < segs; ++i) {
            const float a0 = static_cast<float>(i) * step;
            const float a1 = static_cast<float>(i + 1) * step;
            const float c0 = std::cos(a0) * r;
            const float s0 = std::sin(a0) * r;
            const float c1 = std::cos(a1) * r;
            const float s1 = std::sin(a1) * r;
            out.push_back(WorldLineSegment{ cx + c0, cy, cz + s0, cx + c1, cy, cz + s1, command.c0, command.i0 });
            out.push_back(WorldLineSegment{ cx + c0, cy + s0, cz, cx + c1, cy + s1, cz, command.c0, command.i0 });
            out.push_back(WorldLineSegment{ cx, cy + c0, cz + s0, cx, cy + c1, cz + s1, command.c0, command.i0 });
        }
    }

    void appendBoxLines(const DrawCommand& command, std::vector<WorldLineSegment>& out)
    {
        const float cx = command.f0;
        const float cy = command.f1;
        const float cz = command.f2;
        const float hx = command.f3;
        const float hy = command.f4;
        const float hz = command.f5;

        const std::array<std::array<float, 3>, 8> corners = {{
            { cx - hx, cy - hy, cz - hz },
            { cx + hx, cy - hy, cz - hz },
            { cx + hx, cy - hy, cz + hz },
            { cx - hx, cy - hy, cz + hz },
            { cx - hx, cy + hy, cz - hz },
            { cx + hx, cy + hy, cz - hz },
            { cx + hx, cy + hy, cz + hz },
            { cx - hx, cy + hy, cz + hz },
        }};
        static constexpr std::array<std::array<int, 2>, 12> kEdges = {{
            { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 },
            { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 },
            { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 },
        }};
        for (const auto& edge : kEdges) {
            const auto& a = corners[edge[0]];
            const auto& b = corners[edge[1]];
            out.push_back(WorldLineSegment{ a[0], a[1], a[2], b[0], b[1], b[2], command.c0, command.i0 });
        }
    }

    void drawShapeLine3D(const DrawCommand& command, FrameViewProjCache& cache)
    {
        if (cache.linesInWorldPass)
            return;
        const ViewProjMatrix* m = cache.get(command.i0);
        if (!m)
            return;
        drawLine3D(*m, command.f0, command.f1, command.f2, command.f3, command.f4, command.f5,
                   command.c0, command.f6, cache);
    }

    void drawShapeMarker3D(const DrawCommand& command, FrameViewProjCache& cache)
    {
        const ViewProjMatrix* m = cache.get(command.i0);
        if (!m)
            return;
        ImVec2 pos;
        if (!projectPoint3D(*m, command.f0, command.f1, command.f2, cache.displayW, cache.displayH, cache.aspectX, pos))
            return;
        drawMarkerScreen(pos, command.text, command.c0, command.c1, command.f3, command.i1);
    }

    void drawShapeSphere3D(const DrawCommand& command, FrameViewProjCache& cache)
    {
        const ViewProjMatrix* m = cache.get(command.i0);
        if (!m)
            return;
        const float cx = command.f0;
        const float cy = command.f1;
        const float cz = command.f2;
        const float r = command.f3 > 0.0f ? command.f3 : 1.0f;
        if (!cache.linesInWorldPass) {
            const float thick = command.f4 > 0.0f ? command.f4 : 1.2f;
            const int segs = command.i1 > 2 ? std::min(command.i1, 64) : 16;
            const float step = (2.0f * kPi) / static_cast<float>(segs);

            for (int i = 0; i < segs; ++i) {
                const float a0 = static_cast<float>(i) * step;
                const float a1 = static_cast<float>(i + 1) * step;
                const float c0 = std::cos(a0) * r;
                const float s0 = std::sin(a0) * r;
                const float c1 = std::cos(a1) * r;
                const float s1 = std::sin(a1) * r;
                drawLine3D(*m, cx + c0, cy, cz + s0, cx + c1, cy, cz + s1, command.c0, thick, cache);
                drawLine3D(*m, cx + c0, cy + s0, cz, cx + c1, cy + s1, cz, command.c0, thick * 0.85f, cache);
                drawLine3D(*m, cx, cy + c0, cz + s0, cx, cy + c1, cz + s1, command.c0, thick * 0.85f, cache);
            }
        }
        if (!command.text.empty()) {
            ImVec2 labelPos;
            if (projectPoint3D(*m, cx, cy + r * 0.5f, cz, cache.displayW, cache.displayH, cache.aspectX, labelPos))
                drawMarkerScreen(labelPos, command.text, command.c0, IM_COL32(0, 0, 0, 220), 16.0f, 1);
        }
    }

    void drawShapeBox3D(const DrawCommand& command, FrameViewProjCache& cache)
    {
        const ViewProjMatrix* m = cache.get(command.i0);
        if (!m)
            return;
        const float cx = command.f0;
        const float cy = command.f1;
        const float cz = command.f2;
        const float hx = command.f3;
        const float hy = command.f4;
        const float hz = command.f5;
        if (!cache.linesInWorldPass) {
            const float thick = command.f6 > 0.0f ? command.f6 : 1.2f;
            const std::array<std::array<float, 3>, 8> corners = {{
                { cx - hx, cy - hy, cz - hz },
                { cx + hx, cy - hy, cz - hz },
                { cx + hx, cy - hy, cz + hz },
                { cx - hx, cy - hy, cz + hz },
                { cx - hx, cy + hy, cz - hz },
                { cx + hx, cy + hy, cz - hz },
                { cx + hx, cy + hy, cz + hz },
                { cx - hx, cy + hy, cz + hz },
            }};
            static constexpr std::array<std::array<int, 2>, 12> kEdges = {{
                { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 },
                { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 },
                { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 },
            }};
            for (const auto& edge : kEdges) {
                const auto& a = corners[edge[0]];
                const auto& b = corners[edge[1]];
                drawLine3D(*m, a[0], a[1], a[2], b[0], b[1], b[2], command.c0, thick, cache);
            }
        }
        if (!command.text.empty()) {
            ImVec2 labelPos;
            if (projectPoint3D(*m, cx, cy + hy, cz, cache.displayW, cache.displayH, cache.aspectX, labelPos))
                drawMarkerScreen(labelPos, command.text, command.c0, IM_COL32(0, 0, 0, 220), 16.0f, 1);
        }
    }

    // Image `text` in the box (f0, f1, f2, f3), multiplied by the tint c0. An
    // image the resolver cannot load is skipped, leaving whatever was drawn under it.
    void drawShapeImage(const DrawCommand& command)
    {
        const ImageResolver resolver = g_imageResolver.load(std::memory_order_acquire);
        if (!resolver)
            return;

        void* texture = resolver(command.text);
        if (!texture)
            return;

        ImGui::GetBackgroundDrawList()->AddImage(texture, ImVec2(command.f0, command.f1),
                                                 ImVec2(command.f0 + command.f2, command.f1 + command.f3),
                                                 ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), command.c0);
    }

    // FNV-1a over the label, mixed with the call index. A widget keeps its id
    // only while both its label and its position in the frame hold still, so a
    // menu that changed shape never inherits the previous layout's click.
    std::uint32_t makeWidgetId(const std::string& label, std::uint32_t sequence)
    {
        std::uint32_t hash = crabe::shared::fnv1a32(label);
        hash ^= sequence * 2654435761u;
        return hash ? hash : 1u;
    }

}

// Returns the singleton instance of DrawBuffer.
DrawBuffer& DrawBuffer::get()
{
    static DrawBuffer instance;
    return instance;
}

// Clears current frame recordings on the script thread.
void DrawBuffer::beginFrame()
{
    _recording.clear();
    _sequence = 0;
}

// Appends a draw command to the current recording buffer.
std::uint32_t DrawBuffer::record(DrawCommand command)
{
    command.id = makeWidgetId(command.label, _sequence++);

    std::uint32_t id = command.id;
    _recording.push_back(std::move(command));
    return id;
}

// Appends a scope-opening command and returns previous frame state for it.
bool DrawBuffer::recordScope(DrawCommand command, bool fallback)
{
    command.id = makeWidgetId(command.label, _sequence++);

    bool value = fallback;
    {
        std::lock_guard<std::mutex> lock(_resultsMutex);
        auto found = _results.find(command.id);
        if (found != _results.end())
            value = found->second.flag;
    }

    command.b1 = value;
    _recording.push_back(std::move(command));
    return value;
}

// Publishes the recorded frame for the render thread to replay.
void DrawBuffer::endFrame()
{
    std::lock_guard<std::mutex> lock(_publishMutex);
    _published.swap(_recording);
    _hasPublished = true;
}

// Retrieves measured widget state for the given widget id.
bool DrawBuffer::tryResult(std::uint32_t id, WidgetResult& out) const
{
    std::lock_guard<std::mutex> lock(_resultsMutex);

    auto found = _results.find(id);
    if (found == _results.end())
        return false;
    out = found->second;
    return true;
}

// Retrieves measured widget state and clears a one-shot flag so fast script ticks
// cannot observe the same click multiple times before the next render replay.
bool DrawBuffer::tryConsumeFlag(std::uint32_t id, WidgetResult& out)
{
    std::lock_guard<std::mutex> lock(_resultsMutex);

    auto found = _results.find(id);
    if (found == _results.end())
        return false;
    out = found->second;
    if (found->second.flag) {
        found->second.flag = false;
        _consumedFlags.insert(id);
    }
    return true;
}

namespace {

struct ReplayScopeStack final {
    std::vector<Scope> scopes;
    int skipDepth{-1};

    [[nodiscard]] bool isSkipping() const noexcept
    {
        return skipDepth >= 0;
    }

    void pop(ScopeKind expected)
    {
        if (scopes.empty() || scopes.back().kind != expected)
            return;

        Scope scope = scopes.back();
        scopes.pop_back();
        closeScope(scope);
        if (skipDepth >= 0 && static_cast<int>(scopes.size()) <= skipDepth)
            skipDepth = -1;
    }

    void closeRemaining()
    {
        while (!scopes.empty()) {
            closeScope(scopes.back());
            scopes.pop_back();
        }
    }
};

bool replayScopeCommand(DrawCommand& command,
                        std::unordered_map<std::uint32_t, WidgetResult>& accumulated,
                        ReplayScopeStack& scopeStack)
{
    const bool skipping = scopeStack.isSkipping();
    switch (command.op) {
        case DrawOp::Begin: {
            if (skipping) {
                scopeStack.scopes.push_back(Scope{ ScopeKind::Window, false });
                return true;
            }
            bool open = true;
            const bool visible = command.b0
                ? ImGui::Begin(command.label.c_str(), &open, static_cast<ImGuiWindowFlags>(command.i0))
                : ImGui::Begin(command.label.c_str(), nullptr, static_cast<ImGuiWindowFlags>(command.i0));

            scopeStack.scopes.push_back(Scope{ ScopeKind::Window, true });
            WidgetResult& slot = accumulated[command.id];
            slot.flag = visible;
            slot.open = open;
            return true;
        }
        case DrawOp::End:
            scopeStack.pop(ScopeKind::Window);
            return true;
        case DrawOp::BeginTabBar: {
            if (skipping) {
                if (command.b1)
                    scopeStack.scopes.push_back(Scope{ ScopeKind::TabBar, false });
                return true;
            }
            const bool opened = ImGui::BeginTabBar(command.label.c_str(),
                                                   static_cast<ImGuiTabBarFlags>(command.i0));
            accumulated[command.id].flag = opened;

            if (command.b1) {
                scopeStack.scopes.push_back(Scope{ ScopeKind::TabBar, opened });
                if (!opened)
                    scopeStack.skipDepth = static_cast<int>(scopeStack.scopes.size()) - 1;
            } else if (opened) {
                ImGui::EndTabBar();
            }
            return true;
        }
        case DrawOp::EndTabBar:
            scopeStack.pop(ScopeKind::TabBar);
            return true;
        case DrawOp::BeginTabItem: {
            if (skipping) {
                if (command.b1)
                    scopeStack.scopes.push_back(Scope{ ScopeKind::TabItem, false });
                return true;
            }
            const bool selected = ImGui::BeginTabItem(command.label.c_str(), nullptr,
                                                      static_cast<ImGuiTabItemFlags>(command.i0));
            accumulated[command.id].flag = selected;

            if (command.b1) {
                scopeStack.scopes.push_back(Scope{ ScopeKind::TabItem, selected });
                if (!selected)
                    scopeStack.skipDepth = static_cast<int>(scopeStack.scopes.size()) - 1;
            } else if (selected) {
                ImGui::EndTabItem();
            }
            return true;
        }
        case DrawOp::EndTabItem:
            scopeStack.pop(ScopeKind::TabItem);
            return true;
        case DrawOp::BeginChild: {
            if (skipping) {
                scopeStack.scopes.push_back(Scope{ ScopeKind::Child, false });
                return true;
            }
            const ImGuiChildFlags childFlags =
                command.b0 ? ImGuiChildFlags_Border : ImGuiChildFlags_None;
            const bool visible = ImGui::BeginChild(command.label.c_str(),
                                                   ImVec2(command.f0, command.f1),
                                                   childFlags,
                                                   static_cast<ImGuiWindowFlags>(command.i0));
            scopeStack.scopes.push_back(Scope{ ScopeKind::Child, true });
            accumulated[command.id].flag = visible;
            return true;
        }
        case DrawOp::EndChild:
            scopeStack.pop(ScopeKind::Child);
            return true;
        default:
            return false;
    }
}

bool replayWidgetCommand(DrawCommand& command,
                         std::unordered_map<std::uint32_t, WidgetResult>& accumulated,
                         std::unordered_set<std::uint32_t>& freshClicks)
{
    switch (command.op) {
        case DrawOp::Text:
            ImGui::TextUnformatted(command.text.c_str());
            return true;
        case DrawOp::TextColored:
            ImGui::TextColored(ImVec4(command.f0, command.f1, command.f2, command.f3),
                               "%s", command.text.c_str());
            return true;
        case DrawOp::TextDisabled:
            ImGui::TextDisabled("%s", command.text.c_str());
            return true;
        case DrawOp::Button: {
            const bool clicked = ImGui::Button(command.label.c_str(), ImVec2(command.f0, command.f1));
            if (clicked)
                freshClicks.insert(command.id);
            accumulated[command.id].flag |= clicked;
            return true;
        }
        case DrawOp::Selectable: {
            const bool clicked = ImGui::Selectable(command.label.c_str(), command.b0,
                                                   static_cast<ImGuiSelectableFlags>(command.i0));
            if (clicked)
                freshClicks.insert(command.id);
            accumulated[command.id].flag |= clicked;
            return true;
        }
        case DrawOp::Checkbox: {
            bool value = command.b0;
            ImGui::Checkbox(command.label.c_str(), &value);
            command.b0 = value;
            accumulated[command.id].flag = value;
            return true;
        }
        case DrawOp::SliderFloat: {
            float value = command.f0;
            ImGui::SliderFloat(command.label.c_str(), &value, command.f1, command.f2);
            command.f0 = value;
            accumulated[command.id].number = static_cast<double>(value);
            return true;
        }
        case DrawOp::SliderInt: {
            int value = command.i0;
            ImGui::SliderInt(command.label.c_str(), &value, static_cast<int>(command.f1),
                             static_cast<int>(command.f2));
            command.i0 = value;
            accumulated[command.id].number = static_cast<double>(value);
            return true;
        }
        case DrawOp::InputText: {
            const std::size_t capacity = command.text.size() > 4096 ? command.text.size() : 4096;
            std::vector<char> buffer(capacity + 1, '\0');
            std::memcpy(buffer.data(), command.text.data(), command.text.size());

            const bool changed = ImGui::InputText(command.label.c_str(), buffer.data(), buffer.size());
            command.text.assign(buffer.data());

            WidgetResult& slot = accumulated[command.id];
            slot.text = command.text;
            slot.flag |= changed;
            return true;
        }
        case DrawOp::IsItemClicked: {
            const bool clicked = ImGui::IsItemClicked(static_cast<ImGuiMouseButton>(command.i0));
            if (clicked)
                freshClicks.insert(command.id);
            accumulated[command.id].flag |= clicked;
            return true;
        }
        default:
            return false;
    }
}

void replayLayoutOrShapeCommand(const DrawCommand& command, FrameViewProjCache& vpCache)
{
    switch (command.op) {
        case DrawOp::SetScrollHereY:
            ImGui::SetScrollHereY(command.f0);
            break;
        case DrawOp::SameLine:
            ImGui::SameLine(command.f0, command.f1);
            break;
        case DrawOp::Separator:
            ImGui::Separator();
            break;
        case DrawOp::Spacing:
            ImGui::Spacing();
            break;
        case DrawOp::SetNextWindowPos:
            ImGui::SetNextWindowPos(ImVec2(command.f0, command.f1),
                                    static_cast<ImGuiCond>(command.i0));
            break;
        case DrawOp::SetNextWindowSize:
            ImGui::SetNextWindowSize(ImVec2(command.f0, command.f1),
                                     static_cast<ImGuiCond>(command.i0));
            break;
        case DrawOp::SetKeyboardFocusHere:
            ImGui::SetKeyboardFocusHere(command.i0);
            break;
        case DrawOp::ShapeRect:
            drawShapeRect(command);
            break;
        case DrawOp::ShapeGradient:
            drawShapeGradient(command);
            break;
        case DrawOp::ShapeLine:
            ImGui::GetBackgroundDrawList()->AddLine(
                ImVec2(command.f0, command.f1),
                ImVec2(command.f2, command.f3),
                command.c0,
                command.f4 > 0.0f ? command.f4 : 1.0f);
            break;
        case DrawOp::ShapeCircle:
            drawShapeCircle(command);
            break;
        case DrawOp::ShapeText:
            drawShapeText(command);
            break;
        case DrawOp::ShapeImage:
            drawShapeImage(command);
            break;
        case DrawOp::ShapeLine3D:
            drawShapeLine3D(command, vpCache);
            break;
        case DrawOp::ShapeMarker3D:
            drawShapeMarker3D(command, vpCache);
            break;
        case DrawOp::ShapeSphere3D:
            drawShapeSphere3D(command, vpCache);
            break;
        case DrawOp::ShapeBox3D:
            drawShapeBox3D(command, vpCache);
            break;
        default:
            break;
    }
}

} // namespace

// Present can run several times per script tick, so clicks accumulate until the
// next frame is published, and edited values are written back into the playback
// so that replaying a list twice does not undo what the user just did.
void DrawBuffer::replay()
{
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    _displayWidth.store(display.x, std::memory_order_relaxed);
    _displayHeight.store(display.y, std::memory_order_relaxed);

    bool freshList = false;
    {
        std::lock_guard<std::mutex> lock(_publishMutex);
        if (_hasPublished) {
            _playback.swap(_published);
            _hasPublished = false;
            freshList = true;
        }
    }

    const WorldLineSink worldSink = g_worldLineSink.load(std::memory_order_acquire);

    if (_playback.empty()) {
        if (worldSink) {
            const std::vector<WorldLineSegment> empty;
            worldSink(empty);
        }
        if (freshList) {
            _accumulated.clear();
            std::lock_guard<std::mutex> lock(_resultsMutex);
            _results.clear();
            _consumedFlags.clear();
        }
        return;
    }

    if (freshList) {
        _accumulated.clear();
        std::lock_guard<std::mutex> lock(_resultsMutex);
        _consumedFlags.clear();
    }

    bool linesInWorldPass = false;
    if (worldSink) {
        std::vector<WorldLineSegment> worldLines;
        for (const DrawCommand& command : _playback) {
            switch (command.op) {
                case DrawOp::ShapeLine3D:
                    worldLines.push_back(WorldLineSegment{
                        command.f0, command.f1, command.f2,
                        command.f3, command.f4, command.f5,
                        command.c0, command.i0
                    });
                    break;
                case DrawOp::ShapeSphere3D:
                    appendSphereLines(command, worldLines);
                    break;
                case DrawOp::ShapeBox3D:
                    appendBoxLines(command, worldLines);
                    break;
                default:
                    break;
            }
        }
        linesInWorldPass = worldSink(worldLines);
    }

    FrameViewProjCache vpCache;
    vpCache.displayW = display.x;
    vpCache.displayH = display.y;
    vpCache.aspectX = (display.x > 0.0f && display.y > 0.0f) ? (display.y / display.x) : 1.0f;
    vpCache.linesInWorldPass = linesInWorldPass;

    std::unordered_set<std::uint32_t> freshClicks;
    ReplayScopeStack scopeStack;
    for (DrawCommand& command : _playback) {
        if (scopeStack.isSkipping() && !opensScope(command.op))
            continue;
        if (replayScopeCommand(command, _accumulated, scopeStack))
            continue;
        if (replayWidgetCommand(command, _accumulated, freshClicks))
            continue;
        replayLayoutOrShapeCommand(command, vpCache);
    }

    scopeStack.closeRemaining();

    {
        std::lock_guard<std::mutex> lock(_resultsMutex);
        for (const std::uint32_t id : freshClicks)
            _consumedFlags.erase(id);
        _results = _accumulated;
        for (const std::uint32_t id : _consumedFlags) {
            auto found = _results.find(id);
            if (found != _results.end())
                found->second.flag = false;
        }
    }
}

// Configures the image texture resolver callback.
void DrawBuffer::setImageResolver(ImageResolver resolver)
{
    g_imageResolver.store(resolver, std::memory_order_release);
}

// Configures the camera ViewProjection resolver callback for 3D shape replay.
void DrawBuffer::setViewProjResolver(ViewProjResolver resolver)
{
    g_viewProjResolver.store(resolver, std::memory_order_release);
}

// Configures the optional native D3D11 scene-pass line renderer sink.
void DrawBuffer::setWorldLineSink(WorldLineSink sink)
{
    g_worldLineSink.store(sink, std::memory_order_release);
}

// Returns the last observed display dimensions.
void DrawBuffer::displaySize(float& width, float& height) const
{
    width = _displayWidth.load(std::memory_order_relaxed);
    height = _displayHeight.load(std::memory_order_relaxed);
}

} // namespace crabe::presentation
