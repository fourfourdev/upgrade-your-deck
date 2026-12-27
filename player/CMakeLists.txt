cmake_minimum_required(VERSION 3.20)
# Laufzeit fest einbinden: player.exe läuft ohne nachinstallierte Visual-C++-Pakete
cmake_policy(SET CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(standalone C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/utf-8 /W3 /fp:fast /D_CRT_SECURE_NO_WARNINGS /D_USE_MATH_DEFINES /DNOMINMAX /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING)
else()
  add_compile_options(-Wall -O2 -ffast-math -fno-finite-math-only)
endif()

add_library(kern STATIC
  src/library/library.cpp src/library/hotcue_file.cpp src/library/browse.cpp
  src/decode/decode.cpp
  src/core/deck.cpp src/core/stretch.cpp src/core/mixer.cpp src/core/strip.c src/core/beatfx.c src/core/reverb.c src/core/dsp.c
  src/ddj/jogscreen.cpp src/ddj/joginfo.cpp src/ddj/handshake.cpp src/ddj/leds.cpp src/ddj/fxscreen.cpp
  src/ui/server.cpp src/app/player.cpp src/app/settings.cpp src/app/hotcues.cpp src/app/jogout.cpp src/app/mapping.cpp src/app/diagnose.cpp src/app/control.cpp src/app/beatfx_ctl.cpp)
target_include_directories(kern PUBLIC src)
set_source_files_properties(src/core/stretch.cpp PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_SOURCE_DIR}/third_party/signalsmith)
if(MSVC)
  set_source_files_properties(src/core/stretch.cpp PROPERTIES COMPILE_OPTIONS /wd4244)
endif()
if(WIN32)
  target_link_libraries(kern PUBLIC ws2_32)
  add_executable(player src/app/main.cpp src/platform/win/ddj_win.cpp src/platform/win/diag_win.cpp src/platform/win/asio_out.cpp
    third_party/asiosdk/asio.cpp third_party/asiosdk/asiodrivers.cpp third_party/asiosdk/asiolist.cpp)
  target_include_directories(player PRIVATE third_party/asiosdk)
  target_link_libraries(player kern winmm setupapi hid ole32 advapi32 avrt user32)
elseif(APPLE)
  enable_language(OBJCXX)
  add_executable(player src/platform/mac/main_mac.cpp src/platform/mac/screens_mac.mm src/platform/mac/ctl_mac.cpp src/platform/mac/audio_mac.cpp)
  set_source_files_properties(src/platform/mac/screens_mac.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
  target_link_libraries(player kern "-framework CoreAudio" "-framework CoreFoundation" "-framework CoreMIDI" "-framework IOKit" "-framework AppKit" "-framework ApplicationServices")
  add_executable(pruefen_mac src/platform/mac/tests/pruefen_mac.cpp)
  add_executable(virtual_screens EXCLUDE_FROM_ALL src/platform/mac/tests/virtual_screens.mm)
  target_compile_options(virtual_screens PRIVATE -fobjc-arc)
  target_link_libraries(virtual_screens "-framework AppKit" "-Wl,-undefined,dynamic_lookup")
endif()

add_executable(pruefen tests/pruefen.cpp)
target_link_libraries(pruefen kern)
target_compile_definitions(pruefen PRIVATE CONTROLLERS="${CMAKE_SOURCE_DIR}/controllers")
