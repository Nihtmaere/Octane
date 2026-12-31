cmake_minimum_required(VERSION 3.21)
project(Octane CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

set(SOURCES src/cash.cpp src/common.cpp src/config.cpp src/find.cpp src/speedo.cpp src/race.cpp src/ghost.cpp src/rivals.cpp src/guard.cpp src/menu.cpp src/pad.cpp src/player.cpp src/shop.cpp src/spawner.cpp src/noclip.cpp src/rewind.cpp src/vehicle.cpp src/weapons.cpp src/attach.cpp src/teleport.cpp src/unlocks.cpp
            src/story.cpp src/world.cpp src/places.cpp src/training.cpp src/garage.cpp src/plate.cpp src/look.cpp src/wardrobe.cpp src/search.cpp src/perf.cpp src/shortcuts.cpp src/main.cpp)
add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
add_compile_options(/W4 /WX /utf-8)
include_directories(sdk/inc)

# ViceHook.lib, from the list of its functions: no ViceHook build needed.
set(HOOK_LIB "${CMAKE_BINARY_DIR}/ViceHook.lib")
add_custom_command(OUTPUT "${HOOK_LIB}"
  COMMAND "${CMAKE_AR}" /nologo "/def:${CMAKE_SOURCE_DIR}/sdk/ViceHook.def" "/out:${HOOK_LIB}" /machine:x64
  DEPENDS sdk/ViceHook.def)
add_custom_target(hooklib DEPENDS "${HOOK_LIB}")

add_library(Octane SHARED ${SOURCES})
set_target_properties(Octane PROPERTIES SUFFIX ".asi")
add_dependencies(Octane hooklib)
target_link_libraries(Octane PRIVATE "${HOOK_LIB}" user32)

# Octane.dll: what a layer loads from its mods folder. It starts ViceHook and Octane from the Octane folder there.
add_library(starter SHARED starter/starter.cpp)
set_target_properties(starter PROPERTIES OUTPUT_NAME Octane ARCHIVE_OUTPUT_NAME starter PDB_NAME starter)

# The trainer with a stand-in for ViceHook and the game.
add_executable(octane_test ${SOURCES} tests/test.cpp)
target_compile_definitions(octane_test PRIVATE OCTANE_TEST VICEHOOK_BUILDING)
target_link_libraries(octane_test PRIVATE user32)
enable_testing()
add_test(NAME trainer COMMAND octane_test)
