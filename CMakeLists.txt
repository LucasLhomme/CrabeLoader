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
    src/presentation/render/world_renderer_3d.cpp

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
    src/domain/mods/mod_discovery.cpp
    src/domain/mods/dependency_resolver.cpp
    src/domain/game_profile.cpp
    src/domain/mods/reload_generation.cpp
    src/domain/runtime/config.cpp
    src/domain/runtime/asi_plugins.cpp
    src/domain/runtime/update_check.cpp

    # Infrastructure Layer
    src/infrastructure/diagnostics/crash_handler.cpp
    src/infrastructure/diagnostics/crash_sink.cpp
    src/infrastructure/diagnostics/crash_stackwalk.cpp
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
    src/infrastructure/engine/engine_lights.cpp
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
        src/domain/mods/mod_discovery.cpp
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

enable_testing()

# Adds a C++ test or probe executable with consistent include paths, warnings, and CTest wiring.
function(crabe_add_test_target targetName)
    set(options NO_TEST NO_WIN32_DEFS UTF8_ONLY)
    set(multiValueArgs SOURCES INCLUDES LIBS DEFS DEPENDS TEST_ARGS)
    cmake_parse_arguments(TEST_ARG "${options}" "" "${multiValueArgs}" ${ARGN})

    add_executable(${targetName} ${TEST_ARG_SOURCES})
    if(TEST_ARG_DEPENDS)
        add_dependencies(${targetName} ${TEST_ARG_DEPENDS})
    endif()
    if(TEST_ARG_INCLUDES)
        target_include_directories(${targetName} PRIVATE ${TEST_ARG_INCLUDES})
    endif()
    if(TEST_ARG_LIBS)
        target_link_libraries(${targetName} PRIVATE ${TEST_ARG_LIBS})
    endif()

    set(compileDefs)
    if(NOT TEST_ARG_NO_WIN32_DEFS)
        list(APPEND compileDefs WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
    endif()
    if(TEST_ARG_DEFS)
        list(APPEND compileDefs ${TEST_ARG_DEFS})
    endif()
    if(compileDefs)
        target_compile_definitions(${targetName} PRIVATE ${compileDefs})
    endif()

    if(TEST_ARG_UTF8_ONLY)
        if(MSVC)
            target_compile_options(${targetName} PRIVATE /utf-8)
        endif()
    elseif(MSVC)
        target_compile_options(${targetName} PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${targetName} PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    if(NOT TEST_ARG_NO_TEST)
        add_test(NAME ${targetName} COMMAND ${targetName} ${TEST_ARG_TEST_ARGS})
    endif()
endfunction()

crabe_add_test_target(test_cli_validate
    NO_WIN32_DEFS
    SOURCES
        tests/cpp/test_cli_validate.cpp
        src/cli/validate_command.cpp
        src/domain/runtime/asi_plugins.cpp
        src/domain/runtime/config.cpp
        src/domain/mods/mod_entry.cpp
        src/domain/mods/mod_manifest.cpp
        src/domain/mods/mod_id.cpp
        src/domain/mods/semver.cpp
        src/shared/version.cpp
    INCLUDES include
    LIBS nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus
    DEFS _CRT_SECURE_NO_WARNINGS
)

crabe_add_test_target(test_vfs_override
    SOURCES
        tests/cpp/test_vfs_override.cpp
        src/domain/runtime/config.cpp
        src/domain/game_profile.cpp
        src/infrastructure/vfs/vfs_override_manager.cpp
        src/shared/logger.cpp
        src/shared/version.cpp
    INCLUDES include include/domain include/infrastructure include/shared src
    LIBS nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus
)

crabe_add_test_target(test_chunk_patches
    SOURCES
        tests/cpp/test_chunk_patches.cpp
        src/application/loader/loader_content.cpp
        src/application/scripting/gateway.cpp
        src/shared/logger.cpp
        src/shared/version.cpp
    INCLUDES include include/application include/domain include/shared src
    LIBS nlohmann_json::nlohmann_json
)

crabe_add_test_target(test_igp_custom_skus
    SOURCES
        tests/cpp/test_igp_custom_skus.cpp
        src/application/scripting/gateway.cpp
        src/domain/runtime/config.cpp
        src/domain/game_profile.cpp
    INCLUDES include include/application include/domain include/shared src
    LIBS nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus
)

crabe_add_test_target(test_wwise_music
    SOURCES
        tests/cpp/test_wwise_music.cpp
        src/domain/runtime/config.cpp
        src/domain/game_profile.cpp
    INCLUDES include include/domain include/infrastructure include/shared src
    LIBS nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus
)

crabe_add_test_target(test_purecall_watch
    SOURCES
        tests/cpp/test_purecall_watch.cpp
        src/domain/runtime/config.cpp
        src/domain/game_profile.cpp
    INCLUDES include include/domain include/infrastructure include/shared src
    LIBS nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus
)

crabe_add_test_target(test_bone_palette
    SOURCES
        tests/cpp/test_bone_palette.cpp
        src/infrastructure/patch/patch_bone_palette.cpp
        src/infrastructure/hooking/hook.cpp
        src/infrastructure/hooking/hook_registry.cpp
        src/infrastructure/hooking/minhook_backend.cpp
        src/infrastructure/hooking/code_cave.cpp
        src/infrastructure/hooking/memory.cpp
        src/infrastructure/diagnostics/crash_handler.cpp
        src/infrastructure/diagnostics/crash_sink.cpp
        src/infrastructure/diagnostics/crash_stackwalk.cpp
        src/infrastructure/diagnostics/crash_reporter.cpp
        src/domain/runtime/config.cpp
        src/shared/logger.cpp
        src/shared/version.cpp
        "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp"
    DEPENDS crabe_build_stamp
    INCLUDES include include/domain include/infrastructure include/shared src "${CRABE_BUILD_STAMP_DIR}"
    LIBS d3d11 dbghelp minhook nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus
)

crabe_add_test_target(test_input_remap
    NO_WIN32_DEFS
    SOURCES
        tests/cpp/test_input_remap.cpp
        src/presentation/input/input_remap.cpp
    INCLUDES include
)

crabe_add_test_target(test_hook_registry
    NO_WIN32_DEFS
    SOURCES
        tests/cpp/test_hook_registry.cpp
        src/infrastructure/hooking/hook_registry.cpp
        src/shared/logger.cpp
    INCLUDES include include/infrastructure include/shared src
)

crabe_add_test_target(test_http_redirect
    NO_WIN32_DEFS
    SOURCES
        tests/cpp/test_http_redirect.cpp
        src/infrastructure/runtime/http_redirect_rules.cpp
    INCLUDES include
)

crabe_add_test_target(test_memory
    SOURCES
        tests/cpp/test_memory.cpp
        src/infrastructure/hooking/memory.cpp
    INCLUDES include
)

crabe_add_test_target(test_lights
    SOURCES
        tests/cpp/test_lights.cpp
        src/infrastructure/engine/engine_lights.cpp
        src/infrastructure/engine/game_profile_detect.cpp
        src/domain/game_profile.cpp
        src/infrastructure/hooking/memory.cpp
        src/infrastructure/diagnostics/crash_handler.cpp
        src/infrastructure/diagnostics/crash_sink.cpp
        src/infrastructure/diagnostics/crash_stackwalk.cpp
        src/infrastructure/diagnostics/crash_reporter.cpp
        src/infrastructure/hooking/hook_registry.cpp
        src/shared/logger.cpp
        src/shared/version.cpp
        "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp"
    DEPENDS crabe_build_stamp
    INCLUDES include include/domain include/infrastructure include/shared src "${CRABE_BUILD_STAMP_DIR}"
    LIBS dbghelp nlohmann_json::nlohmann_json
)

crabe_add_test_target(test_kinematics
    SOURCES
        tests/cpp/test_kinematics.cpp
        src/infrastructure/engine/engine_kinematics.cpp
        src/infrastructure/scripting/script_natives.cpp
        src/infrastructure/engine/game_profile_detect.cpp
        src/domain/game_profile.cpp
        src/infrastructure/hooking/memory.cpp
        src/infrastructure/diagnostics/crash_handler.cpp
        src/infrastructure/diagnostics/crash_sink.cpp
        src/infrastructure/diagnostics/crash_stackwalk.cpp
        src/infrastructure/diagnostics/crash_reporter.cpp
        src/infrastructure/hooking/hook_registry.cpp
        src/shared/logger.cpp
        src/shared/version.cpp
        "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp"
    DEPENDS crabe_build_stamp
    INCLUDES include include/domain include/infrastructure include/shared src "${CRABE_BUILD_STAMP_DIR}"
    LIBS dbghelp nlohmann_json::nlohmann_json
)

crabe_add_test_target(test_draw_primitives
    UTF8_ONLY
    SOURCES
        tests/cpp/test_draw_primitives.cpp
        src/presentation/render/draw_buffer.cpp
        src/presentation/input/pad_state.cpp
    INCLUDES include
    LIBS imgui
)

crabe_add_test_target(crabe_fate
    SOURCES
        tests/cpp/crabe_fate_main.cpp
        src/infrastructure/vfs/vfs_override_manager.cpp
        src/domain/mods/dependency_resolver.cpp
        src/domain/mods/mod_manifest.cpp
        src/domain/mods/mod_id.cpp
        src/domain/mods/semver.cpp
        src/shared/logger.cpp
        src/shared/version.cpp
    INCLUDES include include/domain include/infrastructure include/shared src
    LIBS nlohmann_json::nlohmann_json
)

crabe_add_test_target(test_telemetry
    SOURCES
        tests/cpp/test_telemetry.cpp
        src/infrastructure/diagnostics/telemetry_monitor.cpp
    INCLUDES include include/infrastructure include/shared src
    LIBS nlohmann_json::nlohmann_json
)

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

crabe_add_test_target(test_installer
    SOURCES
        tests/cpp/test_installer.cpp
        ${CRABE_INSTALLER_CORE_SOURCES}
        src/infrastructure/runtime/loader_instance.cpp
    INCLUDES include include/shared src
)

crabe_add_test_target(test_hash_key_and_script_call
    SOURCES
        tests/cpp/test_hash_key_and_script_call.cpp
        src/infrastructure/scripting/script_call.cpp
        src/infrastructure/diagnostics/crash_handler.cpp
        src/infrastructure/diagnostics/crash_sink.cpp
        src/infrastructure/diagnostics/crash_stackwalk.cpp
        src/infrastructure/diagnostics/crash_reporter.cpp
        src/infrastructure/hooking/hook_registry.cpp
        src/shared/logger.cpp
        src/shared/version.cpp
        "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp"
    DEPENDS crabe_build_stamp
    INCLUDES include include/infrastructure include/shared src "${CRABE_BUILD_STAMP_DIR}"
    LIBS dbghelp nlohmann_json::nlohmann_json
)

crabe_add_test_target(test_crash_reporter
    SOURCES
        tests/cpp/test_crash_reporter.cpp
        src/infrastructure/diagnostics/crash_sink.cpp
        src/infrastructure/diagnostics/crash_stackwalk.cpp
        src/infrastructure/diagnostics/crash_reporter.cpp
        src/infrastructure/diagnostics/crash_handler.cpp
        src/infrastructure/hooking/hook_registry.cpp
        src/shared/logger.cpp
        src/shared/version.cpp
        "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp"
    DEPENDS crabe_build_stamp
    INCLUDES include include/infrastructure include/shared src "${CRABE_BUILD_STAMP_DIR}"
    LIBS dbghelp nlohmann_json::nlohmann_json
)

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
crabe_add_test_target(test_build_info
    NO_WIN32_DEFS
    SOURCES
        tests/cpp/test_build_info.cpp
        "${CRABE_BUILD_STAMP_DIR}/build_stamp.cpp"
        src/shared/version.cpp
    DEPENDS crabe_build_stamp
    INCLUDES include
)

# test_bootstrap starts a probe as CrabeLoader.asi the way the bootstrap dinput8.dll does,
# and checks every outcome it reports: started, missing, refused, crashed.
crabe_add_test_target(test_bootstrap
    NO_WIN32_DEFS
    SOURCES
        tests/cpp/test_bootstrap.cpp
        src/bootstrap/load_loader.cpp
        src/shared/loader_marker.cpp
    DEPENDS asi_probe asi_probe_refuses asi_probe_init_crash
    INCLUDES include
    DEFS WIN32_LEAN_AND_MEAN NOMINMAX
    TEST_ARGS
        $<TARGET_FILE:asi_probe>
        $<TARGET_FILE:asi_probe_refuses>
        $<TARGET_FILE:asi_probe_init_crash>
)

crabe_add_test_target(test_asi_plugins
    SOURCES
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
    DEPENDS asi_probe asi_probe_refuses asi_probe_init_crash
    INCLUDES include include/domain include/shared src
    LIBS nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus
    TEST_ARGS
        $<TARGET_FILE:asi_probe>
        $<TARGET_FILE:asi_probe_refuses>
        $<TARGET_FILE:asi_probe_init_crash>
)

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

crabe_add_test_target(test_update_checker
    SOURCES
        tests/cpp/test_update_checker.cpp
        src/application/updates/update_checker.cpp
        src/domain/runtime/update_check.cpp
        src/domain/mods/semver.cpp
        src/domain/runtime/config.cpp
        src/shared/logger.cpp
        src/shared/version.cpp
    INCLUDES include include/application include/domain include/shared src
    LIBS nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus
)

crabe_add_test_target(update_probe
    NO_TEST
    SOURCES
        tests/cpp/update_probe.cpp
        src/application/updates/update_checker.cpp
        src/infrastructure/runtime/update_services.cpp
        src/domain/runtime/update_check.cpp
        src/domain/mods/semver.cpp
        src/shared/logger.cpp
        src/shared/version.cpp
    INCLUDES include include/application include/domain include/infrastructure include/shared src
    LIBS nlohmann_json::nlohmann_json
)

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

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
    add_test(NAME test_lua_suite COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_lua_tests.py")
endif()

