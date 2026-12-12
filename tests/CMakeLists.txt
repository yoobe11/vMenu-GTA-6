# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(leonida-tests main.cpp version_test.cpp resolver_test.cpp
  logfmt_test.cpp hooks_test.cpp reload_test.cpp pe_test.cpp loader_test.cpp
  native_queue_test.cpp native_map_test.cpp patch_test.cpp keymap_test.cpp input_test.cpp
  menu_model_test.cpp menu_theme_test.cpp config_test.cpp lang_test.cpp menu_render_test.cpp menu_mood_test.cpp menu_overlay_test.cpp
  features_test.cpp vehicle_test.cpp script_task_test.cpp spooner_test.cpp world_test.cpp teleport_test.cpp
  character_test.cpp bodyguard_test.cpp fun_test.cpp misc_test.cpp game_mods_test.cpp
  xml_store_test.cpp xml_community_test.cpp nativedb_test.cpp process_exit_test.cpp core_stop_test.cpp
  pad_gate_test.cpp animation_table_test.cpp misc_nativedb_test.cpp row_counts_test.cpp leonida_tables_test.cpp
  build_info_test.cpp addresses_test.cpp soft_swap_test.cpp mask_probe_test.cpp yoobe_rename_test.cpp mod_shop_test.cpp entity_pools_test.cpp game_thread_test.cpp game_window_test.cpp inventory_test.cpp
  drive_input_test.cpp drift_math_test.cpp drift_test.cpp noclip_test.cpp missions_test.cpp vehicle_catalog_test.cpp)
target_link_libraries(leonida-tests PRIVATE leonida-logic leonida-win minhook GTest::gtest)
target_compile_definitions(leonida-tests PRIVATE LEONIDA_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
  LEONIDA_REPO_ROOT="${CMAKE_SOURCE_DIR}")


include(GoogleTest)
gtest_discover_tests(leonida-tests)

add_library(leonida-fake-core SHARED fake_core.cpp)
target_link_libraries(leonida-fake-core PRIVATE leonida-logic)
# Final review C1: the real overlay and input threads in a DLL with the core's DllMain body (process_exit_test.cpp core_stop_test.cpp).
add_library(leonida-exit-probe SHARED exit_probe.cpp)
target_link_libraries(leonida-exit-probe PRIVATE leonida-win)
add_dependencies(leonida-tests leonida-core leonida-fake-core leonida-exit-probe)
target_compile_definitions(leonida-tests PRIVATE
  LEONIDA_CORE_DLL="$<TARGET_FILE:leonida-core>"
  LEONIDA_FAKE_CORE_DLL="$<TARGET_FILE:leonida-fake-core>"
  LEONIDA_EXIT_PROBE_DLL="$<TARGET_FILE:leonida-exit-probe>")
