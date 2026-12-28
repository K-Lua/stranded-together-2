# st2-testenv.exe: hidden runs of one or more games. See docs/testenv.md.
# Works on its own (cmake -S testenv -B build-testenv) and through add_subdirectory(testenv).
cmake_minimum_required(VERSION 3.24)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(St2TestEnv LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 20)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options(/W4 /utf-8 /permissive- /MP /Zc:__cplusplus)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  enable_testing()
endif()

add_library(st2_testenv_lib STATIC src/util.cpp src/scenario.cpp src/journal.cpp src/places.cpp src/game.cpp src/run.cpp)
target_include_directories(st2_testenv_lib PUBLIC src)
target_compile_definitions(st2_testenv_lib PUBLIC UNICODE _UNICODE)
target_link_libraries(st2_testenv_lib PUBLIC bcrypt shell32 user32 advapi32 psapi version)

add_executable(st2-testenv src/main.cpp)
target_link_libraries(st2-testenv PRIVATE st2_testenv_lib)

# A game started by the launcher's own code instead of ours.
set(launcher ${CMAKE_CURRENT_SOURCE_DIR}/../launcher/logic)
add_executable(st2-launch src/launch.cpp ${launcher}/util.cpp ${launcher}/ini.cpp ${launcher}/json.cpp ${launcher}/system.cpp ${launcher}/steam.cpp ${launcher}/modfile.cpp
  ${launcher}/session.cpp ${launcher}/status.cpp ${launcher}/report.cpp ${launcher}/backup.cpp ${launcher}/localtest.cpp ${launcher}/zip.cpp ${launcher}/http.cpp ${launcher}/update_rules.cpp ${launcher}/update.cpp ${launcher}/launcher.cpp ../native/net/join_code.cpp ../native/core/crypto.cpp)
target_compile_definitions(st2-launch PRIVATE UNICODE _UNICODE)
target_link_libraries(st2-launch PRIVATE bcrypt iphlpapi ws2_32 shell32 ole32 advapi32 version wintrust crypt32)
add_dependencies(st2-testenv st2-launch)

add_executable(st2-fakegame fakegame/fakegame.cpp)
target_link_libraries(st2-fakegame PRIVATE st2_testenv_lib)

add_executable(testenv_tests tests/testenv_tests.cpp)
target_link_libraries(testenv_tests PRIVATE st2_testenv_lib)
add_dependencies(testenv_tests st2-testenv st2-fakegame)

# One process per case, so that ctest -j runs them side by side.
foreach(t json condition ini scenarios journal
          one two eight reconnect crash bootcrash hang killed closed stop foreign saves badstep asked)
  add_test(NAME testenv_${t} COMMAND testenv_tests ${t} $<TARGET_FILE:st2-testenv> $<TARGET_FILE:st2-fakegame>
           ${CMAKE_CURRENT_SOURCE_DIR}/scenarios ${CMAKE_CURRENT_BINARY_DIR}/e2e)
  set_tests_properties(testenv_${t} PROPERTIES TIMEOUT 60)
endforeach()
