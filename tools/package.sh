#!/bin/sh
# What players get: dist/StrandedTogether2-<version>.zip with the launcher, the mod and its proxy. Own build folders, all features,
# the launcher's and the core's tests first. Nothing else goes in: no symbols, no logs, no saves.
cd "$(dirname "$0")/.." || exit 1
V=$(sed -n 's/^project(StrandedTogether2 VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[ -n "$V" ] || { echo "no version in CMakeLists.txt"; exit 1; }
BUILD=build-package FEATURES= tools/build.sh > build/package-mod.log 2>&1 &
mod=$!
{ cmake -S launcher -B build-launcher -G "Visual Studio 17 2022" -A x64 && cmake --build build-launcher --config Release -- -v:m -nologo; } > build/package-launcher.log 2>&1 &
launcher=$!
wait $mod || { tail -20 build/package-mod.log; exit 1; }
wait $launcher || { tail -20 build/package-launcher.log; exit 1; }
ctest --test-dir build-package -C Release -j 12 --output-on-failure > build/package-test1.log 2>&1 & a=$!
ctest --test-dir build-launcher -C Release -j 12 --output-on-failure > build/package-test2.log 2>&1 & b=$!
wait $a || { tail -30 build/package-test1.log; exit 1; }
wait $b || { tail -30 build/package-test2.log; exit 1; }
D="dist/StrandedTogether2-$V"
rm -rf "$D" "$D.zip"; mkdir -p "$D"
cp build-launcher/Release/StrandedTogether2.exe build-package/Release/st2.dll build-package/Release/winhttp.dll LICENSE "$D/" || exit 1
{ printf 'Dear ImGui\n\n'; cat third_party/imgui/LICENSE.txt; printf '\n\nMinHook\n\n'; cat third_party/minhook/LICENSE.txt; } > "$D/THIRD-PARTY.txt" || exit 1
printf 'Stranded Together 2 %s\r\n\r\nExtract this folder anywhere and start StrandedTogether2.exe. Keep the files together.\r\nEARLY TEST VERSION: copy Documents\\DEATH STRANDING 2 - ON THE BEACH to a safe place before you host.\r\nHost: send your join code to your friends, then "Start and host".\r\nJoin: paste the code, then "Join the game". Your own saves are never opened or changed.\r\nA normal start from Steam is always the untouched game.\r\nHelp and known problems: https://github.com/TrollTaylor/stranded-together-2\r\n' "$V" > "$D/README.txt"
# The user's name in a path would be in every copy.
if grep -aqi "Users.\{1,2\}$(basename "$HOME")" "$D"/*.exe "$D"/*.dll; then echo "a file names this PC's user: not packed"; exit 1; fi
powershell -NoProfile -Command "Compress-Archive -Path '$D' -DestinationPath '$D.zip'" || exit 1
tail -3 build/package-test1.log | head -1; tail -3 build/package-test2.log | head -1; ls -la "$D" "$D.zip"
