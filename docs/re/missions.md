# Campaign: missions, facts, cutscenes (DS2.exe build 23923251)

Image base 0x140000000. LIVE: seen in two running games. Unmarked statements were read in the code. LIKELY and GUESS are marked.
Machine-readable list: `tools/re/bindings/missions.json`.

## 1. The short version

| Need | Lever | State |
|---|---|---|
| Know a mission changed | hook 4 functions: start, end, succeed, reset | PROVEN choke points |
| Change a mission | the game's own request queue (6 enqueue functions) | LIVE |
| Stop a guest's own change | drop entries before the consumer 0x1413EEDD0; the enqueue functions are not enough (2.6) | LIVE, also under the real terminal |
| Know a fact changed | one `FactChangeListener` on the global list | PROVEN code |
| Change a fact | the engine's own "apply from network by GUID" functions | PROVEN code |
| Know a cutscene plays | the game's table at `DSGameState`+0x188 (6.2) | LIVE |
| Start the same cutscene | step the network to the same node (6.3) | LIVE, only if the network is loaded |
| Hold a skip | hook `SkipEventExecute` 0x14046B380, then fade in again (6.4) | LIVE |

DS1 had no safe way to start a story mission. DS2 has a queue that any code can post to, with its own lock.

## 2. Missions

### 2.1 Objects

`g_DSMissionSystem` 0x14623EB30 (size 0x98). `+0x10` = impl (size 0x6EEE0). Impl members:

| Offset | What |
|---|---|
| +0x08 | map u64 missionId -> info (entry 0x18: key, info* +8, hash +0x10) |
| +0x18 | map u32 baseId -> info (entry 0x18: info*, baseId +8, hash +0x10) |
| +0x28 | map mission GUID -> info (entry 0x20: GUID, info* +0x10, hash +0x18) |
| +0x38, +0x40 | count and array of all infos: **walk this for a snapshot** |
| +0xE8 | graph controller; +0xF0 map missionId -> DSMissionGraphInstance |
| +0x1C0 | DSMissionSectionManager (also global 0x14623EB40) |
| +0x210 | **request controller** |
| +0x2D0 | DSMissionMessageService (also global 0x14623EB38) |
| +0x3B0 | current mission controller; current missionId u64 at impl+0x3B8 |
| +0x5CB88 | DSMissionUtility (also global 0x14623EB28); active main/sub infos at +0x40, count +0x118 |
| +0x6ED18 | DSDeliverySurvey (also global 0x14623EB48) |
| +0x6EDF0 | a 0x14400 byte object, LIKELY the online mission controller |

Lookups: by GUID 0x1413A0EB0, by missionId 0x1413A0DD0, by baseId 0x141390E70 (first argument impl+8).

### 2.2 DSMissionInfo

| Offset | Type | Meaning |
|---|---|---|
| +0x10 | ptr | DSMissionResourceBase |
| +0x18 | ptr | section instance |
| +0x20 | u8 | open state: 0 none, 1 displayable, 2 not selectable, 4 not displayable |
| +0x21 | u8 | order state: 0 none, 1 not started, 2 not completed, 4 completed |
| +0x22 | u16 | run state, below |
| +0x24 | u32 | flags: bit27 was started, bit26 and bit1 ended, bit18 prepared, bit17 reset later |
| +0x28 | u64 | **missionId**: bits 0..28 base id, bits 32..37 type (1 and 2 = story main/sub) |
| +0x30, +0x32 | u16 | how often started, how often succeeded |
| +0x36 | i16 | arg2 of the last start |
| +0x38, +0x40 | | start time, end time |
| +0x80, +0x88 | | targets |

Run state: 0x0A can start, 0x14 in progress, 0x1E cancelled or failed, 0x28 succeeded. 0x5A and 0x64 are further
running phases (cancel and fail accept them). Below 0x0B means not started.

The save stores exactly the 0x48 bytes at info+0x20..+0x67. Load copies them back, then rebuilds the active list and
the graph instances. This block is therefore the complete per-mission state, and the thing to hash.

### 2.3 The request queue

`ctrl` = impl+0x210. Queue: `{i32 count, i32 cap, ptr}` at ctrl+0x10; resets use a second one at ctrl+0x20.
Lock: SRWLOCK ctrl+0x70. Entry, 0x18 bytes: `{u64 missionId; u16 op; u32 arg; i32 arg2}`.

| Op | Enqueue | Accepted when |
|---|---|---|
| 1 start | 0x1413EF7D0 (ctrl, info, u32 args[2] or null) | run state 0x0A and not busy |
| 1 start in a section | 0x1413EF8B0 (ctrl, info, args, section GUID*, u8 afterSceneStable) | same |
| 3 cancel | 0x1413EFE80 (ctrl, info, u32 flags) | running |
| 4 fail | 0x1413EFDA0 (ctrl, info, u32 reason); script uses 0x24 | running |
| 5 success | 0x1413EFC00 (ctrl, info, u32 arg) | state 0x14, or a start is queued |
| 6 reset | 0x1413EFB60 (ctrl, info, u32) | |

Op 2 is a start variant whose purpose was not read. The enqueue functions take the lock themselves, so another thread
is LIKELY safe. Call them on the game thread anyway: they read info without a lock.

Consumer 0x1413EEDD0 runs from the mission update, in the order 1, 3, 4, 5. Resets: 0x1413EEAD0, which also wipes
every other queued request of that mission. "Busy" (0x1413CD470) looks at the state machines behind 0x14623EB50.

### 2.4 Choke points to observe

| Function | Signature | Fires on |
|---|---|---|
| 0x141395CC0 | (_, info, req*) | start (the consumer, and one more caller near 0x141401225) |
| 0x1413973C0 | (_, info, u8 kind, req*) | kind 0 fail, 2 or 3 cancel |
| 0x141396730 | (_, info, req*) | success |
| 0x141397B70 | (_, info, req*) | reset; four callers, so not only the queue |

Start sets state 0x14, sets the BooleanFacts of the mission's scenes, activates the section and runs the graph. Scenes
stream in because of those facts, so replaying a start also asks for the right scenes.

One writer bypasses all of this. `MissionSetOpenStates` 0x1413EBF20 (script "OpenMissions") writes info+0x20 directly.
Hook it as well, or let the digest in 5.3 catch it.

### 2.5 Mission graphs, messages and fullgame.dll

- Run one graph event: 0x1413E4470 (graph instance, event 0..9, ctx). 0 start, 2 and 3 success (before, after), 4 and
  6 cancel or fail (before, after), 7 delivery judgement, 8 "can deliver".
- Broadcast to all mission scenes: 0x1413A9110 (service, scene message, u32 hash). 490 call sites. This is the nearest
  thing to DS1's `mission_watch` point, and the place to see objective steps between start and success.
- `LocalCacheWinGame/fullgame.dll` holds the compiled graphs: 0x8DCA programs. 0x142709590 loads it, hands it a
  resolver, and gets the program table (loader+0x48, count +0x50). A program runs through 0x1423F45D0.
- The DLL calls the engine through pointers looked up by name hash in the exe's exported-symbol table. Hooks on the
  exe functions should therefore see every graph action (LIVE for start, success, fail and cancel). **Do not hook inside the DLL.**
  Its programs have no names, and any game update moves them.

### 2.6 Read again while the feature was written (all PROVEN)

- **Not every request goes through the enqueue functions.** The script node at 0x1413AC004 tests 0x1413EFB10 and puts its
  start (arg 0x80) into the queue itself. The one place every request passes is the consumer 0x1413EEDD0 (ctrl). It takes the
  whole array, runs ops 1, 3, 4, 5 in that order and repeats while new ones appear (up to 0x12D rounds). An entry with id 0 is
  ignored: that is how the consumer strikes out entries, and how the mod takes out a guest's.
- Start (0x1413EF7D0), start in a section and success return a bool in al; cancel, fail and reset return nothing.
- Start in a section with afterSceneStable = 0 calls the plain start and then activates the section. With 1 it keeps
  {id, args, section} at ctrl+0x48/+0x50/+0x58, sets the scene facts, and calls itself with 0 later.
- The choke points get req = {id, op +8, arg +0xC, arg2 +0x10} (third argument, fourth for the end); the first is junk.
- After an end or a success the game calls 0x1413932D0 (info, notify): run = 10, open = 1 (4 for types 6, 9, 10, 13..16 or
  attribute bit 48). Orders with a cooldown stay at 0x1E or 0x28 until a timer of this machine reopens them. So "it
  succeeded" is visible in the success count and the order state, not in the run state.
- 0x1413934B0 (info) marks an order as opened (corpus entry, flag bit 2); the game writes info+0x20 after it. The byte
  impl+0x3C0 = 1 makes the mission list be built anew.
- Types (bits 32..37 of the id): 1 main, 2 sub, 3 static delivery, 4 static collect, 5 online lost, 6 online supply, 7 dynamic
  offline lost, 8 free, 9 aid request, 10 dynamic aid request, 11 race, 12 VR training, 13..16 online, 17 beat enemy, 18 collect
  from enemy, 19 break baggage. **5, 6, 7, 10 and 13..16 get their base id from a counter of this machine**: never share them by id.
- The fail reason does not tell a death from anything else. The state bits do: 14 game over, 15 faint, 18 annihilation, 41 died,
  42 fainted.

- **Run 90 and 100 come from each machine's own cargo.** 0x1413F3150 looks at the cargo of a running order: its check
  0x1413F2C80 answers 3 -> 90 (0x141398100), 2 -> 100 (0x1413984A0), 0 -> back to 20 through 0x141398240 and 0x1413985E0, both (unused, info);
  1 -> a fail request with reason 0. 90 and 100 only occur for types 3, 4 and 0x11-0x13, when no piece is left in state 10 and at least one is
  in state 0x28 with sub-state 0x14 or 10. What those cargo states mean in play is not known.
  Neither the success request nor MissionSucceed 0x141396730 accepts 90 or 100: a game told that the order succeeded must go back to 20
  first.
- Bit 0 of the argument of success **and of cancel** means "asked at the terminal": no reset is queued, flag bit 17 is set, and the terminal
  flow resets later (0x1413EFA30). A game that does not stand at the terminal must get the argument without that bit.
- Queue entries of a consumer round may add new ones, which the same call takes in its next round: those pass a hook that looks at the queue
  before the call. The choke points still see them.
- The starts count goes up at the end of the start, the success count at the beginning of the success.

### 2.7 How the mod answers a guest

The host answers "yes" when the order stands as asked, not when the request was queued. Questions about one order are done in the order they
came. A start is tried for 60 s, anything else for 10 min (scripts say "delivered" once), counted from when the host stands in the world.
The guest keeps its question until its own game followed, and asks again after a lost line.

Every question and answer carries the number of the world it was asked in (`transfer::World()`). The host drops one with another number, and a load
clears all that waits. Network units and facilities are answered too, after the table was told. Until then the guest keeps his own value; a
question that is repeated after a lost line is known by its number and is not carried out twice.

A whole-number fact that both games raised from the same value takes the higher one. Two equal raises count once, because the same script often
runs in every game.

### 2.8 Sections: the steps of an order

Only orders of types 1, 2, 8 and 12 have sections. `DSMissionSectionManager` [0x14623EB40]: map at +8 {entries*, count, capacity}, entry 0x20 {GUID, section* +0x10,
hash +0x18}. A section (resource): GUID +0x10, mission id +0x20, order i32 +0x28, parent +0x30, children +0x38/+0x40, graph for its start +0x48 and its end +0x50,
**BooleanFact +0x88** (its GUID at fact+0x10), "done" fact +0x90, first section of its order +0xAA. The order's own list hangs at info+0x18: all sections +0x18/+0x20,
the ones under way +0x28/+0x30 (element +0x10 = resource).

- `SectionSetActive` 0x1413BDAD0 (manager, section, on) needs a running order (run 20 to 0x59, or a queued start) and the parent's fact. It runs the graph of the step, which
  shows the messages, the goals and the movies of that step.
- With the parent's fact off, a switch to on does nothing at all.
- `SectionRun` 0x1413BB280 (own instance, on, info, done): every switch ends here. It returns 0 **without running the graph if the fact already has the value**. An end sets the "done" fact. A section's
  fact that comes from the table and is written raw therefore keeps that step from ever beginning in the other game.
- **A switch can be put off.** 0x1413BD8D0 (no arguments, a byte) says why: 0 not at all; 1 state bits 10, 14, 15 or 41; 2, 3, 4 busy gates 0x1413CD470; 6 page 5 or 0x10 is open; 7 a flag of the player.
  Then 0x1413BE130 appends it to a queue: manager+0x38 count, +0x40 entries of 0x20 {info*, section* +8, time +0x10, reason +0x14, on +0x18}, unless section+0xA9 is set. It does not look for the same
  one, nor later whether it still holds. The game's update (0x140713410 to 0x1407134DB) carries the whole queue out as soon as there is no reason. The end of an order (0x1413BDE10) strikes its entries.
- The mod (`StepWait`, `StepOnce` in campaign_rules.hpp) begins and ends steps itself, but never lets one be queued: it asks 0x1413BD8D0 and the parent's fact first. It writes the bare fact only when the
  order runs on neither side, or after 15 s in which the game could have done it, and two tries. Time in a scene, a menu or a terminal does not count.
- Every game runs the scripts of an order, so a slower player's script (or his queue) comes to a step that the others have finished. The table counts how often a step was switched on. The hook on
  `SectionRun` refuses the script's begin once if the others had that begin already and it is over; a question that reaches the host too late in the same way gets "over" for an answer. When the script
  comes to it again after 10 s it is a second begin of the step, for everybody.
- **A refused begin can have been meant**: a player who only followed the first begin has not used up his "once", and a script asks a single time. So it stays owed (`StepOnce::MakeUp`): when the order runs, no step
  that began since is on, and nothing has moved for 15 s, the mod makes the begin itself, for everybody. It is forgotten when another step of the order begins, or when the queue shows that the script had asked before
  the others were through. Every fact that differs from the table for 10 s and is not on its way is brought to it again.
- A step's graph may count on something that Sam only has then: step 7549486d of order 000001010000000a, begun by command in a finished save, reads a part that he lacks (DS2.exe+0xF0BD0E). The mod catches
  such a fault and keeps the fact. LIVE: both games ran on, the next step ended the order in both.
- LIVE, in a finished save with orders 0000010100000014, ...3C, ...46 and ...DC started by command: a step begun or ended by guest or host was under way, or over, in both games within 5 s. A step that
  steps a scene holds the news back until its player is out of the scene.
- Messages (0x1413A9110) are not sent to anybody: every game says its own when its step begins.
- An order start that a guest only follows sets its first section's facts anew. These writes are not questions for the host (`Echo`, campaign_facts.hpp): the table's values stand.

### 2.9 Orders the game makes up: lost cargo

Type 7. Every one takes its number from one counter of 28 bits, [impl+0xE0]+0x3BA0, which the save holds: id = 0x7_10000000 | n, with bit 46 or 45 set for some kinds. Four places draw from it: 0x141380820 (something
the player picks up), 0x14140E9B0 (pieces that a place or an order puts out), 0x141DF52E0 and 0x141DF9910 (the lost cargo generator, which the guests do not run).

- 0x141381D90 (Ref* out, record*, loading) makes the order out of a **plain record of 0x50 bytes**: u64 piece (order | piece number << 52), u16 area +8, i32 where it goes +0xC (below 0: no order), u32 name code of the
  cargo +0x14, u64 the order it belongs to +0x20, position +0x30. The save holds the same record, and the order keeps a copy: [info+0x10]+0x70.
- impl+0x218 (= controller+8) points to a list {count, capacity, records} under the lock controller+0x70. 0x1404C34C0 (list, record) adds one; the next update makes an order of each (0x1413EE8E0), unless there is one with
  that number, and asks for its start.
- The mod (only with campaign.lost_orders=1): each guest's game counts in a range of its own (player's number in the top four bits, `LostRange`), so a number means one order everywhere. The host tells the record of every such order that runs, and the
  other games add it to their list; from then on it is an order like the others. What a guest's game made up goes to the host the same way, if its piece is still under that number after 5 s.
- The online service's orders (types 5, 6, 13 to 16) come from 0x141407AE0 with a counter of their own, +0x3BA8, and aid requests of type 10 with them; the sessions run offline, so none can come.

The game deletes such an order altogether, unlike all others: some time after it is over, and at once when a save from before it is loaded. The host then writes it off in the table (state 0).

### 2.10 Orders to beat enemies, to collect and to break baggage (types 17, 18)

Read in the data and the code, not seen live. `DSBeatEnemyMissionResource` (15), `DSCollectMissionResource` (34) and `DSBreakBaggageMissionResource` (3) keep how far they are in facts
of their own: `ProgressFact` (bool, +0x78), `Todo0Fact` and `Todo1Fact` (int, +0xF8, +0x100, the first kind). The goals shown for them (`DSMissionDynamicPersistent*TodoInstance`) write their state into an int fact of
the global context (0x14143EAA0: 1, 0x14143EB40: 2) and count nothing themselves. For "collect" the number comes from the order's pieces (0x141393EC0). For "beat enemy" the target
(`DSMTGTBeat*Resource`, `DSMTGTSpecialReportBeatEnemyResource`) names groups of enemies in the world (`NpcGroups`, `BanditCpLocators`). So facts, cargo and enemies carry it, and the order's success is shared like any other.
[0x14623E548] is `DSStoryRemindManager`, the reminders of the story, not a count of these orders.

## 3. Facts

### 3.1 Layout

`g_FactDatabase` 0x1462473C8. +8 SRWLOCK, +0x10 map context GUID -> context, +0x20 set of saved contexts, +0x30
CRITICAL_SECTION for listeners, **+0x58 `{count, cap, FactChangeListener**}`** listeners for every context.

A fact is addressed by (context GUID, fact GUID). Both come from game data, so they are equal on all machines, except
for contexts made per entity at run time (LIKELY to exist). The global context is the GUID at 0x1433FC0A8.
Each stored value has flags: bit0 saved, bit1 replicated.

Containers inside a context (0xC8 bytes), each {vtable, map {entries*, i32 count, i32 capacity}}:

| Type | Container | Entry | Value | Flags | Hash |
|---|---|---|---|---|---|
| enum (GUID) | +0x00 | 0x28 | +0x10 | +0x20 | +0x24 |
| int | +0x18 | 0x1C | +0x10 | +0x14 | +0x18 |
| float | +0x30 | 0x1C | +0x10 | +0x14 | +0x18 |
| bool | +0x48 | 0x18 | +0x10 | +0x11 | +0x14 |
| Vec3, WorldPosition | +0x60, +0x78 | not read | | | |

The key is at +0 of an entry. Hash = crc32c64(crc32c64(0, a), b) | 0x80000000, linear probing, 0 = empty. A container is guarded
by the SRWLOCK at 0x146F36B40 + 64 * (crc32c64(0, container address) & 31), taken while the database's own lock is held shared.

Position facts hold nothing of the story: only two are saved (Vec3 ec7a14d3f5ce4a848c9bf9e8f4f43ec6, WorldPosition 526c647bef9d454689e56a9c8cb8314e), and only scripts that show a hint about bandits use them. Of the decimal facts
that ever changed in our runs, 0f3e9da0e25b4a1ab696e6ad567b554e and 2f52e0b37e17495f92dc9dc7757ecee8 are used by sandstorm areas alone (2000 at first: how far this player is from one, LIKELY). Sharing them would be wrong.

### 3.2 Observe

A listener vtable is `{destructor, OnFactChanged(msg*)}`. It is called with the critical section held: copy and
return, never call the game from it. Message: context GUID +0x10, replicated +0x20, **remote +0x21**, fact GUID +0x28,
value +0x38. Setting the same value again does not notify.

The setters (bool 0x140148D40, int 0x14064CE40, float 0x1401DB520, enum 0x1402EA660) are not a complete view: some code
has the bool setter inlined and calls the lower store 0x1401499C0. LIKELY those paths still notify; the listener is the
better place either way.

### 3.3 Apply

`FactApply*ByGuid`: bool 0x14229C080, int 0x14229BCE0, float 0x14229BEA0, Vec3 0x14229C240, WorldPosition 0x14229C430,
enum 0x14229C650. Signature (db, context GUID*, fact GUID*, value). No fact object is needed. They mark the message as
remote, so our own listener skips msg+0x21 == 1 and nothing echoes.

Two traps:

- A fact that is not in the context yet is created with flags = 2: replicated but **not saved**. Where the fact
  object is known, use the normal setter with an "applying" flag instead, or set bit0 afterwards.
- Loading a save (0x1422925A0, returns true or false) does not notify per fact. After any load, a full snapshot is needed, taken when that function
  returns: scripts write facts within milliseconds after it, long before the world stands for a player.

Scripts also write facts that nobody decided: ac470663d23e430eb520bf5401ef8664 (global int, saved, default -1) belongs to a person of a facility (streaming
group 1185). Its script in fullgame.dll set it 33 ms after the world stood in one game and 7.6 s after in the other, to different values (3 and 2, in another run 0),
and to -1 again 22 minutes later. It looks like a drawn number (guess). Two machines only agree on such a fact when one of them decides.

The engine has its own replication, `NetReplicatedFactManager` (change handler 0x1423D8CD0, full send 0x1423D9920). It
covers only facts marked replicated. Use it as a pattern, not as transport.

### 3.4 State that is already a fact

- Episode and goals: 0x1413A4DA0 and 0x1413A4C80 store crc32(resource GUID) in an int fact. Its context is the GUID
  at 0x1432A1FF8, not the global one. **The allow-list must contain both contexts.**
- Mission scenes on or off: one BooleanFact each, global context.
- A chiral network unit has a fact too, but the fact alone does not run its listeners (next section).

## 4. Other campaign state

| State | Observe and apply | Identity |
|---|---|---|
| Chiral network | 0x140C72FF0 (impl, id, state; 2 = connected); impl = *[0x14623E698] | u32 qpid id |
| Bandwidth level | 0x140C73350 (impl, id, level) | u32 qpid id |
| Facility likes | manager 0x14623E4D8, record +8 i32 points, +0xC i32 level 0..5 (4.1) | u32 household id |
| Corpus, tips | manager 0x14623E568 (4.3) | the entry's number, data+0x58 |
| Sections | 0x1413BDAD0 (manager, section, 1) (2.8) | section GUID |
| Results screen | notify start 0x141398BC0, end 0x141398CA0 | local screen, do not sync |
| Tutorial telops | not read; let each game show its own | |

`HouseholdAddFriendship` 0x141E14C20 (unused, request*) is the one place that adds points: request {i32 points, household* +8, i16 kind +0x10, u8 notice +0x12}. Two ways lead to it:

- `MissionPlainPoints` 0x14141C350 (graph instance, delivery*), called inside the success in every game whose order succeeds. First the virtual +0xD0 (graph, delivery*): points by the delivered pieces
  (delivery: count +8, array +0x10 of 0x20 each), which are none in a game that only follows. Then the order's fixed points (resource +0x2C). **It passes the second argument on in its register**: a hook
  that declares only the first one ends the game (it did, DS2.exe+0x1430FE3).
- the results screen of the terminal (state 0x1413DABA0): the points for a good delivery, only at the player who delivers. LIVE: they come when he leaves the screen;
  the success of an order of type 3 gave none.

So one game gives the points of an order: that of the player who handed it in at a terminal, else the host's. A game that only follows gives none (`mh::elsewhere`). A guest tells the host **what he earned**
(an amount, with a number that is carried out once), not his total: a total would swallow what another player earned at the same facility while this one stood on his results screen. The table holds totals. LIVE: a guest (702) and the host (114) at the same facility, both on their results
screens at the same time: 8700 became 9516 in both games.

### 4.1 Tables

- Chiral network impl = **[0x14623E698]. Units are stored in the entries of two maps {entries*, count, capacity}: impl+0x18 and
  impl+0x08, entry 0xF0, state +0x60, bandwidth +0x74, id +0xD0, hash +0xE0 (0 = empty).
- Facilities, entry 0x18 {pointer, id +8, hash +0x10}: map manager+0x78 goes from the facility's id to its record. Map +0x38 goes from the id
  of a **terminal** to the household object; the facility's id is at household+0x28 and several terminals may share one (LIVE).
  Points stay between household+0x60 and +0x40. Thresholds of the levels: +0x30..+0x40. The cap of the level is an int fact at +0x48.
- The level follows from the points in one of two ways. With household+0x5A set, 0x140B34500 (unused, household*) runs right away, with rewards
  and notice. Without it only the results screen raises it, with 0x140B34710 (manager, household*, 1). LIVE: both work when called from outside.
- Both go through every level from the record's level (+0xC) to the new one, and each step adds an amount to the counter at [0x14623E5D0]+8 (at most
  999999). A level that was set back in the record and is raised again gives its reward again: write the level that was reached before, and raise from there.

### 4.2 Skipping a scene

SkipEventUpdate 0x140820480 (event, float dt in xmm1) calls SkipEventExecute (event, fade = resource+0x40) in three places: when
0x14046ADA0 (event) says the sequence skips by itself, when 0x14623DCE2 is set (by the confirm dialog or a script; cleared there),
and when the button was held (resource+0x40 == 0). Execute may be left out in any frame: event+0x48 stays 0 and nothing else moves.
Sequence: frame +0x34C, length +0x33C, skip not allowed +0x338.

The update makes no skip of any kind unless 0x1403F2BD0 (sequence) says yes: a delegate of the sequence at +0x588, none = yes. Whoever calls
Execute itself has to ask it too.

### 4.3 Corpus and tips

Manager [0x14623E568]: entries from +0x1918, 0x18 each {group*, data* +8, u16 flags +0x10 (1 shown, 2 new, 4 opened once), u16 order +0x12}, count +0x6418 (at most 800), enabled +0x31A92,
lock +0x31A88. The number at data+0x58 is the same in every game. `CorpusUnlock` 0x140B7BC60 (manager, entry, unused, flags) opens one with the game's notice; `CorpusOpen` 0x140B7BE60 (manager,
GUID*) is the script's way in. Entries only ever open, so the mod shares one row of bits. New and read stay each player's own.

## 5. Recommended campaign sync

### 5.1 Ownership

The host owns every row in sections 2 to 4. Identities are (missionId), (context GUID, fact GUID), (qpid id) and
(household id). None depends on the player count or a slot number.

### 5.2 Flow

1. A guest's enqueue call (ops 1, 3, 4, 5, 6) is caught in the hook, sent to the host as {missionId, op, args}, and not
   queued locally.
2. The host checks it against its own state and posts it to its own queue. Two guests asking for the same thing is
   harmless: the state check rejects the second.
3. The host's four choke points publish the outcome with one increasing sequence number, to **every** guest.
4. Each guest posts the matching request on its game thread with a "from host" marker, so the hook lets it through.
5. Facts, qpid and household changes go in the same ordered stream. A mission start must not overtake its facts.

Do not hold a guest's own success back for long. If the host has not answered in a few seconds, show it as pending.

### 5.3 Repair

Every few seconds the host sends a hash over (missionId, +0x20, +0x21, +0x22) and one over the allow-listed facts. A
guest that differs asks for the full table. Join: transfer the host's save, load it, then apply everything newer than
the save's sequence number.

If the queue refuses a step because the local state is too far off (a succeeded mission cannot be failed), send reset
first, then the target step. Writing info+0x20..+0x67 directly is the last resort: load also rebuilds the active list
and the graphs, and a raw write does not.

### 5.4 What breaks with 8 players

- Every guest runs the mission graphs itself. Seven guests then report the same delivery; only the host's result counts.
- Rewards given by a success graph run on each machine. Good for per-player items, wrong for shared cargo: the cargo
  module must own spawned baggage, or a reward appears 8 times.
- Graph conditions such as "player is in the volume" are about the local player. With 8 players in 8 places, several
  steps can fire out of order. The host's sequence decides.
- Fact traffic is unmeasured. Without the allow-list, 7 copies of every change could be the largest stream we send.

## 6. Cutscenes

### 6.1 Objects

`g_SequenceNetworkManager` 0x14623E000: loaded instances `{i32 count, ptr +8}`, start queue +0x10, resume queue +0x20,
SRWLOCK +0xA0. Updated by 0x140498C30, which drains the start queue only when
a flag in its timing argument allows it (LIKELY: not while paused).

SequenceNetworkInstance (size 0x370):

| Offset | Meaning |
|---|---|
| +0x58 | SequenceNetworkResource; **its GUID at +0x10 is the cutscene's identity** |
| +0x70, +0x78 | count and array of active node instances; node instance +8 = node resource |
| +0x100, +0x108 | pending nodes |
| +0xF0 | the entity that carries it |
| +0x128 | current Sequence as a weak pointer (object = value - 0x20) |

The game's own "is it active" test: +0x70 != 0, or +0x100 != 0, or +0x108 != 0.

Sequence (size 0x640): +0x341 playing, +0x34C current frame, +0x33C length in frames.

### 6.2 Observe

LIVE: most loaded networks run all the time and stand at some node. A story scene is a step to another node, not a start, so a hook on
0x14048C0D0 does not see it.

`DSGameState` ([0x14623E4C0]) +0x188 points to the game's own table of the cutscenes that play (+0x190: the same for in-game cutscenes):
{entries*, i32 count +8, i32 capacity +0xC}, entry 0x1C: GUID of the sequence resource, kind +0x14, hash +0x18 (0 = empty). It is filled by
0x140B2E5D0 and emptied by 0x140B2E7E0. Both are called from 0x140B2E340 alone, and that one adds only to the table of kind 6 (Cutscene, table+0x10). So the
table of the in-game cutscenes (kind 0x14) stays empty and state bit 20 never comes on in this version (read in code; no run has shown the bit either).

The scene is named by (network GUID, node GUID): the network whose present node has that sequence at node resource +0x20 (sequence GUID at
+0x10 there). Present node: instance+0x78[0] -> node instance, +8 = node resource, GUID at +0x10.

| Kind | LIVE examples |
|---|---|
| 1 | the opening of a new game |
| 0 | small story scenes, and everything at a terminal: cargo lift, results, gifts |
| 7 | not seen; the game lists it with the story scenes |

Only state bits 0 (TerminalOperation) and 83 tell a terminal's scene from a small story scene. **Never send a terminal's scene to another
player**: his game has no delivery going on, and the scene never ends. Who speaks there is no part of the scene: an `Entity` with 80 human joints, `DSTalkComponent` and
`DSEntityVariableLinkComponent` that stands at the terminal all the time, invisible and asleep (flags +0x98 bits 1 and 9); seen in a running game. Each terminal can have several at one spot, told apart by the resource
of their `ArtPartsDataComponent`. Sequence +0x3A0/+0x3A8: count and array of its cast; `SequenceResource` +0x1D0/+0x1D8 the same before it plays. `DSLinkedSequenceEntityVariableInstance` +0x38 holds the hologram (weak, -0x20),
`DSConstructionSequenceEntityVariableInstance` the building, but most talks have only the first. The talk takes the hologram out of its place: 0.5 m up, 0.2 m back and turned to the player (LIVE, South Fort Knot, 0296e07f75ce4d26b2c113d504137a32). "Rest in Shelter" is chosen at the terminal but plays without those bits: network 45325cd83be24a6ea5dc2b65a833f066, at its first node
3ba9bdc8c46b4b1ca864b508c10fe10c when nobody rests. It drew the player next to him into the rest (LIVE), so it is private.

State bits at `DSGameState`+0x160: 6 Cutscene, 7 CutsceneGameContentInvisible, 19 Movie, 20 InGameCutscene, 3 PrivateRoom, 12 Result,
24 Loading, 31 AreaChanging. `CanStartCutscene` 0x1413B0190 tests 10, 14, 15 and 41: KnotSpace, GameOver, Faint, PlayerDied. Coming back from
death is one or two cutscenes too (bit 6 with 10 and 41, then bit 6 alone): the player's own. The second one ended 12.5 s after
the phase 'dead' (LIVE), and a player may stay in the Seam (bit 10) as long as he likes, so no fixed time covers them: they are private from
the death, through the whole time in the Seam, until he has stood in the world, or in the private room, for a second after the last of them (`Waking`, campaign_rules.hpp; in the logs of 151 runs the world came between
two of them only in the Seam, which counts as dead, and once for 5.4 s in an old run, not explained; without any scene it takes 10 s). The scene the session shares is never private.

### 6.3 Start on other machines

Find the loaded instance with 0x1404990D0 (manager, GUID*); null = not loaded here. Find the node in its resource (count +0x28, nodes +0x30).
Then, all LIVE from the game thread, the scene played in both games, 0.8 s apart and with the same picture:

- network idle: `SeqNetStartInstance` 0x14048C0D0 (instance, node resource)
- network running: `SeqNetGotoNode` 0x140493F10 (instance, node instance, visited), node instance from 0x14048BF30 (instance, node resource),
  visited = 0x208 bytes of zero (its count is at +0x200)

The scene takes Sam to its own place. For small scenes the mod therefore joins only players within 100 m of where it began.

**A player far away** (LIVE, both ways round): an order that succeeds or begins for all also steps the networks on in his game. The next scene then stands at a `SequenceNetworkWaitLoadingNode`:
a black screen until its place is loaded, and that loads only around Sam, so for ever. After 2 s there the mod puts him where the others' scene began (`PlayerTeleport`, mode 2); 4 s later he watches it with them.
That node is nothing to tell others about. The teleport sets him on the ground, which is under the floor of a house, and before the ground there has loaded he falls (seen 300 m deep): the mod puts him
at the exact place (mode 0) once the load is over. LIVE

**A player on the other map** (LIVE): most story networks belong to one map and are not loaded on the other, so nothing happens to him; he goes on playing, his orders and facts go along, and when he travels back the
game builds the networks of that map from them, at the same nodes as the others'. But some networks are loaded on both maps (a8616d49a4884a3780646f890a79c768, five waiting nodes). Such a one leads him into a dark that
never ends: no place of the other map can load, and a player who dies in it does not come back either. The node lists its places at +0xB0 (count +0xA8); 0x1402A4A70 (unused, GUID*) finds a place of the present map,
near or far (+0x494: 1 = loaded), and returns null for one of the other map.
The way out, both LIVE: go back to the node where the network stood before, or `SeqNetStopInstance` 0x14048C510 (instance, 1, 3). `Dark` (campaign_rules.hpp) decides which and when; nobody stays in it longer than 10 s (a place of the other map), 30 s (dead or in his room) or a minute.
The host tells where a network stands after a scene (`EndWire`); a player who missed it is led there instead of back, should his own game step into the dark later.
Several instances can share one resource GUID, and 0x1404990D0 returns the first.

### 6.4 Staying together, and skipping

- Pause and Skip with the pad: the menu makes the screen black (0x14145F7A0, owner 0x4337FAFD), sets 0x14623DCE2, and the skip event
  0x140820480 calls **0x14046B380 (skip event, fade)**. LIVE: returning early there keeps the scene going, but the screen stays black until the
  scene ends. Fade in again with 0x14145FD10 (fader = [[0x14623EBF8]+0x90], owner, colour = fader+0x10, 4, 0, 0).
- LIVE: when everybody agrees, calling 0x14046B380 from the event's update skips in both games within a tenth of a second.
- Short scenes have no pause menu, so nothing to skip.
- A seek exists (0x1403F8F00 (sequence, frame, 0), LIKELY), but it fires or drops events. Let the late one run.
- **Who still counts.** Every player raises a number every 2 s while he waits for or watches the shared scene. If it stands still for 10 s his game does, and skip and end go on without him. LIVE: a game was
  stopped in a scene, the other player's wish took effect 8.4 s later (the last sign of life came up to 2 s before the stop), and the stopped game went on as the same player and saw the next scene from its first
  node. A picture that goes dark for less than 15 s on the same map (the ground at the scene's place loads) changes nothing: a wish was held until the player who was fetched from 1100 m away wished it too. LIVE
- **Two scenes at once.** The table holds up to four (objects 0 to 3). A player takes part in one; a new one is his when his game plays it, when it goes on from his, or when he is in none. The host ends each when
  nobody waits for it or watches it any more.
- **A slow player.** While he is in one scene the others may begin and end the next one: after 8 s they no longer wait for him. His own game goes on to that scene when he is done with his, from its first node. LIVE: a
  guest stood at a choice while the host chose, skipped the next scene (51c2aabe) and was in the one after it; 26 s after the host the guest saw 51c2aabe from the same first node. The order that began meanwhile
  waited until he was out of his scenes. Only a scene that his game cannot show because its place is out of reach is passed over (`Missed`, campaign_rules.hpp).
- **Orders inside a scene.** A scene can go round in a loop until its order has succeeded (65d509fa: 16 frames, order 000001010000000a). A guest's game must therefore take that success from the table while it
  shows the scene, or it never ends. All other changes wait for the end: an order that began because the host was further on tore the guest out of his choice and left the wheel on his screen. LIVE
- **Choices** (`SequenceNetworkDSDemoChoiceNode`) branch the network. The wheel is chosen from by holding a direction of the d-pad (1.8 s; a short press, a stick or a face button does nothing). Each player chooses for himself and goes on when he is done; the branches meet again, and orders and facts were equal at the end. LIVE
- **An agreed skip outlives the scene**: the first game that skips begins the next scene, which must not wipe out the other's wish. Both were out within 35 ms. LIVE
  The wish is about that one sequence: the next can begin before the mod's own step has seen it, and once was skipped 50 ms after it began, so the skip event compares its sequence (+0x40) with the agreed one.
- **A scene that the mod started here and whose picture stands still for 30 s** (frame +0x34C, not paused) is left. LIVE with 9e3e9375145a4ad38f5ff108d1c97ae6, a waiting picture inside a facility. A scene that waits for
  a button or a choice runs in a loop, so its picture moves (watched for a minute).
- **Or that goes round without end**: 588a6f68f76b4fcf8197093bca0d2ceb, node a6f60de8 (16 frames) waits for a fact that the other game had and this one was not told of. The others were in the next scene by then. It is left
  too, 90 s after the last of the others is out of it (one that waits for a button goes round as well), but never at a choice (`HeldScene`). Found in a real game over Steam; that it is left there is not seen yet.
- **What a left scene leaves behind.** LIVE with 8efeb66fd1224172b06e41a87512bb39: state bit 17 (AfterBeatBoss) stayed on, and the player could not move. While one of the state bits 0, 4, 5, 9, 17, 18, 45, 48 or 74 is on, the
  player's controller holds the lock 0x64186850, which takes all actions but two (0x140F67003; locks at controller+0x6F68, 8 of 0x70 bytes: name +0, on +0x6D). The mod clears bit 17 after 10 s (`LeftLocked`). That this frees him follows from the code and is not seen yet.

### 6.5 Movies

`GameMovie` lives at [0x14623E338]+0x518. Play: 0x14075C3F0 (movie, MovieResource*), and with a teleport after it:
0x14075C370 (needs movie+0x68 == 0). Both store the resource at movie+0x10 and open the movie page with a `can_skip`
flag from resource+0x48. Observe by hooking both. Send the resource GUID (at +0x10, LIKELY). A guest needs that
resource loaded; there is no by-GUID movie start here. Some movies are sequence events (`KJPGameMovieEvent*`) and
simply follow their network.
Both play functions are only registered as script exports (0x140746860): the engine itself never plays one, the compiled graphs of orders, steps and places do. A movie of an order's start, end or
step therefore plays in every game whose order takes that step (2.8). One that a place starts belongs to who walks in.
Of the 72 movies in the game's data, those that could be traced to a user are events inside sequences (`KJPGameMovieEventResource`) and so part of a scene that is shared: the opening (network 32049f2ad2be4dc4985a90c82196b604: sq00_000000,
sq00_000900 and sq00_001010), sq02_005000 (ba92f1b5405b41a59a5dc007f1672d81) and others. LIVE at the host: that last one played in the running game with state bits 6, 7 and 19 for 13 s, was shared like any scene and ended for everybody.
Its network exists only while the actor that carries it (`EntityResource` with a `SequenceNetworkComponentResource`) stands in the world; `campaign bring <group> <actor>` puts it there for a test. A script starts only those of the journey between the maps (sq98_005020 to 005040); it belongs to who travels. No order, step or place was found that starts one; four large groups of the data
(499, 896, 1275, 4447) could not be read whole.

### 6.6 Private room and Magellan

Each player has their own room and it is not world state: **do not sync it**. DS1 built rooms together and removed it.
Networks with `SequenceNetworkActivatePrivateRoomNode` and similar nodes are the room's own flow; never start them on
others. What must sync is what happens there: orders, facts, and story scenes that the host sees in the room. For the
last kind a guest who cannot follow should get the facts and a message, not a forced room change.
`ChangeAreaWithPrivateRoom` 0x14074FB80 is the area-change script node (LIKELY arguments: area, flag, construction id).

## 7. Pitfalls

- 0x1400A10E0 is a shared empty function for stripped code. Never hook it. `PlayDeathSequence` points there.
- The first argument of the four choke points is junk. Use the second.
- Do not call game functions from a fact listener (critical section held) or with ctrl+0x70 or manager+0xA0 held.
- `req` can be null for callers outside the queue (LIKELY). Check before reading it.
- Do not compare pointers or list indexes between machines. Only the ids in 5.1 are stable.

## 8. Seen live

- One save in two games: all 573 missions, 47 network units and 43 facilities are equal without any repair.
- A guest's request that is taken out of the queue and answered 30 to 70 ms later does no harm, neither to the graphs nor to the terminal's screens.
  The terminal asks for the start when HEAD OUT is confirmed, and for the success when the delivery is confirmed, before the results.
  **The success must not wait for the host**: answered after 130 ms the results came and the cargo was taken; after 330 ms (eight players on a full line) and 670 ms the order was done, but the
  terminal closed without results and the delivered cargo stayed on the player's back for good. So a success asked for at the terminal happens in the guest's game at once, and the host is told to follow:
  the same delivery over a line of 600 ms then ended as it should. Not tried over such a line: the start at HEAD OUT, which is still held.
- Start, success, fail and cancel queued in the second game bring marker, order line and state there. The player is not moved.
- After a death by a command and after a guest's fatal fall all orders went on (43 active). The game did not ask to fail one, so the code that strikes out such a
  request has never run. The revival scene after the fall stayed the guest's own; the host's game showed nothing.
- **A guest's own order from start to end**: taken and handed in at real terminals, the start carried out by the host 30 ms after the question.
- **A load of the host** while a guest's fact waited: the question was gone, and so was a fact set after the save, in both games. The same with the host's game ended and
  started again: the guest's questions were refused as from another world.
- **A small scene one second after a death**: a guest died and came back through the Seam, the host started a scene: both watched it, one wish to skip changed nothing, the second ended it for both.
  The waking scenes stayed his own, also with "load the last save" out of the Seam, by guest and host. A host's load during a shared scene ends it in both games.
- **Who cannot see a scene** (new game and finished save): on the other map, dead, in a load, in the private room or at a terminal he is 'cannot', is not moved, and nobody waits for him. After a journey back, a load
  or his return from death orders and facts are equal. A player whose game was killed in a scene and started again waits in the main menu ("Waiting for host: a scene is playing") and comes in after it.
- **A skip with eight players** (two games, six without): two, then seven of the eight wishes changed nothing for 6 s; the eighth ended the scene in both games after 1.1 s, and the next one began for both without a wish of its own. A player who crashed held the others up only until he
  counted as gone, about 10 s.
- **An order asked for right before a journey to the other map**: accepted by the host, runs in both, there and back.
- **Fact 83bd28c200f44aa0a24b62e0e3e2e67e**: the game sets it to 1 in every load of a save (graph `EntryPoint_LoadGame`). A game begun anew has not loaded one, a guest always has. In a loaded save it is 1 in both and all
  saved facts are equal. Harmless.
- **An hour of play in two games**: facts_filtered 397 and 380, facts_fought and facts_too_many 0.
- Scene cd9cadb4 started by command leaves both players at the map's origin (0, 0), under the ground, skipped or not: not a place to test from. Scenes that began the ordinary way left nobody there.
- **The first scenes of a new game** (start (1948, 2125, 377), home (1931, 952, 191), they begin on foot at about (1936, 988); the way there: (1893, 1650), (1900, 1500), (1915, 1300), (1930, 1120), (1940, 1010)): seen by both from beginning to end, with both near, with the guest 1100 m away and with
  the host 1100 m away. Afterwards orders, facts and network were equal, each went through the map's lesson by himself, the next scene began for both, and then both walked on.
- **A small scene** seen by both, then a load of the host: started again by the guest, both saw it again.
- **After a scene that several saw** all stand on the same spot. 4 s after it, when no other follows, the guests who have not walked go a step aside, by the same rule as on arrival (players_beside.hpp): 1.3 m,
  inside a narrow room. The host stays. With more guests each takes the lower numbers' places into account; seen with one guest only.
- **Corpus**: an entry opened by the guest and one by the host: 584, 585, 586 open in both within 4 s each.
- **Points**: a guest keeps his points and level while the host is busy (36 s) and gets the reward once, also when the table was ahead of the next level. With the guest's process
  stopped for 15 s meanwhile he came back as the same player and the points counted once.
- **Two raise one int fact** (host 5 to 6, guest 5 to 7): 7 in both, with a line in the host's log.
- **A fact the host does not share** (his skip list): the guest is told and does not ask again.
- A save made earlier brings back the older state of orders, facts and network in the game that loads it.
- A main mission (type 1) started from outside in a finished save can make cargo whose model is not loaded: 0000010100000028 once ended the host's game that way
  (DS2.exe+0x26DA00E). The mod now holds such a piece back (docs/re/cargo.md, section 14). Started twice since, once for six minutes, no crash; but in
  the longer run it did not ask for the piece, so the case itself was made by command.

## 9. Not read

Op 2, the meaning of the two DSGameState masks, the results screen flow, tutorial telops, the enum
fact value type (GUID is LIKELY), online mission controller, bink playback inside the movie page.
