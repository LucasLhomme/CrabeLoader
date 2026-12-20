// SPDX-License-Identifier: GPL-3.0-only
#include "di1/overlay.hpp"
#include "di1/common.hpp"
#include "imgui.h"
#include "imgui_impl_dx9.h"
#include <chrono>
#include <atomic>
#include <mutex>
#include <utility>
#include <windowsx.h>

namespace crabe::di1 {
namespace {
    ImGuiContext* context{};
    IDirect3DDevice9* overlayDevice{};
    std::atomic<bool> visible{};
    std::atomic<WPARAM> requestedTab{};
    struct InputEvent { UINT message; WPARAM key; LPARAM position; };
    std::mutex inputMutex;
    std::vector<InputEvent> inputEvents;
    std::mutex consoleMutex;
    std::atomic<bool> consoleAvailable{};
    std::atomic<bool> commandPending{};
    std::string commandQueue;
    std::string consoleResult;
    std::vector<std::string> loadedMods;
    char consoleInput[1024]{};
    bool focusConsole{};

    ImGuiKey mapKey(WPARAM key) {
        switch (key) {
        case VK_BACK: return ImGuiKey_Backspace;
        case VK_DELETE: return ImGuiKey_Delete;
        case VK_RETURN: return ImGuiKey_Enter;
        case VK_TAB: return ImGuiKey_Tab;
        case VK_LEFT: return ImGuiKey_LeftArrow;
        case VK_RIGHT: return ImGuiKey_RightArrow;
        case VK_HOME: return ImGuiKey_Home;
        case VK_END: return ImGuiKey_End;
        default: return ImGuiKey_None;
        }
    }

    auto lastFrame = std::chrono::steady_clock::now();

    class UseContext {
    public:
        explicit UseContext(ImGuiContext* next) : previous(ImGui::GetCurrentContext()) {
            ImGui::SetCurrentContext(next);
        }
        ~UseContext() { ImGui::SetCurrentContext(previous); }
    private:
        ImGuiContext* previous;
    };
}

bool releaseOverlay(IDirect3DDevice9* device) {
    if (overlayDevice != device || !context) return false;
    UseContext current(context);
    overlayDevice = nullptr;
    ImGui_ImplDX9_Shutdown();
    ImGui::DestroyContext(context);
    context = nullptr;
    return true;
}

void invalidateOverlay(IDirect3DDevice9* device) {
    if (overlayDevice != device || !context) return;
    UseContext current(context);
    ImGui_ImplDX9_InvalidateDeviceObjects();
}

void setOverlayMods(std::vector<std::string> mods) {
    std::lock_guard lock(consoleMutex);
    loadedMods = std::move(mods);
}

void setConsoleAvailable() { consoleAvailable.store(true); }

std::string takeConsoleCommand() {
    if (!commandPending.load()) return {};
    std::lock_guard lock(consoleMutex);
    return std::exchange(commandQueue, {});
}

void finishConsoleCommand(std::string result) {
    std::lock_guard lock(consoleMutex);
    consoleResult = std::move(result);
    commandPending.store(false);
}

bool overlayInput(HWND hwnd, UINT message, WPARAM key, LPARAM position) {
    if (!visible.load()) return false;
    if ((message == WM_KEYDOWN || message == WM_KEYUP) && (key == VK_F7 || key == VK_F8)) {
        if (message == WM_KEYDOWN && (position & (1L << 30)) == 0) requestedTab.store(key);
        return true;
    }
    switch (message) {
    case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP:
    case WM_MOUSEWHEEL: case WM_CHAR: case WM_KEYDOWN: case WM_KEYUP:
    case WM_SETFOCUS: case WM_KILLFOCUS:
        break;
    case WM_SETCURSOR:
        if (LOWORD(position) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
            return true;
        }
        return false;
    default:
        return false;
    }
    if (message == WM_LBUTTONDOWN) SetCapture(hwnd);
    if (message == WM_LBUTTONUP && GetCapture() == hwnd) ReleaseCapture();
    std::lock_guard lock(inputMutex);
    if (inputEvents.size() < 512) inputEvents.push_back({message, key, position});
    return message != WM_KILLFOCUS && message != WM_SETFOCUS;
}

void toggleOverlay() {
    const bool open = !visible.load();
    visible.store(open);
    if (!open) {
        ReleaseCapture();
        std::lock_guard lock(inputMutex);
        inputEvents.clear();
    }
    log("Overlay: %s (F5).", open ? "opened" : "closed");
}

void drawOverlay(IDirect3DDevice9* device, unsigned width, unsigned height, int cap) {
    auto now = std::chrono::steady_clock::now();
    const float elapsed = std::chrono::duration<float>(now - lastFrame).count();
    lastFrame = now;
    if (!visible.load() || !width || !height) return;
    if (overlayDevice != device && overlayDevice) releaseOverlay(overlayDevice);
    if (!context) {
        auto* previous = ImGui::GetCurrentContext();
        context = ImGui::CreateContext();
        ImGui::SetCurrentContext(context);
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::StyleColorsDark();
        if (!ImGui_ImplDX9_Init(device)) {
            ImGui::DestroyContext(context);
            context = nullptr;
        } else {
            overlayDevice = device;
        }
        ImGui::SetCurrentContext(previous);
    }
    if (!context) return;
    IDirect3DSurface9* backBuffer{};
    IDirect3DSurface9* previousTarget{};
    D3DVIEWPORT9 previousViewport{};
    if (FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuffer))) return;
    if (FAILED(device->GetRenderTarget(0, &previousTarget)) ||
        FAILED(device->GetViewport(&previousViewport)) ||
        FAILED(device->SetRenderTarget(0, backBuffer))) {
        if (previousTarget) previousTarget->Release();
        backBuffer->Release();
        return;
    }
    const bool beganScene = SUCCEEDED(device->BeginScene());
    UseContext current(context);
    auto& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
    io.DeltaTime = elapsed > 0 ? elapsed : 1.0f / 60.0f;
    {
        std::lock_guard lock(inputMutex);
        for (const auto& event : inputEvents) {
            switch (event.message) {
            case WM_MOUSEMOVE:
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
                io.AddMousePosEvent(static_cast<float>(GET_X_LPARAM(event.position)),
                    static_cast<float>(GET_Y_LPARAM(event.position)));
                if (event.message != WM_MOUSEMOVE) io.AddMouseButtonEvent(0, event.message == WM_LBUTTONDOWN);
                break;
            case WM_MOUSEWHEEL:
                io.AddMouseWheelEvent(0, static_cast<float>(GET_WHEEL_DELTA_WPARAM(event.key)) / WHEEL_DELTA);
                break;
            case WM_CHAR:
                if (event.key >= 32) io.AddInputCharacterUTF16(static_cast<ImWchar16>(event.key));
                break;
            case WM_KEYDOWN:
            case WM_KEYUP:
                if (auto key = mapKey(event.key); key != ImGuiKey_None) io.AddKeyEvent(key, event.message == WM_KEYDOWN);
                break;
            default:
                io.AddFocusEvent(event.message == WM_SETFOCUS);
            }
        }
        inputEvents.clear();
    }
    ImGui_ImplDX9_NewFrame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(20, 20), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(560, 280), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("CrabeLoader - Disney Infinity 1.0", nullptr,
        ImGuiWindowFlags_NoCollapse)) {
        const auto tab = requestedTab.exchange(0);
        if (tab) focusConsole = tab == VK_F7;
        if (ImGui::BeginTabBar("Tools")) {
            if (ImGui::BeginTabItem("Display")) {
                ImGui::Text("Direct3D 9  |  %u x %u", width, height);
                ImGui::Text("Frame rate: %.1f FPS", io.Framerate);
                if (cap > 0) ImGui::Text("Frame limit: %d FPS", cap);
                else ImGui::TextUnformatted("Frame limit: uncapped");
                ImGui::Separator();
                ImGui::TextUnformatted(config().skipIntro ? "Skip intro is enabled in CrabeLoader.ini." :
                    "Skip intro is disabled in CrabeLoader.ini.");
                ImGui::TextUnformatted("F7 opens Lua Console. F8 opens Mods.");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Lua Console", nullptr, tab == VK_F7 ? ImGuiTabItemFlags_SetSelected : 0)) {
                ImGui::TextWrapped("Commands run in the game Lua state that loads the next script. Change screens or load a Toy Box if a command is waiting.");
                ImGui::BeginDisabled(!consoleAvailable.load() || commandPending.load());
                if (focusConsole && consoleAvailable.load() && !commandPending.load()) {
                    ImGui::SetKeyboardFocusHere();
                    focusConsole = false;
                }
                const bool enter = ImGui::InputText("Lua command", consoleInput, sizeof(consoleInput), ImGuiInputTextFlags_EnterReturnsTrue);
                if ((ImGui::Button("Run Lua") || enter) && consoleInput[0]) {
                    std::lock_guard lock(consoleMutex);
                    commandQueue = consoleInput;
                    consoleInput[0] = '\0';
                    consoleResult = "Waiting for the game to load a Lua script.";
                    commandPending.store(true);
                }
                ImGui::EndDisabled();
                if (commandPending.load() && ImGui::Button("Cancel pending command")) {
                    std::lock_guard lock(consoleMutex);
                    if (!commandQueue.empty()) {
                        commandQueue.clear();
                        commandPending.store(false);
                        consoleResult = "Command canceled.";
                    }
                }
                if (!consoleAvailable.load()) ImGui::TextUnformatted("Game Lua hook unavailable.");
                {
                    std::lock_guard lock(consoleMutex);
                    ImGui::TextWrapped("%s", consoleResult.c_str());
                }
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Mods", nullptr, tab == VK_F8 ? ImGuiTabItemFlags_SetSelected : 0)) {
                std::lock_guard lock(consoleMutex);
                if (!config().mods) ImGui::TextUnformatted("Mods are disabled in CrabeLoader.ini.");
                else if (loadedMods.empty()) ImGui::TextUnformatted("No enabled mods discovered.");
                for (const auto& name : loadedMods) ImGui::BulletText("%s", name.c_str());
                ImGui::TextWrapped("Edit the mod.ini files in the mods folder and restart the game to apply changes.");
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
    ImGui::Render();
    ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
    if (beganScene) device->EndScene();
    device->SetRenderTarget(0, previousTarget);
    device->SetViewport(&previousViewport);
    previousTarget->Release();
    backBuffer->Release();
}
}
