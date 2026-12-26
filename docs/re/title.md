# The title menu, a guest's and a host's (DS2.exe build 23923251)

How the title itself works, what stands behind it and how a save is started from it: save-flow.md, section 6. This page is about the menu's page and its entries.
Code: `native/mod/title.cpp`, the texts in `native/mod/title_rules.hpp`.

## 1. The two objects

| What | Virtual table | Every frame |
|---|---|---|
| `DSUITitleMenuFunction` (0x160 bytes): takes the presses, shows and hides | 0x1432C6028 | [20] `Update` 0x1414DD7E0(this, dt), called from 0x1414FF47F |
| `DSUITitleMenuDataSource`: the values the page is bound to | 0x1432C5480 | [5] `Update` 0x1414DAAE0(this), called from 0x142328840 |

Fields of the first: +0xC8 the page's root, +0xD0 the panel that asks for a difficulty, **+0xF8 the list with the main entries** (seen in a run), +0x100 the difficulties, +0x110 the
list of a dialog.

### Values

The data source has a map at +0x20 and its root entry at +0x28. Keys are the crc32c of a name. An entry: +0x20 value, +0x30 kind (1 bool, 4 text), +0x38 the engine's String.

| VA | What |
|---|---|
| 0x14232B3D0(map, parent, u32* key, int index) | finds the entry or makes it |
| 0x14068C850(map, entry, bool*) | sets a bool, and tells what is bound to it if it is another |
| 0x141489DE0(map, entry, String*) | the same for a text |

| Key | Value |
|---|---|
| 0x7339FA72 | is there a save: Continue and Load Game show while it is true |
| 0x3774B9F7, 0x06F2B2AF, 0x43F7DF2A | texts of Continue, New Game, Load Game |
| 0x37CB07F9, 0x33647238, 0x72AF794D | Options, Recap, Update Overview |
| 0x7FB43A28, 0x61F52199, 0x6D2F45A5 | Quit Game, Connect to PlayStation, Sign in |

`Update` writes the bool every frame and the texts when the language changes. So a value of ours is written right after it, and the page never sees the other one.

### Entries

A tag has its children at +0x28 (count at +0x20), its resource at +0x58 and "visible" at +0xC0; 0x142304500(tag, bool) shows or hides it. Tags have no names in DS2.
The GUID of the resource (+0x10 of it) tells which one it is:

| Place in the list | Entry | GUID begins with |
|---|---|---|
| 0 | Continue | 25a5de14306b |
| 1 | **New Game** | fcc41db1700c |
| 2 | Load Game | 4a85ab02e995 |
| 3 | Recap | 6420ab2decd3 |
| 4 | **Options** | f66dd8a7e0cc |
| 5 | Update Overview | 90c4da7693e5 |
| 7 | Connect to PlayStation | 1325e3839c77 |
| 9 | **Quit Game** | 2bae57ef715c |

### Presses

Handlers of the page's script: `OnContinueGame` 0x1414DDD60, `OnNewGame` 0x1414DE120, `OnSelectLoadSlot` 0x1414DE300, `OnExitGame` 0x1414DE860. While the last save is not loaded yet,
the first two only call 0x141878110(this): the sound for "not possible now".

## 2. A guest's menu

- The entry of New Game says what is going on; its text is ours, everything else about it the game's. Continue and Load Game go away with the bool, the rest except Options and
  Quit by hiding the tag. If those three are not in the list (another version of the game), nothing is hidden.
- The three handlers do nothing but the game's own "not possible". Only when the line offers to join again does a press do something.
- All of it is one group of bindings (`menu`). If one is not found, the menu stays the game's and a guest joins from it as well.
- Whoever is a guest is one until his game ends. So nothing has to be put back.

## 3. Back to the menu

`ReturnToTitle` 0x14070A100(1, 1, 0) works from the running world and with the Ring Terminal open: the loading picture comes at once, the menu 5 to 8 s later. System > Return to Title Menu
gets there by 0x14149FD90(ui), `ui = **(void***)0x14623EBF8`, which fades out first; without a menu open that call does nothing, like `UIQueueLoad` beside it.
The game then asks for a load:

| | type | slot | reason / sub reason |
|---|---|---|---|
| there is a save: it goes behind the menu | 0x7F | -1 | 2 / 4 (PreloadAtTitle) |
| there is none: an empty start | 0x7F | -2 | 5 / 0 |

Both must pass on a guest, where any other load means "the host's world again".

## 4. What the host picks

| Choice | What the game does | When the guests get the world |
|---|---|---|
| Continue, or Load of the save behind the menu | no load is asked for: the menu lets go of it | about 1 s after the press |
| Load of another save | type, slot and reason 1 / 0 | as soon as he stands in it |
| New Game | difficulty, birthday, then a blank start (0x7F, -2, 5 / 0) and the opening scenes, all of them `cutscene` | at the first moment he can walk: the game takes a snapshot 0.5 s later |

All three were done in runs with a guest waiting. `testenv/scenarios/menu.json` goes through the ways back.

## 5. The host's menu when a session is ahead

When a file of the mod's is ahead of the game's newest save (save-flow.md, section 8), the texts and presses of the first four entries move by one:

| Place | Says | Starts |
|---|---|---|
| Continue | Continue the session | the mod's file, by the way of `UIQueueLoad` |
| New Game | Continue | 0x1414DDD60 |
| Load Game | New Game | 0x1414DE120 |
| Recap | Load Game | 0x1414DE300 |

The recap (0x1414DE610) is not there meanwhile. The moved texts are the game's own, in the player's language: they are read from the data before ours are written. Nothing about the tags changes, so
the page, its order and its sounds stay the game's. Without any save of the game's only the first entry is ours, and the bool 0x7339FA72 is set so that it shows.
Until the mod has looked at its files (well under a second after the menu is there, at most 10 s) Continue answers "not possible now": it might lead hours back.
