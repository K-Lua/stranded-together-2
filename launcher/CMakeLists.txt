# StrandedTogether2.exe. Works from the top CMakeLists.txt (add_subdirectory) and alone:
#   cmake -S launcher -B build-launcher -G "Visual Studio 17 2022" -A x64
cmake_minimum_required(VERSION 3.24)
project(StrandedTogether2Launcher LANGUAGES CXX RC)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
enable_testing()

# One version for the whole mod: the top CMakeLists.txt has it.
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/../CMakeLists.txt line REGEX "^project\\(")
string(REGEX MATCH "VERSION ([0-9.]+)" _ "${line}")
set(ST2_VERSION ${CMAKE_MATCH_1})
string(REPLACE "." "," ST2_VERSION_COMMAS "${ST2_VERSION},0")
configure_file(resources/launcher.rc.in ${CMAKE_CURRENT_BINARY_DIR}/launcher.rc @ONLY)

set(imgui ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/imgui)
add_library(st2_launcher_imgui STATIC
  ${imgui}/imgui.cpp ${imgui}/imgui_draw.cpp ${imgui}/imgui_tables.cpp ${imgui}/imgui_widgets.cpp
  ${imgui}/backends/imgui_impl_dx11.cpp ${imgui}/backends/imgui_impl_win32.cpp)
target_include_directories(st2_launcher_imgui SYSTEM PUBLIC ${imgui})
target_compile_definitions(st2_launcher_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_compile_options(st2_launcher_imgui PRIVATE /W3)

add_library(st2_launcher_logic STATIC
  logic/util.cpp logic/ini.cpp logic/json.cpp logic/system.cpp logic/steam.cpp logic/install.cpp logic/session.cpp logic/status.cpp
  logic/report.cpp logic/launcher.cpp ../native/net/join_code.cpp ../native/core/crypto.cpp)
target_link_libraries(st2_launcher_logic PUBLIC bcrypt iphlpapi ws2_32 shell32 ole32 advapi32)

add_executable(StrandedTogether2 WIN32
  ui/main.cpp ui/app.cpp ui/theme.cpp ui/mock.cpp ${CMAKE_CURRENT_BINARY_DIR}/launcher.rc resources/launcher.manifest)
target_include_directories(StrandedTogether2 PRIVATE resources)
target_compile_definitions(StrandedTogether2 PRIVATE ST2_LAUNCHER_VERSION="${ST2_VERSION}")
target_link_libraries(StrandedTogether2 PRIVATE st2_launcher_logic st2_launcher_imgui d3d11 dxgi d3dcompiler dwmapi windowscodecs)
# DLLs only from Windows' own folder: the mod's winhttp.dll lies beside this program.
target_link_options(StrandedTogether2 PRIVATE /DEPENDENTLOADFLAG:0x800)

add_executable(launcher_tests tests/launcher_tests.cpp)
target_link_libraries(launcher_tests PRIVATE st2_launcher_logic)
add_executable(launcher_ui_tests tests/ui_tests.cpp ui/app.cpp ui/theme.cpp ui/mock.cpp)
target_link_libraries(launcher_ui_tests PRIVATE st2_launcher_logic st2_launcher_imgui)
add_executable(launcher_fake_game tests/fake_game.cpp)

foreach(t st2_launcher_logic StrandedTogether2 launcher_tests launcher_ui_tests launcher_fake_game)
  target_compile_options(${t} PRIVATE /W4 /utf-8 /permissive- /MP /Zc:__cplusplus)
  target_compile_definitions(${t} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
endforeach()

foreach(t ini vdf code session install start status report)
  add_test(NAME launcher_${t} COMMAND launcher_tests ${t} $<TARGET_FILE:launcher_fake_game>)
endforeach()
add_test(NAME launcher_write_ini COMMAND launcher_tests write_ini $<TARGET_FILE:StrandedTogether2>)
add_test(NAME launcher_ui COMMAND launcher_ui_tests)
# Draws every page and fails when a text does not fit.
foreach(scale 1 1.25 1.5 2)
  add_test(NAME launcher_pages_${scale} COMMAND StrandedTogether2 --screenshot ${CMAKE_CURRENT_BINARY_DIR}/pages/${scale} --scale ${scale})
endforeach()
add_test(NAME launcher_pages_small COMMAND StrandedTogether2 --screenshot ${CMAKE_CURRENT_BINARY_DIR}/pages/small --size 820x480)
