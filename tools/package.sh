#!/bin/sh
# What players get: dist/StrandedTogether2-<version>.zip. Its root is the game's folder: the launcher, the mod and one folder with the texts.
# Own build folders, all features, the launcher's and the core's tests first. Nothing else goes in: no symbols, no logs, no saves.
cd "$(dirname "$0")/.." || exit 1
V=$(sed -n 's/^project(StrandedTogether2 VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[ -n "$V" ] || { echo "no version in CMakeLists.txt"; exit 1; }
case $V in 0.1.0|0.2.0|0.2.1) echo "$V is released: its files stay as they are"; exit 1;; esac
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
rm -rf "$D" "$D.zip"; mkdir -p "$D/stranded_together_2"
cp build-launcher/Release/StrandedTogether2.exe build-package/Release/winhttp.dll "$D/" || exit 1
{ printf 'Dear ImGui\n\n'; cat third_party/imgui/LICENSE.txt; printf '\n\nMinHook\n\n'; cat third_party/minhook/LICENSE.txt; } | sed 's/\r*$/\r/' > "$D/stranded_together_2/THIRD-PARTY.txt" || exit 1
sed 's/\r*$/\r/' LICENSE > "$D/stranded_together_2/LICENSE.txt" || exit 1
sed 's/\r*$/\r/' NOTICE.md > "$D/stranded_together_2/NOTICE.txt" || exit 1
sed 's/\r*$/\r/' > "$D/stranded_together_2/README.txt" <<TEXT
Stranded Together 2, version $V
Online co-op for DEATH STRANDING 2: ON THE BEACH. An early test version.

INSTALL
  Extract the whole zip into the game's folder, so that these three lie beside DS2.exe:
      StrandedTogether2.exe
      winhttp.dll
      stranded_together_2   (this folder)
  To find the game's folder: in Steam, right-click the game, Manage, Browse local files.
  If Windows asks whether to replace a winhttp.dll that is not from this mod, choose Skip: another mod uses that file, and only one can be there.
  Then start StrandedTogether2.exe. A normal start from Steam is always the untouched game.

PLAY
  Host: send your join code to your friends, press "Start and host", then choose a save in the game's main menu.
  Join: paste the code, press "Join the game". Your game waits in its main menu and loads the host's world by itself.
  Everybody needs the same version of the mod. Guests never open or change their own saves.

SAVES
  Before every start as host, the launcher copies your saves to stranded_together_2\\backups. The newest five copies stay, the last one
  of each of the newest seven days, and the very first.
  To go back to one: close the game, MOVE the folder with the long number out of Documents\\DEATH STRANDING 2 - ON THE BEACH (do not copy over it),
  and copy the one from the backup there. When you host again, take the game's own Continue or Load Game in the main menu, not
  "Continue the session": that is the mod's own, newer save.

UPDATE
  The launcher looks for a new version when it starts and says so. It loads and installs one only when you press Update. Update together
  with your friends: everybody needs the same version. You can turn the look off on the Settings page.
  By hand: close the game and the launcher, extract the new zip into the game's folder and let Windows replace the files.
  If StrandedTogether2.exe is gone after an update, take it from stranded_together_2\\update\\old.

REMOVE
  Delete the three from the game's folder. Your settings and the copies of your saves are in stranded_together_2: keep what you want to keep.

VIRUS SCANNERS
  This program is new and not signed yet, so Windows may warn about it, and a virus scanner may call it suspicious or take it away: it starts a
  game, loads its own updates from the address below when you press Update, and winhttp.dll changes how that game works, which is what a
  scanner looks out for. You do not have to take our word for it. The complete source is
  public (address below), you can read it and build the same files from it, or wait until there is a signed version. If you think that the
  warning is wrong, you can report the file to Microsoft: https://www.microsoft.com/wdsi/filesubmission

HELP
  Known problems and new versions: https://github.com/TrollTaylor/stranded-together-2
TEXT
# The user's name in a path would be in every copy.
if grep -raqi "Users.\{1,2\}$(basename "$HOME")" "$D"; then echo "a file names this PC's user: not packed"; exit 1; fi
# Packed, then read again: the zip itself is looked at, not the folder it was made from.
python - "$D" <<'PACK' || { rm -f "$D.zip"; exit 1; }
import os, sys, zipfile
top = sys.argv[1]
want = ["StrandedTogether2.exe", "stranded_together_2/LICENSE.txt", "stranded_together_2/NOTICE.txt", "stranded_together_2/README.txt", "stranded_together_2/THIRD-PARTY.txt", "winhttp.dll"]
with zipfile.ZipFile(top + ".zip", "w", zipfile.ZIP_DEFLATED) as z:
    for folder, _, files in os.walk(top):
        for f in files:
            path = os.path.join(folder, f)
            z.write(path, os.path.relpath(path, top))
with zipfile.ZipFile(top + ".zip") as z:
    have = sorted(z.namelist())
    if have != want: sys.exit("other files in the zip than expected: " + ", ".join(have))
    for n in have:
        if z.read(n) != open(os.path.join(top, n), "rb").read(): sys.exit(n + " is damaged in the zip")
print("the zip holds exactly: " + ", ".join(have))
PACK
# The launchers that players have must be able to take it: the same check that they do.
build-launcher/Release/launcher_tool.exe --check-update "$D.zip" "$V" || { rm -f "$D.zip"; exit 1; }
sha256sum "$D.zip"
tail -3 build/package-test1.log | head -1; tail -3 build/package-test2.log | head -1; ls -la "$D" "$D/stranded_together_2" "$D.zip"
