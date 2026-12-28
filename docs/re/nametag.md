# A player's name above the body, with the game's own interface

DS2.exe build 23923251, image base 0x140000000. Read statically; what was seen in the running game says so.
PROVEN = read in code or data. LIKELY = conclusion from what was read. Untagged rows in a table are PROVEN.
Built as `native/mod/features/players_names.cpp` (section 13); the code was checked against the disassembly again while writing it.
Bindings: `tools/re/bindings/nametag.json`. Text rules for `String` and threads: also see `platform.md`.

## 1. Answer

Use the **HoloName HUD**. It is the label the game itself writes over an NPC: just the name, white, on a wide band of blue light, no box. Ours has the same parts with other measures (section 2.1).

| Question | Answer |
|---|---|
| Any text? | Yes. The HUD list holds a raw engine `String`, UTF-8. No localized text object is needed. PROVEN |
| Moving position? | Yes. A float4 world position that the owner rewrites every frame. PROVEN |
| Online data needed? | No. PROVEN |
| N players? | One HUD instance shows the **3 nearest** names. More names = more instances of the game's own logic. Section 6, LIKELY |
| Distance | Full to 20 m, fades out to nothing at 25 m. PROVEN (code, the values in the running game, pictures at 20, 24 and 28 m) |
| Through walls | Yes. The logic has no ray cast and no depth test of its own. PROVEN for the logic, probe the picture |
| Map | Not this system. The map can show a native "porter" icon per player, section 9. LIKELY |
| Compass | Not this system. Section 10 |

Work order: (1) one name in the global list, section 5. (2) private lists for all players, section 6. (3) map icon, section 9.

## 2. Objects and how to reach them

| What | Path |
|---|---|
| Controller (global) | `C = *(*(0x14a1ded00) + 0x168)`, vtable 0x1432f53e0, size 0x48. Test both pointers for null |
| Local player's view | `GameView = *(Player + 0xc8)` (read in two running games) |
| HUD | `HUD = *(GameView + 0x8f0)`; HUD+8 = Player |
| HUD logic instances | `HUD+0x358` int count, `HUD+0x360` pointer to an array of instance pointers |
| HoloName logic instance | the instance in that array whose vtable is 0x1432f5290 |

**Controller**

| Offset | Type | Meaning |
|---|---|---|
| +0x10 / +0x18 | int / u32* | visibility flag words, one per HUD part. Set by the game |
| +0x28 | SRWLOCK | guards the list |
| +0x30 | int | next id |
| +0x38 / +0x3c | int | count / capacity |
| +0x40 | Entry** | the list |

**Entry, 0x30 bytes**

| Offset | Type | Meaning |
|---|---|---|
| +0x00 | float4 | world position x, y, z, z. World axes, Z is up |
| +0x10 | String | the text. Never null: an empty String is `*(0x1441bdb58)` |
| +0x18 | u8 | 0 = always shown. 1 = `IsSubjectiveOnly`, first-person view only: LIVE, a prepper's hologram has it and shows its name while LB is held. Use 0 |
| +0x19 | u8 | bit 0 echo voice, bit 1 found by the Odradek. Leave 0 |
| +0x1c | int | id. The HUD recognises an entry by this number, not by its address |
| +0x20 | float | distance squared, **written by the HUD** |
| +0x24 | float | timer, written by the HUD |

**Logic instance** `DSUIHoloNameHUDLogic`, size 0x290

| Offset | Meaning |
|---|---|
| +0x08 | its resource |
| +0x18 | HUD |
| +0xc0 | controller **whose list is read**. One pointer per instance |
| +0xd0 | three label slots, 0x90 each |
| +0x280 | int intro sound, -1 = silent |

Label slot: +0x00 the label (an HUDElement), +0x08 the layer inside of it that fades with the distance; +0x10 int count and +0x18 array of HUDText; +0x68 id; +0x6c state (0 hidden, 1 intro, 2 idle, 3 outro); +0x70 position; +0x80 distance.

HUDElement (vtable 0x1431955a8): +0xd0 float4 position **relative to its parent +0xe0**, y down; +0xac opacity; +0x120 resource; +0x160 u8 = 1: place it anew. A new element
takes its position from the resource (+0x40) once, in 0x14078c060. PROVEN

The parts of a label (group 579, template 178741). Units: 1080 to the picture's height, so 1 unit = 0.67 pixels at 720 lines. PROVEN from the data:

| Part | Resource | Place, size | Look |
|---|---|---|---|
| label > fading layer | 34174 | (0, 0) | opacity = distance fade, written every frame |
| > branch A, first-person view | 9228 | y 0; text at y -11, size 11; picture 512x64 | the intro sets its opacity to 0 |
| > **branch B, the one that shows** | 11712 | **y +80** | |
| >> child 0: the glow band | 18560 | 640x64 | (0, .188, .578), opacity .125, **added** to the picture |
| >> child 1: a thin line | 20240 | 640x16 | the same colour, opacity .25, added; only flashes in the intro |
| >> child 2: the text | 32561, style 186214 | y -16, centred, not clipped | white, size 15, style `highlight_s` of typeface 18272: blue halo |

So the game writes a name across the neck or chest, 30 to 40 pixels below its point at every distance (pictures).
Band and line use one picture (4857, 1024x64): pure white, the shape is only in its alpha, soft at both ends and above and below. Drawn with normal
blending and a dark colour it is a soft dark band. The band is **added light**: before a bright sky or snow it can only make the ground brighter, so
white letters lose their contrast there. Text size = height of the capitals in units; a line of text is 1.83 times that high.

**What is written when.** PROVEN: size, place, colour, opacity, blend, and for a text its size and style name, are copied out of the resource **once**, when the
element is made. After that only the element counts, so other values in our own elements do not touch the resource.

| Animation | Writes into the elements |
|---|---|
| Intro 129582, 20 frames | branch B opacity, blinking, ends at .9; band size, ends at .75 x .5 = **480x32 for any name**; line size and opacity, ends at 0 |
| Idle 102371, every frame | band opacity, flickers .8 to .9 |
| Outro 170198, 15 frames | branch B opacity to 0 |
| Distance fade, every frame | opacity of the fading layer |

They all run inside 0x14078afa0. Drawing is 0x14078b5c0, called from 0x1406a83c0, which 0x1406b4650 calls. LIKELY that is a render job after the update in the
same frame; no picture ever showed the band 480 wide in the intro (five fade-ins, a picture every 0.15 s).
Values written right after the original function are then the ones drawn.

Element fields: +0xa0 float4 colour (+0xac opacity), +0xe8 count and +0xf0 array of children, +0x130 and +0x134 size, +0x15c u8 blend (0 normal, 1 added).
Vtable: +0x38 set size (float2*; a picture also keeps it in +0x230, so call it), +0x58 lay out anew, +0x60 scale from the player's text size setting.
Text fields: +0x188 String style name, +0x3b8 int size, +0x1e0 and +0x1e4 measured width and height. A style name the typeface does not have draws no text.

**The measured size and the large text setting.** PROVEN: 0x140788c50 (lay out) sets the layout's size (+0x2b0) to +0x3b8 **plus** the setting's extra and measures with that.
The draw (0x1407881ca) measures again with the plain size, keeps the factor in +0x3d8 (what vtable +0x60 returns) for drawing, then puts the style it found
back and, if the two differ, marks the layout old (+0x1d0 = 1). So +0x1e0 already contains the setting when +0x1d0 is 0 and +0x2b0 differs from +0x3b8, and only then.

### 2.1 Our look

Only in our own instances, known by the list they read. No resource, style, texture or font is written, and none had to be copied. The band **can** be
resized cleanly, so the game's own three parts stay:

- **Band:** normal blending, (0, .04, .13), opacity .65. Width = .95 x name + 34, at most 10.4 x line of text (381); height = 1.44 x line of text (53). The picture is only a soft
  line in its middle: at a height of 31 it is a thin dark stroke, at 53 a soft shadow just around the letters. Its middle lies .06 of a line below the middle of the capitals.
  Letters beyond the limit have only their black halo.
- **Line:** same width, 6 high, below the letters, the game's blue, opacity 1. What is left of the glow, and what makes the label look like the game's.
- **Letters:** size 20 (1.3 x 15), white, opacity 1, style `shadow` of the same typeface: black all around the letters. It is what makes the name readable: before a bright sky
  `dropshadow` and `dropshadow_em` are nearly as weak as the game's `highlight_s`, whatever the band. The font has one weight; there is no bolder one.
- **Place:** the lower edge of the letters lies on the world point at every distance.
- **Fade-in:** the game's (two blinks, then steady; it ends within 2 s). The first time a new text is drawn, the upper half of its letters is missing, also of letters
  that were on the screen before. So it is drawn for its first three frames at an opacity of .03 (at .004 or less it is not drawn, and the first visible time is still the first), and band and line grow in over
  the ten frames after that. LIVE
- A label that is built in another way than the table says keeps the game's look and only gets the old -80.

Measured in the running game, normal text size:

| Name | Text | Band |
|---|---|---|
| `Al` | 26 | 58x53 |
| `LongRoadSam` | 188 | 212x53 |
| `WanderingPorter_Mia19875` | 352 | 369x53 |
| 24 x `W` | 641 | 381x53 (limit; the outer letters are readable by their halo) |

Large text setting (the float at 0x14623e358 written as 4 and the byte at 0x14623dcff as 1 in a test game; without the byte the draw and vt+0x60 leave the setting out): letters and band are 1.2 times
as large (`StoneSam` 156x44, band 183x63), and back again. The game itself takes a new setting only for texts that come after it, so a name on the screen is laid out anew when the factor of vt+0x60 changes. LIVE
A shared parent has a night opacity of .7 in the data (`TODNightAlpha`): at night the letters are light grey instead of white, and still the clearest thing in the picture.

## 3. What the HUD does each frame (PROVEN)

`0x14168da50(rcx = logic, rdx = MsgHUDUpdate*)`, dt is the float at rdx+0x10. Called through the logic's vtable slot 10.

1. Sorts all entries of `logic+0xc0` by distance to the local player (0x14168d3d0, under the lock; the point comes from 0x14147d3d0).
   **The array is reordered in place**, so an index into it is never stable. Always search by id.
2. Takes the nearest 3 and projects them to the screen (0x141845b70).
3. Sets the opacity from the distance: 1 up to ShowMeter, 0 at HideMeter (0x14168e060). A new label plays an intro, a lost one an outro.
4. **Copies the text only when a slot starts its intro** (0x14168de40, state 1). Changing the String later changes nothing on screen.

ShowMeter and HideMeter are fields +0x180 and +0x184 of `DSUIGameDesignParameters`: `*(*(*(0x14623ebf8) + 0xd0) + 0x50)`. `+0xd0` is filled
on first use, so test it for null. Values in the running game: 20 and 25. They are shared with NPC names; raising them also makes NPC names show
further away.

All of this happens inside 0x14078afa0, on its thread: the HUD sends its update to three groups (0x14078ac50), groups 1 and 2 as jobs, group 0
directly, and vtable slot 3 of HoloName returns group 0. PROVEN

If the controller's visibility flags say hidden, the update is skipped and the names go away with the rest of the HUD. This works for free.

## 4. Text

- **UTF-8.** Decoder 0x1425f0fa0 / 0x1425f10a0. A bad byte stops the text, so check names before use. UTF-16 must be converted first. PROVEN
- **Markup is active.** `<` starts a tag and `&` starts an entity. Escape in this order: `&` to `&amp;`, `<` to `&lt;`, `>` to `&gt;`.
  Without this a player can style or break the label. Remove control characters; CR and LF start a new line. PROVEN
- **Letters depend on the game language.** No font has emoji. PROVEN from the font files:

| Game language | Font | Can draw |
|---|---|---|
| most languages | SST | Latin, Greek, Cyrillic. No Japanese, Chinese, Korean, Arabic |
| Japanese (16) | SSTJpPro | kana, 6356 kanji, Cyrillic |
| Korean (9) | Seol Sans | all Hangul |
| 21 / 8 | M XiangHe SC / TC | 6774 / 2878 Chinese characters |
| 20 | SST Arabic | Arabic |

What appears for a missing letter was not read (probe 6). Safe rule: cut a name to about 24 characters on a code point border, and use
"Player 2" when nothing drawable is left.

**String functions.** A `String` is one `char*`. Its header is at -0x10: u32 reference count, u32 hash (0xffffffff = not computed), i32 length at -8.

| Address | Registers | Use |
|---|---|---|
| 0x1400a4100 | rcx = String*, rdx = const char*, r8d = int length | make text from a buffer. `*rcx` may be null or empty |
| 0x1400a3940 | rcx = String* to, rdx = String* from | copy, thread-safe count. `*rcx` must be a **valid String, never null** |
| 0x1400a38a0 | rcx = String* | release |

## 5. Add, move, rename, remove

### 5.1 Where to run

**Pre-hook of 0x14078afa0**, the HUD update: `rcx = HUD*`, `xmm1 = float dt`, nothing else. The only call site, 0x1406a8393, sets
exactly these (rcx from GameView+0x8f0). There the HUD pointer is given and valid, no logic is running yet, and all label work comes
later in the same call. PROVEN. The hook must pass xmm1 on unchanged.

It is called once per GameView (0x1406a8300 walks an array of them), so compare HUD+8 with the local Player. That loop is called from
0x1406b36c0 (slot 27 of vtable 0x143182a50), which updates one manager after the other, so there is one HUD thread, LIKELY the mod's tick thread
(probe 1 shows both numbers). The mod does not rely on it: names and positions go through a buffer with a lock, and the HUD is touched
only in this hook.

### 5.2 Add

The game does it inline at 0x141ce25ea..0x141ce26da; there is no function to call.

1. Take 0x30 zeroed bytes, 16-byte aligned. Write the text with `0x1400a4100(entry + 0x10, text, length)`. It accepts the null pointer that
   is there. On a String that is in use it makes a copy first, so nobody else's text changes (0x1400a3ca0). Do **not** use the copy function 0x1400a3940 on the zeroed field: it releases the old value first and would crash.
2. Write the position **before** the entry goes in the list.
3. `AcquireSRWLockExclusive(C + 0x28)`.
4. `entry->id = C->nextId; C->nextId++`.
5. If `count + 1 > capacity`, grow: `0x1400ba2b0(rcx = C + 0x38, edx = int new capacity)`. The call site sets only these two.
6. `items[count] = entry; count++`. Release the lock.

Memory: take the 0x30 bytes from a fixed pool of the mod. The HUD never frees an entry. PROVEN

### 5.3 Move

Write the float4 at +0 each frame, from the hook. The game writes it without the lock too. The game's own
labels hang on one bone (LIKELY the head) with 0.25 to 0.35 m. In our own instances the fading layer is raised so that the lower edge of the letters lies on the point (section 2.1).
The point is the head joint (index 32, at the base of the skull) plus 0.23 m, or 0.02 m above the end of the hat or load (`players::Top`, which already has a margin for a load). The remote body already has its pose from the detour on `SkinnedModel::Animate`;
if the head joint is not at hand, use the body's position plus 1.7 m for it. World positions are doubles in the engine; convert to float.

### 5.4 Rename

Take the old entry out and put a **new** entry in with a new id. The old label plays its outro and the new one its intro. Do not change the
String of a listed entry.

### 5.5 Remove

Under the lock: find the entry **by id**, shift the rest down, count--. Do not reuse its memory or release its String for a second or more.
Reason: the HUD keeps entry pointers after it has released the lock. PROVEN
Remove only from the hook of 5.1, also from the global list: when an entry goes between the choice of the nearest three and the start of its
intro, 0x14168de40 does not find the id and reads through a null pointer. The game crashes. PROVEN

`0x141ce4b50(rcx = Entry** holder)` is the game's remove. It takes the entry out of the **global** list, releases the String and **frees the
memory with the engine's free**, so never give it an entry from the mod's pool.

### 5.6 Hide

To hide one name (player in another area, loading, dead), remove the entry. There is no "hidden" flag in it.

## 6. More than 3 names

The limit is the three slots built into the logic. The list itself has no limit. In the global list NPC names also compete for the slots.

**Design (LIKELY, each step read, the whole not tried):** for N remote players make `ceil(N / 3)` more instances of the game's own HoloName logic,
each reading a private list of up to 3 entries.

1. Find the game's instance: vtable 0x1432f5290 in HUD+0x360. Take its resource, `instance+8`. If there is none, wait for the next frame.
2. `0x14078a360(rcx = HUD*, rdx = resource*)` returns the new instance in rax. It builds, initialises, appends to HUD+0x360 and registers it.
   The init (slot 2, 0x1417a4650, then slot 7, 0x14168d740) makes three label elements of its own for every instance (0x14078dc00) below the
   shared parent, and sets +0xc0 to the global controller. PROVEN
   The only call site, 0x14078ff05, sets rcx and rdx. It then calls vtable slot 4 of the instance, which for HoloName is an empty function: skip it.
3. Set `instance+0xc0` to a private block: 0x48 zeroed bytes of mod memory with a fixed array at +0x40 and its capacity at +0x3c. Through
   +0xc0 only +0x28, +0x38 and +0x40 are read by the logic. Zero is a valid SRWLOCK.
4. Set `instance+0x280 = -1` so that no intro sound plays.
5. Add entries as in 5.2, with the lock, id and list of the private block. Give each player a fixed instance, so labels do not swap.

The game does step 2 at run time itself (`HUDCustomLogicComponent`, 0x14078fbd0 and 0x14078fed0), so an instance added in play is a normal
case. PROVEN

- If the new instance is not what was expected, use the global list for everybody: the nearest three of all names are shown.
- Hiding by the controller's flags works for every instance: vtable slot 6 always returns the global controller. PROVEN. Which game states set
  those flags was not read (probe 8).
- **Hiding by scripts needs care.** PROVEN: every instance has its own hide counts (+0x20 hidden, +0x24 without fade, +0x40 and +0x70 in
  its condition listeners), and at the end of the HUD update (0x14078b4f7) every instance shows or hides `+0x10`, which is the **same element for
  all HoloName instances**. An instance made while the HUD is hidden, or missed by one hide call, would fight with the game's every frame. So the
  mod copies the effective counts, +0x28 (visible) and +0x2c (fade) from the game's instance to ours before every update.
- **Each own instance needs its own resource pointer in +8.** PROVEN: the script node at 0x14081208f raises +0x20 of every instance and notes
  each one's `+8`; its end (0x140812210) lowers, for each note, only the **first** instance with that `+8`. With a shared pointer the game's
  instance would go to -3 with three of ours and could not be hidden again. The mod writes the address of a copy (the resource has 0xe0 bytes) into
  +8 after the init. The init has already put the original into +0xb8, which the label code uses.
- All instances share one parent element, and starting one sets its opacity to 0. Expect one short fade-in of all names, NPC names too.
  Create all instances at once, when the session starts, not one per join. LIKELY
- Two labels at the same place on the screen overlap. The game does not push them apart.
- Normally do not remove instances: with an empty list they draw nothing. If needed: `0x14078a5e0(rcx = HUD*, rdx = instance)` only
  unregisters. The caller (0x14078fd70..0x14078fec7) then finds it in HUD+0x360, calls vtable slot 1 with `rcx = instance, edx = 1`, shifts
  the array and lowers the count.

## 7. Loads and lifetime

- The HUD belongs to GameView. Its destructor (0x140789f20) deletes **all** logic instances, ours too. It is rebuilt by 0x140780d80.
- Never keep an instance pointer without a check. Each frame in the hook: if the HUD pointer changed, or our instance is no longer in
  HUD+0x360, forget all instances and make them again. Do not free them; the game did. The new HUD can get the old address, so also check
  that `instance+0xc0` still points to our block.
- The private blocks and entries are mod memory and stay. Their ids can stay too: a new instance knows none and plays the intro again.
- The global controller is not part of the HUD. An entry left in the global list outlives a load, so remove it when the session ends or the world
  unloads. LIKELY
- On mod unload: point every `+0xc0` back to the global controller, or remove the instances, before the memory goes away.

## 8. Candidates that were rejected

| System | Why not |
|---|---|
| `DSUIHoloName3DHUDLogic` (other porters' names on structures) | Draws on 3D screens of structures; with a user id the name comes from the online service |
| `DSUIMarkerHUDLogic` (scanner and marker labels) | Titles are built from game data by marker type (section 9). No free text in the marker |
| `DSUserMarker` (the player's own map markers) | Text is only "A".."E" and a number. **They are written into the player's save.** Never use them |
| `DSTextDisplayComponent` (what NPCs carry) | Same label, but fed by a localized text object, and it needs a component on the entity |
| Signboards, floating combat text | Seen by name only, not read |

## 9. Map

HUD markers, map and compass share `DSMarkerManager` (`*(0x14623e638)`). HoloName is not part of it. A name can still get on the map in two hooks,
without making a marker.

**The icon.** 0x1417c6060(rcx = widget) collects all icons again, for the HUD and for the map. The only call site, 0x1417c5f8b, sets rcx.
In a **post-hook**, when `*(u32*)(widget + 0x10)` has **bit 7** set (map menu), call for each player:

`bool 0x1417cd3e0(rcx = widget, dx = u16 icon type, r8 = float4* world position, r9 = marker* or 0, [rsp+0x20] = u64 0,
[rsp+0x28] = u64 id, [rsp+0x30] = u8 0, [rsp+0x38] = u8 priority, [rsp+0x40] = u16 0)`

- All nine arguments are set at the call sites. Model: 0x1417c744e, which also passes **r9 = 0**. The code tests r9
  for null on every path read. PROVEN
- Icon type **0xf9 = PorterIcon**. It has a picture and its own text in the archive (56/54439, 56/47636). The game uses it on the map for some
  human NPCs (0x1417c8f5d), there with a marker in r9. PROVEN. No call was found that passes 0xf9 with r9 = 0, as we do. The filter
  (0x141730ae0), the height offset (0x1417cdce0) and the title function were read and are safe with it. A button press is open (probe 9).
- Do not use 0x112 PhantomIcon: it has no picture in the archive (56/29876), so the map drops it.
- Priority 0 obeys the map's filters and zoom; the filter mask of 0xf9 is 9 (modes 0 and 3; mode 3 is the custom filter, LIKELY). Priority 9 or more skips both tests;
  the game itself passes 9 and 10. In a map mode with bit 18 of widget+0x10 only icons with exactly 10 can be chosen with the cursor.
  Skipping the test does not keep the size: 0xf9 has a size curve that ends at 0 when the map is zoomed out. The last argument ("as type") = 1 takes the size of the
  player's own icon, which has no curve. Section 14.
- The function refuses nearly all icon types (returns 0) while bit 15 or 16 of `*(0x14623e4c0) + 0x168` is set. PROVEN
- Without the test for bit 7 the same icon also appears in the world, up to 30 m away, over the name.
- This runs in a **HUD job**, not on the thread of section 5.1: MarkerHUD is in update group 1. Read positions from a locked copy.

**The name on the map card.** All titles come from one function, called at 0x1416b2258 (map), 0x1416cb93c (compass plate) and 0x1417ee2e9 (HUD):

`0x1416cba90(rcx = info*, rdx = String* title, r8 = String* second line, r9 = void** , [rsp+0x20] = void** , [rsp+0x28] = u8 1)`

- `info+4` = u16 icon type, `info+8` = u64 id, `info+0x10` = marker or 0, `info+0x58` = String, the icon's own text.
- The caller at 0x1416b2258 sets all six; all three Strings are valid when it is called.
- Type 0xf9 has no case of its own: the function clears both Strings and then copies `info+0x58` to the title. PROVEN
- **Post-hook:** if type is 0xf9 and the id is one of ours, copy a ready String with the player's name to the title
  with `0x1400a3940(rdx of the call, our String*)`. Keep rdx from before the call. Escape the name as in section 4.
  Its three callers are different systems, so expect more than one thread.
- The id given to 0x1417cd3e0 arrives here: it is stored in the icon item (+8) and copied to the list for the map cursor
  (`*(widget+8)`: +0x438 count, +0x440 array, 0x60 each) by 0x1417cb810. PROVEN
- Choose ids the game cannot have, for example 0x5354320000000000 + slot. What the map does when the player **presses** a button on an icon with a
  null marker: section 14.

So the map shows an icon, and the name when the cursor is on it, like every other map icon. LIKELY

## 10. Compass

The compass plate (`DSUICompassHUDLogic`, 0x14165e2e0) asks the marker manager for real markers near one point, LIKELY where the player
looks (0x140c09570 with type 0 = all), and refuses several types. It cannot read the map icons of section 9. A player on the compass would need a real
`DSMarker` in the manager. That is possible in principle, but not advised for a first version:

- Each marker type has exactly **one** contiguous range. Adding a second group of a type the game uses overwrites the game's count and start.
- Types 2 and 0xc have no creator that I found, but all per-type tables of the map, compass and HUD would have to accept them. The map skips 2.
- The query returns 25 markers at most, and the compass takes one of them.

Layout, if someone tries: manager +0x10 SRWLOCK, +0x20 `DSMarker*[3744]`, +0x7520 int total, +0x7524 + type*4 count, +0x759c + type*4 first index,
+0x763c + type byte "hidden". Marker: +0x10 float4 position, +0x20 u64 id, +0x28 u8 type, +0x2a i16 zone (-1 = any), +0x2c u32 flags,
+0x30 bit 0 in use.
The title would pass through the same function as in section 9.

## 11. Pitfalls

- The text is copied at the intro only. An entry added with an empty String stays empty until it is added again.
- Do not take `count` or `items` without the lock. NPC components add and remove entries from their own update.
- Names of players further than 25 m away are not drawn. That is the game's rule, not a fault.
- Private entries are only as fresh as the position copy. Use the smoothed body position, not the raw network position, or the name shakes.
- Do not call 0x141ce4b50 for private lists: it works on the global list only.
- Several functions here are split in the program file. `gh.py dec` says "No function" for the later parts; disassemble them.

## 12. Live probes, in this order

One game is enough up to 9 (`st2-testenv run explore`, then `python tools/ask.py "<command>" ...`). `names state` shows everything between a
wanted name and the screen: labels, all HoloName instances with their three slots, the hidden words of the controller, threads.

1. **Hook and thread.** `names state`: `hud_calls` grows; `hud_thread` equals `this_thread`; one instance with `"game":true`.
2. **One name in the game's list.** `names mode game`, `names ring 1 4 Test`. The NPC style label 4 m from Sam, slot state 2. Nothing: read
   `hidden` (bits 0, 1 and 4 matter) and the slots.
3. **Own instances.** `names mode private` with the ring still on. Three instances with `"game":false`, the name is there again, no sound.
4. **Many names.** `names ring 9 4`: nine labels, no crash, NPC names still there. Then `names ring 20 6`: seven own instances.
5. **Distance.** `names ring 3 23`: half faded. `names ring 3 28`: none.
6. **Text.** `names ring 1 4 A<b>&B`, then Cyrillic and Japanese. Note what a missing letter looks like.
Seen on 2026-12-25: 7 with a real friend (standing, walking, crouched, on a bike, with a full load, bare head and headpiece, 3 to 20 m; gone at 28 m). Not with a hat.
7. **On a body.** `names ring 0`, `players echo tomorrow`: "Echo" above the head, moving with it, at 3 m and at 20 m, standing and crouched, with a hat and with a high load. With `names mode game` it is lower: the game's own instance keeps its layout. `players echo off`: it goes with an outro.
8. **Load and hiding.** With `names ring 5 4`: load a save, enter and leave a room, title and back; `instances_made` grows by three per new
   HUD and nothing is left over. All instances always have the same `hides` and `visible`, and `hides` of the game's is never negative. Cutscene, pause menu, map, photo mode, first-person aim, vehicle: names go and come back.
9. **Map.** Moved: section 14.
10. **Session.** Two games: the names of both. Then three and more.
11. **Walls.** Stand behind a rock at 10 m. If names through walls are not wanted, the mod must do its own ray cast and remove the entry.
12. **Look (section 2.1).** Done: sky, pale rock and night; 3, 10 and 18 m; short, usual and long names; seven at once; 1280x720 and 1920x1080. `names look ...` changes the values
    until the game ends (factors on those of section 2.1), `names look reset` brings them back. `shared_style` in `names state` must still be "highlight_s 15".
13. **Height.** `names ring 0`, `players echo tomorrow` at 3, 10 and 18 m, bare head, hat, high load: the letters stand just above, no wide gap, not on the head.
    `names look up <units>` moves them. In pictures of several players, a name across a headpiece can belong to somebody standing **behind** that player.
14. **The game's own names.** Done with an entry written into the game's list by hand: the label is the same before our first instance, beside ours, and after them (style highlight_s 15, band 480x32).
    A real one, "The Architect" at prepper 214 (-201, 1126, 242) in area 200, with LB held: the wide band of the game above him, our small label above the friend beside him.
    `names mode game`, `names ring 1 4 Test` shows our text in the game's look, for comparison.

## 13. As built

- Feature `names`, order 12. Setting: `[names] on=1`. The map is a feature of its own (section 14).
- The game thread writes the wanted names and places (`players::Bodies()`, section 5.3). The pre-hook of 0x14078afa0 makes the lists equal to that.
  Until the first name is wanted it changes nothing in the HUD; from then on it only keeps our instances' hide counts like the game's.
- Instances: enough for `max_players - 1` names at once, more when more are wanted. A name keeps its block until it goes.
- No instance pointer is kept: every frame the instances are read from HUD+0x360 and known by the list they read. A block whose
  instance is missing gets a new one, and an instance that is there is never doubled.
- Look: before the HUD update the letters' size and style, so that a new name is measured right; after it, every frame, sizes, places, colours and
  opacities, because the animations have just written theirs. Defaults are constants (`struct Look`); `names look ...` changes them until the game ends. No setting.
- An entry's memory is used again after 2 s; the blocks are never freed.
- Names nobody has written for 1 s go (the feature was stopped after faults).
- A fault in the hook takes all names out of the lists and stops the feature.
- **How he is and what he is doing** (feature `friends`, `players_status*`): behind the name, as the game writes "Custom Marker  g1 - B": "Taylor - Private Room". One thing at a time, only when he is busy or
  something is wrong, and in the game's own words where it has them. A menu must be open for 0.6 s before it is told; who falls unconscious or dies is told at once.
  The styles of the label's typeface are all 15 units, and `shadow` has no coloured ones, so a second, smaller line or a coloured word is not to be had from the game.
- The thin line under the name is his health when he has three quarters or less: red and that much shorter from its right end. When he is well but has a third of his stamina or less, it is blue and as short as that. The element's own offset (+0xD0) moves the shorter line so that its left end stays where it was (LIVE).
- Another text goes into the label that is there (0x140787e80), or every new word would let the name fade out and in.
- Who is not to be seen (private room, scene, loading, Seam, hot spring) has his name where he was seen last, 1.9 m above the ground; several at one door stand above each other.
- Text: 24 letters; a full-width one (kana, Chinese, Hangul, full-width forms) counts as two. Bad UTF-8, control marks, private-use symbols (LIKELY the game's button pictures) and emoji are left out; "Player 2" when
  nothing is left.

## 14. The map as built

Feature `map`, order 13 (`map.cpp`, rules without the game in `map_rules.hpp`, `tests/map_tests.cpp`). Every other player is an icon with his name; his own markers A to E and
routes are on everybody's map, the markers in the HUD, too. PROVEN here means read in the code of build 23923251; "seen" means seen in a running game on 2026-12-26.

**The game's own markers.** `M = *(0x14623e638)`; `*(M+0x7620)` = 100 objects of 0x70 bytes, 5 groups of 20 points. One point is a marker, more are a route. +0x10 float4 place, +0x20 u64 id,
+0x28 u8 type 3, +0x2a i16 area (-1 = the present one), +0x2c bit 0 on the map, bit 1 in the HUD, +0x30 bit 0 in use, +0x41 waits for its height (no icon meanwhile),
+0x60 group, +0x61 index, +0x62 number (0 = a bend of a route, no icon). These 100 are what the save holds. The mod only reads them: a foreign marker in there would be
saved, would take one of the five, and would go on arrival. A foreign marker object behind an icon is as bad: Remove and Edit on the map work by group number on the player's own table.

**Icons without a marker.** The post-hook of 0x1417c6060 adds players as 0xf9 (priority 9, as type 1) and pins as 0x110 (priority 0, so they obey filter and zoom like one's own).
- Every press on them was read or tried: with a null marker the map only offers to set the player's **own** marker or route there. In Chart Course a player's icon cannot be chosen.
- The game chooses the picture of 0x110 with the lookup 0x140c05ba0(M, 3, id) and shows none when it fails. Group and number are part of our ids, so a small piece of machine code
  in front of the lookup hands ours to a constant stand-in. **It must not be a C++ function:** 7 of the 17 callers use r11 after the call, because the game's compiler knew that the lookup leaves it alone.
- Picture = group * 11 + number; number 0 is the letter alone. The stand-in has index 1, or the size of the player's own group would decide.
- No icons in the modes (`*(u8*)(mapData+0x20)`) 0, 2, 10, 16, 24, 25, 32, and in 7 and 9 only with bit 5 of `*(u32*)(mapData+0x30)`. Players also not with bit 10 of widget+0x10.
  Pins not while the game hides the player's own: `*(u32*)(*(0x14623e4c0)+0x168) & 0x100020`, UI mode bit 0x16 (HUD: 0x2c as well), `*(u8*)(M+0x763c+3) & 1`.
- The map shows the area `*(i16*)(*(mapData+0x448)+0x20)`, or the present one without a region. Only what is in that area is added.
- The map takes 256 icons at most, sorted: 0x110, then the own player, then priority 10, 9, the rest. So at most 64 foreign pins; single markers first, then points of routes, the players take turns.
  In the HUD 20: single markers, then the nearest points.

**The scanner and the compass.** Three places of the game ask the marker behind an icon, and an icon of ours has none.
- *After a scan* the player's own markers stay in the HUD until a timer has run out. `D = *(HUD icon widget)`: u32 +0x108 is 1 and float +0x114 runs down. The range function 0x1417cddd0 lets an icon in
  meanwhile when its marker is of type 3; bit 4 of widget+0x10 lets everything in, and only the scan itself sets it. The mod sets that bit while it adds its pins, and only then. The size
  0x1417cc0b0(widget, slot) asks the marker again: for the time of the call an icon of ours has one, of type 3.
- *What is in the middle of the screen*: 0x1417e0a80(hud, tick) works with u16 hud+0x3AD28 (kind of icon), +0x3AD20 (its marker) and float4 +0x3AD30, chosen before among the icons at hud+0x1B0. The words
  "Remove Marker" and the routes come from there. A friend's pin in the middle is replaced by the player's own marker next to it, or by nothing.
- *Compass and "Jump to Marker"*: 0x14164b770(compass, float dt) walks the icons of the widget at +0x2450, leaves out those without a marker, and looks each marker up again in the manager's list
  (pointers at M+0x20 + first*8, first = i32 M+0x75A8, count = i32 M+0x7530, the 100 of type 3). While it runs our icons have a marker of their own, kept for good, and it stands in that list
  on places that are free. Afterwards both are as before. The table itself (`*(M+0x7620)`), which is what the save holds and what an arrival clears, is never written.
- *The words of the plate* above the compass come from 0x140c06a00(marker, String* out); for a marker of ours the mod gives the words of the game's own marker with name and letter: "Custom Marker  g1 - B".

Seen on 2026-12-27 in two games: after a scan a friend's marker 700 m away fades in the same moment as the player's own at 2.6 km (after 19 to 20 s), near ones stay as the player's own do; dpad right goes through
both players' markers, a friend's offers "Place Marker", one's own "Remove Marker"; the tables of both games stayed as they were.

**Routes.** 0x1418806d0(component, float dt) draws the player's own into slots from 0 on and hides the rest of 96. After it each foreign route goes into one free slot with
0x141881240(component, slot, {count, capacity, {float4 from, to, look}*}). Straight pieces between all points. Hiding and showing a slot again (0x14159ed70, 0x14159ed10) has no fade: seen steady.

**Whose markers.** Object type `kPins` = 7, one per player, a field per group, sent when it changed. A guest's game is given the host's markers with the host's world. They are remembered
after each world that comes in, and a group is published only when it has a point that did not come that way. A route of the host's that he went on with
is his as long as a point of his own is in it. So what the host moves or takes away is gone for everybody
but in the guest's own copy: that one stays on the guest's own map until he removes it. A guest's own markers are lost when the host's world is loaded anew, as before.

**Places.** By presence, and exactly where a body stands. In a private room, dead, or loading the last place stays. Each player sends it himself (`last_area`, `last_pos`: `presence_rules.hpp`), so
who joins meanwhile sees it, too. While he loads, or stands in the old world until the host's is fetched once more, it stays 60 s at most. A player in the title menu, in another world,
or whose line is down has none, and his markers are not shown.
Seen on 2026-12-27: with the host in the private room (his own place is then 206 m below ground) a guest who joined had him on the map in front of the safehouse. With the guest on the other map each
kept the other's place and markers with their area; of the other map's nothing was in the HUD, and it was back when both were on one map again. The game itself clears the markers of whoever travels, on each arrival.

Settings `[map] players=1 pins=1 pins_hud=1 compass=1 lines=1` (`[names] map` is still read for the first). Commands: `map state`, `map players|pins|pins_hud|compass|lines on|off`, `map far <metres>`,
`map fake <A..E> <points> [metres] [players]`, `map fake off`: icons without another player. Bindings `map`, `map_pins`, `map_scan`, `map_compass`, `map_lines`: a missing address takes out its part only;
the compass needs `map_scan`, or the scanner would take a friend's marker there for one's own.
