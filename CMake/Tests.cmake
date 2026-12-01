include(GoogleTest)
include(functions/copy_files)

# With vcpkg on Windows, every executable and DLL gets a post-link step that
# copies its DLL dependencies next to it. All the test binaries share the build
# directory, so rather than running one such step after each of them is linked,
# deploy the DLLs for all of them in a single step at the end (see below).
set(_deploy_test_dlls OFF)
if(WIN32 AND VCPKG_APPLOCAL_DEPS AND Z_VCPKG_EXECUTABLE)
  set(_deploy_test_dlls ON)
  set(VCPKG_APPLOCAL_DEPS OFF)
endif()

add_library(libdevilutionx_so SHARED)
set_target_properties(libdevilutionx_so PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

target_link_dependencies(libdevilutionx_so PUBLIC libdevilutionx)
set_target_properties(libdevilutionx_so PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(test_main OBJECT test/main.cpp)
target_link_dependencies(test_main PUBLIC libdevilutionx_so GTest::gtest GTest::gmock)

set(tests
  animationinfo_test
  appfat_test
  assets_test
  automap_test
  cursor_test
  custom_items_test
  dead_test
  diablo_test
  drlg_common_test
  drlg_l1_test
  drlg_l2_test
  drlg_l3_test
  drlg_l4_test
  effects_test
  game_controls_test
  inv_test
  items_test
  lua_events_test
  math_test
  missiles_test
  multi_logging_test
  options_test
  pack_test
  player_test
  quests_test
  reencode_dun_cels_test
  scrollrt_test
  shrines_test
  stores_test
  tile_properties_test
  timedemo_test
  town_registry_test
  townerdat_test
  writehero_test
  vendor_test
  panel_state_test
  store_transaction_test
  visual_store_test
  stash_test
  inventory_ui_test
  spell_ui_test
  char_panel_test
  game_menu_test
  lua_game_api_test
)
set(standalone_tests
  cl2_to_clx_test
  codec_test
  crawl_test
  data_file_test
  file_util_test
  fixed_point_test
  format_int_test
  ini_test
  mod_identity_test
  palette_blending_test
  parse_int_test
  path_test
  vision_test
  random_test
  rectangle_test
  sheen_bidi_test
  static_vector_test
  str_cat_test
  utf8_test
)
if(NOT USE_SDL1)
  list(APPEND standalone_tests text_render_integration_test)
endif()
if(NOT UNPACKED_MPQS)
  list(APPEND standalone_tests pcx_to_clx_test)
endif()
set(benchmarks
  clx_render_benchmark
  crawl_benchmark
  dun_render_benchmark
  light_render_benchmark
  palette_blending_benchmark
  path_benchmark
)

include(test/Fixtures.cmake)

foreach(test_target ${tests} ${standalone_tests} ${benchmarks})
  add_executable(${test_target} "test/${test_target}.cpp")
  set_target_properties(${test_target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
  if(GPERF)
    target_link_libraries(${test_target} PUBLIC ${GPERFTOOLS_LIBRARIES})
  endif()
endforeach()

if(_deploy_test_dlls)
  unset(VCPKG_APPLOCAL_DEPS)
  set(_deploy_test_dlls_commands)
  foreach(target libdevilutionx_so ${tests} ${standalone_tests} ${benchmarks})
    list(APPEND _deploy_test_dlls_commands
      COMMAND "${Z_VCPKG_EXECUTABLE}" z-applocal
        "--target-binary=$<TARGET_FILE:${target}>"
        "--installed-bin-dir=${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}$<$<CONFIG:Debug>:/debug>/bin"
    )
  endforeach()
  add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/test_dlls.stamp"
    ${_deploy_test_dlls_commands}
    COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/test_dlls.stamp"
    DEPENDS libdevilutionx_so ${tests} ${standalone_tests} ${benchmarks}
    VERBATIM
  )
  add_custom_target(test_dlls ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/test_dlls.stamp")
endif()

# Discover the tests when they are run, not right after each one is linked:
# a test cannot run before its DLLs are deployed.
foreach(test_target ${tests} ${standalone_tests})
  gtest_discover_tests(${test_target} DISCOVERY_MODE PRE_TEST)
endforeach()

foreach(test_target ${tests})
  target_link_libraries(${test_target} PRIVATE test_main)
endforeach()

foreach(test_target ${standalone_tests})
  target_link_libraries(${test_target} PRIVATE GTest::gtest_main)
  # These standalone tests include <gmock/gmock.h> but only linked gtest_main,
  # which carries no gmock include dirs - they only ever built where system
  # gtest headers sat on the default include path. Link GTest::gmock when the
  # dependency tree provides it (vendored googletest always does; system
  # FindGTest defines it when libgmock was found) so the suite builds anywhere.
  if(TARGET GTest::gmock)
    target_link_libraries(${test_target} PRIVATE GTest::gmock)
  endif()
  target_include_directories(${test_target} PRIVATE "${PROJECT_SOURCE_DIR}/Source")
endforeach()

foreach(target ${benchmarks})
  target_link_libraries(${target} PRIVATE benchmark::benchmark benchmark::benchmark_main)
  target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/Source")
endforeach()

add_library(app_fatal_for_testing OBJECT test/app_fatal_for_testing.cpp)
target_sources(app_fatal_for_testing INTERFACE $<TARGET_OBJECTS:app_fatal_for_testing>)

add_library(language_for_testing OBJECT test/language_for_testing.cpp)
target_sources(language_for_testing INTERFACE $<TARGET_OBJECTS:language_for_testing>)

target_link_dependencies(cl2_to_clx_test
  PRIVATE
  DevilutionX::SDL
  app_fatal_for_testing
  language_for_testing
  libdevilutionx_cl2_to_clx
  libdevilutionx_clx_render
  libdevilutionx_log
  libdevilutionx_surface
)
target_link_dependencies(codec_test PRIVATE libdevilutionx_codec app_fatal_for_testing)
if(NOT UNPACKED_MPQS)
  target_link_dependencies(pcx_to_clx_test
    PRIVATE
    DevilutionX::SDL
    app_fatal_for_testing
    language_for_testing
    libdevilutionx_clx_render
    libdevilutionx_log
    libdevilutionx_pcx_to_clx
    libdevilutionx_surface
    libdevilutionx_surface_to_pcx
  )
endif()

add_custom_target(clx_render_benchmark_resources
  DEPENDS
  "${DEVILUTIONX_ASSETS_OUTPUT_DIRECTORY}/data/resistance.clx"
  "${DEVILUTIONX_ASSETS_OUTPUT_DIRECTORY}/ui_art/dvl_lrpopup.clx"
)
add_dependencies(clx_render_benchmark clx_render_benchmark_resources)
target_link_dependencies(clx_render_benchmark
  PRIVATE
  DevilutionX::SDL
  tl
  app_fatal_for_testing
  language_for_testing
  libdevilutionx_clx_render
  libdevilutionx_load_clx
  libdevilutionx_log
  libdevilutionx_surface
)
target_link_dependencies(crawl_test PRIVATE libdevilutionx_crawl)
target_link_dependencies(crawl_benchmark PRIVATE libdevilutionx_crawl)
target_link_dependencies(data_file_test PRIVATE libdevilutionx_txtdata app_fatal_for_testing language_for_testing)
target_link_dependencies(dun_render_benchmark
  PRIVATE
  libdevilutionx_assets
  libdevilutionx_dun_tile_data
  libdevilutionx_light_tables
  libdevilutionx_dun_render
  libdevilutionx_options
  app_fatal_for_testing
  language_for_testing
  tl
  unordered_dense::unordered_dense
)
target_link_dependencies(file_util_test PRIVATE libdevilutionx_file_util app_fatal_for_testing)
target_link_dependencies(format_int_test PRIVATE libdevilutionx_format_int language_for_testing)
target_link_dependencies(ini_test PRIVATE libdevilutionx_ini app_fatal_for_testing)
target_link_dependencies(mod_identity_test PRIVATE libdevilutionx_mod_identity app_fatal_for_testing)
target_include_directories(mod_identity_test PRIVATE "${PROJECT_SOURCE_DIR}/3rdParty/PicoSHA2")
# Shader-filter option layer tests (stale-value self-heal, custom-index
# mapping, ini round-trip) and the corrupt-ini recovery (preserve-and-
# restart), headless. The options machinery links standalone via
# libdevilutionx_options; SDL is needed only for SDL_SetBasePath/SDL_Init
# (no GPU, no window).
target_link_dependencies(options_test
  PRIVATE
  DevilutionX::SDL
  libdevilutionx_options
  libdevilutionx_paths
  libdevilutionx_assets
  tl
  unordered_dense::unordered_dense
  app_fatal_for_testing
  language_for_testing
)
target_link_dependencies(light_render_benchmark PRIVATE libdevilutionx_light_render DevilutionX::SDL libdevilutionx_surface libdevilutionx_paths app_fatal_for_testing)
target_link_dependencies(palette_blending_test PRIVATE libdevilutionx_palette_blending DevilutionX::SDL libdevilutionx_strings GTest::gmock app_fatal_for_testing)
target_link_dependencies(palette_blending_benchmark
  PRIVATE
  DevilutionX::SDL
  libdevilutionx_palette_blending
  libdevilutionx_palette_kd_tree
  app_fatal_for_testing
)
target_link_dependencies(parse_int_test PRIVATE libdevilutionx_parse_int)
target_link_dependencies(path_test PRIVATE libdevilutionx_pathfinding libdevilutionx_direction app_fatal_for_testing)
target_link_dependencies(vision_test PRIVATE libdevilutionx_vision)
target_link_dependencies(path_benchmark PRIVATE libdevilutionx_pathfinding app_fatal_for_testing)
target_link_dependencies(random_test PRIVATE libdevilutionx_random)
target_link_dependencies(static_vector_test PRIVATE libdevilutionx_random app_fatal_for_testing)
target_link_dependencies(str_cat_test PRIVATE libdevilutionx_strings)
if(DEVILUTIONX_SCREENSHOT_FORMAT STREQUAL DEVILUTIONX_SCREENSHOT_FORMAT_PNG AND NOT USE_SDL1)
  target_link_dependencies(text_render_integration_test
    PRIVATE
    DevilutionX::SDL
    GTest::gmock
    GTest::gtest
    tl
    app_fatal_for_testing
    language_for_testing
    libdevilutionx_primitive_render
    libdevilutionx_strings
    libdevilutionx_surface
    libdevilutionx_surface_to_png
    libdevilutionx_text_render
  )
  copy_files(
    FILES
      basic-colors.png
      basic.png
      horizontal_overflow.png
      horizontal_overflow-colors.png
      kerning_fit_spacing-colors.png
      kerning_fit_spacing.png
      kerning_fit_spacing__align_center-colors.png
      kerning_fit_spacing__align_center.png
      kerning_fit_spacing__align_center__newlines.png
      kerning_fit_spacing__align_center__newlines_in_fmt-colors.png
      kerning_fit_spacing__align_center__newlines_in_value-colors.png
      kerning_fit_spacing__align_right-colors.png
      kerning_fit_spacing__align_right.png
      vertical_overflow.png
      vertical_overflow-colors.png
      cursor-start.png
      cursor-middle.png
      cursor-end.png
      multiline_cursor-end_first_line.png
      multiline_cursor-start_second_line.png
      multiline_cursor-middle_second_line.png
      multiline_cursor-end_second_line.png
      highlight-partial.png
      highlight-full.png
      multiline_highlight.png
    SRC_PREFIX test/fixtures/text_render_integration_test/
    OUTPUT_DIR "${DEVILUTIONX_TEST_FIXTURES_OUTPUT_DIRECTORY}/text_render_integration_test"
    OUTPUT_VARIABLE _text_render_integration_test_fixtures
  )
  add_custom_target(text_render_integration_test_resources
    DEPENDS
    "${DEVILUTIONX_ASSETS_OUTPUT_DIRECTORY}/fonts/12-00.clx"
    "${DEVILUTIONX_ASSETS_OUTPUT_DIRECTORY}/fonts/goldui.trn"
    "${DEVILUTIONX_ASSETS_OUTPUT_DIRECTORY}/fonts/golduis.trn"
    "${DEVILUTIONX_ASSETS_OUTPUT_DIRECTORY}/fonts/grayuis.trn"
    "${DEVILUTIONX_ASSETS_OUTPUT_DIRECTORY}/fonts/grayui.trn"
    "${DEVILUTIONX_ASSETS_OUTPUT_DIRECTORY}/ui_art/diablo.pal"
    ${_text_render_integration_test_fixtures}
  )
  add_dependencies(text_render_integration_test text_render_integration_test_resources)
endif()
target_link_dependencies(sheen_bidi_test PRIVATE libdevilutionx_sheen_bidi)
target_link_dependencies(utf8_test PRIVATE libdevilutionx_utf8)

target_include_directories(writehero_test PRIVATE 3rdParty/PicoSHA2)
