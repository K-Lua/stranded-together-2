# Cargo (baggage) in Death Stranding 2

DS2.exe build 23923251, image base 0x140000000.
Marks: **V** = seen live (host and one guest, one 100 % save), **P** = proven (code read), **L** = likely, **G** = guess. Unmarked rows in a table are P.
Bindings: `tools/re/bindings/cargo.json`.

## 1. The model in one paragraph

Every cargo piece, weapon, tool, vehicle load and body bag is one `DSBaggage` record (0x160 bytes) in one array owned by
`DSBaggageManager`. A piece is either loose (state 1, own world transform) or in a stack of a slot of a carrier (state 2). Players,
bikes, trucks, carts, posts, terminals, bandits and hidden storages are all carriers. The world entity is only a view of the record:
**sync the record, never the entity.** Pieces have a u64 id that is saved with the game.

## 2. Globals

| Address | What |
|---|---|
| 0x14623ea48 | `DSBaggageManager*` (null until the world exists; also test mgr+0x10 and mgr+0x3664b) |
| 0x14623eb48 | terminal delivery owner; the delivery work context is at +8 |
| 0x14623eb30 | `DSMissionSystem*` (L); +0x10 = implementation with the mission arrays |
| 0x14623ead8 | registry of posts/terminals by index (0x141269580, 0x1412699d0) |
| 0x1463c0060 | `DSGenericLostBaggageGeneratorSystem*` |
| 0x14623e338 | level manager (area id through 0x1406a5b30) |
| 0x14623e4c0 | game state flags +0x160/+0x168 (loading, cutscene, menu; the generators test them) |

## 3. DSBaggageManager (size 0x36ce0)

| Offset | Meaning |
|---|---|
| +0x30 / +0x38 | record array count / pointer, stride 0x160; index = `(id >> 41) & 0x7fff` |
| +0x60 / +0x68 | **live `DSBaggage*` list: walk this** |
| +0x80 / +0x88 | pieces of orders |
| +0x12168 / +0x12170 | pending creates (stride 0xf0, new id at +0xe8) |
| +0x12178 / +0x12180 | pending deletes |
| +0x24228, +0x24230 / +0x24238 | **clone** array, free clone indices |
| +0x24240 / +0x24248 | live clones (section 8) |
| +0x24268 / +0x24270 | global carriers (terminal shelf, warehouse, backup) |
| +0x24278 / +0x24280 | all registered carriers |
| +0x24288 | the player's carrier (type 1) |
| +0x24290 | the player's backpack carrier (type 19) |
| +0x24298 / +0x242a0 | further carriers that count as the player's (a cart in tow, a ridden vehicle; added by MsgDsBaggageEvent) |
| +0x242a8 / +0x242b0 | coffin board piece |
| +0x242c0 | serial counter for new ids |
| +0x2434a.. | limits per category, stride 10 (used, limit, pending delete); category = bag+0x82 |
| +0x3664b | ready flag |
| +0x36728 | in-update count; +0x36720 = owner thread |
| +0x36738 | main SRW lock; +0x36748 carrier list lock; +0x36750 kd-tree lock |

## 4. DSBaggage (size 0x160)

| Offset | Type | Meaning |
|---|---|---|
| +0x18 | u64 | id = slot index << 41 \| serial |
| +0x28 | u64 | mission key; valid if low 29 bits and bits 32..37 are both nonzero |
| +0x30 | u64 | second mission key |
| +0x38 | ptr | `DSGameBaggageListItem*` (the kind of cargo) |
| +0x40 | 3 double + 9 float | WorldTransform |
| +0x80 | u16 | area id |
| +0x82 | u8 | capacity category |
| +0x83 | u8 | state: 0 free, 1 loose, 2 in a slot, 3 deleted, 4 delivered or broken (L) |
| +0x84 / +0x88 / +0x8c | f32 | case durability / contents durability / amount |
| +0x98 / +0xa0 / +0xa8 | ptr | slot / stack / previous slot (compared with +0x98 by 0x141231440; L) |
| +0xe8, +0xec, +0xf0 | u32 | flags, below |
| +0xf8 | weak ptr | realized entity; stored value is entity + 0x20 |
| +0x120 | u32 | online user handle; >= 2 = another online player's cargo |
| +0xd0 | ptr | weapons only: ammunition. Six sorts: +0 kind u8[6], +6 magazine u16[6], +0x12 rest u16[6]. This much is in the saved record too (0x141184650, 0x141184b50) |
| +0x128 / +0x138 | lock | SRW lock for transform and flags / critical section for the slot link |

Flags worth knowing:
- e8 bit1: not in the kd-tree (all clones). bit3: delete pending. bit15: generated lost cargo (L).
- e8 bit26 (0x04000000): a floating carrier stands unfolded (section 16). In the saved record too.
- **e8 bit27 (0x08000000): not to be moved** (setter 0x140beea00 `(bag, on)`, asked by 0x1412389f0): the coffin board while its vehicle stands somewhere, a floating carrier while somebody pulls it or rides on it (LIVE). e8 bit28: moving forced allowed.
- ec bit0: other user's online cargo. ec 0x42: also blocks moves. ec 0x40000: a delete becomes a move to Warehouse slot 0x3f.
- ec 0x800: treated as not present by 0x141231490.

Kind (`DSGameBaggageListItem`): +0x44 name code (u32, stable between machines and versions of the save), +0x48 attribute, +0x49 case
type, +0x4d volume, +0x60 weight, +0x74 mission id, +0x7c captured animal type. 0x140b6f010 finds one by name code. Special codes:
0x5e576a19 coffin board, 0x4111fb17 and 0x3041bd9b heavy main weapons, 0x648bd970 hand only, 0x2a889790 thrown item,
0x3b2ead77 body.

## 5. Carriers, slots, stacks

Carrier (0xf0): +0x10 type, +0x18 id, +0x20 identifier, +0x28/+0x30 slots (stride 0x1d0), +0x40 parent, +0x48/+0x50 children,
+0x58 owner entity, +0x60 u16 area (0x141199d20 sets it, and with it that of all its pieces; a vehicle that is moved to the other area calls that), +0xac weight, +0xb0 virtual storage (no entity for its pieces).
Slot (0x1d0): +0 slot type, +8 carrier, +0x10/+0x18 stacks (count / array of **pointers**, P: 0x141193040, 0x141191e30), +0x20 used volume, +0x22 capacity, +0x1c0 lock.
Stack (0x128, allocated one by one): +0 slot, +0x108/+0x110 pieces.

Carrier types: 1 Player, 2 Bandit, 3 GhostMech, 4 Cart (floating carrier), 5 Bike, 6 Truck, 7 Post, 8 Terminal, 9 BanditPost,
10 Catapult, 11 CatapultShell, 12 Monorail, 13 SupportHunter, 14 Jellyfish, 15 Ground, 16 TerminalShelf, 17 Warehouse, 18 BackupTrash,
19 PlayerBackpack, 20/21 TerminalBaggageLift/Rack, 22 EnemyCart, 23 MinedMaterialShelf, 24 WeaponStorager, 25 BuildingOnCatcher,
26 AnotherAreaBandit, 27 SubspaceMonorail, 28 PrivateRoomElevator.

Slot types: 1 Backpack, 2 BanditBackpack, 4-7 arms and waist, 8/9 right/left hand, 10-13 weapons and tools, 14/15 shoes, 21/22 hooks,
16 Item (utility pouch), 17 Skeleton, 18 Glove, 19 Mask, 20 Chest, 25/26 backpack item and grenade, 27 Private and 28 Public locker, 31 Supply, 32 Material, 33 Animal, 35 PassengerSeat, 38-55 TerminalShelf*
(38 Mission, 40 Order, 43 Return, 45 Commit, 51 Delivered), 56 Trash, 57 Reserved, 58/59/62 menu backups, 60 MissionTemporary,
63 SuppressDeletion, 66 RelocateAtNextArea, 69 MonorailInTransitVehicle, 70 MagellanInTransitVehicle. The enum's descriptor is at 0x143dfad48, its values and names at 0x142e0fb30 (stride 48).

## 6. Functions

All on the game thread unless noted. `mgr` = *0x14623ea48.

| Address | Call | Notes |
|---|---|---|
| 0x1411c7cc0 | `UpdatePre(mgr?, float dt)` | creates, deletes, request queue. Job `DSGMPreU_DSBaggageManager` (0x1411c55b0) |
| 0x1411c7fa0 | `UpdatePost(mgr?, float dt)` | transforms, entities, clones. Job `DSGMPostU_DSBaggageManager` (0x1411c55e0). Holds the main lock |
| 0x1411d6d10 | `FindById(mgr, u64* id) -> bag` | takes the lock shared; checks state and id |
| 0x1411dca50 | `FindCarrierById(mgr, u64* id)` | |
| 0x1411dd450 | `GetGlobalCarrier(mgr, u8 type)` | types 16, 17, 18, 26 |
| 0x141198fd0 | `Carrier::FindSlot(carrier, u8 slotType)` | also searches children |
| 0x141198ae0 | `Carrier::Collect(carrier, list*, filter*)` | filter 0x14a1d3730 = everything |
| 0x1411d7530 | `CollectPlayerBaggage(mgr, list*)` | player carrier plus +0x242a0; 12 callers |
| 0x1411c5c00 | `RequestCreate(mgr, u64* outId, CreateParams*)` | returns the id now, creates in the next Pre; -1 on failure |
| 0x140abd190 | `CreateParams::ctor(p)` | 0xf0 bytes, layout below |
| 0x1411c6030 | `Delete(mgr, bag)` | queues. Take the piece out of its slot first |
| 0x1411c6260 | `DeleteById(mgr, u64*)` | also cancels a pending create |
| 0x141198610 | `Carrier::Add(carrier, bag, slotType) -> bool` | bag must not be in a slot |
| 0x141191db0 | `Slot::Remove(slot, bag, 1, 0)` | the piece becomes loose |
| 0x141193f30 | `Slot::MoveHere(slot, bag, flag)` | remove and add; list version 0x141193fa0 |
| 0x141231fc0 | `SetTransform(bag, WorldTransform*, bool notify, bool immediate)` | notify = 1 moves the entity too |
| 0x140beea00 | `SetMoveProhibited(bag, int on)` | e8 bit27 under the lock; the game uses it for parked vehicles |
| 0x1412389f0 | `IsMovable(bag) -> bool` | false for bit27, delete pending, ec 0x42 |
| 0x1412372c0 | `CanMoveList(list, slot, ignore) -> u8` | 0 ok, 2 size, 3 refused, 4 capacity, 8 body bag |
| 0x1411d9eb0 | `PassesQueryFilter(mgr, bag, flags)` | skips prohibited pieces unless flag bit25 |
| 0x1412333f0 | `ApplyDamage(bag, info*)` | |
| 0x14122ea30 | `GetWeight(bag) -> f32` | |
| 0x1411d8ad0 | `CreateClone(mgr, srcBag, WorldTransform*, bool noEntity) -> bag` | view-only copy, section 8 |
| 0x1411d8be0 | `DestroyClone(mgr, clone)` | |
| 0x1411ca860 | `IsAreaChanging(mgr) -> bool` | read-only test; do not apply remote state while true. 0x1411c7bf0 = update paused |

CreateParams: +0 mission key, +8 second key, +0x10 name code, +0x18 WorldTransform, +0x58 i16 area (-1 = current), +0x60 carrier*,
+0x68 slot type, +0x69 category (0xff = auto), +0xb4 case durability (-1 = use the ratio at +0xb8), +0xbc contents durability (ratio at
+0xc0), +0xc4 amount (-1 = default), +0xe0 online user handle, +0xe8 id, filled in by the call.

Thread-safe request queue (P): the script exports take the lock themselves and queue for the next update. Good for a first version:
`CreateAndAddBaggageToPlayer(nameCode, slot)` 0x1412046c0, `AddBaggageToPlayer(GUID*, slot)` 0x1412046d0, `DeleteBaggage(id)`
0x1412046b0, `BreakBaggage(id, ...)` 0x1412046a0, `GetAllBaggages(carrierId or 0, Array*, bool)` 0x141204750.

Locking: 0x1411e9b80 / 0x1411e9c70 are the manager's exclusive / shared guards, recursive for the thread that is inside the update. SRW
locks are not recursive otherwise. Never call a manager function while holding +0x36738 yourself outside the update.

## 7. Delivery at a terminal

Read path (P): `DSTerminalOperationState` slot 3 (0x1413d3d00) and the terminal menu (0x141511280) build a **delivery work context** at
`*0x14623eb48 + 8`:
1. 0x1413d43b0 → 0x1413d45a0 clears it (0x1413d4250), collects the cargo (0x1413d9490 → 0x1411d7530) and matches it with the active
   orders (0x1413d5070).
2. The menu command `DSGameMenuCommandPutBaggageInDeliveryPoint` runs slot 7 (0x1413da9e0) → **0x1413d51d0 Deliver(context)**, then
   0x1413eec90 on the mission system. Slot 9 clears the context.
3. Deliver looks up each piece by id (0x1411d6d10), moves it to the post's slots with `MoveHere` (0x21 Animal, 0x1b Private seen), writes
   statistics, and sends `MsgMissionPlayerNotify` through 0x1413a9110.

Context: +0 count, +8 orders (stride 0xb8), +0x30 post index, +0x3f disabled. Order: +0 mission key, +0x10/+0x18 pieces (stride 0x28, id
at +8), +0xad deliverable, +0xae used by the "anything to deliver" test 0x141502e10, +0xb1 online, +0xb5 kind.

Donate and consign (online) use their own commands: 0x1413d87e0, 0x1413d8fb0, 0x1413d9240. The mission side is
`DSMTGTDeliveryStandardInstance` and `DSMTGTDeliverySpecifiedBaggageInstance`; not read here, see the missions topic.

What this gives us:
- Observe: detour 0x1413d51d0. Before the original, copy post index, mission keys and piece ids.
- Extend: 0x1411d7530 is the single "what does the player have" list. A detour active only while 0x1413d45a0 runs can add pieces held by
  other players. A piece in a slot of another carrier type may be refused by the matcher (section 13, open 3).
- The host must be able to run Deliver for a guest who is at another terminal. The context is built from a post index, so calling
  0x1413d45a0 with the guest's post looks possible (G).

## 8. Showing cargo on other players: clones

`CreateClone` (P) makes a DSBaggage in a separate array with e8 bit1 set, id copied from the source, kind, transform and durability
copied, and a real entity unless noEntity = 1 or manager +0x24250 is nonzero. Clones are not in the live list, the kd-tree or the limits,
and are not saved (L: the save walks the main array). The game uses them for cutscene and menu copies of the player's load.

That is the wanted "visible, but not real" piece for a remote player: keep the real record parked, and show a clone that follows the
puppet's back. The clone pool is limited and `CreateClone` only logs when it is empty and then reads index 0 of an empty list, so **check
mgr+0x24230 > 0 first**. Clone index is at bag+0xf4.

The richer alternative is a real carrier on the puppet: an entity with `DSBaggageCarrierComponent` registers its own carrier when
0x14123bad0 runs (type from its resource). A bandit body has one (type 2, slot BanditBackpack). Then a real piece is moved with
`Carrier::Add` and the game stacks it on the back itself. Prefer this if the puppet body has such a component; else use clones.

## 9. Parking a piece held by a remote player

Needed: the record stays alive with its id, has no entity, and cannot be reached by the local player. Options:
1. Move to a Warehouse (type 17) slot: `MoveHere(FindSlot(GetGlobalCarrier(mgr, 17), 60), bag, 1)`. Warehouse is virtual, so no entity. This is what the mod does (V).
   Slot 57 Reserved is the game's own parking: `0x1411c7570(mgr, bag)` moves a piece there in one call (P, 5 callers) and the player code
   0x141012b40 uses the slot too, so the game may take pieces out again. Slot 63 is for suppressed deletion. Slot 60 MissionTemporary has only two users (0x141a1e3ae, 0x141b3a238). (L)
2. Leave it loose, set bit27 and move it out of reach. Not advised: distance streaming and physics still act on it.
Warehouse contents are saved. A guest who saves while others hold cargo would find it in the warehouse. Un-park everything (put it at the
holder's feet) before a save, or keep guests from writing campaign saves at all.

## 10. Local systems that would fight the sync

| System | Lever |
|---|---|
| Lost cargo generator | update 0x141df10c0, called by job 0x141dee440. Skipping the call on guests stops both generation and respawns (+0x1408, stride 0x130). The game's own pause bit is +0x3f0 bit 1, but it is rewritten every update, so detour rather than poke |
| Lost cargo delivered/removed | 0x141df7a10 moves or deletes the piece and records the regeneration; 0x141dfa740(id*) = "is it a generated piece" |
| Bandits picking cargo up | search passes the query filter, so bit27 hides pieces from it (L). Decide on the host; enemies topic |
| Menu | the open cargo menu moves nearby loose pieces into a Ground carrier (type 15, L) and keeps a snapshot (CreateBackupBaggageCommand 0x1411ec7d0, slots 58, 59, 62). Do not touch a piece in those slots |
| Player backpack layout | pieces are repacked between stacks; compare carrier and slot type, not stacks |
| Area change | creation returns -1; pieces go through slots 57 and 66 |
| Damage, timefall, rust | runs locally; only the holder (or the host for loose pieces) reports durability |
| Online cargo of strangers | ec bit0 and handle >= 2: leave out of the shared table |

## 11. How the mod does it (native/mod/features/cargo.cpp)

- **Objects**, all owned by the host. kCargo, one per piece: field 0 = the whole state in one block (revision, place, holder, slot, carrier type and id, area, transform,
  condition), field 1 = kind, mission keys, the host's local id. kCargoHead: object 0 = how many pieces there are, the others = delivered pieces per order.
- **Identity**: the baggage id for pieces of the common save (V: equal in both games), else a made id of the player whose game made it. Local ids differ then; each
  game keeps its own map. The serial counter at the load says which ids are common.
- **Carriers** have names (`CarrierNames`, cargo_rules.hpp). The number stands for itself when it came with the save, for porters and the three global carriers, and on the host.
  A guest gives any other carrier a name of his own; the others find it by kind and place once and remember it. A piece keeps the name the table has for its carrier.
- **To the game** (before its update): each piece is brought to the table's state, at most 24 pieces and 4 creations a frame, not while a menu fills the screen, the area changes
  or a scene plays. A piece on somebody else is parked in Warehouse slot 60.
- **To the table** (after the update): 1/8 of the live list per frame is compared with what this game last agreed to. The host commits at once. A guest asks, and his change stands
  while the question is open; the host takes the first one it hears, the loser's piece is put where the table says. A piece that moves in a guest's game without
  his doing is put back.
- **A guest's equipment** (slots 10-20, 25, 26): the save he loads is the host's, so he keeps copies of it as pieces of his own. They go when he goes,
  wherever they lie by then, and no save holds them (written as a free record). When his place was given up, what he still wears is asked for again.
- **Porters**: a load that a guest's game made for its own porter is deleted, the host's is put there. A guest never reports a porter's load as gone.
- **Models**: no piece is created before its model is loaded (section 14).
- **Pieces on their way** (cargo_flight_rules.hpp): whose game moves a loose piece tells its way, kCargoFlight, one object per throw. It notes place, rotation, speed and spin every 28 ms and tells
  them every 50 ms or slower (`Pause`: pieces in flight times players who hear of them). Of a free flight few moments are told, more around a hit: those without which the curve through the
  speeds would be off by 1.5 cm or 3 degrees (`Tale`). Each time goes back to before the last one, for a lost packet; the first has the last swing of the arm. That is 2 to 2.5 kB/s for a piece
  and receiver. On a full line the bodies and the table go first (priority 0.5). The others take it out of slot 60 at the hand and put entity and physics body on that way in every frame, with its speeds
  (`Put`), at first as far behind as the thrower's body is drawn, then little by little as far as its news need to be in time (`Behind`): drawn 60 to 70 ms behind, it flew on past what it had hit before that
  was heard, and came back in a step of a metre. Between two moments the speeds give the curve. When news stay out, the piece's own physics go on, and it glides back (`Glide`). The
  table hears of the place once it lies still for 0.35 s. Leading the body by its speeds alone was tried: the piece hung on the thrower's double, out of whose hands it comes, and the
  entity followed its body only 2 to 4 frames after it came out of the slot, in one step of up to 2.7 m.
  Led pieces take no damage here (`ApplyDamage`): their mover tells the condition.
- **Whose move**: thrown or put down: his who had it. Pushed or sliding: the host's, or a guest's for 10 s after he touched it. Caught or picked up on its way: the catcher's.
- **Vehicles on the move**: the state of a load says who drives (`State::driver`), and the vehicle he drives here is the one (`VehicleOf`), however far it is by now.
- **While the line is down** a guest's game notes what changes in his hands or within 20 m (`Watch`). Back in the session he tells it, unless the table has moved the piece since. The same
  for what he picked up between his load and the first complete table.
- **Records on the host**: a piece that a guest's game made gets a record in slot 60 of the host's game at once, so a save made while he carries it holds it. Not his copies of the equipment.
- **Ammunition** is field 2 of a piece that has some. What a player shoots is told at most every 2 s. His own weapon is never written while he has it: the game writes
  its block from the live weapon all the time, and what was put in is gone at once (V).
- **Saving**: a parked piece is written as lying next to its carrier, so a save never swallows cargo.
- **Loading**: on the host his world counts, except for what others carry. A guest drops all bindings and follows the table.
- **Leaving**: what a player carried lies in a ring where he was last seen. A crashed player keeps it for the 5 minutes in which he may come back.
  The host also writes it down (`saves\belongings-<campaign>-<player>.st2`, by the player's name), and gives it back when he returns: from the ground if it still lies there, made anew if the save is older than the piece.
  After a load what an absent friend left is put away again, but only within 10 m of where the last save or his leaving laid it: what the host carried elsewhere stays there.
- **Delivery** runs in the game of the player at the terminal. The ids of Deliver make those pieces `gone(delivered)` everywhere, counted once per piece by the host.
- **8 players**: every rule is per PlayerId. Another player costs parked records, and they count towards the limits per category (+0x2434a).

## 12. Pitfalls

- A parked piece can still have its entity (V): what stands at the end of bag+0xf8 is no proof that it is in the world.

- Slot index in the id is reused with a new serial. Always resolve by full id each time; never cache `DSBaggage*` across frames.
- `Carrier::Add` fails silently if the piece is still in a slot, delete-pending or ec bit1.
- `Delete` on a coffin board does nothing, and on ec 0x40000 pieces moves them to the warehouse.
- 0x141230d00 and 0x1412310f0 are taken-out / put-in notifications (sound graph event, mission notify), not entity destroy and create.
- Vehicles are baggage too (case type 11). Leave their records to the vehicle topic and sync only what is in their slots. A floating carrier (case type 8) is an ordinary piece with slots of its own.
- `tools/re/ds2db.py types` prints wrong fields and handlers: the attribute count is a u16 at RTTI +0x0a with the table at +0x60 (stride
  0x38), message handlers are count +7, table +0x68.

## 13. Seen live, and what is still open

Seen live (V):
- **Ids**: after the join both games have the same serial counter and the same ids for all common pieces (2240 of 2240). Ids of vehicles, posts, terminals
  and porters (carrier type 2) were the same in both games too: 465 of 465 carriers of the types 2, 3, 9, 13 and 22, with the same GUIDs. They all stand in the list from the
  load on, wherever the players are; in about 8 minutes of play none was added.
- **Vehicles built during play** get their numbers in the order in which each game makes them. One truck was 258 in one game and 259 in the other; its load was in
  the right one in both, also after 25 m of driving between two equal trucks.
- **Parking**: a piece moved to Warehouse slot 60 is gone from the ground (no prompt, no marker) and stays there. Taken out with SlotRemove, SetTransform and SetArea it is
  back in the world and can be picked up.
- **Pick-up by hand** passes slot 9 (left hand) for about 0.3 s, then slot 1. A piece offloaded in the cargo menu stays in the player's slot until the
  menu closes; then it is loose.
- **Menus** (state bits of 0x14623e4c0): cargo menu = 4, 9, 30, 49; ring terminal (map) = 5, 9, 30, 49; cargo ring = 8; delivery terminal = 0, 83.
- **Porters** (carrier type 2, slots 2, 4) get a new load of two pieces each time they appear, made by each game for itself, and the old one is deleted. In a guest's
  game his own load fills the slots, and the host's pieces do not fit until it is deleted.
- **AnotherAreaBandit** (type 26) holds about 30 pieces of the save. They are in both games and are not shared: these are the "strays".
- **Damage**: `ExportBreakBaggage` on a carried piece breaks the contents (contents 0) and throws the piece to the ground. It did nothing to a loose piece that was far from the
  player who asked. With case and contents 0 the game deletes the record. State 4 was not seen in either case.
- **Delivery** at a terminal: the pieces stay in the player's slots until the scene after the results is over, then the game deletes the records. They were not seen on a
  shelf. Two lost orders with one piece each, and by a guest a standard order with four pieces (0000030300036ef3): taken at one terminal, carried on the back, handed in
  at another; delivered count 4 and equal tables afterwards. The terminal opens when X is held for about a second.
- **What a guest carries, in the host's save**: the host's game was started alone from an autosave made meanwhile. The two pieces lay at the guest's last place
  and could be picked up, none of his 14 copies of equipment was there.
- **What a guest left behind** is put away (not seen live yet): `kStowed`, cargo_owned.hpp, a holder that no player is, so every game parks it as what somebody else holds. Saves have it on the ground where he
  was; after a load the host puts the heap away again from the guest's file (`Tidy`). Pieces of an order and what is not in the file lie on the ground. `stow=0` under `[cargo]` in st2.ini: all of it does.
- **A guest who leaves**: his copies went at once, on the ground, in a locker and on him; the save's pieces he carried lay where he had stood.
- **The host's game restarted while a guest stays**: he keeps the same 14 pieces of equipment in the same slots.
- **A guest beside a porter** through a load of the host: the porters' pieces stayed in their slots in both games, and the guest reported nothing.
- **Picked up while it still settles**: news of a piece's place (from whoever put it down) can arrive between the pick-up and the next look at that piece, up to
  0.3 s later. Such news no longer puts the piece back on the ground (`JustTaken`); before that such a pick-up was undone without a word, seen twice, once on the host and once on a guest.
- **Lost cargo generator**: a guest can skip 0x141df10c0 for more than 11 minutes without errors or missing pieces.
- 0x14071fea0 (fast travel) did nothing in free play. 0x140752560 with mode 2 in steps of 40 m moves Sam over hundreds of metres.

Still open:
1. Bit27 as a pick-up lock, and whether it is saved. Not used by the mod.
2. Clones for the load on another player's back (section 8): pool size, and whether one follows smoothly.
3. A delivery of an order's pieces that several players carry: probe 0x1411d7530 with a piece that lies in the Warehouse.
4. State 4: which callers of SetState 0x14122e640 use it.

## 14. Corrections and additions (read again for native/mod/features/cargo.cpp; P unless marked)

- **Id width**: 15 bits index << 41 | 41 bits serial = 56 bits. `FindById` does not check the index against the array: check it before.
- **Mission key**: bits 52..60 number the pieces of one order, the order itself is `key & 0xE00FFFFFFFFFFFFF`. The whole key names one piece.
- **WorldTransform**: world = pos + x * f[0..2] + y * f[3..5] + z * f[6..8] (the rows are the axes). Same layout at entity+0xE8.
- Maxima are in the kind: case +0x68, contents +0x64, default amount +0x58 (all u32, the values in the piece are floats).
- `SlotRemove` 0x141191db0 and `MoveHere` 0x141193f30: the 4th argument of the first is 64 bit; the second takes loose pieces too, and always
  returns 1: compare bag+0x98 with the slot afterwards. Neither checks capacity (`CanMoveOne` does).
- `GetGlobalCarrier` 0x1411dd450 reads ptr[-1] when there is none of that type: search +0x24268/+0x24270 oneself.
- Warehouse (17) has the slots 0x39, 0x3a, 0x3c..0x44, BackupTrash (18) has 0x3b, TerminalShelf (16) 0x26..0x37. What lies in 0x3f is deleted
  by the update. Slot 0x3c: 0x141b3a200 moves a refused order piece of a structure into it, nothing else fills it.
- `Delete` 0x1411c6030 moves pieces that a running mission lists (mgr+0x24550) to BackupTrash slot 0x3b instead of deleting them.
- `SetArea` 0x14122fe80 `(bag, i16)` adds or drops the entity. The game's own move queue (0x1411d8a50, worked off by 0x1411ccb80) does Remove,
  then Add or SetTransform(notify 1) and SetArea: the same order the mod uses.
- **Saved record** (0x1d0 bytes, built by 0x141184650 `(out, bag)`, read by 0x141184b50): +0 transform, +0xd0 id, +0xe0 carrier id, +0xe8 mission
  key, +0xf8 second key, +0x110 carrier identifier, +0x114 carrier type code, +0x118 slot type code, +0x11c name code, +0x140 area, +0x142 slot
  order, +0x171 state, +0x184/+0x188/+0x18c case, contents, amount. Loose: +0xe0 and +0x110 (u64) and +0x118 (u32) all ones, +0x142 0, state 1.
- **Deliver** 0x1413d51d0 fills the list of delivered ids at context +0x20 (count) / +0x28 and queues the mission's success itself through
  0x1413efc00. Only 0x1413da9e0 calls it.
- Deliver does not move the pieces it lists; only pieces of an order of kind 1 (+0xb5) and animals are moved by it (post slots 0x1b, 0x21). The
  id list decides, not the slot: lost orders' pieces went straight from the player's slots to deleted (V).
- **Loading**: a loaded piece waits in mgr+0x121b0 with its saved carrier at bag+0xe0 (type, identifier +4, id +8, slot +0x10, order +0x12) and
  enters the live list when its carrier exists, or loose after 10 s (0x1411ca900). `IsAreaChanging` is true until that list is empty. An order's
  piece whose BuildingOnCatcher is missing goes to Warehouse slot 0x3c: the slot is not the mod's alone.
- `MoveHere` takes the piece out first: when the new slot refuses, it is loose, not back in the old one.
- After a load the serial counter goes back: ids made later repeat ids of the abandoned time line. An id from after the save must be forgotten.
- State 4 has no constant writer among the callers of SetState; its meaning stays L. Neither a broken nor a delivered piece was seen in it.
- 0x1412046a0 BreakBaggage `(u64 id, u8, u8 hasDir, float* dir)`: the vector is only read when hasDir is set.
- **Pending creates**: RequestCreate only reserves the id and appends 0xF0 bytes to mgr+0x12168 (count), +0x12170 (array): name +0x10, carrier +0x60 (a pointer), slot +0x68, online owner +0xe0 (counted
  when bit 31 is set), id +0xe8. 0x1411c8180 `(mgr, float dt)` works the list off, called by UpdatePre alone under the main lock. An unknown name makes it give
  the id back and drop the request. 0x1411dd4b0 says "busy" while the list is not empty, and saves and terminals wait for that.
  The mod holds a request back whose model is not loaded, up to 30 s. The carrier can go meanwhile, so it is looked up in the carrier lists (mgr+0x24278 and +0x24268,
  lock +0x36748) before the request goes on; without it the request is dropped. V with kind c2e27d5, which ended the host's game before: dropped after 30 s, the game
  went on. A kind whose model came after 5 s was made and shared.
- **Model**: 0x1411dcb00 `(mgr, list item)` gives the EntityResource, 0 while it is not loaded. The loader 0x1411ca900 asks and waits. 0x1411c8180 does not:
  it calls 0x141236ca0 and the spawn follows a null reference (c0000005 at 0x1426da00e, V). Leaving out the entity there would not do, the loop uses bag+0xf8 later.
  List item by name: 0x140b6f010 `(unused, u32 name)`, 0 for an unknown one.
- **A saved piece without a model** ends no load: the last stage (GameModule+0x4F8 = 6, 0x14070DF68) waits for `IsAreaChanging`, and that for the list mgr+0x121b0. LIVE: a loose piece of kind c2e27d5
  of order 0000010100000046 kept the preload of the title and the load of the session waiting for minutes, with nothing left to stream. The loader takes a piece with ec 0x80000 out by itself (0x1411cb7f9): with
  mgr+0x121c1 off, a load, it gives the record back and resets it. The mod sets that mark when only such pieces wait and nothing was loaded for 180 s (`LoadStuck`). That the save loads then is not seen yet.
  The next save is without the piece. So the host's save is copied out of the game's buffer first, into `saves\before-<its id>.st2` (`transfer::KeepLoaded`, a spot: `save from` loads it); without that copy nothing is given up.
  The launcher's `backups` do not cover it: they have neither the saves of the same run nor the mod's own files. The launcher shows the loss as the mod's last error.
  Why the model does not come is not known.
- **Free saved record**: the builder is called for free records too. Id and name code all ones: 0x141184b50 looks for no item, and 0x1411e1850 enters only records whose id is
  not all ones. What a free record holds is what 0x14122e360 (reset) leaves: state 0, area 0xffff.

## 15. How a piece moves

P unless marked.
- **Body**: entity +0xC0 = `PhysicsMover` (vtable 0x14311ee60, RTTI 0x1441d82c0, V on real pieces in both games); +0x61 = active. Its table: +0xB0 impulse 0x14018ff80, +0xC8 `SetVelocity` 0x1401901d0
  (wakes the body, Jolt's BodyInterface 0x1427be060), +0xD0 `GetVelocity` 0x1401902e0 `(mover, float4* out)`, +0xD8 `SetSpin` 0x1401903f0, +0xE0 `GetSpin` 0x140190500. The two for the spin look too much
  alike for a signature and are called through the table. Entity +0xC8 = collision component (bodies +0x58 count, +0x60 array, stride 0x140, body at +0xC0).
- **SetTransform** 0x141231fc0 with notify = 1 sends MsgDsBaggageEvent of type 0x48d0c36a; its handler 0x1411b3090 sets the entity's transform and sends MsgEntityTeleported: a jump, by design.
- **Throw**: `DSPlayerBaggagePunchState` (vtable 0x143263b38; can enter 0x14109c910, enter 0x14109ca10, update 0x14109d7e0 and 0x14109ddb0, release 0x14109e710). The piece in the hand is swung; attack
  (bit 0x2e of pad +0x7378) again after 0.4 s while the hand's trigger is no longer held (0x140e400b0 `(pad, -0x4a / -0x49)` < 0.95) sets bit 0x20 of +0x1d4, and the piece leaves the slot (0x141193040) with the speed of the swing. `Baggage_Throw_Speed_Modifier` (animation) and
  `DSPlayerBaggageThrowConfig` (0x140da21b0) shape it. `DSPlayerAirCatchBaggageState` catches one in the air.
- **Left alone by its thrower**: MsgDsBaggageEvent of type 0x697b90e5 (+0x70 entity + 0x20, +0x9c on or off, +0x18 centre) lets a piece ignore an entity for a while. 0x141231760 `(bag, on)` sends it when a piece
  leaves or enters a slot, except of the carrier types 7, 8, 9, 12, 16, 17, 18, 26. A piece that comes out of slot 60 has no such rest.
- **By pad (V)**: hold RT (right hand, slot 8; LT = left hand, slot 9), B swings the piece, let go of RT, B again within the swing: it leaves the slot 0.35 s later at 19 to 28 m/s and flies about 30 m.
  A piece that is put into slot 8 or 9 while the trigger is not held falls to the ground at once.
- **In a hand (V)** the piece has another mover at entity +0xC0; the `PhysicsMover` is there only some frames after it left the slot. Until then its speeds come from the difference of two places.
- **Collision instance** (vtable 0x143414330): +0x40 GetTransform 0x1424394f0, +0x48 SetTransform without speeds 0x14243bb50, +0x108 GetVelocity; with speeds 0x14243bf40 `(instance, transform, velocity4,
  spin4)`. In the component's array: flags +0x138 (4 = has an instance, 0x10 = its local matrix is the identity), instance +0xC0, the local 4x4 matrix at the start: body = local * entity.

## 16. Floating carriers, coffin board, strangers' cargo, mines

What the mod does here is switched off in 0.5.0 (constants at the top of cargo.cpp, docs/live-cargo.md); the facts about the game stand.

**Floating carrier ("cart")**, case type 8 of the list item. Its entity has a `DSHoveringCartComponent`: +0x48 entity, +0x3a0 baggage component (+0x50 the piece), +0xf6 / +0xf7 pose now / wanted
(1 opening, 2 folded, 3 folding, 4 open), +0x4d8 state (1 folded or carried, 2 stands open, 3 pulled by its handle +0x640, 4 hangs on another cart +0x650), +0x5e8 its mover.
- **Folded or open is bit 26 of the piece's +0xe8**, set by 0x1410ebbd0 `(bag, on)`. The component's updates 0x141215330 and 0x141215680 follow it: set while it lies loose, the cart unfolds. The other way does not work
  there: loose, the component sets the bit again within 2 s (LIVE). In a slot it clears it. So nobody has a folded cart on the ground for long, and the mod never folds one.
- **Mover** `DSCartMover` (vtable 0x14327d118), Update 0x14120d590 (slot 41, +0x148): +0x450 speed, +0x5d4 = 1 "stand where the entity is, without speed". A cart that a friend pulls is led like a thrown piece (section 15),
  with +0x5d4 in every frame; its way does not end while it is pulled.
- **Letting go**: 0x140d95360 `()` tells the player to let go of the cart he pulls. Two who took hold in the same moment: the lower player number keeps it.
- **Tied down** (LIVE): byte +0x3a of the cart's slot. The game sets it when the player ties the load with his strand ("Tie Down Cargo"); it alone draws the strand. It stays when pieces are added or taken and while the
  cart is pulled, and goes with the last piece.
- **By hand** (LIVE, pad): beside an unfolded cart hold X attaches it, A gets on, a jump to a far place takes it off the line (hold X beside or away from it did not), B kicks while riding (5 to 6 m each), hold Y opens the cargo screen, whose list has the cart's slot; LT and RT take what lies on it
  or the cart itself. Riding is the same as pulling to the game's lists.
- A cart in tow is one of the carriers of mgr +0x24298 / +0x242a0. For the table what lies on it lies on the piece: the carrier's name is the cart's own number.

**Order numbers.** Only creation (0x1411c841b) and the load write +0x28 and +0x30. A piece with one is in the list +0x80 / +0x88 or +0x90 / +0x98 of the manager as well (0x1400ba6a0 `(list, pointer)` appends), and has e8 bit 17.
0x14122f870 and 0x14122f790 take one away.

**Coffin board** (0x5e576a19). Every game makes one for its player (slot 22) and one for the store (slot 57 of the warehouse) by itself, 0x1411d18f2, and no more: it is his own as the backpack is, so it is not in the table.
Standing, it is a vehicle of kind 3. In slot 22 its entity hangs on Sam without a mover and is not drawn (LIVE), as the shoes and tools in his backpack are not: there is nothing to show to the others.
On the ground each board vehicle has a hidden piece that carries, kind 0x2a889790 (0x1411c6e90 makes it), and the manager pairs them: +0x24488 count, +0x24490 array of 0x28 (+0 piece, +8 vehicle, +0x10 the piece's id, +0x18 the
vehicle's handle). "Attach Coffin Board" (hold X) puts a carrier of type 4 on the line, mgr +0x24298 / +0x242a0 as with a cart. Its +0x58 is an entity that is neither the vehicle nor the hidden piece's body (LIVE), so the mod knows the
board by the place of that carrier. The vehicle has no driver then.

**Bodies** (e.g. 0x037f93b2 "Body Bag", case type 6) are ordinary pieces: picked up with Y, on the back, seen there by the others, put down and picked up by a friend (LIVE). The mod can hold them in the table (`kShareBodies`).

**Strangers' cargo** in the public lockers comes from the game's servers, for each player his own. It is left alone there. What a player takes out is a piece of the table only with `kShareLockers`.

**Mines.** `ConstructionDoMining` is called by the game's scripts alone, in every game. The machine's component makes the pieces (0x14134d5ba) by RequestCreate with 0x16 at +0x69 of the request, which nobody else says. A guest's
game leaves such requests out only with `kHostMines`: he gets what the host's mine made then.

**Handing a piece to somebody** was not found as an action of the game. The texts of the button prompts (`EDSUIActionLocalizedId`, 0x142e2fd90) have a `GiveBaggage` (121) beside `LeaveBaggages` and `SendBaggages`, but no code of the player or the
menus was found that asks for it: every 121 between 0x140c00000 and 0x141900000 was read, and they are other lists (input functions, graphics options, numbers of tables). Game data was not searched.
