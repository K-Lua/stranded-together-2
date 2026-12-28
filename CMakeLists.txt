cmake_minimum_required(VERSION 3.24)
project(StrandedTogether2 VERSION 0.5.0 LANGUAGES C CXX RC)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
  add_compile_options(/W4 /utf-8 /permissive- /MP /Zc:__cplusplus)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()
add_compile_definitions(ST2_VERSION="${PROJECT_VERSION}")
enable_testing()

add_library(st2_core STATIC
  native/core/crypto.cpp native/core/link.cpp native/core/replica.cpp native/core/node.cpp)
target_include_directories(st2_core PUBLIC native)

add_library(st2_net STATIC
  native/net/udp_transport.cpp native/net/steam_transport.cpp native/net/join_code.cpp)
target_link_libraries(st2_net PUBLIC st2_core ws2_32)

function(st2_test name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE st2_core)
  target_compile_options(${name} PRIVATE /EHa)      # as the mod itself, whose code they run
  set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
endfunction()

st2_test(core_tests tests/core_tests.cpp)
# One process per group: ctest -j runs them side by side.
foreach(t link sync eight sixteen late owner drop restart host_restart leave place churn again ended changes bulk narrow shallow lossy beside code events heal stall limits twins kept clock elsewhere)
  add_test(NAME core_${t} COMMAND core_tests ${t})
endforeach()
st2_test(net_tests tests/net_tests.cpp)
target_link_libraries(net_tests PRIVATE st2_net)
foreach(t udp joincode)
  add_test(NAME net_${t} COMMAND net_tests ${t})
endforeach()

# ---- the mod
add_library(minhook STATIC third_party/minhook/src/buffer.c third_party/minhook/src/hook.c third_party/minhook/src/trampoline.c
  third_party/minhook/src/hde/hde64.c)
target_include_directories(minhook PUBLIC third_party/minhook/include)
target_compile_options(minhook PRIVATE /W0)

# -DST2_FEATURE_LIST="presence;cargo": only these, for a build of one's own while others are being written.
if(ST2_FEATURE_LIST)
  list(TRANSFORM ST2_FEATURE_LIST REPLACE "(.+)" "native/mod/features/\\1.cpp" OUTPUT_VARIABLE ST2_FEATURES)
else()
  file(GLOB ST2_FEATURES CONFIGURE_DEPENDS native/mod/features/*.cpp)
endif()
st2_test(pose_tests tests/pose_tests.cpp native/mod/features/players_pose.cpp)
add_test(NAME pose COMMAND pose_tests)
st2_test(bodies_tests tests/bodies_tests.cpp)
add_test(NAME bodies COMMAND bodies_tests)
st2_test(suit_tests tests/suit_tests.cpp)
add_test(NAME suit COMMAND suit_tests)
st2_test(presence_tests tests/presence_tests.cpp native/mod/features/presence.cpp)
add_test(NAME presence COMMAND presence_tests)
st2_test(campaign_tests tests/campaign_tests.cpp)
add_test(NAME campaign COMMAND campaign_tests)
st2_test(enemies_tests tests/enemies_tests.cpp native/mod/features/players_pose.cpp)
add_test(NAME enemies COMMAND enemies_tests)
st2_test(shots_tests tests/shots_tests.cpp)
add_test(NAME shots COMMAND shots_tests)
st2_test(throw_tests tests/throw_tests.cpp)
add_test(NAME throws COMMAND throw_tests)
st2_test(cargo_tests tests/cargo_tests.cpp)
add_test(NAME cargo COMMAND cargo_tests)
st2_test(world_tests tests/world_tests.cpp)
add_test(NAME world COMMAND world_tests)
st2_test(engine_tests tests/engine_tests.cpp native/mod/features/ride_engine.cpp)
add_test(NAME engine COMMAND engine_tests)
st2_test(transfer_tests tests/transfer_tests.cpp)
add_test(NAME transfer COMMAND transfer_tests)
st2_test(title_tests tests/title_tests.cpp)
add_test(NAME title COMMAND title_tests)
st2_test(local_tests tests/local_tests.cpp)
add_test(NAME local COMMAND local_tests)
st2_test(bind_tests tests/bind_tests.cpp)
add_test(NAME bind COMMAND bind_tests)
st2_test(fault_tests tests/fault_tests.cpp native/mod/common.cpp)
target_link_libraries(fault_tests PRIVATE bcrypt)
add_test(NAME fault COMMAND fault_tests)
st2_test(map_tests tests/map_tests.cpp)
add_test(NAME map COMMAND map_tests)
st2_test(st2_phantoms tests/phantoms.cpp)      # players without a game, for the long test
target_link_libraries(st2_phantoms PRIVATE st2_net)

# winhttp.dll in the game's folder: the whole mod is this one file.
string(REPLACE "." "," ST2_VERSION_COMMAS "${PROJECT_VERSION},0")
configure_file(native/mod/winhttp.rc.in ${CMAKE_CURRENT_BINARY_DIR}/winhttp.rc @ONLY)
add_library(st2 SHARED native/mod/common.cpp native/mod/bind.cpp native/mod/hook.cpp native/mod/platform.cpp native/mod/session.cpp
  native/mod/world.cpp native/mod/feature.cpp native/mod/transfer.cpp native/mod/title.cpp native/mod/status.cpp native/mod/crash.cpp native/mod/shot.cpp
  native/mod/pipe.cpp native/mod/probe.cpp native/mod/boot.cpp ${ST2_FEATURES} ${CMAKE_CURRENT_BINARY_DIR}/winhttp.rc)
set_target_properties(st2 PROPERTIES OUTPUT_NAME winhttp)
# /EHa: a fault inside a guarded call unwinds like an exception, so locks held by an object are released (tests/fault_tests.cpp).
target_compile_options(st2 PRIVATE /EHa /Zi)
target_link_options(st2 PRIVATE /DEBUG /OPT:REF /OPT:ICF /PDBALTPATH:winhttp.pdb /IGNORE:4104)   # winhttp.pdb: names for crash logs, never shipped
target_link_libraries(st2 PRIVATE st2_net minhook bcrypt cabinet dbghelp winmm windowscodecs dxguid ole32 shell32 advapi32)

