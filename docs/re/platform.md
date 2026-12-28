# Platform and boot in Death Stranding 2

DS2.exe build 23923251 (FileVersion 1.10.89.0; two players' games are compared by that and the PE time stamp), preferred image base 0x140000000 (the image is relocatable: always add the real base). Static analysis plus
one existing game log; nothing here has been run live by the mod.
Marks: **P** = proven (code read), **L** = likely, **G** = guess. Unmarked table rows are P.
Bindings: `tools/re/bindings/platform.json`.

## 1. What to use, in one table

| Need | Lever |
|---|---|
| Load the mod | `winhttp.dll` proxy; DS2.exe imports WINHTTP statically, so DllMain runs before WinMain |
| Main-thread tick | hook 0x140676900 (whole frame) or 0x1406774d0 (simulation part) |
| Steam networking | flat API of the already loaded `steam_api64.dll`, polled from the mod's own thread |
| Hidden instance never pauses | hook IsActive 0x140d304a0 to return 1, plus `"PauseOnFocusLost" "0"` |
| Never skip rendering when occluded | windowed swapchain; if needed clear DXGI+0x5d / force DXGI+0x0a (section 8) |
| Settings per instance | redirect the registry key and the Documents/AppData folders by IAT patch |
| Offline test run | refuse in WinHttpConnect inside the proxy |
| No crash reports from tests | make `crs_start_handler` return 0 by IAT patch |
| Silence | `AK::SoundEngine::SetOutputVolume(0, 0.0f)` |
| Drive the game by script | replace the XInputGetState pointer at 0x14623e990 |

## 2. Boot order (P)

1. Entry 0x140ce10a0 -> WinMain-like 0x142083a20.
2. 0x1400f45b0(hInst, cmdline): creates the `nx::` singletons, reads the app name and registry path, sets the crash URLs, starts Steam
   with app id 3280350.
3. 0x142083900 finds the export `MainProg` (0x1400a10f0) and calls it on the primary thread -> `GameMainProg` 0x1400a1610.
4. Init 0x1406740c0(&0x146281c10): calls NxApp PreInit 0x140d0c760 and slot 4 0x140d0d380 (launcher, settings), later slot 5
   0x140d0e180 (window on its own "MessageThread" 0x140d129a0, swapchain, renderer).
5. Run loop 0x140676460 until the quit flag 0x146281c40.
6. Shutdown 0x1400a13e0 / 0x140675dc0.

Because the proxy loads before step 2, every IAT patch in this file can be in place before the game reads anything. Do only IAT patches
and environment changes in DllMain; start threads and install inline hooks from the first frame or from a hook on 0x1406740c0.

## 3. Main loop (P)

`0x140676460` calls `0x140676900(&0x146281c10)` once per frame, then busy-waits. Limit: 360 fps (immediate 0x168 at 0x1406764d9), or
60 fps while the cutscene counter 0x14623e308 is above 0. Lowering that immediate caps the frame rate but burns a core; a Sleep-based
wait in our own frame hook is better for two instances on one PC.

Order inside 0x140676900:

1. frame token (NxApp slot 12), low latency markers
2. NxApp Update 0x140d0e800: game state, Steam, window. Returns 0 to quit
3. starts the network job (0x14067a150, runs 0x1423e78f0 on the NetSystemManager) on the job system
4. input update 0x14067a160
5. streaming work 0x1426e1b40 / 0x1426e3490
6. **main update 0x1406774d0**: player profile, config save pump, waits for the network job, NetManagerGame, job flush, MenuModule, then
   GameModule::Update 0x14070c180

Threads: the log shows one thread id for startup, Steam init, renderer and app, which is the process's primary thread. Entity updates may
fan out into jobs (L), so a hook deep in the simulation must not assume the main thread.

**Mod rule:** receive on the network thread, put into a queue, apply in a pre-hook of 0x1406774d0, and capture local state in its
post-hook. One apply point and one capture point for all peers.

### Globals

| Address | What |
|---|---|
| 0x146281c10 | application object (argument of the frame tick) |
| 0x146281c40 | quit flag (byte) |
| 0x146281f40 | GameModule* (also at 0x14623e338) |
| 0x146281f48 | MenuModule* |
| 0x146281f68 | PlayerProfile*; +0xa0 = option bytes indexed by option id (section 9) |
| 0x146281f78 | NetManagerGame* |
| 0x146281ef0 | config object for game_settings.cfg |
| 0x14a1de688 | NetSystemManager* |
| 0x146268a40 | job system |
| 0x1441c1960 | Win32System object |
| 0x146f366c0 | RenderSystem |

GameModule (vtable 0x14318a6e0): slot 6 Update; slot 8 Pause(this, reason) 0x14070bdc0; slot 9 Resume(this, reason) 0x14070bee0;
+0x15c / +0x19c time scales (0 paused, 1 running); +0x1b9 system-paused flag. **For co-op, hook Pause and ignore the reasons a menu
uses while a session is live**; which reason is which needs a probe.

### Nx singletons (pointers)

App 0x14a1bb550, Exceptions 568, Log 578, Settings 580, Monitor 590, DXGI 598, D3D 5a0, SwapChain 5c8, Steam 5d8, MiniDump 5e8, FailDialog
5f0, GameWindow 5f8, Input 600, Actions 608, GameState 610, Launcher 618, Benchmark 620, Upscaler 630, FrameGen 640, LowLatency 648 (all
0x14a1bbXXX). 5e0 is null-checked everywhere (G: PlayStation PC services). NxLog slot +0x48 is a printf (log, category, format, ...): the mod
can write into the game's own log, or hook it to see every platform message.

## 4. Steam (P unless marked)

- `NxSteamImpl` vtable 0x143221200. Init 0x140d03e00(this, appId): RestartAppIfNecessary (true ends the process), IsSteamRunning,
  SteamInternal_SteamAPI_Init, BIsSubscribed. Object: +0x14c initialised, +0x148 failure code (1 restarting, 2 Steam not running, 3 init
  failed, 4 not owned), +0x168 steamid, +0x170 name.
- **SteamAPI_RunCallbacks runs only on a worker thread (0x140d03050)**, woken once per frame from 0x140d048b0. A callback or call result
  that the mod registers therefore arrives on that thread. Never touch game state in it.
- The game does not use manual dispatch. The mod must not call SteamAPI_ManualDispatch_Init or its own RunCallbacks loop: both would
  take callbacks away from the game.
- Shipped `steam_api64.dll`: file version 08.33.09.23, 1076 exports, full flat API. Accessors that matter:
  `SteamAPI_SteamNetworkingMessages_SteamAPI_v002`, `SteamAPI_SteamNetworkingUtils_SteamAPI_v004`, `SteamAPI_SteamNetworkingSockets_SteamAPI_v012`,
  `SteamAPI_SteamMatchmaking_v009`, `SteamAPI_SteamFriends_v017`, `SteamAPI_SteamUser_v023`, `SteamAPI_SteamUtils_v010`. Resolve with GetProcAddress on
  the loaded module; do not ship a second steam_api64.dll.
- The game itself never creates a lobby (no matchmaking accessor is called from the exe), so lobby use cannot collide with it (L).

**N players.** Identity across machines = SteamID64. Lobby = roster and join path; set the member limit at creation from a config value
(Steam allows far more than 8). Messages = `SendMessageToUser` per peer. Session requests must be accepted for **every** lobby member, from
one place that walks the roster; DS1's bug class was code that knew "the other player". Host = lobby owner; a host change needs an epoch
number in every packet so late packets of the old host are dropped.

**Two instances on one PC share one Steam account**, hence one SteamID64 and one save folder name. Steam cannot connect an account to
itself through a lobby. Tests need a second transport (loopback UDP) behind the same interface, with the peer id taken from the command
line or environment and not from Steam.

Relaunch: starting DS2.exe directly may make RestartAppIfNecessary end the process and start it through Steam. Setting the environment
variables SteamAppId and SteamGameId to 3280350 in the child process avoids that (L, standard Steam behaviour). Do not put a
steam_appid.txt into the game folder.

## 5. A second DS2.exe on the same PC

- No FindWindow import and no single-instance check found (P for the import, L for the rest).
- The only named mutex is in 0x1400e3350 (`Global\GG_MUT_*`, `Global\GG_SHM_*`), a shared-memory heap tracker selected by a memory debug
  switch. When creation fails the caller installs another allocator and goes on, so it is not a blocker (L).
- What two instances share, and therefore must be split:

| Shared thing | Lever |
|---|---|
| Documents\DEATH STRANDING 2 - ON THE BEACH (saves, game_settings.cfg, log) | SHGetFolderPathW IAT 0x142c16730, CSIDL 5, call 0x140d0c223 |
| Roaming AppData (crash folder, UserHashDB.bin) | same import, CSIDL 0x1a, call 0x140d0c2fc |
| HKCU graphics settings | RegOpenKeyExA IAT 0x142c17310, RegCreateKeyExA IAT 0x142c17308: rewrite the subkey |
| %LOCALAPPDATA% settings.ini | SHGetKnownFolderPath IAT 0x142c16748 (callers 0x140d62bb0, 0x142057143; L) |
| Steam cloud | saves are mirrored through ISteamRemoteStorage: see pitfalls |

- Save layout: `<Documents>\DEATH STRANDING 2 - ON THE BEACH\<steamid64>\` with profile.dat, game_settings.cfg, bindings.cfg and
  checkpointsave*.dat. Path devices (`user:`, `docs:`, `appdata:`, `appdir:`) are built in 0x1400c42e0.
- Memory: the existing log shows about 8 GB working set and 7.2 GB video memory at High 1440p. Two instances need the low preset.

## 6. Crash handling (P)

- `NxExceptionsImpl::Init` 0x140d2c040 starts the Sony crash reporter (0x140d2c0b0), adds a **first-position vectored handler**
  0x140d2be60, and sets the unhandled filter 0x140d2bb80, invalid-parameter, purecall and terminate handlers.
- The vectored handler reports a first-chance exception only for a stack overflow (0xC00000FD) or when byte **0x14623dce4** is not 0. That
  byte is 0 in the file and only the destructor writes it. So an access violation that a mod `__except` handles is **not** reported.
  DS1's seh_guard hook is not needed; keep a one-line check of that byte at start.
- A crash that nobody handles goes to the unhandled filter -> report 0x140d2c9a0. 0x14a1defb5 = "already reported".
- Video capture is off unless `-record-crash-video` is given.
- Keep the reporter out of a run: IAT 0x142c17b18 (`crs_start_handler`, call 0x140d2c4f3) -> stub returning 0. The game continues without
  it. Do this in **every** modded session, not only tests: crashes caused by a mod should not be sent to the developer. The mod then
  needs its own unhandled filter and minidump, installed after 0x140d2c040.

## 7. Integrity and online

- **No integrity check on code found.** `HashDB.bin` / `UserHashDB.bin` are pipeline-state (shader) hash lists: the game's log line about
  them counts shader hashes. No packer section; .text is an ordinary section. Not an exhaustive search (L).
- WinVerifyTrust, ImageEnumerateCertificates and CryptVerifyMessageSignature sit together at 0x142970000-0x14297a000 in SDK-style code
  that opens a DLL and reads its signer (G: Streamline or NGX plugin loading). Nothing ties it to the proxy DLL.
- Every HTTP request of the exe goes through the WINHTTP imports:

| Client | Connect call | Hosts |
|---|---|---|
| game server (`HTTPClientPC` 0x14216fb50) | 0x14216fdfb | wws-gs4.com |
| telemetry and client config (same client, L) | same | wwsga.me |
| PlayStation account linking 0x142059c40 | 0x142059e1a | Sony hosts |
| crash upload | separate process crs-handler.exe | studiocrs.playstation.com |

- **Narrowest offline lever: the proxy itself.** Return NULL from WinHttpConnect with ERROR_WINHTTP_CANNOT_CONNECT. Both callers check for
  NULL. Log host and path of every request in development builds: that is the full list of server contacts.
- In a co-op session block the game server for **all** players. Structures, roads and likes from the server would differ per player and
  co-op changes would be uploaded. The mod's host becomes the only source of shared world objects.
- Second layer, per instance: `"SyncGameObject" "0"`, `"AutoLogin" "0"`, `"TelemetryEnabled" "0"` in game_settings.cfg.
- Raw sockets: only the PingService (0x1423e4410, 0x1423e46e0).

## 8. Window, graphics, frame presentation

The texts' language is `WrittenLanguage` (a number, title.md) in `HKCU\Software\KOJIMA PRODUCTIONS\DEATH STRANDING 2 - ON THE BEACH`. Written there before the start it has no effect (tried, also with
`UserStoreLanguage`, which holds the store's): the game goes by Steam's. For a test write 0x1441C1960 + 0x98 in the running game: the mod's lines follow at once, the page's own texts do not.
Settings are in the registry: `HKCU\Software\KOJIMA PRODUCTIONS\DEATH STRANDING 2 - ON THE BEACH\Graphics`, loaded by 0x140cff620 into the
display settings struct (NxApp+0x808, also returned by NxApp slot 36 0x140d0f110). The value `Version` must be 6 or the values are ignored.
Offsets in that struct, from the table built in 0x140cff9c0:

| Offset | Setting | Offset | Setting |
|---|---|---|---|
| 0x00 / 0x01 | Fullscreen / ExclusiveFullscreen | 0x6c / 0x68 | AmbientOcclusion / DOF quality |
| 0x04 | Monitor | 0x7c | LevelOfDetail |
| 0x08 / 0x0c | WindowLeft / Top | 0x88 / 0x8c | ScreenSpaceReflections / AA |
| 0x10 / 0x14 | WindowWidth / Height | 0x90 / 0x94 | ScreenSpaceShadows / Lighting |
| 0x18 / 0x1c | UserWindowWidth / Height | 0x98 / 0xa4 / 0xac | Translucency / Terrain / Clouds |
| 0x20 | WindowMaximized | 0xc4 / 0xc8 | UpscaleMethod / UpscaleQuality |
| 0x2c / 0x30 / 0x34 | Fullscreen width / height / rate | 0xe5 | HDR |
| 0x38 | VSync (sync interval) | 0xfc | LatencyReductionMode |
| 0x50 | DynamicResolutionTargetFPS | 0x100 / 0x104 | FrameGen / MaxGeneratedFrame |
| 0x58..0x64 | texture, filtering, shadow quality, shadow resolution | 0x105 | IncreasedMemoryStreamingCache |

**Test profile:** `-nolauncher -noStreamline`, and in a redirected key: Fullscreen 0, UserWindowWidth 1280, UserWindowHeight 720, VSync 0, HDR 0,
FrameGen 0, LatencyReductionMode 0, UpscaleMethod 0 (G: 0 = none), all quality values 0. Never write the user's real key.
There is no command line switch for window size, quality or frame rate.

Useful switches: `-nolauncher`, `-noStreamline`, `-resetSettings` (do not use: it hits the real key), `-disablesteamoverlay`, `-job_thread_count`,
`-reduce_world_textures_on`, `-localdata_dir` (effect not read), `-benchmark`. The complete list is in section 11.

Window: `NxGameWindowImpl` vtable 0x143226b68. +0x10 HWND, +0x18 activated, +0x19 focus, +0x1a caption active, +0x1b minimized. IsActive (slot 13,
**0x140d304a0**) combines them. WndProc 0x140d30890 runs on the message thread and queues to 0x140d2fdc0 on the main thread.
UpdateState 0x140d30240 calls ShowWindow, so hiding the window from outside can be undone by a settings change; a separate desktop avoids that.

**PauseOnFocusLost** is option byte 0x7a (`[0x146281f68]+0xa0+0x7a`). Read sites and effect:

| Site | Effect when not active |
|---|---|
| 0x140679081 | suspends / wakes the whole sound engine |
| 0x140c15475 | pauses the movie or sequence player at 0x14623e630 |
| 0x140820c04, 0x140f7ac18, 0x140fe49e9, 0x140fff58e, 0x141090325, 0x1411281c4, 0x14203f1a0 | sequence events, terminal, private room, catapult, coffin board, menu |

The sites other than the movie player ask NxApp slot 34 (0x140d0f440) = "not active, or Steam overlay open". So **opening the Steam overlay can
pause parts of one player's game**: in a live session force the option byte to 0 for every player, not only in tests.

Present: DXGI wrapper (vtable 0x143229ca8), slot 10 **0x140d47b70** = Present(this, frame info); create 0x140d46480; resize 0x140d47290. Fields: +0x48
swapchain, +0x5c tearing allowed, +0x5d occluded, +0x0a skip the occlusion test. In some modes it first presents with the TEST flag; on
"occluded" it sets +0x5d, logs once and skips. The simulation goes on in that case, only the picture stops. Hook 0x140d47b70 for overlay
drawing or for skipping presents of a hidden instance.

## 9. Audio, options, input

Audio: Wwise is linked in and exported by name. `SetOutputVolume(output id, volume)` 0x14286e4e0; id 0 = main output. Call it on the main
thread once `IsInitialized` 0x142866780 is true, and again after a device change. Do not use Suspend 0x14286fac0 for muting: the
focus code calls WakeupFromSuspend 0x142870ef0, and sequences may wait for audio callbacks.

Gameplay options: `user:game_settings.cfg`, lines of `"Key" "Value"`, loader 0x140aef7e0, saver 0x140aef160, name table 0x142dd46b0 (stride 0x30).
Ids: AutoLogin 2, SyncGameObject 3, TelemetryEnabled 0x79, PauseOnFocusLost 0x7a.

Input: `NxInputImpl` vtable 0x143225b10. Update 0x140d27ed0(this, dt, active) polls every pad through 0x140d25cf0 (skipped when not active);
SetActive 0x140d27d50 clears keys. Pads: 20 slots at this+0x598; pad object +0x79 connected, +0x80 button states (30 ids from 400), +0x15c type,
+0x17c XInput index. Keyboard states at this+0xf8 (4 bytes per key), mouse buttons at +0x4c0. State bits: 2 pressed this frame, 4 held, 8 released.

**Virtual pad:** 0x140d254a0 loads xinput1_4.dll and stores the function pointers: XInputGetState **0x14623e990**, SetState 0x14623e980, GetCapabilities
0x14623e988; 0x14623dcea = available. Replace the pointer at 0x14623e990 with a mod function: index 0 returns the scripted pad, others return
ERROR_DEVICE_NOT_CONNECTED. The packet number must change with each new state, because the reader 0x140d6aaf0 skips equal numbers.
It needs IsActive = 1, and Steam Input must not own a pad (0x143b34d46 is cleared while a Steam pad is connected). It also stops both test
instances from reacting to the user's real pad.
Seen in the running game: the sticks do nothing while the active device is "keyboard and mouse". The object at `[0x14A1BB600]` has the active device at +0x6A0
(1 keyboard and mouse, 2 pad), +0x6A4 = 2 keeps it on the pad, +0x6A8 says that it changed. A scripted pad sets these every frame.

## 10. Pitfalls

- 0x14a1bbXXX and all addresses here are for this build only. Check the exe's build before hooking and refuse to start on a mismatch.
- Large functions are split into chunks. An address without callers can be the middle of a function; hook only real entries.
- **Steam cloud:** a redirected test profile under the same account can still sync to the user's cloud saves. Block or stub
  ISteamRemoteStorage writes in test instances until a probe shows it is safe.
- The unhandled filter and the vectored handler belong to the game; adding ours before 0x140d2c040 means the game replaces the filter.
- The proxy must forward all 14 imported WinHTTP functions and, for other modules in the process, the rest of the exports as well.
- Pausing: one player's menu must not stop the shared world. Anything that sets the time scale has to be ignored in a session, for all N.
- Do not wait for a peer on the main thread. The engine waits for the network job every frame, so a stall there freezes the game.

## 11. All command line switches with a code reference

-nolauncher -launcher -resetSettings -nixxes -benchmark -d3ddebug -noStreamline -fsrDebugDraw -enablesteamoverlay -disablesteamoverlay
-record-crash-video -no_prefetch_modules -pause_framegen_in_cutscenes -localdata_dir -app_base_path -steamdeck_base_path -app_name
-job_thread_count -job_background_thread_count -job_scheduler_dont_limit_event_count -use_all_numa_nodes -mimalloc -fastalloc -jemalloc
-winmalloc -dlmalloc -debug_heap_size_mb= -track_memory -track_memory_on_rtdbg -track_system_shared_memory -event_pooling -no_event_pooling
-event_pooling_sl -event_pooling_m -force_sg_occlusion_sync_on/off -disable_legacy_dlss_workaround -print_pso_cache_stats
-use_original_render_data_budget_method -use_new_render_data_budget_method -vram_reduction_mbpf -run_async_compute_direct
-run_async_compute_async -disable_tight_alignment -mem12_display_*_stats -disable_small_tex_pool -enable_nvapi_raytracing_validation
-enable_breadcrumbs -gpu_wait_no_timeout -online_id -gpu_needs_reflectance_clear -gpu_needs_full_gbuffer_clear (both with a no_ form)
-reduce_world_textures_on/off -run_single_compute_queue -force_early_occlusion_on/off -preload_shaders -debug_dlc_is_preorder -debug_dlc_is_deluxe

## 12. Open questions as live probes

1. **Two instances.** Start two with redirected folders and registry key and the SteamAppId variable. Read Steam+0x14c and +0x148 in both.
   1 / 0 in both = fine. Code 1 = relaunch, the variable was not seen. Code 3 = Steam refuses the second one: stub Steam in it.
2. **Redirection.** Log every SHGetFolderPathW, SHGetKnownFolderPath, RegOpenKeyExA and CreateFileW path during boot. Any path below the
   real Documents or AppData game folder = a hole to close before a save is ever written.
3. **Steam cloud.** Log ISteamRemoteStorage FileWrite calls in a redirected instance. Any call = the user's cloud is at risk.
4. **Caught exceptions.** Read 0x14623dce4 after the main menu. 0 = handled faults are not reported. Then raise one harmless AV inside a mod
   `__except`: 0x14a1defb5 must stay 0.
5. **Threads.** Log GetCurrentThreadId in 0x140676900, 0x1406774d0, 0x14070c180 and in the setters other topics want to call. Equal ids = apply
   directly in the tick. Different ids = that setter runs in jobs; use its own lock or message.
6. **Pause reasons.** Log the reason and caller in 0x14070bdc0 while opening the pause menu, map, terminal, photo mode and a cutscene. This gives
   the list of reasons to ignore in a session.
7. **Hidden rendering.** On a separate desktop with IsActive = 1, count frames at 0x140676900 and read DXGI+0x5d. Counter rises = the
   simulation runs. +0x5d = 1 = presents are skipped, which is acceptable for tests without screenshots.
8. **Virtual pad.** Replace 0x14623e990, press A with a rising packet number and read pad+0x79 and pad+0x80. 1 and bit 4 = works. Connected but
   no reaction in the menu = the action layer uses another device type.
9. **Offline.** Refuse every WinHttpConnect and boot to a loaded save. Reaching the world without an endless dialog = the lever is enough.
10. **Mute.** SetOutputVolume(0, 0) returns 1 = success. Sound still audible = pass the id of the real output device.
11. **UpscaleMethod.** Log the struct at +0xc4 while changing the option in the menu once, in a redirected profile, to learn which value is off.
12. **Log file.** With both instances on the same Documents folder, does the second one still write its log? Only matters if probe 2 fails.
