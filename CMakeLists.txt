cmake_minimum_required(VERSION 3.20)
project(dejavu C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(dv_core STATIC src/cpu6502.c src/nes_hw.c src/coro.c src/dv_cpu_infra.c
            src/dv_rtl.c src/bank_calls.c src/input.c src/ppu_upload.c src/vram_queue.c
            src/screens.c src/palette.c src/nmi.c src/text.c src/scenes.c src/commands.c
            src/scripts.c src/flags.c src/opcodes.c src/rooms.c src/special_scenes.c
            src/saves.c src/layouts.c src/room_view.c src/room_commands.c src/inventory.c
            src/slot_machine.c src/menus.c src/sound.c src/game.c src/ppu_render.c src/apu.c
            src/assets.c src/save_file.c src/config.c src/text_fixes.c src/pointer.c)
target_include_directories(dv_core PUBLIC src)
if(NOT WIN32)
  target_link_libraries(dv_core PUBLIC m)
endif()

find_package(SDL2 CONFIG QUIET HINTS ${CMAKE_SOURCE_DIR}/external/SDL2-2.32.10/cmake)
if(NOT SDL2_FOUND AND EXISTS "${CMAKE_SOURCE_DIR}/tools/fetch_sdl2.py")
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_FOUND)
    message(STATUS "SDL2 not found; fetching via tools/fetch_sdl2.py...")
    execute_process(COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/fetch_sdl2.py"
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    find_package(SDL2 CONFIG QUIET HINTS ${CMAKE_SOURCE_DIR}/external/SDL2-2.32.10/cmake)
  endif()
endif()
add_executable(dejavu src/main.c)
if(MSVC)
  set_target_properties(dejavu PROPERTIES WIN32_EXECUTABLE TRUE LINK_FLAGS "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup /DEBUG:NONE")
endif()
target_link_libraries(dejavu PRIVATE dv_core)
if(WIN32)
  target_link_libraries(dejavu PRIVATE comdlg32)
endif()
if(SDL2_FOUND)
  target_sources(dejavu PRIVATE src/platform_sdl.c)
  target_link_libraries(dejavu PRIVATE SDL2::SDL2)
  if(WIN32)
    add_custom_command(TARGET dejavu POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
                       $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:dejavu>)
  endif()
else()
  message(STATUS "No SDL2, so dejavu will have no window (tools/fetch_sdl2.py, or a package)")
  target_sources(dejavu PRIVATE src/platform_none.c)
endif()

foreach(target dv_core dejavu)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endforeach()
