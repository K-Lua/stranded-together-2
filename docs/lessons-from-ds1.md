# Lessons from the DS1 mod (C:/Projects/stranded-together, v1.5.x)

Source for this file: static reading of the DS1 mod's code and docs. Tags: PROVEN = read in code, DOC = stated by the
DS1 docs (runs/logs not re-checked), LIKELY, GUESS. `mod/` = `native/mod/`, `net/` = `native/net/`.

## 1. Why, with 8 players, only the first two were fully synced

**It was built that way (PROVEN).** The mod was a two-player mod; players 3..8 were bolted on as "further guests" behind
allow-lists. The host's link is `SessionSet` with `g_session = g_set.slot(0)` (mod/link.cpp:51-52, comment :46-50:
"slot 0 IS g_session (guest 1, the partner of every other module, all of whose state below is unchanged)"). Modules
call `link::SendCombat` / `link::PopX`, which mean "the partner". Guests 2..7 pass only through three tables in
mod/players_rules.hpp, and anything not named is refused:

- `AcceptFromLater` (:214) - what the host takes from guest 2+.
- `Broadcast` (:241) / `ToEveryGuest` (:32) - which host messages go to guest 2+ at all; the rest go to slot 0.
- `MaskForLater` (:282) - rewrites the host's HELLO/CAPS to guest 2+ so their games do not wait for features he
  will not do with them.
- Only `PopDrive`, `PopVehicleEvent`, `PopWorldEvent`, `PopCombat(SCB1)`, `PopScene`, `PopLedger`,
  `PopCombatFrame(beacon)` fall through to further guests (`StarPop`, mod/link.cpp:1345). The other ~20 Pop* queues
  are slot 0 only.

docs/coop-session.md "More than two players" says it outright: the first guest is "the partner every existing feature
serves". The player saw exactly this: host + first guest = "the first two players".

### Feature table (host's point of view)

G1 = first guest (slot 0). G2+ = guests 2..7. All rows PROVEN by the tables above unless marked DOC.

| Feature | G1 | G2..G7 |
|---|---|---|
| Pose, joints, name, outfit | full | presence, relayed by host (thinned at 5+ players) |
| Positional sounds (STA1) | full | relayed, but only one partner's are played (DOC) |
| Speech / voice lines (STS1, ch 2) | full | dropped at host |
| Custom textures (ch 5), suit colours of Fragile | full | dropped / first partner only |
| Backpack and cargo visuals | full | nearest 2 further players only, static props (DOC) |
| Body collision | full | capsule per body |
| Weapons, Odradek, BB pod, hood, face | full | not drawn (DOC) |
| Host's save on load / late join | full | full (own STX1 sender per guest, transfers take turns) |
| Host's story, area, host-started cutscenes, movies, difficulty | full | full (one-way, host to all) |
| Guest-started cutscene pulls others | yes | no (her message is dropped) |
| Weather and clock | full | weather/clock only; rest of the BT protocol never sent |
| Orders list, subtitles, host pings/Hey, delivery bots | full | host -> them only; their own pings/Hey are refused |
| Deliveries (BAG1), Likes | full | none; counted only in her throwaway copy |
| World cargo, drops, lost cargo, handover, throws | full | none |
| Structures, shared materials | full | full (per-guest `g_peer[slot]`); build refused near game limit |
| Vehicles: sight | full | full |
| Vehicles: drive, ride along, cargo on it, battery, garage, hits | full | refused (CLAIM answered DENY, mod/vehicle_drive.cpp:861-890) |
| Enemies: see, hit, defeat | full | yes |
| Enemy targeting/notice, tie-up, carried MULEs, camp alert, MULE health | full | no (DOC) |
| Enemy ownership (guest-simulated camps) | yes | forced OFF for everyone above 2 (mod/config_values.hpp:93) |
| BTs (beyond weather/clock), bosses, BB state, Odradek scan | full | none |
| Down / revive, friendly fire, rope beyond 3 | full | none / limited |
| New Game together, friendly visits | yes | no (visits refuse max_players > 2) |
| Guest saved state (kit, look, vitals, spot) on host | full | full, keyed by Steam account hash (good, keep) |

Campaign progress: only the host's exists. Every guest plays a disposable copy of the host's save; orders, deliveries,
grade, materials and story progress made only on her side are lost at the next host load (docs/features.md:328).

**Testing hid it (DOC).** At most 3 real games ever ran; the 8-player run was 2 games + 6 fake peers that only walk
and send poses, so no test could notice that gameplay features ignored them (docs/open-work.md:849-930).

## 2. Architectural mistakes (do not repeat)

1. **A privileged "partner" slot and singletons per partner.** `g_session`, `g_sender`/`g_hw`/`g_ui` (coop_session),
   `g_peer[0]` (world_share), `g_ln` (scene_sync), `sync::PartnerPosePlace` (enemy/BT/camera code asks "where is
   THE partner"). Extension added parallel arrays `g_star_peers[1..]`, `g_gs[1..]`, `g_x[p]`, `g_further[slot]`,
   each with a second code path ("with two players nothing changed"). Two paths = one tested. (PROVEN)
2. **Sender identity is implicit.** `link::RxSlot()` is a thread-local set by the last Pop (mod/link.cpp:81). A module
   that forgets it applies guest 2's message as guest 1's. Identity is the link slot (connect order, re-used after
   2 min), not the player. (PROVEN)
3. **Per-feature wire formats.** ~35 four-letter magics (STP1 STJ1 STD1 SCN1 SCB1 SWS1 SVM1 LDG1 BTS1 BAG1 THR1 ...),
   each with its own encoder, queue in link.cpp, sequence/dedup rules, capability bits in HELLO/CAPS/CAPS2/CAPS3 and
   own reliability tricks. link.cpp is 204 KB, coop_session 279 KB, enemy_sync 530 KB. Every new player count rule had
   to be re-taught to each. (PROVEN)
4. **Per-feature resync.** `scene::StateEpoch`, `link::ResyncEpoch(slot)`, "id table and corpses go out again",
   "the whole vehicle table again", world SNAP_REQ, STORY-before-OFFER. A module that lacks one silently stays wrong
   for late joiners. (PROVEN)
5. **Campaign sync by shipping the whole save.** A progress change = 1.8 MB to every guest and a loading screen, at
   most once per 120 s (DOC, open-work.md:863). N players = N reloads; guest-side progress discarded by design.
6. **Coupled backpressure.** `SendCombat` (mod/link.cpp:3421-3440) queues to guest 1 first and only then to the
   others (`(queued || !first_up) && Broadcast`): guest 1's full window stalls broadcasts to everybody. Retrying
   callers had to be prevented from giving others a copy per tick. (PROVEN)
7. **Acked then dropped.** Slot 0's per-kind receive queues are drop-oldest AFTER the reliable layer acked the
   message: scene 16, orders 4, subtitles 16, BB 4, visit 4, bot 8, BT 32 (mod/link.cpp:411-590, comments). A load
   hitch can lose "reliable" events forever. (PROVEN)
8. **Lying capabilities** (`MaskForLater`) to make one host behave as two different hosts.

### Limits and costs (PROVEN constants; measured numbers DOC)

| Item | Value |
|---|---|
| Datagram / body | 1200 / 1148 bytes, HMAC tag 16, header 36 |
| Reliable channels | 7 fixed; ~20 features share channel 6 (head-of-line blocking) |
| Reliable message | max 1024, no fragmentation; window 32 per channel |
| Reliable throughput | 4 packets per 20 ms tick (16 for saves), retransmit 2400 B/tick; save ~68 KB/s at 200-320 ms RTT + 3 % loss |
| Further-guest queues | in 48/48/64 reliable + 16 frames; out 256 per channel, overflow => skip her, then full resync |
| Steam send ring | 512 datagrams; rate clamps 256..1024 KB/s, buffer 1 MB |
| Players | compile-time `kMaxGuests = 7`, arrays everywhere |
| Joint frame | 20 + 6/joint + extras, about 520 B for Sam at `send_hz` 30, uncompressed, no delta |
| Host upload | 26 KB/s (2 players) -> 191 (4) -> 503 (6) -> 959 KB/s (8), O(N^2) relay; guest upload 23 KB/s |
| Host mod tick | 1.4 ms (p99 5.1) alone -> 1.6 (p99 5.4) with fakes; enemy sync spikes 5.6 ms, camp work 10 ms |
| Body spawn | one 85-165 ms frame each, so spawns are serialized 1 s apart |
| Relay thinning | only 5+ players: joints every 4th past 60 m, 16th past 250 m |

## 3. What was good: port nearly as is

Sizes in lines. "Portable" = no game memory.

| Files | Lines | Depends on | Change for a true N-player star |
|---|---|---|---|
| net/link_crypto.cpp + include/stcoop/link_crypto.hpp | 252+90 | nothing | New labels (`kPskLabel` ".../v1" -> DS2) and lab secret. Keep key schedule. |
| net/link_session.cpp + .hpp | 1016+376 | crypto, protocol, udp Endpoint | Handshake HELLO/WELCOME/CONFIRM, rate limits, REJECT reasons, replay window: keep. `SessionSet` -> dynamic container keyed by player identity; drop `slot(0)`, `kFirstSlotLostMs`, one-reservation limit; pin = allow-list of accounts. |
| net/link_protocol.cpp + .hpp | 731+442 | crypto | Keep header, ReplayWindow, RTT/loss/jitter meters. Replace: 7 channels, 1024-byte messages without fragments, `kMaxGuests`, RELAYED's 1-byte slot origin. New magic/proto number. |
| net/link_seal.cpp + .hpp (AES-GCM, bcrypt; UDP only) | 175+82 | crypto | As is, one per peer; extend to all reliable bulk. |
| net/udp_transport.cpp + .hpp | 515+242 | winsock | As is (one socket, any source). LAN and tests. |
| net/steam_transport.cpp + .hpp | 1194+426 | steam_net_abi, udp types | ISteamNetworkingMessages (unreliable, relay fallback) on our own thread: keep. `kMaxPeers = 7` and `extra_[]` arrays -> dynamic; send ring per peer or priority-aware; new channel number (was 0x4D47). |
| include/stcoop/steam_net_abi.hpp + net/steam_net_{gates,callbacks,dispatch}.* | 460 + 215/172/290 (+106/68/130) | Steam client vtables | Self-declared vtable ABI (no SDK headers), fault-guarded thunks. `kAppId 1850570` -> 3280350. Re-verify slots against the running steamclient. |
| mod/steam_owner.cpp/.hpp (+steam_invite*, steam_selftest) | ~300 core | MinHook, log, DS2's steam_api64 flat exports | Needs SteamAPI_GetHSteamUser, _ISteamUser_GetSteamID, _BLoggedOn, _ISteamFriends_*, _RegisterCallback, _Shutdown (probe P1). Replace "ds.exe". |
| net/steam_join_code.cpp + .hpp | 350+96 | crypto | Keep format + `#version` suffix. New prefix (was DST1) and `+stranded_join` verb so the two games never cross. |
| mod/save_xfer.cpp/.hpp, save_xfer_io.cpp | 1278+484+312 | self-contained SHA; Win32 | Keep Sender/Receiver state machines, resume by SHA, read-only reader that avoids the game's temp-file rename, sandbox writer. One Sender per peer. DS2 save format, magic, paths and `ValidateCheckpoint` are new (probe P2). Move chunks to a real bulk stream (no 984-byte lockstep), transfer to all peers in parallel. |
| tools/fakepeer/{fake_guest.cpp,.hpp,fake_rules.hpp,fakepeer.cpp} | 570+139+544+503 | net lib, DS1 wire headers, save_xfer | Keep the idea (N headless peers in one process, `--selftest N` in ctest). Rewrite on the new replication protocol; fakes must receive, apply to a model and report state hashes for every channel. |
| tests/link_star_tests.cpp | 1014 | real link over loopback | Keep the method (real link code, two/three/eight players, golden transcript). Assert every registered channel reaches every peer. |
| mod/player_roster.* | 210 | scene wire | Idea (host-owned roster with epoch) is right; make it the core of the session, with stable player ids, not a late add-on. |
| net/pose_interp.*, players_rules `PlayTime`, `TakeSeq`, `SpawnGate`, `RelayThin` | small | pure | Port as is; `TakeSeq` must use an explicit sender epoch. |

Do not port: mod/link.cpp (rewrite), the three players_rules tables, star_queue.hpp, CAPS masking.

Note: `native/core/` in this repo already holds a new link scaffold (per-peer Link, 3 channels, fragmentation,
rate control). It was not reviewed here; check it against section 5.

## 4. Link and session stability bugs they hit, with the fix

| # | Symptom | Fix (file / doc) |
|---|---|---|
| 1 | Slow relay delivered queued HELLOs in a burst; 2 pending slots evicted the one the guest committed to (`wrong_session`, never connects) | `kPendingSlots = kGuestNonces = 4` (link_session.hpp). PROVEN |
| 2 | One lost keepalive forced a reconnect | keepalive 400 ms vs guest reconnect 2000 ms, host lost 3000 ms. PROVEN (values are tight for game hitches: see R9) |
| 3 | Link came back within the window with the same session number; a stale Continue offer was delivered to the late guest | treat "link back" as a new session (coop-session.md:340-350). DOC |
| 4 | Guest whose line returned in the same session had missed broadcasts for good | `g_star0_missed` / resync epoch (mod/link.cpp:1614, commit 708c2b9). PROVEN |
| 5 | STORY from an older link session named a loaded save | tie STORY to session generation (commit 51d6072) |
| 6 | Relayed player restarted or slot changed hands: seq restarted at 0, frames dropped as old for up to ~28 min | `TakeSeq` restart if >256 behind or 2 s quiet (players_rules.hpp). PROVEN |
| 7 | Late join moved the host's "world number" for only one guest: guests in "another world", structures/vehicles/BTs silently off | late join never moves it; STORY names it (coop-session.md:7500). DOC |
| 8 | One guest's late join / down reload was offered to the others too | host events carry `to` (coop-session.md:7711). DOC |
| 9 | Save reader's open handle made the game's atomic save rename fail; that save lost | open nothing while `checkpoint.dattemp` exists; short reads (coop-session.md §4). DOC |
| 10 | Late join offered nothing: game leaves junk after the NUL in header size fields | check digits up to NUL only (§4). DOC |
| 11 | Restarted host's offers ignored as older (counters from 1 again) | `Receiver::NewSession()` on new link generation; keep partial bytes for resume. DOC |
| 12 | Host restart invalidated the guest's saved join code | launcher persists `host_secret`, "New code" button (M2 G09). DOC |
| 13 | Version mismatch showed as endless "connecting" | `#version` in code, launcher refuses early; REJECT reason shown in-game; play mode refuses another build (link_session.cpp:402). PROVEN |
| 14 | "secret bad_length" (issue #7) | accept the 20-char ini secret |
| 15 | Steam not ready, resolve timeout or a fault in steamclient ended co-op for the whole run | restart transport 5,10,20,40,60 s; at most one fault restart (M2 G10). DOC |
| 16 | Steam default send rate/buffer too small for save bursts; `LimitExceeded` | SendRateMin/Max, SendBufferSize at global scope; pace by pending bytes (48 KB -> 4 pkt, 128 KB -> 1). DOC |
| 17 | Relay forwarding for 8 filled the send ring in one receive pass | ring 512, drain while forwarding (steam_transport.hpp). PROVEN |
| 18 | Messages over 1024 impossible; UDP seal (+24 B) broke chunk size | CHUNK 1000 -> 984 with static_assert. PROVEN |
| 19 | Second account with the code could take a lost player's slot | pin accounts, REJECT pinned; slot reservation. PROVEN |
| 20 | Game thread stopped (menu, map, system pause, load): partner treated as gone, camps reassigned | transport on own thread; poses carry `kPoseStopped`, 2 Hz keepalive, pause policy (coop-session.md:5699). DOC |
| 21 | Partner load timeout refused her character for the session (hologram for 38 min) | do not count paused time; retry ladder 60/120/300 s (`body_pause_defer`, `body_recover`). DOC |
| 22 | Cutscenes always started late for guest 2: her game waited for an answer the host never sends | capability masking (`kCap2CutRelay`); proper fix is no per-peer feature asymmetry. PROVEN |
| 23 | Retrying a broadcast gave later guests one copy per tick | send to others only when G1 queued (link.cpp:3430), which created mistake 2.6. PROVEN |
| 24 | New session of one guest wiped messages of others | per-guest queues. PROVEN |

Untested in DS1 (DOC): 3+ accounts over Steam, NAT/relay behaviour between two PCs, real 8-player upload, guests in
slots 3..7 as real games. Treat all as open in DS2 too.

## 5. Requirements for the new replication core

Each one makes a failure above impossible by construction.

- **R1 No partner.** A player is `PlayerId` (stable: account hash) + session epoch. Host is player with authority, not
  a special code path. No `slot 0`, no `GetPartner()`; code gets "all players" or a named id. 2 players is N=2 of the
  same path. No compile-time max (config only). Fixes 1, 2.1, 2.2.
- **R2 Sender is a parameter.** Every handler is `apply(PlayerId from, Reader&)`. Nothing implicit. Fixes 2.2.
- **R3 One registry, one wire.** A feature registers one Channel {name/hash, reliable or state, authority (host /
  owner player), scope, `snapshot(peer)`, `apply`, `clear(player)`, `hash()`}. Features never see transport, queues,
  magics or caps. Default scope is ALL; narrowing must be declared. No allow-lists. Fixes 1, 2.3.
- **R4 Join = snapshot, generically.** Late join, reconnect, overflow and divergence all run the same
  "snapshot every channel, then deltas from that point" path. A channel without `snapshot` does not compile.
  Fixes 2.4, bugs 3, 4, 8, 11.
- **R5 Same build, same features.** No per-peer capability negotiation or masking; refuse other versions at
  handshake with a readable reason. Feature toggles are host settings replicated to all. Fixes 2.8, bugs 13, 22.
- **R6 Never ack-then-drop.** Reliable data is bounded by backpressure per peer; if the bound is hit, that peer alone
  is resnapshotted. State channels are latest-wins by entity, never queued. Fragmentation built in. Fixes 2.7, 18.
- **R7 Peers are independent.** Own queues, budget, rate control per peer; one slow or loading peer never delays
  another; fan-out iterates peers, not "first then rest". Fixes 2.6, bug 23.
- **R8 Entity identity.** Every replicated object keyed by something equal in all games on the same save (GUID, name
  hash) or a host-allocated net id with a replicated spawn table. Ownership (player id + ownership epoch) is one
  generic facility for vehicles, camps, cargo; disconnect returns ownership to the host.
- **R9 Liveness apart from the game.** Network on its own thread; "stopped/loading" is a replicated player state;
  generous timeouts (seconds, not 2 s); loading never counts toward any failure. Fixes 2, 20, 21.
- **R10 Epochs everywhere.** Session epoch and world epoch in every relayed message; stale ones dropped, restarts
  detected exactly, no seq heuristics. Fixes 5, 6, 7.
- **R11 Bandwidth by design.** Budget per peer with priorities (events > near state > far state); quantized and
  delta-coded poses (target <8 KB/s per visible player, GUESS), distance-rate LOD from 3 players up, and an encode
  once / send many path. 8 players must fit under ~300 KB/s host upload (target). Decide early whether cosmetic pose
  traffic may go player-to-player over Steam (saves the host O(N^2); authority stays with the host).
- **R12 Campaign state is replicated facts, not reloads.** Orders, facts, deliveries, unlocks, materials: host
  authoritative events any player can request (request -> host applies -> all apply). Save transfer only for join or
  repair. Without this, guest actions are throwaway again. Feasibility in DS2 is open (probe P3).
- **R13 Per-player persistence on the host**, keyed by account, never by slot (DS1 `guest-state` got this right).
- **R14 Prove it with N.** ctest: N=2,3,8,16 fakes, every channel reaches and is applied by every peer, joiner at
  any time converges, kill/rejoin any peer. In game: each client sends a per-channel state hash every few seconds; the
  N >= 3. Log per-channel bytes per peer.

## 6. Probes needed before porting

- **P1 Steam.** In DS2, list steam_api64.dll exports and hook the per-frame RunCallbacks; acquire
  SteamNetworkingMessages002 / Utils004 / Sockets012 and run the self-send selftest. All acquired and echoed = port the
  transport unchanged; any missing or failed vtable check = update steam_net_abi.
- **P2 Save format.** With a copy of a DS2 save (never the live folder): header magic, size fields, typical size,
  write pattern (temp file + rename?). Decides `ValidateCheckpoint`, reader safety and join time for 7 peers.
- **P3 Live progress apply.** Find whether an order/fact/unlock can be applied in a running game without a reload;
  log the functions hit on one delivery. If yes, R12 as written; if no, join/repair by save plus a host-side ledger.
- **P4 Pause behaviour.** Does DS2 stop the game thread when unfocused, in menus, in photo mode? Log tick gaps.
- **P5 Body cost.** Frame time and memory to spawn 7 player bodies in DS2; DS1 paid 85-165 ms per body.
