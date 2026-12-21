/*
** CrabeLoader
** File description:
** Draws the loader overlay: console log filtering, commands and diagnostics.
** Runs on the render thread inside Present, so it reads snapshots and never calls into Lua.
** Draws no mod window itself; those arrive already recorded in the draw buffer.
**
** Authors: @LucasLhomme
*/

#include <format>
#include <string>
#include <windows.h>

#include "presentation/render/overlay.hpp"
#include "application/loader/loader.hpp"
#include "domain/runtime/config.hpp"
#include "infrastructure/vfs/vfs_override_manager.hpp"
#include "infrastructure/vfs/vfs_hook.hpp"
#include "shared/logger.hpp"
#include "shared/build_info.hpp"

namespace crabe::presentation {

// Constructs the Overlay instance and initializes ImGui context.
Overlay::Overlay()
{
    initialize();
}

// Destructs the Overlay instance and destroys ImGui context.
Overlay::~Overlay()
{
    uninitialize();
}

// Sets the default window position and size for the overlay window.
void Overlay::defaultSettings()
{
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImVec2 work_pos = viewport->WorkPos;

    ImVec2 window_pos = ImVec2(work_pos.x + 10.0f, work_pos.y + 10.0f);
    ImVec2 window_pos_pivot = ImVec2(0.0f, 0.0f);

    ImGui::SetNextWindowPos(window_pos, ImGuiCond_FirstUseEver, window_pos_pivot);
    ImGui::SetNextWindowSize(ImVec2(420.0f, 320.0f), ImGuiCond_FirstUseEver);
}

// Checks whether a given log severity level is enabled in the console filters.
bool Overlay::isLevelVisible(crabe::shared::LogLevel level) const
{
    switch (level) {
        case crabe::shared::LogLevel::DEBUG:   return _showDebug;
        case crabe::shared::LogLevel::INFO:    return _showInfo;
        case crabe::shared::LogLevel::WARNING: return _showWarning;
        case crabe::shared::LogLevel::ERR:     return _showError;
        default:                return true;
    }
}

// Renders the overlay console tab, showing filtered logs and input submission.
void Overlay::drawConsoleTab()
{
    ImGui::Checkbox("Debug", &_showDebug); ImGui::SameLine();
    ImGui::Checkbox("Info", &_showInfo); ImGui::SameLine();
    ImGui::Checkbox("Warning", &_showWarning); ImGui::SameLine();
    ImGui::Checkbox("Error", &_showError);

    const float footerHeight = ImGui::GetStyle().ItemSpacing.y + ImGui::GetFrameHeightWithSpacing();

    ImGui::BeginChild("ConsoleScroll", ImVec2(0.0f, -footerHeight), false, ImGuiWindowFlags_HorizontalScrollbar);
    for (const crabe::shared::LogEntry& entry : crabe::shared::Logger::getInstance().getHistory()) {
        if (isLevelVisible(entry.level))
            ImGui::TextUnformatted(entry.text.c_str());
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();

    ImGui::Separator();

    ImGui::PushItemWidth(-1.0f);
    if (ImGui::InputText("##ConsoleInput", _consoleInputBuffer, sizeof(_consoleInputBuffer),
                        ImGuiInputTextFlags_EnterReturnsTrue)) {
        submitConsoleInput();
        _consoleInputBuffer[0] = '\0';
        ImGui::SetKeyboardFocusHere(-1);
    }
    ImGui::PopItemWidth();
}

// Forwards the typed console command snippet to the Loader queue.
void Overlay::submitConsoleInput()
{
    crabe::application::Loader::get().queueConsoleSnippet(_consoleInputBuffer);
}

// Renders the VFS diagnostic tab showing redirection stats and active overrides.
void Overlay::drawVfsTab()
{
    using crabe::infrastructure::VfsOverrideManager;
    using crabe::infrastructure::VfsHook;

    const bool isHooked = VfsHook::get().isHooked();
    if (isHooked)
        ImGui::TextColored(ImVec4(0.2f, 0.9f, 0.3f, 1.0f), "VFS Status: Active (Win32 Detours Installed)");
    else
        ImGui::TextColored(ImVec4(0.9f, 0.4f, 0.2f, 1.0f), "VFS Status: Inactive");

    const auto stats = VfsOverrideManager::get().getStats();
    ImGui::Text("Overrides: %zu | Resolutions: %zu | Hits: %zu",
                stats.totalOverrides, stats.totalResolutions, stats.totalHits);

    const std::string last = VfsOverrideManager::get().getLastRedirectedFile();
    ImGui::Text("Last Redirected: %s", last.empty() ? "(none)" : last.c_str());

    ImGui::Separator();
    ImGui::InputText("Filter", _vfsFilterBuffer, sizeof(_vfsFilterBuffer));

    std::string filter = _vfsFilterBuffer;
    for (char& c : filter)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    ImGui::BeginChild("VfsList", ImVec2(0.0f, 0.0f), true);
    for (const auto& [virtualPath, entry] : VfsOverrideManager::get().getActiveOverrides()) {
        if (!filter.empty() && virtualPath.find(filter) == std::string::npos &&
            entry.originMod.find(filter) == std::string::npos)
            continue;

        ImGui::TextColored(ImVec4(0.4f, 0.8f, 1.0f, 1.0f), "[%s]", entry.originMod.c_str());
        ImGui::SameLine();
        ImGui::Text("%s", virtualPath.c_str());
        ImGui::TextDisabled("  -> %s (hits: %zu)", entry.physicalPath.string().c_str(), entry.hitCount);
    }
    ImGui::EndChild();
}

// Renders the main ImGui overlay window with tabbed diagnostics.
void Overlay::renderOverlay()
{
    Overlay::defaultSettings();

    std::string title = std::format("CrabeLoader v{} Overlay###CrabeLoaderOverlay", crabe::build::label());
    ImGui::Begin(title.c_str());

    if (ImGui::BeginTabBar("MainTabBar")) {
        if (ImGui::BeginTabItem("Main")) {
            ImGui::Text("CrabeLoader v%s", crabe::build::label().data());
            ImGui::Text("Built %s, commit %s", crabe::build::time().data(), crabe::build::commit().data());
            ImGui::Separator();
            ImGui::Text("Press F5 to toggle the In-Game Mod Menu.");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Console")) {
            drawConsoleTab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("VFS")) {
            drawVfsTab();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::End();
}

namespace {

    constexpr ImWchar kUiGlyphRanges[] = {
        0x0020, 0x00FF,
        0x2000, 0x206F,
        0x2190, 0x21FF,
        0x2200, 0x22FF,
        0x25A0, 0x25FF,
        0x2600, 0x26FF,
        0,
    };

    // Adds a face from the Windows font folder, or a default-font placeholder
    // when it is missing, so the DrawFont indices never shift.
    void addSystemFont(ImGuiIO& io, const char* fileName, float size)
    {
        char windows[MAX_PATH] = {};
        UINT length = GetWindowsDirectoryA(windows, MAX_PATH);
        std::string path = std::string(windows, length) + "\\Fonts\\" + fileName;

        if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES
            && io.Fonts->AddFontFromFileTTF(path.c_str(), size, nullptr, kUiGlyphRanges)) {
            return;
        }
        crabe::shared::Logger::getInstance().warning("Overlay: font '{}' not found, mods get the default font.", path);
        io.Fonts->AddFontDefault();
    }

}

// Index 0 stays ProggyClean for the console; 1 and 2 are the DrawFont::Body
// and DrawFont::Display faces mods draw with through ImGui.DrawText.
void Overlay::loadFonts(ImGuiIO& io)
{
    io.Fonts->AddFontDefault();
    addSystemFont(io, "seguisb.ttf", 26.0f);
    addSystemFont(io, "seguibl.ttf", 52.0f);
}

// Initializes ImGui context settings, dark styling, and fonts.
void Overlay::initialize()
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO(); (void)io;
    io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;

    ImGui::StyleColorsDark();
    loadFonts(io);

    ImGuiStyle& style = ImGui::GetStyle();
    style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    style.Colors[ImGuiCol_HeaderActive] = style.Colors[ImGuiCol_Header];
    style.Colors[ImGuiCol_NavHighlight] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    style.Colors[ImGuiCol_NavWindowingHighlight] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    style.Colors[ImGuiCol_NavWindowingDimBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
}

// Destroys the ImGui context.
void Overlay::uninitialize()
{
    ImGui::DestroyContext();
}

} // namespace crabe::presentation


