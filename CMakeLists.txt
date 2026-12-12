# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
# The release version, in this one place: tools/package-release.cmd names the zip from build/version.txt.
# Yoobe Menu: tools/package-release.cmd writes yoobe-menu-<version>.zip and yoobe-menu-<version>-src.zip.
project(yoobe-menu VERSION 0.1.0 LANGUAGES CXX)

# The build number counts the commits on HEAD: cmake/gen_build_info.cmake writes build/version.txt (0.1.<commits>, the
# zip's name) and build/generated/build_info_gen.cpp (the menu's version label, the log's start line) at configure time
# and again on every build (the leonida-build-info target), rewriting a file only when its content changed.
set(LEONIDA_BUILD_INFO_CPP "${CMAKE_BINARY_DIR}/generated/build_info_gen.cpp")
set(LEONIDA_BUILD_INFO_ARGS -DSOURCE_DIR=${CMAKE_SOURCE_DIR} -DOUT_CPP=${LEONIDA_BUILD_INFO_CPP}
  -DOUT_VERSION=${CMAKE_BINARY_DIR}/version.txt -DMAJOR=${PROJECT_VERSION_MAJOR} -DMINOR=${PROJECT_VERSION_MINOR}
  -P ${CMAKE_SOURCE_DIR}/cmake/gen_build_info.cmake)
execute_process(COMMAND ${CMAKE_COMMAND} ${LEONIDA_BUILD_INFO_ARGS})
add_custom_target(leonida-build-info
  COMMAND ${CMAKE_COMMAND} ${LEONIDA_BUILD_INFO_ARGS}
  BYPRODUCTS ${LEONIDA_BUILD_INFO_CPP} ${CMAKE_BINARY_DIR}/version.txt
  COMMENT "Version label from git" VERBATIM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Ruling 8: mod DLLs live inside the darner process and must not need the VC++ redistributable,
# so everything (including the fetched dependencies and the tests) uses the static CRT.
cmake_policy(SET CMP0091 NEW)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_Declare(googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.15.2)
# Test-only: tests/patch_test.cpp's MinHookEntry test shows why Leonida does not hook the PLAYER_PED_ID entry with
# MinHook (ruling 2). Nothing that ships links it (final review M6).
FetchContent_Declare(minhook
  GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
  GIT_TAG v1.3.4)
FetchContent_MakeAvailable(googletest minhook)

# Pure-logic static library (unit-testable without Windows/game dependencies).
add_library(leonida-logic STATIC
  src/core/version.cpp src/core/build_info.cpp ${LEONIDA_BUILD_INFO_CPP} src/core/resolver.cpp src/core/addresses.cpp
  src/core/logfmt.cpp src/core/hooks.cpp src/core/core_stop.cpp src/core/reload.cpp src/core/pe.cpp
  src/core/native_queue.cpp src/core/natives.cpp src/core/native_map.cpp src/core/patch_bytes.cpp
  src/core/joaat.cpp src/core/keymap.cpp src/core/drive_input.cpp src/core/json.cpp src/core/config.cpp src/core/lang.cpp src/core/xml_store.cpp
  src/core/yoobe_rename.cpp src/core/entity_pools.cpp src/core/game_thread.cpp src/core/game_window.cpp src/core/inventory.cpp
  src/menu/model.cpp src/menu/theme.cpp src/menu/mood.cpp src/features/mood_read.cpp
  src/features/registry.cpp src/features/self.cpp src/features/weapon.cpp src/features/vehicle.cpp src/features/spawn.cpp src/features/script_task.cpp src/features/spooner.cpp
  src/features/teleport.cpp src/features/world.cpp src/features/wanted.cpp src/features/stats.cpp
  src/features/consumables.cpp src/features/player_model.cpp src/features/bodyguard.cpp src/features/fun.cpp
  src/features/particles.cpp src/features/misc.cpp src/features/debug.cpp src/features/ipl.cpp
  src/features/game_mods.cpp src/features/runtime_pages.cpp src/features/settings.cpp src/features/features.cpp
  src/features/xml_community.cpp src/features/soft_swap.cpp src/features/mask_probe.cpp
  src/features/mod_shop.cpp src/features/mod_shop_pages.cpp src/features/mod_shop_names.cpp src/features/drift_math.cpp src/features/drift.cpp src/features/noclip.cpp src/features/missions.cpp src/features/vehicle_catalog.cpp)
target_include_directories(leonida-logic PUBLIC src/core src/menu src/features)
add_dependencies(leonida-logic leonida-build-info)
target_compile_options(leonida-logic PRIVATE /W4)

# Windows-only pieces shared by the loader, the core and the integration tests.
add_library(leonida-win STATIC src/core/log.cpp src/core/dll_exit.cpp src/core/code_patch.cpp src/core/pad_gate.cpp src/core/callsite_hook.cpp src/core/script_gate.cpp src/core/input.cpp
  src/core/entity_pools_win.cpp src/core/game_thread_win.cpp src/core/game_window_win.cpp src/core/inventory_win.cpp src/features/soft_swap_win.cpp src/features/mod_shop_win.cpp
  src/menu/render.cpp src/menu/overlay.cpp src/loader/runtime.cpp)
target_include_directories(leonida-win PUBLIC src/core src/loader)
target_link_libraries(leonida-win PUBLIC leonida-logic gdi32 user32 msimg32)
target_compile_options(leonida-win PRIVATE /W4)

add_library(leonida SHARED src/loader/main.cpp)
target_compile_options(leonida PRIVATE /W4)
target_link_libraries(leonida PRIVATE leonida-win)
# The files are named for Yoobe Menu (mods\yoobe.dll, mods\yoobe\yoobe-core.dll); the targets keep their names.
set_target_properties(leonida PROPERTIES OUTPUT_NAME yoobe)

add_library(leonida-core SHARED src/core/main.cpp src/core/game.cpp src/core/script_bridge.cpp)
target_compile_options(leonida-core PRIVATE /W4)
target_link_libraries(leonida-core PRIVATE leonida-logic leonida-win psapi)
set_target_properties(leonida-core PROPERTIES OUTPUT_NAME yoobe-core)

enable_testing()
add_subdirectory(tests)
