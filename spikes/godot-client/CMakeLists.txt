cmake_minimum_required(VERSION 3.25)
project(apsis_godot_spike LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

add_subdirectory(../../sim sim EXCLUDE_FROM_ALL SYSTEM)

include(FetchContent)
set(GODOTCPP_API_VERSION "4.7")
set(GODOTCPP_TARGET "template_release")
set(GODOTCPP_SYSTEM_HEADERS ON)
set(GODOTCPP_BUILD_PROFILE "${CMAKE_CURRENT_SOURCE_DIR}/godot-build-profile.json")
FetchContent_Declare(
    godot-cpp
    GIT_REPOSITORY https://github.com/godotengine/godot-cpp.git
    # 10.0.0-stable, pinned to its commit.
    GIT_TAG 507ed9d840c01a3c5b2a39af8bb4000bfac30bf5
    SYSTEM
)
FetchContent_MakeAvailable(godot-cpp)

add_executable(apsis_native native.cpp)
target_link_libraries(apsis_native PRIVATE apsis_pilot)
target_compile_options(apsis_native PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_library(apsis_extension SHARED extension.cpp)
target_link_libraries(apsis_extension PRIVATE apsis_pilot godot-cpp)
target_compile_options(apsis_extension PRIVATE -Wall -Wextra -Wpedantic -Werror)
set_target_properties(apsis_extension PROPERTIES
    OUTPUT_NAME apsis_spike
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/project/bin"
)
