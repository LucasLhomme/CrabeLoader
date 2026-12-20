# Private target isolates DI3 headers and namespace from DI2 upstream code.
set(DI3_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/di3")
set(DI3_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/dependencies")
set(DI3_SHIMS "${CMAKE_CURRENT_BINARY_DIR}/di3_shims")
file(MAKE_DIRECTORY "${DI3_SHIMS}/imgui" "${DI3_SHIMS}/minhook/hde")
foreach(h imgui imgui_internal imgui_impl_win32 imgui_impl_dx11)
    file(WRITE "${DI3_SHIMS}/imgui/${h}.h" "#pragma once\n#include <${h}.h>\n")
endforeach()
file(WRITE "${DI3_SHIMS}/minhook/hde/hde32.h" "#pragma once\n#include \"${CMAKE_CURRENT_SOURCE_DIR}/src/minhook/hde/hde32.h\"\n")
set(DI3_SOURCES
    src/presentation/overlay.cpp
    src/presentation/render_hook.cpp
    src/presentation/input_hook.cpp
    src/presentation/pad_state.cpp
    src/presentation/input_remap.cpp
    src/presentation/input_remap_natives.cpp
    src/presentation/dinput_hook.cpp
    src/presentation/imgui_bindings.cpp
    src/presentation/draw_buffer.cpp
    src/presentation/texture_cache.cpp
    src/application/loader.cpp
    src/application/loader_content.cpp
    src/application/gateway.cpp
    src/application/lua_runtime.cpp
    src/application/lua_natives.cpp
    src/application/plugin_api.cpp
    src/application/plugin_host.cpp
    src/application/update_checker.cpp
    src/application/update_launcher.cpp
    src/domain/semver.cpp
    src/domain/mod_manifest.cpp
    src/domain/mod_id.cpp
    src/domain/mod_entry.cpp
    src/domain/dependency_resolver.cpp
    src/domain/game_profile.cpp
    src/domain/mod_manager.cpp
    src/domain/reload_generation.cpp
    src/domain/config.cpp
    src/domain/asi_plugins.cpp
    src/domain/update_check.cpp
    src/infrastructure/crash_handler.cpp
    src/infrastructure/crash_reporter.cpp
    src/infrastructure/memory.cpp
    src/infrastructure/game_profile_detect.cpp
    src/infrastructure/hook.cpp
    src/infrastructure/hook_registry.cpp
    src/infrastructure/minhook_backend.cpp
    src/infrastructure/code_cave.cpp
    src/infrastructure/engine_actors.cpp
    src/infrastructure/engine_avatar.cpp
    src/infrastructure/engine_free_camera.cpp
    src/infrastructure/engine_gateway.cpp
    src/infrastructure/engine_kinematics.cpp
    src/infrastructure/engine_meridian.cpp
    src/infrastructure/engine_resolution.cpp
    src/infrastructure/engine_startup.cpp
    src/infrastructure/patch/patch_resolution.cpp
    src/infrastructure/patch/patch_borderless.cpp
    src/infrastructure/patch/patch_keybind.cpp
    src/infrastructure/engine_shaders.cpp
    src/infrastructure/engine_asset_loader.cpp
    src/infrastructure/engine_sky.cpp
    src/infrastructure/engine_script_call.cpp
    src/infrastructure/script_natives.cpp
    src/infrastructure/message_hook.cpp
    src/infrastructure/lua_call.cpp
    src/infrastructure/lua_symbols.cpp
    src/infrastructure/vfs_override_manager.cpp
    src/domain/mod_load_plan.cpp
    src/infrastructure/bank_dependency_patch.cpp
    src/infrastructure/vfs_hook.cpp
    src/infrastructure/http_redirect_rules.cpp
    src/infrastructure/http_redirect.cpp
    src/infrastructure/update_services.cpp
    src/infrastructure/portal/portal_crypto.cpp
    src/infrastructure/portal/portal_protocol.cpp
    src/infrastructure/portal/portal_transports.cpp
    src/infrastructure/portal/portal_transport_gip.cpp
    src/infrastructure/portal/usb_device.cpp
    src/infrastructure/portal/portal_worker.cpp
    src/infrastructure/portal/portal_service.cpp
    src/infrastructure/loader_instance.cpp
    src/infrastructure/asi_loader.cpp
    src/infrastructure/entry_point_hook.cpp
    src/shared/logger.cpp
    src/shared/version.cpp
    src/shared/keybind_names.cpp
    src/shared/loader_marker.cpp
    src/unified_entry.cpp
)
set(DI3_MULTIPLAYER
    src/application/multiplayer/multiplayer_manager.cpp
    src/application/multiplayer/multiplayer_natives.cpp
    src/infrastructure/multiplayer/memory_patcher.cpp
    src/infrastructure/multiplayer/winhttp_redirector.cpp
    src/infrastructure/multiplayer/fallback_response_provider.cpp
    src/infrastructure/multiplayer/upnp_nat_service.cpp
    src/infrastructure/multiplayer/steamworks_service.cpp
)
set(DI3_HAS_MULTIPLAYER ON)
foreach(s IN LISTS DI3_MULTIPLAYER)
    if(NOT EXISTS "${DI3_ROOT}/${s}")
        set(DI3_HAS_MULTIPLAYER OFF)
    endif()
endforeach()
if(DI3_HAS_MULTIPLAYER)
    list(APPEND DI3_SOURCES ${DI3_MULTIPLAYER})
endif()
list(TRANSFORM DI3_SOURCES PREPEND "${DI3_ROOT}/")
find_package(Python3 COMPONENTS Interpreter REQUIRED)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${DI3_ROOT}/tools/embed_api.py"
    WORKING_DIRECTORY "${DI3_ROOT}" COMMAND_ERROR_IS_FATAL ANY)
set(DI3_STAMP "${CMAKE_CURRENT_BINARY_DIR}/di3_stamp")
file(STRINGS "${DI3_ROOT}/VERSION" DI3_VERSION LIMIT_COUNT 1)
execute_process(COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${DI3_ROOT}" "-DOUTPUT_DIR=${DI3_STAMP}"
    "-DVERSION=${DI3_VERSION}" -DRELEASE=OFF -P "${DI3_ROOT}/tools/build_stamp.cmake" COMMAND_ERROR_IS_FATAL ANY)
add_library(crabe_di3_backend STATIC ${DI3_SOURCES} "${DI3_STAMP}/build_stamp.cpp")
target_compile_features(crabe_di3_backend PRIVATE cxx_std_23)
target_compile_definitions(crabe_di3_backend PRIVATE crabe=crabe_di3 CRABE_DI3_UNIFIED WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
if(DI3_HAS_MULTIPLAYER)
    target_compile_definitions(crabe_di3_backend PRIVATE CRABELOADER_WITH_MULTIPLAYER=1)
endif()
target_compile_options(crabe_di3_backend PRIVATE /utf-8 /W4)
target_include_directories(crabe_di3_backend PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${DI3_ROOT}/include" "${DI3_ROOT}/include/presentation" "${DI3_ROOT}/include/application"
    "${DI3_ROOT}/include/domain" "${DI3_ROOT}/include/infrastructure" "${DI3_ROOT}/include/shared"
    "${DI3_ROOT}/src" "${DI3_SHIMS}" "${DI3_STAMP}"
    "${DI3_DEPS}/nlohmann_json-src/include" "${DI3_DEPS}/tomlplusplus-src/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/include/minhook"
    "${DI3_DEPS}/imgui-src/backends")
target_link_libraries(crabe_di3_backend PRIVATE crabe_imgui_dx9)
target_sources(CrabeLoader PRIVATE "${DI3_DEPS}/imgui-src/backends/imgui_impl_dx11.cpp")
if(NOT CRABELOADER_ENABLE_DI2)
    target_sources(CrabeLoader PRIVATE "${DI3_DEPS}/imgui-src/backends/imgui_impl_win32.cpp")
endif()
target_compile_definitions(CrabeLoader PRIVATE CRABELOADER_ENABLE_DI3)
target_link_libraries(CrabeLoader PRIVATE crabe_di3_backend dbghelp bcrypt ole32 oleaut32 hid setupapi winusb
    d3d11 dxgi d3dcompiler user32 gdi32 winhttp windowscodecs ws2_32 iphlpapi shell32 dwmapi imm32)
# Preserve the upstream loader marker for duplicate-loader detection.
target_sources(CrabeLoader PRIVATE "${DI3_ROOT}/src/version.rc")
set_source_files_properties("${DI3_ROOT}/src/version.rc" PROPERTIES INCLUDE_DIRECTORIES "${DI3_STAMP}")
target_include_directories(CrabeLoader PRIVATE "${DI3_STAMP}")
