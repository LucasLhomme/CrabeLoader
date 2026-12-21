cmake_minimum_required(VERSION 3.21)

# Read VERSION file as the single source of truth
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" CRABELOADER_VERSION_RAW)
string(STRIP "${CRABELOADER_VERSION_RAW}" CRABELOADER_VERSION)

project(CrabeLoader VERSION ${CRABELOADER_VERSION} LANGUAGES C CXX)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/include/shared/version.hpp.in"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/shared/version.hpp"
    @ONLY
)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/version.rc.in"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/version.rc"
    @ONLY
)

# The build label (include/shared/build_info.hpp): restamped at every build, so two
# builds never look alike in the log, the overlay or a crash report. A release
# build (the release workflow) is labelled with the plain version.
option(CRABELOADER_RELEASE_BUILD "Label this build as a release (plain version) instead of a development build." OFF)
set(CRABE_BUILD_STAMP_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(CRABE_BUILD_STAMP_COMMAND
    "${CMAKE_COMMAND}"
    "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
    "-DOUTPUT_DIR=${CRABE_BUILD_STAMP_DIR}"
    "-DVERSION=${CRABELOADER_VERSION}"
    "-DRELEASE=${CRABELOADER_RELEASE_BUILD}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_stamp.cmake"
)
execute_process(COMMAND ${CRABE_BUILD_STAMP_COMMAND})
add_custom_target(crabe_build_stamp
    COMMAND ${CRABE_BUILD_STAMP_COMMAND}
    BYPRODUCTS "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp" "${CRABE_BUILD_STAMP_DIR}/build_stamp.h"
    COMMENT "Stamping the build label"
    VERBATIM
)

option(CRABELOADER_AS_SHARED "Build CrabeLoader as a shared library (DLL)." OFF)
option(CRABELOADER_BUILD_IMGUI "Build bundled Dear ImGui sources/backends." ON)
option(CRABELOADER_BUILD_TESTS "Build the unit test suite." OFF)
option(CRABELOADER_BUILD_CLI "Build crabe-cli, the offline mod-authoring tool." OFF)
option(CRABELOADER_BUILD_INSTALLER "Build CrabeInstaller.exe, the one-click installer." OFF)
option(CRABELOADER_INSTALLER_EMBED_DLL "Embed CrabeLoader.asi and dinput8.dll inside CrabeInstaller.exe (needs CRABELOADER_AS_SHARED)." ON)

# The test suite exercises the real crabe-cli.exe (new-mod's scaffold is fed
# straight into validate, end to end), so a test build needs it regardless of
# what the option above says. This does not change what a plain `-DCRABELOADER_
# BUILD_TESTS=OFF` configuration produces: crabe-cli stays off there unless
# asked for explicitly.
if(CRABELOADER_BUILD_TESTS)
    set(CRABELOADER_BUILD_CLI ON)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static CRT: the proxy DLL is dropped into a game folder, so it must not
# depend on a VC++ redistributable (debug or release) being installed there.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Enable multi-processor compilation (/MP) for MSVC
if(MSVC)
    add_compile_options(/MP)
endif()

include(FetchContent)

# Third-party dependencies
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

set(BUILD_TESTING OFF CACHE INTERNAL "")
set(TOML_ENABLE_TESTS OFF CACHE INTERNAL "")
set(TOML_BUILD_EXAMPLES OFF CACHE INTERNAL "")
FetchContent_Declare(
    tomlplusplus
    URL https://github.com/marzer/tomlplusplus/archive/refs/tags/v3.4.0.tar.gz
    URL_HASH SHA256=8517f65938a4faae9ccf8ebb36631a38c1cadfb5efa85d9a72e15b9e97d25155
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

FetchContent_Declare(
    minhook
    URL https://github.com/TsudaKageyu/minhook/archive/refs/tags/v1.3.3.tar.gz
    URL_HASH SHA256=5bec16358ec9086d4593124bf558635e89135abea2c76e5761ecaf09f4546b19
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR crabe-does-not-configure-minhook
)

FetchContent_Declare(
    imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.90.9.tar.gz
    URL_HASH SHA256=04943919721e874ac75a2f45e6eb6c0224395034667bf508923388afda5a50bf
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR crabe-does-not-configure-imgui
)

FetchContent_MakeAvailable(nlohmann_json tomlplusplus minhook imgui)

# Compatibility include shims for "imgui/imgui.h" and "minhook/MinHook.h"
set(CRABE_INCLUDE_SHIM_DIR "${CMAKE_CURRENT_BINARY_DIR}/include_shims")
file(WRITE "${CRABE_INCLUDE_SHIM_DIR}/imgui/imgui.h" "#pragma once\n#include <imgui.h>\n")
file(WRITE "${CRABE_INCLUDE_SHIM_DIR}/imgui/imgui_internal.h" "#pragma once\n#include <imgui_internal.h>\n")
file(WRITE "${CRABE_INCLUDE_SHIM_DIR}/imgui/imgui_impl_win32.h" "#pragma once\n#include <imgui_impl_win32.h>\n")
file(WRITE "${CRABE_INCLUDE_SHIM_DIR}/imgui/imgui_impl_dx11.h" "#pragma once\n#include <imgui_impl_dx11.h>\n")
file(WRITE "${CRABE_INCLUDE_SHIM_DIR}/minhook/MinHook.h" "#pragma once\n#include <MinHook.h>\n")
file(MAKE_DIRECTORY "${CRABE_INCLUDE_SHIM_DIR}/minhook/hde")
file(WRITE "${CRABE_INCLUDE_SHIM_DIR}/minhook/hde/hde32.h" "#pragma once\n#include \"${minhook_SOURCE_DIR}/src/hde/hde32.h\"\n")
file(WRITE "${CRABE_INCLUDE_SHIM_DIR}/minhook/hde/hde64.h" "#pragma once\n#include \"${minhook_SOURCE_DIR}/src/hde/hde64.h\"\n")

add_library(minhook STATIC
    "${minhook_SOURCE_DIR}/src/buffer.c"
    "${minhook_SOURCE_DIR}/src/hook.c"
    "${minhook_SOURCE_DIR}/src/trampoline.c"
    "${minhook_SOURCE_DIR}/src/hde/hde32.c"
    "${minhook_SOURCE_DIR}/src/hde/hde64.c"
)
target_include_directories(minhook PUBLIC
    "${minhook_SOURCE_DIR}/include"
    "${minhook_SOURCE_DIR}/src"
    "${CRABE_INCLUDE_SHIM_DIR}"
)
if(MSVC)
    target_compile_options(minhook PRIVATE /W0)
else()
    target_compile_options(minhook PRIVATE -w)
endif()

if(CRABELOADER_BUILD_IMGUI)
    add_library(imgui STATIC
        "${imgui_SOURCE_DIR}/imgui.cpp"
        "${imgui_SOURCE_DIR}/imgui_draw.cpp"
        "${imgui_SOURCE_DIR}/imgui_tables.cpp"
        "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
        "${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp"
        "${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp"
    )
    target_include_directories(imgui PUBLIC
        "${imgui_SOURCE_DIR}"
        "${imgui_SOURCE_DIR}/backends"
        "${CRABE_INCLUDE_SHIM_DIR}"
    )
    target_link_libraries(imgui PUBLIC
        d3d11
    )
    if(MSVC)
        target_compile_options(imgui PRIVATE /utf-8 /W0)
    else()
        target_compile_options(imgui PRIVATE -w)
    endif()
endif()


set(CRABELOADER_CORE_SOURCES
    src/main.cpp
    src/version.rc

    # Presentation Layer
    src/presentation/render/overlay.cpp
    src/presentation/render/render_hook.cpp
    src/presentation/input/input_hook.cpp
    src/presentation/input/pad_state.cpp
    src/presentation/input/input_remap.cpp
    src/presentation/input/input_remap_natives.cpp
    src/presentation/input/dinput_hook.cpp
    src/presentation/render/imgui_bindings.cpp
    src/presentation/render/draw_buffer.cpp
    src/presentation/render/texture_cache.cpp

    # Application Layer
    src/application/loader/loader.cpp
    src/application/loader/loader_content.cpp
    src/application/scripting/gateway.cpp
    src/application/scripting/lua_runtime.cpp
    src/application/scripting/lua_natives.cpp
    src/application/loader/mod_manager.cpp
    src/application/plugins/plugin_api.cpp
    src/application/plugins/plugin_host.cpp
    src/application/updates/update_checker.cpp
    src/application/updates/update_launcher.cpp

    # Domain Layer
    src/domain/mods/semver.cpp
    src/domain/mods/mod_manifest.cpp
    src/domain/mods/mod_id.cpp
    src/domain/mods/mod_entry.cpp
    src/domain/mods/dependency_resolver.cpp
    src/domain/game_profile.cpp
    src/domain/mods/reload_generation.cpp
    src/domain/runtime/config.cpp
    src/domain/runtime/asi_plugins.cpp
    src/domain/runtime/update_check.cpp

    # Infrastructure Layer
    src/infrastructure/diagnostics/crash_handler.cpp
    src/infrastructure/diagnostics/crash_reporter.cpp
    src/infrastructure/hooking/memory.cpp
    src/infrastructure/engine/game_profile_detect.cpp
    src/infrastructure/hooking/hook.cpp
    src/infrastructure/hooking/hook_registry.cpp
    src/infrastructure/hooking/minhook_backend.cpp
    src/infrastructure/hooking/code_cave.cpp
    src/infrastructure/engine/engine_actors.cpp
    src/infrastructure/engine/engine_avatar.cpp
    src/infrastructure/engine/engine_free_camera.cpp
    src/infrastructure/engine/engine_gateway.cpp
    src/infrastructure/engine/engine_kinematics.cpp
    src/infrastructure/engine/engine_meridian.cpp
    src/infrastructure/engine/engine_resolution.cpp
    src/infrastructure/engine/engine_startup.cpp
    src/infrastructure/patch/patch_resolution.cpp
    src/infrastructure/patch/patch_borderless.cpp
    src/infrastructure/patch/patch_keybind.cpp
    src/infrastructure/patch/patch_wwise_music.cpp
    src/infrastructure/patch/patch_bone_palette.cpp
    src/infrastructure/patch/patch_purecall_watch.cpp
    src/infrastructure/engine/engine_shaders.cpp
    src/infrastructure/engine/engine_asset_loader.cpp
    src/infrastructure/engine/engine_sky.cpp
    src/infrastructure/engine/engine_script_call.cpp
    src/infrastructure/scripting/script_call.cpp
    src/infrastructure/scripting/script_natives.cpp
    src/infrastructure/hooking/message_hook.cpp
    src/infrastructure/scripting/lua_call.cpp
    src/infrastructure/scripting/lua_symbols.cpp
    src/infrastructure/vfs/vfs_override_manager.cpp
    src/infrastructure/vfs/vfs_hook.cpp
    src/infrastructure/runtime/http_redirect_rules.cpp
    src/infrastructure/runtime/http_redirect.cpp
    src/infrastructure/runtime/update_services.cpp
    src/infrastructure/runtime/loader_instance.cpp
    src/infrastructure/runtime/asi_loader.cpp
    src/infrastructure/hooking/entry_point_hook.cpp

    # Shared Layer
    src/shared/logger.cpp
    src/shared/version.cpp
    src/shared/keybind_names.cpp
    src/shared/loader_marker.cpp
)

set(CRABELOADER_SOURCES
    ${CRABELOADER_CORE_SOURCES}
)

if(CRABELOADER_AS_SHARED)
    add_library(${PROJECT_NAME} SHARED ${CRABELOADER_SOURCES})
    # The loader is an .asi plugin: the bootstrap dinput8.dll below loads it,
    # and so does any other ASI loader. proxy.hpp keeps the Bink exports, so the
    # same file still works as the bink2w32.dll of a 1.x install.
    set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "CrabeLoader" SUFFIX ".asi")

    # The game imports dinput8.dll and Windows looks in the game folder first:
    # this small DLL answers as dinput8.dll, forwards DirectInput to the system
    # copy, and starts CrabeLoader.asi at the game's entry point.
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/src/bootstrap/bootstrap.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/bootstrap/bootstrap.rc"
        @ONLY
    )
    add_library(CrabeBootstrap SHARED
        src/bootstrap/bootstrap_main.cpp
        src/bootstrap/load_loader.cpp
        src/bootstrap/dinput8_proxy.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/bootstrap/bootstrap.rc"
    )
    set_target_properties(CrabeBootstrap PROPERTIES OUTPUT_NAME "dinput8")
    target_include_directories(CrabeBootstrap PRIVATE include "${CRABE_BUILD_STAMP_DIR}")
    add_dependencies(CrabeBootstrap crabe_build_stamp)
    target_compile_definitions(CrabeBootstrap PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    if(MSVC)
        target_compile_options(CrabeBootstrap PRIVATE /W4 /utf-8)
    endif()
else()
    add_executable(${PROJECT_NAME} ${CRABELOADER_SOURCES})
endif()

target_include_directories(${PROJECT_NAME}
    PRIVATE
        include
        include/presentation
        include/application
        include/domain
        include/infrastructure
        include/shared
        src
)

target_compile_definitions(${PROJECT_NAME}
    PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
)

target_sources(${PROJECT_NAME} PRIVATE "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp")
target_include_directories(${PROJECT_NAME} PRIVATE "${CRABE_BUILD_STAMP_DIR}")
add_dependencies(${PROJECT_NAME} crabe_build_stamp)

# Embedded Lua API generation
find_package(Python3 COMPONENTS Interpreter REQUIRED)
file(GLOB CRABELOADER_API_LUA_FILES
    CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/api/*.lua"
)
execute_process(
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_api.py"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_SOURCE_DIR}/include/application/embedded_api.hpp"
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_api.py"
    DEPENDS ${CRABELOADER_API_LUA_FILES} "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_api.py"
    COMMENT "Embedding Lua API modules into embedded_api.hpp..."
)
add_custom_target(generate_embedded_api
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/include/application/embedded_api.hpp"
)
add_dependencies(${PROJECT_NAME} generate_embedded_api)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W4 /utf-8)
else()
    target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wextra -Wpedantic)
endif()

# The crash reporter's stack walk, symbol lookup and MiniDumpWriteDump. Needed
# whether or not Dear ImGui is built, so it is stated outside the block below.
# src/infrastructure/diagnostics/crash_reporter.cpp also carries a #pragma comment(lib) for
# it, so that the test suite and the crash probe -- which compile that
# translation unit without going through this target -- link it too.
target_link_libraries(${PROJECT_NAME}
    PRIVATE
        dbghelp
        nlohmann_json::nlohmann_json
        tomlplusplus::tomlplusplus
        minhook
)

if(CRABELOADER_BUILD_IMGUI)
    target_link_libraries(${PROJECT_NAME}
        PRIVATE
            imgui
            d3d11
            dxgi
            d3dcompiler
            user32
            gdi32
            winhttp
            ole32
            windowscodecs
    )
endif()

# ---------------------------------------------------------------------------
# crabe-cli -- an offline console tool for mod authors (new-mod, validate,
# resolve, check-api). It links the domain layer only: manifest parsing,
# SemVer and the dependency resolver, plus the "shared" layer domain already
# sits on top of. No Win32 API, no Direct3D, no Dear ImGui, no Lua runtime --
# see tests/resolver_purity.cmake, which audits every one of its translation
# units the same way it already audits dependency_resolver.cpp.
#
# Off by default so a plain configure still produces exactly the one artefact
# (bink2w32.dll or the .exe fallback) it always has; CRABELOADER_BUILD_TESTS
# turns it on above because the test suite drives the real binary.
# ---------------------------------------------------------------------------
if(CRABELOADER_BUILD_CLI)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)

    # check-api's ground truth is docs/crabe_api.def.lua; embedding a copy
    # (mirroring generate_embedded_api below, kept separate because that one
    # feeds the shipped DLL) means crabe-cli.exe can check a mod against it
    # from anywhere, without the CrabeLoader source tree nearby. `--api-def`
    # can still point check-api at a different file at run time.
    set(CRABE_CLI_API_DEF_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/include/cli/embedded_api_def.hpp")
    add_custom_command(
        OUTPUT "${CRABE_CLI_API_DEF_HEADER}"
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_api_def.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/docs/crabe_api.def.lua" "${CRABE_CLI_API_DEF_HEADER}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/docs/crabe_api.def.lua"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_api_def.py"
        COMMENT "Embedding docs/crabe_api.def.lua for crabe-cli check-api..."
    )
    add_custom_target(generate_cli_api_def DEPENDS "${CRABE_CLI_API_DEF_HEADER}")

    add_executable(crabe-cli
        src/cli/main.cpp
        src/cli/mod_scaffold.cpp
        src/cli/validate_command.cpp
        src/cli/resolve_command.cpp
        src/cli/check_api.cpp
        src/cli/lua_call_scan.cpp

        src/domain/runtime/asi_plugins.cpp
        src/domain/runtime/config.cpp
        src/domain/mods/semver.cpp
        src/domain/mods/mod_manifest.cpp
        src/domain/mods/mod_id.cpp
        src/domain/mods/mod_entry.cpp
        src/domain/mods/dependency_resolver.cpp
        src/shared/version.cpp
    )
    add_dependencies(crabe-cli generate_cli_api_def)

    # include/ alone: no src/, no imgui, no minhook, no Lua. Mirrors
    # crabe_resolver_pure's own include directories in tests/CMakeLists.txt.
    target_include_directories(crabe-cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_link_libraries(crabe-cli PRIVATE nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus)

    target_compile_definitions(crabe-cli
        PRIVATE
            _CRT_SECURE_NO_WARNINGS
            CRABE_CLI_VERSION="${CRABELOADER_VERSION}"
    )

    if(MSVC)
        target_compile_options(crabe-cli PRIVATE /W4 /utf-8)
    else()
        target_compile_options(crabe-cli PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

add_executable(test_cli_validate
    tests/cpp/test_cli_validate.cpp
    src/cli/validate_command.cpp
    src/domain/runtime/asi_plugins.cpp
    src/domain/runtime/config.cpp
    src/domain/mods/mod_entry.cpp
    src/domain/mods/mod_manifest.cpp
    src/domain/mods/mod_id.cpp
    src/domain/mods/semver.cpp
    src/shared/version.cpp
)
target_include_directories(test_cli_validate PRIVATE include)
target_link_libraries(test_cli_validate PRIVATE nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus)
target_compile_definitions(test_cli_validate PRIVATE _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(test_cli_validate PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_cli_validate PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_vfs_override
    tests/cpp/test_vfs_override.cpp
    src/domain/runtime/config.cpp
    src/domain/game_profile.cpp
    src/infrastructure/vfs/vfs_override_manager.cpp
    src/shared/logger.cpp
    src/shared/version.cpp
)
target_include_directories(test_vfs_override PRIVATE
    include
    include/domain
    include/infrastructure
    include/shared
    src
)
target_link_libraries(test_vfs_override PRIVATE
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
)
target_compile_definitions(test_vfs_override PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
if(MSVC)
    target_compile_options(test_vfs_override PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_vfs_override PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_chunk_patches
    tests/cpp/test_chunk_patches.cpp
    src/application/loader/loader_content.cpp
    src/application/scripting/gateway.cpp
    src/shared/logger.cpp
    src/shared/version.cpp
)
target_include_directories(test_chunk_patches PRIVATE
    include
    include/application
    include/domain
    include/shared
    src
)
target_link_libraries(test_chunk_patches PRIVATE nlohmann_json::nlohmann_json)
target_compile_definitions(test_chunk_patches PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
if(MSVC)
    target_compile_options(test_chunk_patches PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_chunk_patches PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_igp_custom_skus
    tests/cpp/test_igp_custom_skus.cpp
    src/application/scripting/gateway.cpp
    src/domain/runtime/config.cpp
    src/domain/game_profile.cpp
)
target_include_directories(test_igp_custom_skus PRIVATE
    include
    include/application
    include/domain
    include/shared
    src
)
target_link_libraries(test_igp_custom_skus PRIVATE
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
)
target_compile_definitions(test_igp_custom_skus PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
if(MSVC)
    target_compile_options(test_igp_custom_skus PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_igp_custom_skus PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_wwise_music
    tests/cpp/test_wwise_music.cpp
    src/domain/runtime/config.cpp
    src/domain/game_profile.cpp
)
target_include_directories(test_wwise_music PRIVATE
    include
    include/domain
    include/infrastructure
    include/shared
    src
)
target_link_libraries(test_wwise_music PRIVATE
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
)
target_compile_definitions(test_wwise_music PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
if(MSVC)
    target_compile_options(test_wwise_music PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_wwise_music PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_purecall_watch
    tests/cpp/test_purecall_watch.cpp
    src/domain/runtime/config.cpp
    src/domain/game_profile.cpp
)
target_include_directories(test_purecall_watch PRIVATE
    include
    include/domain
    include/infrastructure
    include/shared
    src
)
target_link_libraries(test_purecall_watch PRIVATE
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
)
target_compile_definitions(test_purecall_watch PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
if(MSVC)
    target_compile_options(test_purecall_watch PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_purecall_watch PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_bone_palette
    tests/cpp/test_bone_palette.cpp
    src/infrastructure/patch/patch_bone_palette.cpp
    src/infrastructure/hooking/hook.cpp
    src/infrastructure/hooking/hook_registry.cpp
    src/infrastructure/hooking/minhook_backend.cpp
    src/infrastructure/hooking/code_cave.cpp
    src/infrastructure/hooking/memory.cpp
    src/infrastructure/diagnostics/crash_handler.cpp
    src/infrastructure/diagnostics/crash_reporter.cpp
    src/domain/runtime/config.cpp
    src/shared/logger.cpp
    src/shared/version.cpp
    "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp"
)
add_dependencies(test_bone_palette crabe_build_stamp)
target_include_directories(test_bone_palette PRIVATE
    include
    include/domain
    include/infrastructure
    include/shared
    src
    "${CRABE_BUILD_STAMP_DIR}"
)
target_link_libraries(test_bone_palette PRIVATE
    d3d11
    dbghelp
    minhook
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
)
target_compile_definitions(test_bone_palette PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
if(MSVC)
    target_compile_options(test_bone_palette PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_bone_palette PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_input_remap
    tests/cpp/test_input_remap.cpp
    src/presentation/input/input_remap.cpp
)
target_include_directories(test_input_remap PRIVATE
    include
)
if(MSVC)
    target_compile_options(test_input_remap PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_input_remap PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_hook_registry
    tests/cpp/test_hook_registry.cpp
    src/infrastructure/hooking/hook_registry.cpp
    src/shared/logger.cpp
)
target_include_directories(test_hook_registry PRIVATE
    include
    include/infrastructure
    include/shared
    src
)
if(MSVC)
    target_compile_options(test_hook_registry PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_hook_registry PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_http_redirect
    tests/cpp/test_http_redirect.cpp
    src/infrastructure/runtime/http_redirect_rules.cpp
)
target_include_directories(test_http_redirect PRIVATE
    include
)
if(MSVC)
    target_compile_options(test_http_redirect PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_http_redirect PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_memory
    tests/cpp/test_memory.cpp
    src/infrastructure/hooking/memory.cpp
)
target_include_directories(test_memory PRIVATE
    include
)
target_compile_definitions(test_memory PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
if(MSVC)
    target_compile_options(test_memory PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_memory PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_draw_primitives
    tests/cpp/test_draw_primitives.cpp
    src/presentation/render/draw_buffer.cpp
    src/presentation/input/pad_state.cpp
)
target_include_directories(test_draw_primitives PRIVATE
    include
)
target_compile_definitions(test_draw_primitives PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
target_link_libraries(test_draw_primitives PRIVATE
    imgui
)
if(MSVC)
    target_compile_options(test_draw_primitives PRIVATE /utf-8)
endif()

add_executable(crabe_fate
    tests/cpp/crabe_fate_main.cpp
    src/infrastructure/vfs/vfs_override_manager.cpp
    src/domain/mods/dependency_resolver.cpp
    src/domain/mods/mod_manifest.cpp
    src/domain/mods/mod_id.cpp
    src/domain/mods/semver.cpp
    src/shared/logger.cpp
    src/shared/version.cpp
)
target_include_directories(crabe_fate PRIVATE
    include
    include/domain
    include/infrastructure
    include/shared
    src
)
target_compile_definitions(crabe_fate PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
target_link_libraries(crabe_fate PRIVATE
    nlohmann_json::nlohmann_json
)
if(MSVC)
    target_compile_options(crabe_fate PRIVATE /W4 /utf-8)
else()
    target_compile_options(crabe_fate PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_telemetry
    tests/cpp/test_telemetry.cpp
    src/infrastructure/diagnostics/telemetry_monitor.cpp
)
target_include_directories(test_telemetry PRIVATE
    include
    include/infrastructure
    include/shared
    src
)
target_compile_definitions(test_telemetry PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
target_link_libraries(test_telemetry PRIVATE
    nlohmann_json::nlohmann_json
)
if(MSVC)
    target_compile_options(test_telemetry PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_telemetry PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# CrabeInstaller -- the one-click installer. It shares nothing with the loader
# but include/shared/version.hpp: it is a plain Win32 program that decides what
# it may do to a game folder (install_plan) and then does it (game_installer).
# The same sources feed test_installer, which drives the real file operations
# in a temporary folder.
# ---------------------------------------------------------------------------
set(CRABE_INSTALLER_CORE_SOURCES
    src/installer/install_plan.cpp
    src/installer/sha256.cpp
    src/installer/game_installer.cpp
    src/installer/mods_readme.cpp
    src/installer/steam_locator.cpp
    src/shared/loader_marker.cpp
)

add_executable(test_installer
    tests/cpp/test_installer.cpp
    ${CRABE_INSTALLER_CORE_SOURCES}
    src/infrastructure/runtime/loader_instance.cpp
)
target_include_directories(test_installer PRIVATE
    include
    include/shared
    src
)
target_compile_definitions(test_installer PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
if(MSVC)
    target_compile_options(test_installer PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_installer PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_hash_key_and_script_call
    tests/cpp/test_hash_key_and_script_call.cpp
    src/infrastructure/scripting/script_call.cpp
    src/infrastructure/diagnostics/crash_handler.cpp
    src/infrastructure/diagnostics/crash_reporter.cpp
    src/infrastructure/hooking/hook_registry.cpp
    src/shared/logger.cpp
    src/shared/version.cpp
    "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp"
)
add_dependencies(test_hash_key_and_script_call crabe_build_stamp)
target_include_directories(test_hash_key_and_script_call PRIVATE
    include
    include/infrastructure
    include/shared
    src
    "${CRABE_BUILD_STAMP_DIR}"
)
target_link_libraries(test_hash_key_and_script_call PRIVATE dbghelp nlohmann_json::nlohmann_json)
target_compile_definitions(test_hash_key_and_script_call PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
if(MSVC)
    target_compile_options(test_hash_key_and_script_call PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_hash_key_and_script_call PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_crash_reporter
    tests/cpp/test_crash_reporter.cpp
    src/infrastructure/diagnostics/crash_reporter.cpp
    src/infrastructure/diagnostics/crash_handler.cpp
    src/infrastructure/hooking/hook_registry.cpp
    src/shared/logger.cpp
    src/shared/version.cpp
    "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp"
)
add_dependencies(test_crash_reporter crabe_build_stamp)
target_include_directories(test_crash_reporter PRIVATE
    include
    include/infrastructure
    include/shared
    src
    "${CRABE_BUILD_STAMP_DIR}"
)
target_link_libraries(test_crash_reporter PRIVATE dbghelp nlohmann_json::nlohmann_json)
target_compile_definitions(test_crash_reporter PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
if(MSVC)
    target_compile_options(test_crash_reporter PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_crash_reporter PRIVATE -Wall -Wextra -Wpedantic)
endif()

# test_asi_plugins loads three real plugins built here: asi_probe starts and drives the plugin API,
# asi_probe_refuses returns FALSE from DllMain, asi_probe_init_crash faults in CrabePluginInit.
foreach(probe IN ITEMS asi_probe asi_probe_refuses asi_probe_init_crash)
    add_library(${probe} SHARED tests/cpp/asi_probe.cpp)
    target_include_directories(${probe} PRIVATE include)
    set_target_properties(${probe} PROPERTIES SUFFIX ".asi" PREFIX "")
    if(probe STREQUAL "asi_probe_refuses")
        target_compile_definitions(${probe} PRIVATE CRABE_ASI_PROBE_REFUSES=1)
    elseif(probe STREQUAL "asi_probe_init_crash")
        target_compile_definitions(${probe} PRIVATE CRABE_ASI_PROBE_INIT_CRASHES=1)
    endif()
endforeach()

# test_build_info checks the label this very build was stamped with.
add_executable(test_build_info
    tests/cpp/test_build_info.cpp
    "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp"
    src/shared/version.cpp
)
add_dependencies(test_build_info crabe_build_stamp)
target_include_directories(test_build_info PRIVATE include)
if(MSVC)
    target_compile_options(test_build_info PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_build_info PRIVATE -Wall -Wextra -Wpedantic)
endif()

# test_bootstrap starts a probe as CrabeLoader.asi the way the bootstrap dinput8.dll does,
# and checks every outcome it reports: started, missing, refused, crashed.
add_executable(test_bootstrap
    tests/cpp/test_bootstrap.cpp
    src/bootstrap/load_loader.cpp
    src/shared/loader_marker.cpp
)
add_dependencies(test_bootstrap asi_probe asi_probe_refuses asi_probe_init_crash)
target_include_directories(test_bootstrap PRIVATE include)
target_compile_definitions(test_bootstrap PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
    target_compile_options(test_bootstrap PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_bootstrap PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(test_asi_plugins
    tests/cpp/test_asi_plugins.cpp
    src/domain/runtime/asi_plugins.cpp
    src/domain/runtime/config.cpp
    src/domain/mods/mod_manifest.cpp
    src/domain/mods/mod_id.cpp
    src/domain/mods/semver.cpp
    src/infrastructure/runtime/asi_loader.cpp
    src/application/plugins/plugin_api.cpp
    src/shared/loader_marker.cpp
    src/shared/logger.cpp
    src/shared/version.cpp
)
add_dependencies(test_asi_plugins asi_probe asi_probe_refuses asi_probe_init_crash)
target_include_directories(test_asi_plugins PRIVATE
    include
    include/domain
    include/shared
    src
)
target_compile_definitions(test_asi_plugins PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
target_link_libraries(test_asi_plugins PRIVATE
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
)
if(MSVC)
    target_compile_options(test_asi_plugins PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_asi_plugins PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(CRABELOADER_BUILD_INSTALLER)
    set(CRABE_INSTALLER_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/installer")
    set(CRABE_INSTALLER_EMBED OFF)
    if(CRABELOADER_INSTALLER_EMBED_DLL AND CRABELOADER_AS_SHARED)
        set(CRABE_INSTALLER_EMBED ON)
    endif()

    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/src/installer/installer.rc.in"
        "${CRABE_INSTALLER_GEN_DIR}/installer.rc"
        @ONLY
    )
    if(CRABE_INSTALLER_EMBED)
        file(GENERATE
            OUTPUT "${CRABE_INSTALLER_GEN_DIR}/$<CONFIG>/payload.rc"
            CONTENT "101 RCDATA \"$<TARGET_FILE:${PROJECT_NAME}>\"\n102 RCDATA \"$<TARGET_FILE:CrabeBootstrap>\"\n"
        )
    else()
        file(GENERATE
            OUTPUT "${CRABE_INSTALLER_GEN_DIR}/$<CONFIG>/payload.rc"
            CONTENT "/* no embedded payload: the installer looks for CrabeLoader.asi and dinput8.dll beside itself */\n"
        )
    endif()

    add_executable(CrabeInstaller WIN32
        src/installer/main.cpp
        ${CRABE_INSTALLER_CORE_SOURCES}
        src/installer/installer.manifest
        "${CRABE_INSTALLER_GEN_DIR}/installer.rc"
    )
    target_include_directories(CrabeInstaller PRIVATE
        include
        include/shared
        src
        "${CRABE_INSTALLER_GEN_DIR}/$<CONFIG>"
    )
    target_compile_definitions(CrabeInstaller PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE
        _CRT_SECURE_NO_WARNINGS
    )
    if(MSVC)
        target_compile_options(CrabeInstaller PRIVATE /W4 /utf-8)
    else()
        target_compile_options(CrabeInstaller PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    if(CRABE_INSTALLER_EMBED)
        add_dependencies(CrabeInstaller ${PROJECT_NAME} CrabeBootstrap)
        add_custom_command(TARGET CrabeInstaller PRE_BUILD
            COMMAND ${CMAKE_COMMAND} -E touch "${CRABE_INSTALLER_GEN_DIR}/installer.rc"
            COMMENT "Refreshing the embedded CrabeLoader.asi and dinput8.dll"
        )
    endif()
endif()

add_executable(test_update_checker
    tests/cpp/test_update_checker.cpp
    src/application/updates/update_checker.cpp
    src/domain/runtime/update_check.cpp
    src/domain/mods/semver.cpp
    src/domain/runtime/config.cpp
    src/shared/logger.cpp
    src/shared/version.cpp
)
target_include_directories(test_update_checker PRIVATE
    include
    include/application
    include/domain
    include/shared
    src
)
target_compile_definitions(test_update_checker PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
target_link_libraries(test_update_checker PRIVATE
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
)
if(MSVC)
    target_compile_options(test_update_checker PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_update_checker PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(update_probe
    tests/cpp/update_probe.cpp
    src/application/updates/update_checker.cpp
    src/infrastructure/runtime/update_services.cpp
    src/domain/runtime/update_check.cpp
    src/domain/mods/semver.cpp
    src/shared/logger.cpp
    src/shared/version.cpp
)
target_include_directories(update_probe PRIVATE
    include
    include/application
    include/domain
    include/infrastructure
    include/shared
    src
)
target_compile_definitions(update_probe PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
target_link_libraries(update_probe PRIVATE
    nlohmann_json::nlohmann_json
)
if(MSVC)
    target_compile_options(update_probe PRIVATE /W4 /utf-8)
else()
    target_compile_options(update_probe PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# crabe_lua -- standalone Lua 5.1.5 interpreter used to execute the Lua API
# test suite (tests/lua/run_tests.lua) offline without requiring the game.
# ---------------------------------------------------------------------------
FetchContent_Declare(lua51
    URL https://www.lua.org/ftp/lua-5.1.5.tar.gz
    URL_HASH SHA256=2640fc56a795f29d28ef15e13c34a47e223960b0240e8cb0a82d9b0738695333
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR crabe-does-not-configure-lua
)
FetchContent_MakeAvailable(lua51)

set(CRABELOADER_LUA_SRC_DIR "${lua51_SOURCE_DIR}/src")
file(GLOB CRABELOADER_LUA_SOURCES "${CRABELOADER_LUA_SRC_DIR}/*.c")
list(REMOVE_ITEM CRABELOADER_LUA_SOURCES
    "${CRABELOADER_LUA_SRC_DIR}/lua.c"
    "${CRABELOADER_LUA_SRC_DIR}/luac.c"
    "${CRABELOADER_LUA_SRC_DIR}/print.c"
)

add_library(crabe_lua51 STATIC ${CRABELOADER_LUA_SOURCES})
target_include_directories(crabe_lua51 PUBLIC "${CRABELOADER_LUA_SRC_DIR}")
target_compile_definitions(crabe_lua51 PRIVATE _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(crabe_lua51 PRIVATE /W0)
else()
    target_compile_options(crabe_lua51 PRIVATE -w)
endif()

add_executable(crabe_lua "${CRABELOADER_LUA_SRC_DIR}/lua.c")
target_link_libraries(crabe_lua PRIVATE crabe_lua51)
target_compile_definitions(crabe_lua PRIVATE _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(crabe_lua PRIVATE /W0)
else()
    target_compile_options(crabe_lua PRIVATE -w)
endif()

enable_testing()
add_test(NAME test_cli_validate COMMAND test_cli_validate)
add_test(NAME test_vfs_override COMMAND test_vfs_override)
add_test(NAME test_chunk_patches COMMAND test_chunk_patches)
add_test(NAME test_igp_custom_skus COMMAND test_igp_custom_skus)
add_test(NAME test_wwise_music COMMAND test_wwise_music)
add_test(NAME test_purecall_watch COMMAND test_purecall_watch)
add_test(NAME test_bone_palette COMMAND test_bone_palette)
add_test(NAME test_input_remap COMMAND test_input_remap)
add_test(NAME test_hook_registry COMMAND test_hook_registry)
add_test(NAME test_memory COMMAND test_memory)
add_test(NAME test_draw_primitives COMMAND test_draw_primitives)
add_test(NAME test_telemetry COMMAND test_telemetry)
add_test(NAME test_update_checker COMMAND test_update_checker)
add_test(NAME test_installer COMMAND test_installer)
add_test(NAME test_crash_reporter COMMAND test_crash_reporter)
add_test(NAME test_hash_key_and_script_call COMMAND test_hash_key_and_script_call)
add_test(NAME test_build_info COMMAND test_build_info)
add_test(NAME test_bootstrap COMMAND test_bootstrap $<TARGET_FILE:asi_probe> $<TARGET_FILE:asi_probe_refuses>
    $<TARGET_FILE:asi_probe_init_crash>)
add_test(NAME test_asi_plugins COMMAND test_asi_plugins $<TARGET_FILE:asi_probe> $<TARGET_FILE:asi_probe_refuses>
    $<TARGET_FILE:asi_probe_init_crash>)
add_test(NAME crabe_fate COMMAND crabe_fate)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
    add_test(NAME test_lua_suite COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_lua_tests.py")
endif()

