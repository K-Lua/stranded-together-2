# Saves, title flow, loading, pause (DS2.exe build 23923251)

Image base 0x140000000. Read in the code; what has also been seen in the running game is in section 1.1.
Unmarked statements are PROVEN (the code was read). LIKELY and GUESS are marked.
Two parts were also checked offline on the copied 100% save: the file format and the MD5.
Machine-readable list: `tools/re/bindings/save-flow.json`.

## 1. The short version

| Need | Lever | State |
|---|---|---|
| Keep the mod away from real saves | hook `SHGetFolderPathW` (IAT 0x142C16730) before the app object exists | PROVEN path code |
| Guest never writes progress to disk | detour `StartSave` 0x1406BB130, force slot to -2 (Memory) | live |
| Host makes a save for guests | `StartSave` with slot -2, then read the buffer at `SaveGameSystem+0xD8` | live |
| Guest loads the host's save | copy blob into the same buffer, then `RequestLoad` 0x1406BA6B0 with slot -2 | live |
| Continue / load slot N, no input | `UIQueueLoad` 0x14149FBB0 (what the game's own load menu calls) | PROVEN code |
| Is a load running | `IsLoadBusyAny` 0x140709C60 | PROVEN |
| Which area | `GetCurrentArea` 0x1406A5B30 | PROVEN |
| Stop pauses | detour GameModule `Pause`/`Unpause` 0x14070BDC0 / 0x14070BEE0 | PROVEN choke points |

DS1 needed files, 31 file hooks and a save rewrite. DS2 has a real "Memory" slot, so a save can go from
one game to all others without touching a file.

### 1.1 Seen in the running game

- A guest without any save of its own enters the host's world: the snapshot is 12.8 MB, takes about 100 ms to make and 2.7 MB on the line.
- In the title, act only after the menu's OnShowSelectList.
- **The picture is held apart from the world.** Byte +0xAA9 of the object at `[0x146F366C0]` holds the loading picture. When a load is started without the game's own menu it
  has to be cleared, or the bar stays on the screen while the world behind it runs. The phase "world" alone is therefore no proof: look at a picture.
- `RenderSetMode` 0x1420C40E0 takes an **i32** (how many threads compile pipelines: 1 while playing, 2 while loading). A wrong width gives a number the game
  answers with a deliberate crash (0x1420C436A).
- A load out of a running world needs no fade (`ReloadLast` and SelectAndLoadGame were called from the running world, LIVE), but the pause it takes must go through (section 9).

## 2. Paths and files

`nx::NxAppImpl` (global pointer 0x14A1BB550, vtable 0x143223D30) builds the roots in 0x140D0BF20 (caller 0x140D0C450):

| Root | Source | Where |
|---|---|---|
| Documents\DEATH STRANDING 2 - ON THE BEACH\ | `SHGetFolderPathW` CSIDL 5 | app+0xBA, wchar[260]; getter vt+0xD0 |
| AppData\KOJIMA PRODUCTIONS\DEATH STRANDING 2 - ON THE BEACH\ | `SHGetFolderPathW` CSIDL 0x1A | app+0x310; getter vt+0xD8 |
| failure flag (missing Documents dialog) | | app+0xD88 |

0x1400C42E0 registers the engine's virtual devices from them: `user:` = Documents root + `<steamid64>\`,
`docs:`, `appdata:`, `user_screenshots:`. The id comes from `NxSteam` (0x14A1BB5D8) vt+0x48.
All save files are `user:<name>.dat`. The profile is `user:profile.dat`.

- **Redirect:** answer CSIDL 5 and 0x1A with a sandbox folder. This moves saves, profile, config, log and crash
  files, and keeps them out of Steam Auto-Cloud (its marker file is in the real user folder).
- The hook must be in before 0x140D0BF20 runs. A winhttp proxy can do that in DllMain. LIKELY early enough: probe P1.
- Not read: `SHGetKnownFolderPath` users 0x140D62BB0 and 0x142057143. Registry settings
  (HKCU\Software\KOJIMA PRODUCTIONS\...) are NOT moved by this.
- Documents may be redirected to OneDrive. Never build the path yourself; ask the same API.
- No single-instance mutex was found (the one `CreateMutexA` user, 0x1400E3350, is not one). LIKELY two games can run.
- File API IAT slots: CreateFileW 0x142C16F40, MoveFileExW 0x142C16FB8, DeleteFileW 0x142C16F48. Use them only for a
  self-test ("log any write outside the sandbox").

## 3. Save file format (decoded offline, all checks passed)

```
+0x00 u64 0xA9FBB52DC10EF649   +0x08 version 0   +0x10 u64 0xF08BD34DDA51F01E   +0x18 u32 seed
+0x20 ... XOR with a repeating 16-byte key = MurmurHash3_x64_128(seed 0x2A) of {u32 seed, 12 constant bytes}
+0x20 {u16 0, u16 nBlocks (<0x60), u32 ownerLen}   +0x30 u32 blockSize[nBlocks], owner string, blocks
```

The 12 bytes are 4..15 of 0x143466D50. The key restarts at each block. A block is LZ4, or raw if it did not shrink.
Block 0 = 0x520 header (campaign id, version 0x0A, title, area text, FILETIME). Block 1 = thumbnail.
Blocks 2.. = the payload in 0x40000 chunks. Payload = one 16 MB (0x1000000) buffer:

| Buffer offset | What |
|---|---|
| +0x00 | game version text "v1.7.76.0" |
| +0x24 u8 | save version, must be 10 |
| +0x25 u8 | bit 0 New Game Plus, bit 7 must equal `0x1406B7FF0(1)` |
| +0x26 u16 | campaign id. 0x56D3 = hash16("ds_world"), LIKELY the same for every area |
| +0x2C / +0x30 | game time block |
| +0x130 / +0x134 | slot / type it was made with |
| +0x138, +0x148.. | playthrough and save GUIDs |
| +0x190 | offset of the fact block |
| +0x198 | world position used for the restart |
| +0x1EC 16 B | MD5 of the serialized data, first byte XOR 6 |
| +0x1FC u32 | serialized size |
| +0x200 | serialized data |

- **There is an MD5, but the file container has no signature.** Checked offline: 13,327,566 bytes of data in the 100% save,
  MD5 matches. It is written only by the file path (0x1406B7490). It is tested by 0x1406B74D0 (file read) and in
  InGame state 9 (0x14071A900). The Memory load (section 5) does not test it. Fill it in anyway when building a blob.
- **No account check in practice.** The owner string is compared with global 0x1444E5550, which nothing ever sets.
  Another player's save loads. A file with a non-empty owner fails with result 0x12.
- The payload holds account ids and names of *other* online players (`steam_<id>`): their shared structures.
  Treat blobs as private: send only to session members, never log or upload them, delete with the sandbox.

### Backend

`SaveDataSystem*` global 0x146247270 (`SaveDataSystemPC`, vtable 0x1433E9998), one worker thread (0x1421611D0).
vt+0x18 lists slots from a **cached** list, vt+0x38 (0x14215CCC0) refreshes one name, vt+0x50 creates a `SaveDataSlotPC`
(vtable 0x1433E9A28: +0x28 Read 0x14215DB20, +0x30 Write 0x14215DB80, +0x40 done?, +0x48 result).
Results: 2 ok, 3 failed, 7 missing, 0x12 corrupt. A missing file falls back to `<name>.tmp`.
A file dropped in while the game runs is not seen until the list is refreshed.

## 4. Slot model

| | Values |
|---|---|
| ESaveGameType | 1 Manual, 2 Quick, 4 Automatic, 8 Checkpoint, 0x40 DSQuick, 0x7F All, 0x10 internal retry |
| ESaveGameSlot | **-2 Memory**, -1 newest/auto, 0..9 |
| RestoreReason | 1 Manual, 2 Continue, 3 MissionFailed, 4 NewGamePlusStart, 5 (internal) blank start |
| SubReason | 0 None, 1 GameOverNormal, 2 GameOverAllDream, 3 GameOverLouDied, 4 PreloadAtTitle |

File names: `manualsave<N>`, `quicksave<N>`, `autosave<N>`, `checkpointsave<N>`; type to name 0x1406B8150.

`GameModule*` 0x14623E338. `SaveGameSystem` (SGS) is embedded at GameModule+0x298 (vtable 0x1431833A8):

| Offset | What |
|---|---|
| +0xA8 / +0xB0 | entry count / array (= GameModule+0x340/+0x348) |
| +0xC0 | running serialize jobs |
| +0xD0 | current file slot object |
| **+0xD8** | **16 MB buffer pointer** (index int at +0xE0) |
| +0x193 | last save result: 1 ok, 2 failed. A save that is dropped on the way leaves the old value |
| +0x1A0 | save/load listeners (vt+8 save ok, vt+0x10 save failed) |

Entry (0x170 bytes): +0x10 state, +0x18 type, +0x19 slot, +0x1A restore reason, +0x152 sub reason.

| VA | Function | Notes |
|---|---|---|
| 0x1406BB130 | `StartSave(sgs, u8 type, i8 slot, u32, char, String* title, u64[2]* id, u64, char mode, void* req)` | the only save start. Callers: coordinator tick, 0x140720DC0 |
| 0x1406BA6B0 | `RequestLoad(sgs, u32 4, u8 type, i8 slot, u8 reason, u8 subReason, u8 1, u32 -1)` | the only in-game load start |
| 0x140678FB0 | `SelectAndLoadGame(_, type, slot, reason, sub)` | checks the save exists, RequestLoad, sets app mode |
| 0x140B65820 | `ReloadLast(_, reason, sub)` | RequestLoad with coordinator +0x220/+0x221 |
| 0x1406BB890 | SGS tick | state machine below; game thread |
| 0x1406BD450 | serialize | worker job; writes into the 16 MB buffer |
| 0x1406BE220 | file write | sets metadata, thumbnail, MD5, then slot Write |
| 0x1406BE860 | restore | reads the buffer into the world |
| 0x140678450 | `SaveGameExists` | |
| 0x1406C0040 | `DeleteSave(sgs, type, slot)` | |

**Entry states.** Save: 1 start job, 2 wait, 3 write file (**skipped for slot -2**), 4 finish: listeners told "ok", result 1.
Load: 5 (**slot -2: use the buffer as it is, no file**; else read 16 MB), 6-7 wait, 8 validate and restore,
9-0xD error, 0xE-0x13 wait for world and finish, 0x17 remove.
"Load running" in the game's own code means state 5..0x13.

State 8 accepts a blob when: version byte is 10, flag bit 7 matches, and the campaign id equals the current one.
Reason 5 skips that test and starts blank in area 100.

**Which file slot -1 becomes** (read in code, 0x1406B84C0): the lowest free number while there are fewer than ten autosaves (99 manual ones); with ten the oldest, or first one of an old version. In area
800 an autosave made there is written over even if numbers are free. A number from 0 on is taken as it is. The list is a cache: count 0x14A1DE5F0, entries at +8, 0x40 bytes each (name +0, time +8 in
100 ns since 1601), lock at SaveDataSystem +0x60. It is filled at the start of the game from the files `<type><0..98>.dat` and kept up to date by each write.

**How a file is written** (read in code, 0x14215FD40): all of it goes to `<name>.dat.tmp`, then the old `.dat` is deleted and the new one renamed. A game that ends while it writes leaves the old file whole.
Only between the delete and the rename there is just the complete `.tmp`: the list does not show it, though reading that number would find it. No flush to the disk was seen before the rename, so what a
power cut leaves is not known.

**What makes RequestLoad do nothing** (silently): GameModule state < 4 or == 7, a load already active,
`AllowSaveGames` off. GameModule state object at +0x490, vt+8 = id: 1 Loading, 3 SyncingObjects, 4 PreGame, 5 InGame.
**What makes StartSave do nothing:** load active, `AllowSaveGames` off, the player object missing or its bit 8 at +0x98 set
(LIKELY dead), or a menu/world check that is skipped when `mode == 3`. State 1 also fails (code 2) if any listed player has that bit.

`AllowSaveGames` (LIKELY the name; byte +0x20 of the settings object behind 0x146281F60+0x50) blocks loads too.
Do not use it to stop guests saving.

### What a save covers

The serializer writes, in order: player spawn point, checkpoint GUIDs, area manager state (0x146266968), the fact database
(0x1462473C8), persistent object list (0x14623DF28), 0x14623E380, the DS systems block (0x140B0ADC0), 0x14623E670, 0x14623F9B8,
online world data (0x14623FA20), map/menu data, then sends `MsgPostSavePlayer` to every listed player.
LIKELY this includes missions, facts, structures, deliveries, baggage and Sam's kit in one blob.
So a guest who loads the host's save also becomes the host's Sam: own kit, look and position must be restored by the mod after the load.

## 5. Moving the host's save to N guests

1. Host: `StartSave(sgs, 8, -2, ..., mode 3)` on the game thread. Wait until the entry is gone and +0x193 == 1.
   Template: the call in 0x140720DC0 (type 8, slot 0xFF, u32 1). `title` and `id` are read without a null test: pass an
   empty String and 16 zero bytes. `req` may be null. `mode` 3 is the coordinator's normal value.
2. Host: on the game thread copy `0x200 + [buf+0x1FC]` bytes from `*(sgs+0xD8)`. Set the MD5. LZ4 it on a worker.
   Expect about 13 MB raw, 3.4 MB packed for a 100% save.
3. Send the same blob to every guest. Id = {session id, serial, MD5}. One sender per guest, own pace.
4. Guest: check size (<= 0x1000000), MD5, version 10, campaign id. On the game thread, with no entry active and job count 0,
   copy it to `*(sgs+0xD8)` and zero 0x200 bytes after the end. Then `RequestLoad(sgs, 4, 8, -2, 2, 0, 1, -1)`.
5. Guest says "world ready" only when section 7's test holds.

At the title, `SelectAndLoadGame` also sets the application mode. Whether RequestLoad alone leaves the title is open: probe P3.
Fallback with files: write `checkpointsave0.dat` in the guest sandbox before start, and press Continue by code (section 6).

**Guests never save to disk.** Detour StartSave; on a guest set `slot = -2`. The game then serializes, skips the file and reports
success, so scripts and menus that wait for a save do not hang. Dropping the call instead leaves waiters without an answer
(DS1 lost time on exactly that). Two costs:
- each such save overwrites the buffer. Do not let it run between steps 4 and the restore: refuse StartSave while a blob is pending.
- "reload last save" then restores the guest's own Memory save. In co-op route game over through the mod instead (section 9).

Three things keep a guest's own files safe, each by itself: his folders are the sandbox (`redirect` is always on for a guest, common.cpp and boot.cpp); `SlotFor` (transfer_rules.hpp) sends
every save to the memory slot by the role alone, whoever starts it; and a game keeps the role it was started with: an invitation accepted by a host is refused (`Node::Join`), he has to quit first.

`profile.dat` is still written by 0x140687240 (options, difficulty). The sandbox catches it.

## 6. Title and starting a game without input

The title is not a separate map: the last save is preloaded and `WaitOnTitle` (state bit 67) holds it.
GameModule+0x4D8 = hash of the preloaded save, -1 = none. The menu's page, its entries and the guest's version of it: title.md.

| VA | Script name | |
|---|---|---|
| 0x1414DDD60 | OnContinueGame | sets title controller action (0x400/0x800, or 1), fades |
| 0x1414DE120 | OnNewGame | action 2, or 8 when a save exists; sets GameModule+0x4D6 bit 5 when nothing is preloaded |
| 0x1414DE300 | OnSelectLoadSlot | opens the load page |
| 0x1414DE920 | OnPressAcceptDifficulty | action 4, stores difficulty at controller+0x51 |
| 0x1414DF240 | OnStartGameFlowImpl | closes the title page, loads "newest" if nothing is preloaded |
| 0x1414DE860 | OnExitGame | |

Names come from the registration table 0x1414DCB20 (function follows its name; confirmed by OnPressAcceptFontSize writing "FontSize").

Without input, in order of preference:
1. **Load slot N:** `UIQueueLoad(ui, type, slot, reason, subReason)` 0x14149FBB0, where `ui = **(void***)0x14623EBF8`
   (two loads, checked at the call 0x1414DF2E5; test both for null). It fades and the page manager then calls SelectAndLoadGame. From a running world: section 6.1.
2. **Newest save:** same call with type 0x7F, slot 0xFF, reason 2 (the game itself uses reason 1 in OnStartGameFlowImpl).
3. **Return to title:** 0x14070A100(1, preloadLast, 0): title.md, section 3.
4. **New game:** 0x14070A9F0(GameModule*) sets +0x4D6 bits 2 and 4; the GameModule tick then does the blank start.
   GUESS that this alone is enough from the title.

Difficulty: `[[0x146281F68]+0xA0]+1` is the profile's current value (0..5 = VeryEasy..Extreme). The byte at +0x48 changes how 3 is shown.
LIKELY it is a profile setting rather than save data, so the host must send it separately.

### 6.1 A load out of a running world, from every screen

Two ways, and each works only where the other does not (`QueueLoad`, transfer.cpp):

| | `ReloadLastFade(delay, reason)` 0x14067B1D0 | `UIQueueLoad` 0x14149FBB0 |
|---|---|---|
| No page open | begins inside the call with delay 0 | does nothing |
| A page open (map, ring terminal, menus) | a delay above 0 is a timer on the world's clock (entity manager +0x2038), which stands while a page pauses the game: it never begins (LIVE). With 0 the pages would stay open | shuts all pages, then loads |

The pages are one manager, `*(ui + 0x19B8)`, tick 0x1414A5CB0: +0x18 open, +0x50 how many, +0x30 the pages (2 bytes each), +0x64 flags, +0x66 the page on top, +0x124 step, +0x13A what comes after the pages are shut
(1 load, 2 reload the last, 3 title), +0x13B type, +0x13C slot, +0x13D reason. `UIQueueLoad` sets flag 0x800; after the fade all pages are shut (0x1414A67C0, flag 0x1000) and +0x124 goes 1, 2.
In step 2 it waits until flag 2 is clear, the fade is over, and **`DSSubspaceState` is not running**.

`DSSubspaceState` (vtable 0x1432A6618, second controller of `g_DSStateMachineManager`, state bit 9) is the room behind some pages: orders, cargo, backpack, vehicle and costume pages. The page that began it ends it when the player leaves it.
Pages shut by force do not always: the map page (0x1416A1A70) leaves it to the page above it when it was opened for orders, so the load waited for good and the player had an empty paused screen (LIVE).
`SubspaceEnd(fade)` 0x1413D3630 is the game's own request to end it and does nothing when none runs; the mod sends it while a queued load waits (`EndView`).

**Pages that a script opened.** The delivery terminal is a sequence network: a node opens the page, and when it is shut takes the next node by the page's choice. The terminal's top page (4) opens with the choice 0x1E, none
(+0x8B, 0x1415039D0), and its node (0x142047400) looks it up unchecked among 29 next nodes: shut by force, the game crashes at 0x14048BF9B (LIVE). The preparation page (0x17) is the same with 0x0A at +0x4C and 9 next nodes
(0x142046000, READ IN CODE). With both nodes held while flag 0x1000 is set there was no crash, but step 2 waited for good (the terminal sets flag 2), and after the load the terminal's flags (0xA) were still set and Sam could not sit down at a terminal again (LIVE). So the
mod shuts pages only when the first one is 2 (the map and all of the ring terminal) or 0x2A (photo mode); everywhere else a guest's load goes by `ReloadLastFade(0.4)`, which runs on as nothing is paused there.
Not solved: a map opened in these 0.4 s, or a page of a script that pauses the game, holds the load until the player closes it.

## 7. World state

`DSGameState*` 0x14623E4C0. Bits 0-63 at +0x160, 64-127 at +0x168; next frame's set at +0x170/+0x178; SRWLOCK at +0x180.
Read the current set without the lock; write only through the game.

| Bit | Name | Bit | Name |
|---|---|---|---|
| 0 | TerminalOperation | 24 | Loading |
| 2 | PauseMenu | 30 | SystemPause |
| 3 | PrivateRoom | 31 | AreaChanging |
| 6 / 20 | Cutscene / InGameCutscene | 40 | WaitCloseLoadingScreen |
| 12 | Result | 41 / 42 | PlayerDied / PlayerFainted |
| 13 | FastTravel | 67 | **WaitOnTitle** |
| 14 | GameOver | 77 | PhotoMode |

**World ready** = GameModule state id 5, and `IsLoadBusyAny(GameModule*)` 0x140709C60 false, and bits 24, 28, 31, 40 and 67 clear,
and a local player exists. Hold it for about a second (LIKELY enough: P4).
Do not use the script export `IsGameLoading`: in this build it is a stub that returns false.

**Area.** `GetCurrentArea(GameModule*)` 0x1406A5B30 -> 100 l100_mex, 200 l200_aus, 300/310 usa, 400/500/600 Nirvana,
700/710 beach, 800 l800_fra, 900 l900_wtl, 910 l910_sea, 0xFFFF none.
Area manager 0x146266968: +0x50 current, +0x54 requested, +0xA4 reason, +0xA8 active flag.
`ChangeArea` 0x140709CC0(_, i16 area, u8, WorldTransform*, u32 reason, u8) refuses while loading or when already there, then
calls `RequestSwitchArea` 0x140BE6420(areaMgr, area, reason) and sets the AreaChanging bit.
Hook 0x140BE6420 to learn about every change; the blank start uses it directly.

## 8. When the game saves

Requests go to `DSSaveCoordinator` (0x14623E538) through **RequestSave 0x140B64410(coordinator, req*)**; its tick 0x140B64EA0
checks the refusal mask (0x140B689E0 / 0x140B65350) and calls StartSave. req+0 is a source code:

| Code | Type | Source |
|---|---|---|
| 1, 2 | 4 / 8 | script DSCreateSaveGame, mission start 0x14074F000 |
| 3 | 4 | resting (DSPlayerTakeABreakActionPlugin) |
| 4 | 4 | leaving a terminal; also a sequence network node |
| 7 | 1 | manual save menu 0x141717020 |
| 8 | 0x40 | DSQuick, UI 0x1416F1B00 |
| 9 | 4 | auto save leaving private room, area 100 or 200 only (0x140B63DB0) |
| 0xB | 0x10 | retry point DSCreateSaveGameForRetry |
| 0xC, 0x10, 0x15 | 4 | 0x140B14810, 0x140F527C0, UI 0x1415138F0 |
| 0x11, 0x12 | 4 / 8 | before bike battle, leaving private room |
| 0x13, 0x14 | 4 / 8 | private room requester 0x140B63430 |
| 0x16 | - | before the Higgs fight |

The pending request lies at +0x100 (type +0x130, slot +0x131, -1 = none); 0x140B5CD30 clears it. When StartSave does nothing it stays and is tried again in every frame, and only a type 8
request can replace it. Result at +0x2F3: 1 issued, 2 refused, 3 done. Timers +0x230 (20 s), +0x234 (30 s), +0x238 (180 s).
Requests are dropped on the title and can be refused: enemy or BT area, vehicle, danger, moving baggage, loading and more
(the bits of 0x140B65350 are `EDSUnsaveReason`, 44 values, names at 0x142DD7D00). So a host snapshot must call StartSave itself, retry, and
never assume a request worked. Snapshotting while the game would refuse is a risk for the *content* (half-moved baggage):
still ask 0x140B65350 and wait up to a limit.

**There is no autosave by time** (read in code), and beginning an order is no reason either: in about 100 starts in our logs 3 were followed by a save. So the mod saves by itself:
a memory save (section 5) on the host, at least 3 minutes after the last save or load (1 minute with others in the session), once structures, orders, the network, points, roads or players' vehicles differ from those at the last save
(`AutoSave` in transfer.cpp). It waits while a menu is open, during scenes, death and loads, and while the refusal mask holds anything but bits 0 and 21 (with others in the session also 2, 3 and 34: an enemy's area, a drive).
`status` shows `unsaved`, `saved_s`, `save_held_by`, `kept` (the mod's file for what is played now, empty: none yet) and `kept_s` (its age) under `transfer`.

**The mod's own files** (rules in session_save.hpp and transfer_rules.hpp, the disk in session_file.hpp). With ten autosaves the game writes over the oldest, so a save of the mod among them
would cost the player one of his. The mod's are not the game's files at all: `saves/<account>/session<n>.st2` in the mod's folder, a head and the same blob that goes to a guest. `<account>`
is a hash of the SteamID64; the number itself is in no log.

- **A number for every state.** Each save, the mod's and the game's own, gets one that is higher than all before it: the time, or one more than the highest seen. A wrong clock does not
  change the order.
- **A line of play has a file of its own.** The head names the line, and what is played knows the number of the state it goes on from (`Played`, `Now::base`). A save goes over a file only
  when exactly that state is in it. After an older save was loaded, or on another PC with the same folder, or while somebody holds the file, it goes to a new one.
- **Which save was loaded** is read from the buffer: the game gives every save a GUID at +0x148 (the campaign's is at +0x138). `game.txt` beside the files notes for the game's own saves
  which line and state they belong to. A save it does not know begins a line; so a lost `game.txt` costs a file more, never one that is there.
- **Twelve files stay.** The thirteenth drops first what was left behind within a line (a retry point, say), beginning with the least play time ahead; then the line that rested longest. The
  file with the most play time always stays.
- A file that is damaged (checksum over head and body), of another version or account, or cannot be opened is never written over, never dropped and never counted. The launcher says so.
- The file goes to `<name>.tmp`, is flushed, then moved over the old one: a crash or a full disk leaves the old file whole.
- The two files of 0.1.0 (`saves/session0.st2`, `session1.st2`) are read and never written. They do not say whose they are: the menu offers one only when the game's newest save is of the same
  campaign and older.
- **In the title** the mod looks for a state that is ahead of the save the game has put behind its menu. With both numbers known they decide; for a save made without the mod it is the
  clock, or more play time in the same campaign (play time in seconds: double at GameModule+0x160). What the menu shows then: title.md, section 5.
- **Two copies in memory.** The host's last save (`g_host.own`) and the copy for guests (`g_blob`) are kept apart. The buffer is shared, and "load the last save" with slot -2 takes what is in
  it: after a start the game's newest file is loaded this way (type 0x7F, slot -2), so without that a copy for a guest would become the host's last save. A load gets its world when its entry
  is the first one: before that a save may still be on its way from the same buffer to its file.
- A copy for a guest waits up to 20 s while the host fights, falls or is in danger (`kBadMoment`); the mod's own save waits for all reasons but 21.
- A spot (`save from`, architecture.md) carries the number of the save it was made from, which may be one of a session: `Played::Spot` takes that number over, and nothing played from it reaches a file.
- The game's "last save" fields (+0x220/+0x221) name the memory slot after the mod's save, so "load the last save" after a death leads to it. They are set when a save is finished and in the
  restore of a load (0x1406BE860), not when RequestLoad is called. A retry point (type 0x10) does not set them.
- A save counts as done only when an entry was made and result +0x193, cleared at that moment, is 1. Dropped or failed: asked again after 30 s. A load counts as begun only when there is an
  entry in state 5 to 0x13 that was not there before: `RequestLoad` may refuse without a word, and it throws away saves that have not begun.

`EDSUnsaveReason`, by bit: 1 BTEncounter, 2 EnemyArea, 3 RideVehicle, 4 PoisonArea, 5 FallingSam, 6 Adrenaline, 7 InWater, 8 BossBattle, 9 WaitSavingByGame, 10 WaitSavingBySystem,
11 CancelSavingByGame, 12 CancelSavingBySystem, 13 IsLoading, 14 DisableAutosaveByFact, 15 DisableSaveByFact, 16 MovingSamBaggages, 17 BusyBaggageManager, 18 BusyLostBaggageSystem,
19 BaggageInTarSwamp, 20 ZipLine, 21 InFiringRange, 22 InDanger, 23 InDSPreparationPhase, 24 BusyMissionSystem, 25 BikeBattleMode, 26 BusyParkingManager, 27 BeginCountDown,
28 InconvenientAction, 29 Wildfire, 30 OutOfArea, 31 Earthquake, 32 RunForbidSaveTimer, 33 BusyConstructionManager, 34 RideBike, 35 BusyAidRequestStart, 36 CCEncounter,
37 TheMuleRunning, 38 UsingCatapult, 39 BeachArea, 40 WeaponReloading, 41 OnStrandObject, 42 OutOfPrivateRoomByFact, 43 WaitingChangeSection.

LIVE (runs 20261226-131908, -140204, -141706): after a kill of the game the menu offers the session when it is ahead, and leads there; when the game's autosave came later the menu is the game's
own, and the next save of the mod goes into the same file; the same after a return to the title. A death, the last save, the mod's next save: the same file. A new game: a file of its own, and a
start from the old one goes on in the old one. A game killed six times while saves followed each other: the file was whole each time. A file of 0.1.0 is offered and goes on in a new file, its hash
stays. Without any save of the game's the session is offered too. A guest who joined during a fight with bandits (mask: bits 2 and 6) got the copy after 20 s, and "load the last save"
then took the host to his own save before the fight. A pause let through in the title is taken back in the world.
With the game's saving switched off (`AllowSaveGames` 0) the mod asks again every 31 s and saves as soon as it is on.
What happens in the first 20 s after a load is not noticed as unsaved by itself (the tables fill then); it is saved with the next change. A guest without saves of his own has no load entries in his menu.

## 9. Pause, menus, game over

All engine pauses pass GameModule vt+0x40 `Pause(this, u8 group)` 0x14070BDC0 and vt+0x48 `Unpause` 0x14070BEE0.
They count at **GameModule+0x20**. At 0 -> 1 the world stops and SystemPause (bit 30) is set. Groups 1..5 also pause a system at 0x14A1AE7A0
(LIKELY audio).

| Group | Users found |
|---|---|
| 1 | load entries 0x1406BAA60, InGame/PreGame state, game state code 0x140B13E60, photo 0x140B79560, 0x14163A0D0 |
| 2 | 0x141794980 (unpause also 0x14178DDE0) |
| 3 | 0x1406D9850 |
| 5 | script PauseGame 0x140709130, flag at GameModule+0x1B8 |

**Rule for co-op:** detour both. For a call site or group that is a menu/photo/script pause and not a load, count it in the mod and return
without calling the original; do the same for its partner, or the counter goes wrong and the world stays stopped.
Load pauses (0x1406BAA60 and the state classes) must go through. The Ring Terminal with its System menu uses group 1 (LIVE).
**A load takes group 0 too**, a millisecond after RequestLoad (0x1406BA6B0) returned and while the old world still counts as loaded, and holds it until the new world is there (LIVE: the count is
3 then, and 1 at the end). A mod that kept this one back let the world run on while the player was taken apart: a crash on another thread, at 0x140347867 after System > Load Latest Save Data and at
0x140FC0E8F after `ReloadLast`. `IsLoadBusyAny` (0x140709C60) is true by then, so boot.cpp holds nothing back while it is.

Local states others must tolerate: private room, terminal, cutscene, result, fast travel. They stop input, not the world.
Send each player's state bits (both u64) at a low rate, so all N games know who is loading, in a menu or in a cutscene.

Game over: the bits are 14 and 41; reloads run through `ReloadLast` 0x140B65820, 0x14067B1B0 and 0x140B14723 (inside 0x140B13E60),
all ending in RequestLoad. For a guest, hold any RequestLoad the mod did not start and ask the host what to do.
Never discard one silently: the game-over screen waits for it.

**What the host's death takes from the others.** An ordinary death loads nothing: he goes through the Seam (player-entity.md, section 8), and the world stays as it is for everybody (LIVE). A load, and with it a
step back for all, comes from three ways only:

| Way | What is loaded | What is lost |
|---|---|---|
| "Load the last save", in the menu or out of the Seam | the mod's or the game's last save, whichever is newer | with others in the session about a minute, if a save was possible |
| A mission's game over (0x1413C4D40; at its end 0x1413C4F40) | the game: the last save if it is a file of this mission and stage (0x1413C1F40), else a checkpoint file of them (0x1413C1C60), else the newest file; never the memory slot (READ IN CODE). The mod, with others in the session: its own last save, when no file is newer (LIVE: the host is back after 2 s, his guests with him). When the player has died (reason 7 of 0x1413AFC80, what a mission's graph calls) the game does not come this way: 13 s later it loads "the last save", which is the mod's (type 8, slot -2; LIVE) | as above. If the next game over comes within five minutes, the game's file: a save can lie too close to the end |
| He picks an older save | that one | his choice |

The world as it is at that moment cannot be taken instead: the mission is lost in it (its state, the destroyed cargo, a count of deaths), so the load would lead straight back into the
game over. Nor can what the others did since be put over the loaded world: the save has Sam's cargo, the materials and the orders of its own moment. A structure or a delivery added to that would leave
the materials in his hands as well, and an order both delivered and still carried. So the mod keeps the last save young instead.

## 10. Design for N players

- One owner: the host. Saves, area, difficulty and progress come from the host only.
- Every blob has {session, serial, MD5}. Every guest acknowledges the serial it *restored*, not the one it received.
  DS1's "only the first two were synced" class of bug is avoided by holding this per player, never as one flag.
- The world is resent only on join, host load, or a proven split. A save per progress change was DS1's worst cost:
  a loading screen for everybody. Live progress goes through facts and missions (`docs/re/missions.md`).
- 8 players: 7 x 3.4 MB from the host. Pace per guest, make the snapshot once, reuse it for joins that arrive together.
- Changes made by others while a guest loads must be queued (or resent as current state) after its "world ready".
- If the host changes area, guests follow with ChangeArea. If a guest triggers one alone, hold it until the host agrees.

## 11. Pitfalls

1. All SGS and coordinator calls belong on the game thread. There is no lock on the entry list.
2. RequestLoad has no return value. Confirm by watching GameModule+0x340 go non-zero.
3. `[GameModule+0x340] != 0` is true for saves as well; use the state range 5..0x13 for loads.
4. The buffer is shared by saves and loads. Copy out or in only when no entry is active.
5. The host's own Memory save also changes "last save" (coordinator +0x220/+0x221/+0x228) to slot -2, so its next game-over reload
   would use the snapshot. Put type and slot back after a snapshot for guests. That is not enough when the last save is the memory slot itself: keep its content too (section 8).
6. A game update can change save version 10 or the flag bit. Compare `v1.7.76.0` text in the handshake and refuse a mismatch.
7. The slot list is cached; a file added later is invisible (section 3).

## 12. Live probes

- **P1 redirect.** Hook SHGetFolderPathW in DllMain, log CSIDLs and time, then read app+0xBA. Sandbox path there = the redirect works.
  Also log every CreateFileW for writing outside the sandbox. Any hit = another path source.
- **P2 memory save.** In game call StartSave with slot -2. Log GameModule+0x340, entry state, SGS+0x193, `[buf+0x1FC]`, time.
  Good: states 1, 2, 4, result 1, size about 13 MB, no file change. Refused = log which gate in section 4.
- **P3 memory load.** Load that blob back in the same game, then in a second game, then from the title. Good: states 5, 8, 0xE.., InGame.
  Entry vanishes at 8 = validation failed: log version, flags, and both campaign ids. Try reason 1 and 2.
- **P4 ready test.** Log both state words, state id, `IsLoadBusyAny`, area and player pointer each time one changes, over title -> continue -> play
  and one area change. Find the last bit to clear.
- **P5 pauses.** Log group and return address on Pause/Unpause while opening: pause menu, map, terminal, photo mode, private room, alt-tab.
  Gives the exact skip list. A tick that stops with no Pause call = another mechanism (NxGameState 0x14321CB60 was only skimmed).
- **P6 other area.** Load an area 100 blob from area 200. Works = campaign id is the same everywhere (0x56D3). Fails = the area must be changed first.
- **P7 guest save.** With slot forced to -2, sleep, leave a private room, use the manual save menu. Each must finish without an error box.
- **P8 no-input start.** From the title call UIQueueLoad(ui, 0x7F, 0xFF, 2, 0). Reaches InGame without a key = done.
- **P9 difficulty.** Read `[[0x146281F68]+0xA0]+1` before and after changing it in the options and after loading a save made at another level.
  Changes on load = saved per game; does not = per profile.
- **P10 reload.** Let Sam die once. Log every RequestLoad with type, slot, reason and return address.
