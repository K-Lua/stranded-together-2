#!/bin/sh
# The run "launcher" (testenv/scenarios): the launcher writes the settings of host and guest as a player would get them, then the games start with them.
# tools/launcherrun.sh [--bin <folder with st2.dll and winhttp.dll>]
cd "$(dirname "$0")/.." || exit 1
cmake -S launcher -B build-launcher >/dev/null && cmake --build build-launcher --config Release --target StrandedTogether2 -- -v:q -nologo &&
cmake -S testenv -B build-testenv >/dev/null && cmake --build build-testenv --config Release --target st2-testenv st2-launch -- -v:q -nologo || exit 1
D=testenv-local/launcher
rm -rf "$D"; mkdir -p "$D/host" "$D/g1"
code=$(build-launcher/Release/StrandedTogether2.exe --write-ini "$D/host" --role host --loopback --udp 27031 --name Host | cat)
build-launcher/Release/StrandedTogether2.exe --write-ini "$D/g1" --role guest --loopback --code "$code" --name Guest --model tomorrow | cat
[ -s "$D/g1/st2.ini" ] || { echo "the launcher wrote no st2.ini"; exit 1; }
build-testenv/Release/st2-testenv.exe run launcher "$@"
