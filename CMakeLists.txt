cmake_minimum_required(VERSION 3.24)
project(HungerMod LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: the mod DLL needs no Visual C++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
add_compile_options(/W4 /utf-8 /permissive-)
# Embed only the PDB file name, never the local build path, in shipped binaries.
add_link_options(/PDBALTPATH:%_PDB%)

include(FetchContent)
# SOURCE_SUBDIR points nowhere so MinHook's own CMake project is not added;
# we compile its sources into a static library below.
FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.3
    SOURCE_SUBDIR do-not-add)
FetchContent_MakeAvailable(minhook)

add_library(minhook_static STATIC
    ${minhook_SOURCE_DIR}/src/buffer.c
    ${minhook_SOURCE_DIR}/src/hook.c
    ${minhook_SOURCE_DIR}/src/trampoline.c
    ${minhook_SOURCE_DIR}/src/hde/hde64.c)
target_include_directories(minhook_static PUBLIC ${minhook_SOURCE_DIR}/include)
target_compile_options(minhook_static PRIVATE /W0)

add_library(hunger_core STATIC
    src/core/config.cpp
    src/core/hunger.cpp
    src/core/crafting.cpp
    src/core/save_registry.cpp
    src/core/sickness.cpp
    src/core/signature.cpp)
target_include_directories(hunger_core PUBLIC src)

add_library(hunger_game STATIC
    src/game/log.cpp
    src/game/memory.cpp
    src/game/native_game.cpp
    src/game/pointer_game.cpp
    src/game/reaction_spy.cpp
    src/game/save_monitor.cpp)
target_link_libraries(hunger_game PUBLIC hunger_core minhook_static shell32 ole32)

add_library(hunger_ui STATIC src/ui/hud_renderer.cpp src/ui/overlay.cpp)
target_link_libraries(hunger_ui PUBLIC hunger_core d2d1 dwrite)

# The mod itself: winmm.dll proxy loaded by the game.
add_library(winmm_proxy SHARED src/dllmain.cpp src/mod.cpp)
set_target_properties(winmm_proxy PROPERTIES OUTPUT_NAME winmm)
target_link_libraries(winmm_proxy PRIVATE hunger_game hunger_ui delayimp)
# Graphics DLLs load only when the overlay starts, not inside the game's import phase.
target_link_options(winmm_proxy PRIVATE /DELAYLOAD:d2d1.dll /DELAYLOAD:dwrite.dll)

add_executable(hud_preview tools/hud_preview.cpp)
target_link_libraries(hud_preview PRIVATE hunger_ui windowscodecs ole32)

add_executable(hunger_tests tests/core_tests.cpp)
target_link_libraries(hunger_tests PRIVATE hunger_core)
target_compile_definitions(hunger_tests PRIVATE HUNGERMOD_SOURCE_DIR=L"${CMAKE_SOURCE_DIR}")

add_executable(save_monitor_tests tests/save_monitor_tests.cpp)
target_link_libraries(save_monitor_tests PRIVATE hunger_game)

# Native backend: job logic against fake engine structures, and signature
# resolution against the real game exe when it is next to the repo (else skipped).
add_executable(native_tests tests/native_tests.cpp)
target_link_libraries(native_tests PRIVATE hunger_game version)
# Default: the repo sits in the game folder. Otherwise set the HFW_EXE
# environment variable (or -DHFW_EXE=...) to the game's exe.
if(DEFINED ENV{HFW_EXE})
    set(HFW_EXE_DEFAULT "$ENV{HFW_EXE}")
else()
    set(HFW_EXE_DEFAULT "${CMAKE_SOURCE_DIR}/../HorizonForbiddenWest.exe")
endif()
set(HFW_EXE "${HFW_EXE_DEFAULT}" CACHE FILEPATH "Game exe for signature tests")
file(TO_CMAKE_PATH "${HFW_EXE}" HFW_EXE)
target_compile_definitions(native_tests PRIVATE HFW_EXE_PATH=L"${HFW_EXE}")

# End-to-end host that pretends to be the game (runs in its own folder).
add_executable(fake_game tests/fake_game.cpp)
set_target_properties(fake_game PROPERTIES OUTPUT_NAME HorizonForbiddenWest
    RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}/e2e
    RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_BINARY_DIR}/e2e)
add_dependencies(fake_game winmm_proxy)
# A 32-bit cmake.exe sees SysWOW64 through "System32"; Sysnative is the real 64-bit folder.
if(EXISTS "$ENV{SystemRoot}/Sysnative/winmm.dll")
    set(SYSTEM_WINMM "$ENV{SystemRoot}/Sysnative/winmm.dll")
else()
    set(SYSTEM_WINMM "$ENV{SystemRoot}/System32/winmm.dll")
endif()
add_custom_command(TARGET fake_game POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:winmm_proxy> ${CMAKE_BINARY_DIR}/e2e/winmm.dll
    COMMAND ${CMAKE_COMMAND} -E copy ${SYSTEM_WINMM} ${CMAKE_BINARY_DIR}/e2e/winmm_orig.dll)

enable_testing()
add_test(NAME hunger_tests COMMAND hunger_tests)
add_test(NAME save_monitor_tests COMMAND save_monitor_tests)
add_test(NAME native_tests COMMAND native_tests)
add_test(NAME e2e_fake_game COMMAND fake_game WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/e2e)
