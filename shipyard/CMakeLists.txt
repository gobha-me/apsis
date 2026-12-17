cmake_minimum_required(VERSION 3.20)
project(apsis_shipyard LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(OpenSSL 3.0 REQUIRED COMPONENTS Crypto)
add_library(shipyard-utf8proc STATIC vendor/utf8proc/utf8proc.c)
set_target_properties(shipyard-utf8proc PROPERTIES
  C_STANDARD 99 C_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON
  C_VISIBILITY_PRESET hidden)
target_compile_definitions(shipyard-utf8proc PUBLIC UTF8PROC_STATIC)
target_include_directories(shipyard-utf8proc SYSTEM PUBLIC vendor/utf8proc)
set(utf8proc_symbols
  utf8class version unicode_version errmsg iterate codepoint_valid encode_char
  get_property decompose_char decompose decompose_custom normalize_utf32
  reencode grapheme_break_stateful grapheme_break tolower toupper totitle
  islower isupper charwidth charwidth_ambiguous category category_string
  map map_custom NFD NFC NFKD NFKC NFKC_Casefold free)
foreach(symbol IN LISTS utf8proc_symbols)
  target_compile_definitions(shipyard-utf8proc PUBLIC
    "utf8proc_${symbol}=apsis_shipyard_utf8proc_${symbol}")
endforeach()

add_library(apsis-shipyard-miniz STATIC
  vendor/miniz/miniz.c vendor/miniz/miniz_tdef.c
  vendor/miniz/miniz_tinfl.c vendor/miniz/miniz_zip.c)
target_include_directories(apsis-shipyard-miniz SYSTEM PUBLIC vendor/miniz)
target_compile_definitions(apsis-shipyard-miniz PUBLIC
  MINIZ_NO_STDIO MINIZ_NO_TIME MINIZ_NO_ZLIB_APIS
  MINIZ_NO_ZLIB_COMPATIBLE_NAMES MINIZ_USE_UNALIGNED_LOADS_AND_STORES=0)
set_target_properties(apsis-shipyard-miniz PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
add_library(apsis-shipyard src/json.cpp src/schema.cpp src/rules.cpp src/import.cpp
  src/structure.cpp src/validate.cpp src/dock.cpp src/perf.cpp src/perf_calculation.cpp
  src/render.cpp src/name_text.cpp)
add_library(apsis::shipyard ALIAS apsis-shipyard)
target_include_directories(apsis-shipyard PUBLIC include)
target_include_directories(apsis-shipyard SYSTEM PUBLIC vendor)
target_link_libraries(apsis-shipyard PRIVATE OpenSSL::Crypto apsis-shipyard-miniz shipyard-utf8proc)
target_compile_features(apsis-shipyard PUBLIC cxx_std_23)
target_compile_options(apsis-shipyard PRIVATE -Wall -Wextra -Wpedantic)

# Keep the compiled asset identities in sync with the files packaged with the CLI.
find_package(Threads REQUIRED)
include(GNUInstallDirs)
file(RELATIVE_PATH headless_install_assets "${CMAKE_INSTALL_FULL_BINDIR}"
  "${CMAKE_INSTALL_FULL_DATADIR}/apsis/shipyard")
set(headless_rules rules/apsis-rules-v4.json)
set(headless_schemas
  schemas/apsis-ship-definition-v3.schema.json
  schemas/apsis-ship-definition-v4.schema.json
  schemas/apsis-ship-rules-v4.schema.json
  schemas/apsis-shipyard-v3.schema.json
  schemas/apsis-shipyard-v4.schema.json)
set(headless_stock stock/wren.json stock/skiff.json stock/kestrel-tender.json
  stock/wayfarer-anchorage.json stock/rustbucket.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${headless_rules} ${headless_schemas} ${headless_stock})
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${headless_rules}" headless_rules_sha)
set(headless_asset_digests "")
foreach(asset IN LISTS headless_schemas headless_stock)
  file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${asset}" asset_sha)
  string(APPEND headless_asset_digests "  {\"${asset}\", \"${asset_sha}\"},\n")
  get_filename_component(asset_dir "${asset}" DIRECTORY)
  install(FILES "${asset}" DESTINATION "${CMAKE_INSTALL_DATADIR}/apsis/shipyard/${asset_dir}")
endforeach()
configure_file(src/headless_assets.hpp.in headless_assets.hpp @ONLY)
add_executable(shipyard src/cli.cpp src/headless.cpp src/http.cpp)
target_include_directories(shipyard PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(shipyard PRIVATE apsis::shipyard OpenSSL::Crypto Threads::Threads)
target_compile_options(shipyard PRIVATE -Wall -Wextra -Wpedantic)
install(TARGETS shipyard RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES "${headless_rules}" DESTINATION "${CMAKE_INSTALL_DATADIR}/apsis/shipyard/rules")

option(BUILD_TESTING "Build shipyard tests" OFF)
include(CTest)
if(BUILD_TESTING)
  foreach(suite IN ITEMS rules migration input json_numeric validator dock pending grapheme_names note_retention
      perf perf_pending perf_scenario perf_issue_cap perf_review
      issue_cap loader_regression schema_boundary structure_regression
      dock_regression validator_cap loader_r2 structure_r2 hangar_r2 validator_r2_cap alignment holds hold_work)
    add_executable(shipyard-${suite}-tests tests/${suite}_tests.cpp)
    target_link_libraries(shipyard-${suite}-tests PRIVATE apsis::shipyard)
    target_compile_definitions(shipyard-${suite}-tests PRIVATE
      SHIPYARD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_options(shipyard-${suite}-tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME shipyard-${suite} COMMAND shipyard-${suite}-tests)
    set_tests_properties(shipyard-${suite} PROPERTIES TIMEOUT 120)
  endforeach()
  target_link_libraries(shipyard-migration-tests PRIVATE OpenSSL::Crypto)
  add_test(NAME shipyard-formula-nesting
    COMMAND shipyard-rules-tests --formula-nesting)
  set_tests_properties(shipyard-formula-nesting PROPERTIES TIMEOUT 120)
  find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
  add_executable(shipyard-render-driver tests/render_driver.cpp)
  target_link_libraries(shipyard-render-driver PRIVATE apsis::shipyard)
  target_compile_definitions(shipyard-render-driver PRIVATE
    SHIPYARD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_options(shipyard-render-driver PRIVATE -Wall -Wextra -Wpedantic -Werror)
  foreach(suite IN ITEMS Artifacts Geometry Bounds)
    add_test(NAME shipyard-render-${suite}
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/render_tests.py
        --driver $<TARGET_FILE:shipyard-render-driver>
        --source ${CMAKE_CURRENT_SOURCE_DIR} --suite ${suite})
    set_tests_properties(shipyard-render-${suite} PROPERTIES TIMEOUT 120)
  endforeach()
  add_executable(shipyard-render-argus-driver tests/render_argus_driver.cpp)
  target_link_libraries(shipyard-render-argus-driver PRIVATE apsis::shipyard)
  target_compile_definitions(shipyard-render-argus-driver PRIVATE
    SHIPYARD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_options(shipyard-render-argus-driver PRIVATE -Wall -Wextra -Wpedantic -Werror)
  add_test(NAME shipyard-render-Argus
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/render_argus_tests.py
      --driver $<TARGET_FILE:shipyard-render-argus-driver>
      --source ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(shipyard-render-Argus PROPERTIES TIMEOUT 120)
  add_test(NAME shipyard-render-MullBoundaries
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/render_mull_tests.py
      --driver $<TARGET_FILE:shipyard-render-argus-driver>
      --source ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(shipyard-render-MullBoundaries PROPERTIES TIMEOUT 120)
endif()
