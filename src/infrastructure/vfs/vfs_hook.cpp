/*
** CrabeLoader
** File description:
** Implements MinHook interception for Win32 CreateFile, GetFileAttributes and FindFirstFile.
** Substitutes requested asset paths with loose files from active mods under SEH armor.
** Indexing and priority rules are delegated to infrastructure/vfs_override_manager.cpp.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/vfs/vfs_hook.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>

#include "domain/game_profile.hpp"
#include "infrastructure/diagnostics/crash_handler.hpp"
#include "infrastructure/hooking/memory.hpp"
#include "infrastructure/vfs/vfs_override_manager.hpp"
#include "shared/logger.hpp"

namespace crabe::infrastructure {

namespace {

using CreateFileAFn = HANDLE(WINAPI*)(
    LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

using CreateFileWFn = HANDLE(WINAPI*)(
    LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

using GetFileAttributesAFn = DWORD(WINAPI*)(LPCSTR);

using GetFileAttributesExAFn = BOOL(WINAPI*)(LPCSTR, GET_FILEEX_INFO_LEVELS, LPVOID);

using FindFirstFileAFn = HANDLE(WINAPI*)(LPCSTR, LPWIN32_FIND_DATAA);

using FindFirstFileExAFn = HANDLE(WINAPI*)(
    LPCSTR, FINDEX_INFO_LEVELS, LPVOID, FINDEX_SEARCH_OPS, LPVOID, DWORD);

using FindFirstFileExWFn = HANDLE(WINAPI*)(
    LPCWSTR, FINDEX_INFO_LEVELS, LPVOID, FINDEX_SEARCH_OPS, LPVOID, DWORD);

using OpenGenieFileFn = void*(__cdecl*)(
    const char*, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t*);

constexpr const char* kOpenGenieFileOwner = "CrabeLoader:OpenGenieFile";
constexpr const char* kOpenGenieFileSymbol = "OpenGenieFile";
constexpr std::size_t kMaxSafePathChars = 4096;

// Verified OpenGenieFile (RVA 0x1CB10) prologue with HIGHLOW-relocated SEH handler at [3..6]:
// [0..2]  push -1; push imm32
// [7..26] mov eax, fs:[0]; push eax; mov fs:[0], esp; sub esp, 0x310
constexpr std::array<std::uint8_t, 3> kOpenGenieFileProloguePrefix = {
    0x6A, 0xFF, 0x68,
};
constexpr std::size_t kOpenGenieFilePrologueSuffixOffset = 7;
constexpr std::array<std::uint8_t, 20> kOpenGenieFilePrologueSuffix = {
    0x64, 0xA1, 0x00, 0x00, 0x00, 0x00,
    0x50,
    0x64, 0x89, 0x25, 0x00, 0x00, 0x00, 0x00,
    0x81, 0xEC, 0x10, 0x03, 0x00, 0x00,
};
constexpr std::size_t kOpenGenieFilePrologueLength =
    kOpenGenieFilePrologueSuffixOffset + kOpenGenieFilePrologueSuffix.size();

// Checks whether the target address holds the expected position-independent OpenGenieFile prologue.
bool matchesOpenGenieFilePrologue(std::uintptr_t target) noexcept
{
    if (!crabe::memory::isReadable(target, kOpenGenieFilePrologueLength))
        return false;

    const auto* bytes = reinterpret_cast<const std::uint8_t*>(target);
    return std::memcmp(bytes, kOpenGenieFileProloguePrefix.data(),
                       kOpenGenieFileProloguePrefix.size()) == 0
        && std::memcmp(bytes + kOpenGenieFilePrologueSuffixOffset,
                       kOpenGenieFilePrologueSuffix.data(),
                       kOpenGenieFilePrologueSuffix.size()) == 0;
}

thread_local bool t_reentrancyGuard = false;

constexpr std::uint32_t kMaxTraceLines = 4000;
std::atomic<bool> g_traceTextures{false};
std::atomic<std::uint32_t> g_traceLines{0};

// Logs a texture-looking request and whether a mod override served it; a no-op unless tracing is on.
void traceTexture(const char* scope, std::string_view requested, bool redirected)
{
    if (!g_traceTextures.load(std::memory_order_relaxed))
        return;

    std::string lowered(requested);
    std::ranges::transform(lowered, lowered.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lowered.find(".tbody") == std::string::npos && lowered.find("textures") == std::string::npos)
        return;

    if (g_traceLines.fetch_add(1, std::memory_order_relaxed) >= kMaxTraceLines)
        return;

    crabe::shared::Logger::getInstance().info("VfsTrace: {} '{}' -> {}", scope, requested,
                                              redirected ? "mod override" : "passthrough");
}

struct ReentrancyScope final {
    // Acquires the thread-local reentrancy lock.
    ReentrancyScope() noexcept { t_reentrancyGuard = true; }
    // Releases the thread-local reentrancy lock.
    ~ReentrancyScope() noexcept { t_reentrancyGuard = false; }
    ReentrancyScope(const ReentrancyScope&) = delete;
    ReentrancyScope& operator=(const ReentrancyScope&) = delete;
};

// Converts a wide character string to a UTF-8 string.
std::string wideToUtf8(LPCWSTR wideStr)
{
    if (!wideStr || wideStr[0] == L'\0')
        return {};

    int requiredSize = WideCharToMultiByte(CP_UTF8, 0, wideStr, -1, nullptr, 0, nullptr, nullptr);
    if (requiredSize <= 1)
        return {};

    std::string result(static_cast<std::size_t>(requiredSize - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wideStr, -1, result.data(), requiredSize, nullptr, nullptr);
    return result;
}

// Calls `call` with the mod override of an ANSI path when one is indexed, else with the path itself.
// Re-entrant calls and SEH faults fall through to the original path untouched.
template <typename Result, typename Call>
Result redirectAnsi(LPCSTR path, Result failure, const Call& call, const char* scope)
{
    if (t_reentrancyGuard || !path)
        return call(path);

    ReentrancyScope guard;
    Result result = failure;

    bool executed = CrashHandler::runGuarded([&]() {
        std::filesystem::path overridePath;
        const bool redirected = VfsOverrideManager::get().resolve(path, overridePath);
        traceTexture(scope, path, redirected);
        if (redirected)
            result = call(overridePath.string().c_str());
        else
            result = call(path);
    }, scope);

    if (!executed)
        result = call(path);
    return result;
}

// Wide-character counterpart of redirectAnsi.
template <typename Result, typename Call>
Result redirectWide(LPCWSTR path, Result failure, const Call& call, const char* scope)
{
    if (t_reentrancyGuard || !path)
        return call(path);

    ReentrancyScope guard;
    Result result = failure;

    bool executed = CrashHandler::runGuarded([&]() {
        std::string narrowName = wideToUtf8(path);
        std::filesystem::path overridePath;
        const bool redirected = !narrowName.empty() && VfsOverrideManager::get().resolve(narrowName, overridePath);
        traceTexture(scope, narrowName, redirected);
        if (redirected)
            result = call(overridePath.c_str());
        else
            result = call(path);
    }, scope);

    if (!executed)
        result = call(path);
    return result;
}

} // namespace

// Returns the singleton instance of VfsHook.
VfsHook& VfsHook::get() noexcept
{
    static VfsHook instance;
    return instance;
}

// Installs the Win32 filesystem API hooks and optionally the engine OpenGenieFile hook.
bool VfsHook::initialize(bool looseOverPacked)
{
    std::lock_guard<std::mutex> lock(_initMutex);
    if (_initialized.load(std::memory_order_relaxed)) {
        if (looseOverPacked && !_hookOpenGenieFile.isInstalled())
            installOpenGenieFileHook(true);
        return true;
    }

    crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();
    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    if (!kernel32) {
        logger.error("VfsHook: failed to get handle for kernel32.dll.");
        return false;
    }

    struct Target {
        Hook& hook;
        const char* exportName;
        void* detour;
        const char* label;
    };

    const Target targets[] = {
        {_hookCreateFileA, "CreateFileA", reinterpret_cast<void*>(&VfsHook::hkCreateFileA), "VfsHook::CreateFileA"},
        {_hookCreateFileW, "CreateFileW", reinterpret_cast<void*>(&VfsHook::hkCreateFileW), "VfsHook::CreateFileW"},
        {_hookGetFileAttributesA, "GetFileAttributesA", reinterpret_cast<void*>(&VfsHook::hkGetFileAttributesA),
         "VfsHook::GetFileAttributesA"},
        {_hookGetFileAttributesExA, "GetFileAttributesExA", reinterpret_cast<void*>(&VfsHook::hkGetFileAttributesExA),
         "VfsHook::GetFileAttributesExA"},
        {_hookFindFirstFileA, "FindFirstFileA", reinterpret_cast<void*>(&VfsHook::hkFindFirstFileA),
         "VfsHook::FindFirstFileA"},
        {_hookFindFirstFileExA, "FindFirstFileExA", reinterpret_cast<void*>(&VfsHook::hkFindFirstFileExA),
         "VfsHook::FindFirstFileExA"},
        {_hookFindFirstFileExW, "FindFirstFileExW", reinterpret_cast<void*>(&VfsHook::hkFindFirstFileExW),
         "VfsHook::FindFirstFileExW"},
    };

    for (const Target& target : targets) {
        void* address = reinterpret_cast<void*>(GetProcAddress(kernel32, target.exportName));
        if (!address || !target.hook.install(address, target.detour, target.label)) {
            logger.error("VfsHook: failed to hook kernel32!{}.", target.exportName);
            for (const Target& installed : targets)
                installed.hook.remove();
            return false;
        }
    }

    _initialized.store(true, std::memory_order_release);
    logger.info("VfsHook: CreateFile, GetFileAttributes and FindFirstFile detours successfully installed.");
    installOpenGenieFileHook(looseOverPacked);
    return true;
}

// Installs the OpenGenieFile detour after validating the active profile and prologue bytes.
bool VfsHook::installOpenGenieFileHook(bool looseOverPacked)
{
    if (_hookOpenGenieFile.isInstalled())
        return true;

    crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();
    if (!looseOverPacked) {
        logger.info("VfsHook: OpenGenieFile hook disabled by crabe.toml ([vfs].loose_over_packed = false).");
        return false;
    }

    const crabe::domain::GameProfile* profile = crabe::domain::activeProfile();
    const std::uint32_t rva = profile ? profile->openGenieFileRva() : crabe::domain::kUnmeasured;
    if (rva == crabe::domain::kUnmeasured) {
        logger.info("VfsHook: no OpenGenieFile RVA for active profile; loose-over-packed hook skipped.");
        return false;
    }

    const HMODULE mainModule = GetModuleHandleW(nullptr);
    if (!mainModule) {
        logger.warning("VfsHook: failed to resolve main module handle for OpenGenieFile.");
        return false;
    }

    const std::uintptr_t target = reinterpret_cast<std::uintptr_t>(mainModule) + rva;
    if (!matchesOpenGenieFilePrologue(target)) {
        logger.warning("VfsHook: OpenGenieFile at rva 0x{:X} does not match the expected prologue; refusing.", rva);
        return false;
    }

    const auto installed = _hookOpenGenieFile.installChecked(
        kOpenGenieFileOwner,
        reinterpret_cast<void*>(target),
        reinterpret_cast<void*>(&VfsHook::hkOpenGenieFile),
        kOpenGenieFileSymbol);
    if (!installed) {
        logger.warning("VfsHook: could not hook {} at rva 0x{:X}: {}.",
                       kOpenGenieFileSymbol, rva, describe(installed.error()));
        return false;
    }

    logger.info("VfsHook: OpenGenieFile priority-0 loose override hook installed (rva 0x{:X}).", rva);
    return true;
}

// Uninstalls all active Win32 filesystem hooks.
void VfsHook::uninitialize()
{
    std::lock_guard<std::mutex> lock(_initMutex);
    if (!_initialized.load(std::memory_order_relaxed))
        return;

    _hookOpenGenieFile.remove();
    _hookCreateFileA.remove();
    _hookCreateFileW.remove();
    _hookGetFileAttributesA.remove();
    _hookGetFileAttributesExA.remove();
    _hookFindFirstFileA.remove();
    _hookFindFirstFileExA.remove();
    _hookFindFirstFileExW.remove();
    _initialized.store(false, std::memory_order_release);
    crabe::shared::Logger::getInstance().info("VfsHook: Win32 file and OpenGenieFile detours uninstalled.");
}

// Checks whether the filesystem hooks are currently installed.
bool VfsHook::isHooked() const noexcept
{
    return _initialized.load(std::memory_order_acquire);
}

// Checks whether the OpenGenieFile hook is currently installed.
bool VfsHook::isOpenGenieFileHooked() const noexcept
{
    return _hookOpenGenieFile.isInstalled();
}

// Enables or disables diagnostic texture file tracing.
void VfsHook::setTraceTextures(bool enabled) noexcept
{
    g_traceTextures.store(enabled, std::memory_order_relaxed);
}

// Intercepts CreateFileA to redirect paths to active mod overrides.
HANDLE WINAPI VfsHook::hkCreateFileA(
    LPCSTR lpFileName,
    DWORD dwDesiredAccess,
    DWORD dwShareMode,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    DWORD dwCreationDisposition,
    DWORD dwFlagsAndAttributes,
    HANDLE hTemplateFile)
{
    auto orig = reinterpret_cast<CreateFileAFn>(get()._hookCreateFileA.getOriginal());
    if (!orig)
        return INVALID_HANDLE_VALUE;

    return redirectAnsi(lpFileName, INVALID_HANDLE_VALUE, [&](LPCSTR path) {
        return orig(path, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
                    dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    }, "VfsHook::hkCreateFileA");
}

// Intercepts CreateFileW to redirect paths to active mod overrides.
HANDLE WINAPI VfsHook::hkCreateFileW(
    LPCWSTR lpFileName,
    DWORD dwDesiredAccess,
    DWORD dwShareMode,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    DWORD dwCreationDisposition,
    DWORD dwFlagsAndAttributes,
    HANDLE hTemplateFile)
{
    auto orig = reinterpret_cast<CreateFileWFn>(get()._hookCreateFileW.getOriginal());
    if (!orig)
        return INVALID_HANDLE_VALUE;

    return redirectWide(lpFileName, INVALID_HANDLE_VALUE, [&](LPCWSTR path) {
        return orig(path, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
                    dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    }, "VfsHook::hkCreateFileW");
}

// Intercepts GetFileAttributesA to resolve attributes from mod overrides.
DWORD WINAPI VfsHook::hkGetFileAttributesA(LPCSTR lpFileName)
{
    auto orig = reinterpret_cast<GetFileAttributesAFn>(get()._hookGetFileAttributesA.getOriginal());
    if (!orig)
        return INVALID_FILE_ATTRIBUTES;

    return redirectAnsi(lpFileName, INVALID_FILE_ATTRIBUTES, [&](LPCSTR path) {
        return orig(path);
    }, "VfsHook::hkGetFileAttributesA");
}

// Intercepts GetFileAttributesExA to resolve extended attributes from mod overrides.
BOOL WINAPI VfsHook::hkGetFileAttributesExA(
    LPCSTR lpFileName,
    GET_FILEEX_INFO_LEVELS fInfoLevelId,
    LPVOID lpFileInformation)
{
    auto orig = reinterpret_cast<GetFileAttributesExAFn>(get()._hookGetFileAttributesExA.getOriginal());
    if (!orig)
        return FALSE;

    return redirectAnsi(lpFileName, FALSE, [&](LPCSTR path) {
        return orig(path, fInfoLevelId, lpFileInformation);
    }, "VfsHook::hkGetFileAttributesExA");
}

// Intercepts FindFirstFileA to redirect searches to mod overrides.
HANDLE WINAPI VfsHook::hkFindFirstFileA(LPCSTR lpFileName, LPWIN32_FIND_DATAA lpFindFileData)
{
    auto orig = reinterpret_cast<FindFirstFileAFn>(get()._hookFindFirstFileA.getOriginal());
    if (!orig)
        return INVALID_HANDLE_VALUE;

    return redirectAnsi(lpFileName, INVALID_HANDLE_VALUE, [&](LPCSTR path) {
        return orig(path, lpFindFileData);
    }, "VfsHook::hkFindFirstFileA");
}

// Intercepts FindFirstFileExA to redirect searches to mod overrides.
HANDLE WINAPI VfsHook::hkFindFirstFileExA(
    LPCSTR lpFileName,
    FINDEX_INFO_LEVELS fInfoLevelId,
    LPVOID lpFindFileData,
    FINDEX_SEARCH_OPS fSearchOp,
    LPVOID lpSearchFilter,
    DWORD dwAdditionalFlags)
{
    auto orig = reinterpret_cast<FindFirstFileExAFn>(get()._hookFindFirstFileExA.getOriginal());
    if (!orig)
        return INVALID_HANDLE_VALUE;

    return redirectAnsi(lpFileName, INVALID_HANDLE_VALUE, [&](LPCSTR path) {
        return orig(path, fInfoLevelId, lpFindFileData, fSearchOp, lpSearchFilter, dwAdditionalFlags);
    }, "VfsHook::hkFindFirstFileExA");
}

// Intercepts FindFirstFileExW to redirect searches to mod overrides.
HANDLE WINAPI VfsHook::hkFindFirstFileExW(
    LPCWSTR lpFileName,
    FINDEX_INFO_LEVELS fInfoLevelId,
    LPVOID lpFindFileData,
    FINDEX_SEARCH_OPS fSearchOp,
    LPVOID lpSearchFilter,
    DWORD dwAdditionalFlags)
{
    auto orig = reinterpret_cast<FindFirstFileExWFn>(get()._hookFindFirstFileExW.getOriginal());
    if (!orig)
        return INVALID_HANDLE_VALUE;

    return redirectWide(lpFileName, INVALID_HANDLE_VALUE, [&](LPCWSTR path) {
        return orig(path, fInfoLevelId, lpFindFileData, fSearchOp, lpSearchFilter, dwAdditionalFlags);
    }, "VfsHook::hkFindFirstFileExW");
}

// Intercepts engine OpenGenieFile to serve readable loose mod overrides ahead of packed archives.
void* __cdecl VfsHook::hkOpenGenieFile(
    const char* path,
    std::uint32_t openFlags,
    std::uint32_t arg2,
    std::uint32_t arg3,
    std::uint32_t* outArg4)
{
    auto orig = reinterpret_cast<OpenGenieFileFn>(get()._hookOpenGenieFile.getOriginal());
    if (!orig)
        return nullptr;

    if (t_reentrancyGuard || !path || (openFlags & VfsOverrideManager::kOpenFlagWrite) != 0u)
        return orig(path, openFlags, arg2, arg3, outArg4);

    std::string overridePath;
    std::uint32_t redirectedFlags = openFlags;
    bool redirected = false;
    void* redirectedResult = nullptr;

    {
        ReentrancyScope guard;
        const bool executed = CrashHandler::runGuarded([&]() {
            try {
                std::string requestedPath;
                requestedPath.reserve(260);
                std::size_t len = 0;
                while (len < kMaxSafePathChars && path[len] != '\0') {
                    requestedPath.push_back(path[len]);
                    ++len;
                }
                if (len == 0 || len == kMaxSafePathChars)
                    return;

                const auto decision = VfsOverrideManager::get().decideLooseOpen(
                    requestedPath, openFlags, true);
                traceTexture("VfsHook::hkOpenGenieFile", requestedPath, decision.redirect);
                if (!decision.redirect)
                    return;

                overridePath = decision.resolvedPath.string();
                redirectedFlags = decision.openFlags;
                redirected = !overridePath.empty();
            } catch (...) {
                redirected = false;
            }
        }, "VfsHook::hkOpenGenieFile");

        if (executed && redirected)
            redirectedResult = orig(overridePath.c_str(), redirectedFlags, arg2, arg3, outArg4);
    }

    if (redirectedResult != nullptr)
        return redirectedResult;

    return orig(path, openFlags, arg2, arg3, outArg4);
}

} // namespace crabe::infrastructure
