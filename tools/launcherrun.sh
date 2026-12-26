#!/bin/sh
# The run "launcher" (testenv/scenarios): the launcher writes the settings of host and guest as a player would get them, then the games start with them.
# tools/launcherrun.sh [--bin <folder with winhttp.dll>]
cd "$(dirname "$0")/.." || exit 1
cmake -S launcher -B build-launcher >/dev/null && cmake --build build-launcher --config Release --target launcher_tool -- -v:q -nologo &&
cmake -S testenv -B build-testenv >/dev/null && cmake --build build-testenv --config Release --target st2-testenv st2-launch -- -v:q -nologo || exit 1
D=testenv-local/launcher
rm -rf "$D"; mkdir -p "$D/host" "$D/g1"
code=$(build-launcher/Release/launcher_tool.exe --write-ini "$D/host" --role host --loopback --udp 27031 --name Host)
build-launcher/Release/launcher_tool.exe --write-ini "$D/g1" --role guest --loopback --code "$code" --name Guest > /dev/null
[ -s "$D/g1/st2.ini" ] || { echo "the launcher wrote no st2.ini"; exit 1; }
build-testenv/Release/st2-testenv.exe run launcher "$@"
