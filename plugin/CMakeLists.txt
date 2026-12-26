# SPDX-License-Identifier: MPL-2.0
# Ohmblobs as a VST3 / AU instrument: the firmware itself (fm1-base's emulator platform, compiled natively with the
# browser emulator's flags: firmware_flags.cmake), plugin/core around it, and DPF (plugin/dpf) for the formats.
#   python3 base/tools/build.py app --host      (once: the firmware's generated headers, app/build/gen)
#   cmake -S plugin -B build/plugin -DCMAKE_BUILD_TYPE=Release && cmake --build build/plugin
cmake_minimum_required(VERSION 3.15)
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
endif()
project(Ohmblobs C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(OB_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT EXISTS "${OB_ROOT}/app/build/gen")
  message(FATAL_ERROR "No app/build/gen: run python3 base/tools/build.py app --host first (the firmware's generated headers)")
endif()

# the version: app/app.h's APP_VERSION
file(STRINGS "${OB_ROOT}/app/app.h" _v REGEX "#define APP_VERSION \"[0-9]+\\.[0-9]+\\.[0-9]+\"")
string(REGEX MATCH "([0-9]+)\\.([0-9]+)\\.([0-9]+)" _v "${_v}")
set(OB_VERSION "${CMAKE_MATCH_0}")
set(OB_V_MAJOR ${CMAKE_MATCH_1})
set(OB_V_MINOR ${CMAKE_MATCH_2})
set(OB_V_PATCH ${CMAKE_MATCH_3})

# the firmware, as the emulator builds it
include(firmware_flags.cmake)
set(_fw_common -O2 -ffp-contract=off -w)
add_library(ob_fw_units OBJECT ${OB_FW_UNITS})
target_compile_options(ob_fw_units PRIVATE ${_fw_common} ${OB_FW_UNIT_FLAGS})
add_library(ob_fw_main OBJECT ${OB_FW_MAIN})
target_compile_options(ob_fw_main PRIVATE ${_fw_common} ${OB_FW_MAIN_FLAGS})
add_library(obcore STATIC core/obcore.c $<TARGET_OBJECTS:ob_fw_units> $<TARGET_OBJECTS:ob_fw_main>)
target_include_directories(obcore PUBLIC core)
target_compile_options(obcore PRIVATE -O2)
if(NOT MSVC)
  target_link_libraries(obcore PUBLIC m)
endif()

# its test: the core against the firmware
add_executable(obcore_test tests/core_test.c)
target_link_libraries(obcore_test PRIVATE obcore)
enable_testing()
add_test(NAME obcore COMMAND obcore_test)

# the plugin (OB_CORE_ONLY: just the core and its test, as tests/run_tests.sh builds it, without DPF's needs)
option(OB_CORE_ONLY "build only the core and its test" OFF)
if(OB_CORE_ONLY)
  return()
endif()
add_subdirectory(dpf)
set(_targets vst3)
if(OB_STANDALONE)
  list(APPEND _targets jack)   # (a standalone app: for screenshots and trying it without a DAW)
endif()
if(APPLE)
  list(APPEND _targets au)
endif()
dpf_add_plugin(Ohmblobs
  TARGETS ${_targets}
  FILES_DSP src/OhmblobsPlugin.cpp
  FILES_UI src/OhmblobsUI.cpp)
target_include_directories(Ohmblobs PUBLIC src core)
target_link_libraries(Ohmblobs PUBLIC obcore)
target_compile_definitions(Ohmblobs PUBLIC OB_VERSION="${OB_VERSION}" OB_V_MAJOR=${OB_V_MAJOR} OB_V_MINOR=${OB_V_MINOR} OB_V_PATCH=${OB_V_PATCH})
