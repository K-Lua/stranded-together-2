# The porter suit: how it looks, and how Tomorrow's follows it

Addresses are those of 1.10.89.0. LIVE = seen in the running game, PROVEN = read in code or data.

## 1. Where the player chooses

Every delivery terminal: Fabrication and Management, **Customize Look**, first page (Body, Suit). There is no choice of ours, in the launcher or anywhere else. LIVE
The private room was not looked at. The mod reads what Sam wears, not the menu, so a change made anywhere counts.
The page has 14 suits. "Normal" alone opens a row of 25 colours (Main Color); the first of them put on is the one worn. The picture beside the list is a second Sam, he shows what the cursor is on.
Sam himself changes when the page is left with a confirmed choice. LIVE

## 2. What the game keeps

`DSPlayerModelControlComponent` (Sam +0x5720; `EntityFindComponent` finds it) puts it on him:

| At | What |
|---|---|
| +0x2E08 u8 / +0x2E09 | pattern wanted / put on (`EDSPlayerCamouflageType`, 0 none) |
| +0x2E10 | the variation component of the pattern |
| +0x2E18 | -> {i32 count, .., +8 data}: 16 bytes per pattern, {u8 number, +8 ArtPartsVariationResource*} |
| +0x2E20 float / +0x2E24 | colour wanted / put on; looked at only while there is no pattern |
| +0x2E28 | the variation component of a metal (30, 31) |

They come from the player's state object, `[Sam + 0x56D0]`: +0x16CAC pattern, +0x16CB0 colour, each with what was put on right behind it (+0x16CAD, +0x16CB4); 0x140EA8F10 copies them each time
they change. `SetCamouflageType` 0x140D94ED0 `(u8)` sends MsgDsNotify 0xD4B134E, which writes +0x16CAC. PROVEN

The menu page works on one block of 0x3C bytes, `[0x14623EA38]` (0x14436C170). PROVEN in code, the marked ones LIVE:

| At | What |
|---|---|
| +0, +1, +2, +3 | number of what is worn of the item categories 10 (mask, LIVE), 9 (cap, LIVE), 7 (glasses), 11; 0 nothing |
| +0x04 .. +0x23, +0x2C .. +0x37 | colours; those from +0x2C also go to DSPlayerSystem +0x2263F8 |
| +0x24, +0x25 | how the cap and the mask are worn |
| +0x26 u8, +0x28 float | pattern and colour (LIVE) |
| +0x38 | goes to the control component +0x2E30, meaning unknown |
| +0x39, +0x3A, +0x3B | the open page's own: +0x3A is set while the block is in use, +0x3B is the tab: 0 body, 1 waist, 2 chest, 3 head, 4 face (LIVE). While 3 or 4 is open +1 or +0 is what the cursor is on |

`0x140EA6830(state)` fills it from what Sam has on, `0x140EA6B40(state)` puts it onto him, headgear and all. The page (`DSUICostumeCustomizeMenuController`) does the first when it opens (0x141490C40) and
the second when it closes (0x141490EE0); while it is open the block is what the cursor is on. 0x1411EC7D0 and 0x1411ECEC0 use the same two to set a look aside and give it back.

## 3. How it is drawn

The suits of Sam, Tomorrow and the porters have the same shader. PROVEN from data, LIVE on Tomorrow. Its variables:

| Variable | Id | Values |
|---|---|---|
| colour | 211533159 (0x0C9BBD67) | 1..23 as float |
| pattern on | 1425922776 | 0 / 1 |
| size of the pattern | 559227340 | Sam 1.0 to 2.4 by part; "Rescue" 2.5 times, "Day of the Dead" 1.25 times that |

- A pattern is the texture set at the node `Textureset_camouflage`. The mask that says where it goes (`TextureSet_Camouflage_mask`) is painted for each body; Tomorrow's came with her.
- A variable of one entity: `0x14033BD40(entity+0xD8, &id, float*, count, &part)`, part 0 = all. It makes the component of the variables and links it to the parts. `0x140347D30`, which it
  calls, reads that link for a named part: called by itself on a new body it faults at 0x140347D78. LIVE
- A texture set of one entity: `0x140349AB0(0, entity+0xD8, &names, &node, set)`, undone by `0x140349950(0, entity+0xD8, &names, &node)`.
- The game itself does both through an `ArtPartsVariationResource`: +0x40 texture sets ({+0x20 node, +0x28 set, +0x30 names of parts}), +0x50 variables ({+0x24 id, +0x30 value, +0x40 names}).
- Tomorrow's parts with that shader: 6D95B8DD, 369142ED, 069C0378, 2D88FC99, 73207A14, the hood down 506236FC and up 353A946A. Boots, straps, pouches and gloves have none, as with Sam.
- Memory: the 14 patterns belong to the resource of Sam's control component, so every game has them loaded before the mod asks. The host wearing one, then all 14 in turn, then none: 13356 to 13375 MB of
  its own and 4359 to 4365 MB on the graphics card, no more than it moves by itself. Nothing is loaded for the mod. LIVE

## 4. Every suit, and what Tomorrow gets

`players_suit_rules.hpp` holds the numbers, `players_suit.cpp` the game's own changes. "Same" = the game's own colour or pattern on the same shader.

| In the menu | Pattern | Tomorrow |
|---|---|---|
| Normal, in one of 23 colours | 0, colour 1 original, 2 Wolf Gray, 3 Olive Drab, 4 Stealth Black, 5 Mars Red, 6 Desert Pink, 7 Emergency Yellow, 8 Snow White, 9 Cool Blue, 10 Grass Green, 11 Express Purple, 12 Coyote Brown, 13 Sandy Tan, 14 Bridges Orange, 15 Navy Blue, 16 Blood Red, 17 Volcano Orange, 18 Bright Yellow, 19 Ghost Green, 20 Signal Green, 21 Lightning Blue, 22 Rainbow Purple, 23 Rose Pink | same |
| Normal, Chiral Gold | 0, colour 30 | **near**: Emergency Yellow, not metal |
| Normal, Omnireflector | 0, colour 31 | **near**: Snow White, not metal |
| Black Camo, Desert Yellow, Snow, AI Camo, Squares, Woodland, Desert Red, Desert Green | 1, 2, 3, 4, 5, 6, 7, 8 | same |
| Junji Ito, Link (PlayStation) | 11, 12 | same |
| Rescue, Day of the Dead (not in every game's list) | 10, 14 | same picture; Sam's is drawn 2.5 and 1.25 times as often on the same cloth |
| Pizza Chef's Suit | 9 | **near**: Snow White with a Mars Red hood; without the red front and the writing |
| ROG | 13 | **near**: Wolf Gray, without the fine lines |

The four near ones are whole textures painted for the cut of Sam's suit: on hers they would lie anywhere.
The porter and Sam's body on others get the game's own `ArtPartsVariationResource`, so theirs is always the same as in the game. Other characters have clothes of their own and stay as they are.

## 5. What the mod does with it

Feature `suit` reads pattern and colour of the own Sam at the end of every update, tells them as field 1 of `kLook` and puts them on the bodies, his own one (`players::OwnSuit`) and those of the others.
It is done per entity: two Tomorrows wear different colours at the same time. LIVE, by day and at night; in the rain the hood comes up and has the suit's colour.

| When | What happens |
|---|---|
| Chosen in the menu, as host or as guest | on the own body and in the other games when the menu is left. Only that player changes. LIVE |
| While choosing | the figure beside the list shows the player's own character in it (section 6). LIVE |
| Somebody joins or comes back | sees everybody's suit as it is now. LIVE |
| A guest who never chose anything | wears what the host's save has: he loads that save. LIVE |
| The host loads, or a guest leaves and joins again | the guest gets back what he chose himself. LIVE |

A choice is what changed in the block between the opening and the closing of the page, part by part (`suit::Kept`): who only took another cap keeps the host's suit.
What was taken off and put on again in the same visit counts too, although the block is the same afterwards. What a load sets is never one. It is kept in
`look-<account>.st2` in the instance folder, <account> being the same mark of the Steam account as in `saves`, and put back half a second after the game has put on what the save says, by the game's own two
functions above. It is put back for guests only; the host's save has the host's own look. A cap or mask he chose is no longer taken for the host's (`players::ChosenHead`), so it is seen on another character.

Pipe commands: `suit state`, `suit test <pattern> <colour>|off` for the test body (`players echo tomorrow`).

## 6. The figure in the menus

A second Sam (`DSPlayerAKukanEntity`) stands in a place of his own, [0x14623EA00] +0x38 is a weak pointer to him (the entity is 0x20 before it). He sleeps while no menu shows him, and has his own
control component, so everything the mod does with the real Sam works with him: his parts are switched off and the player's character hangs on him in his pose (feature `menu_body`, `Body::Wear(sam, true)`).
Caps, masks, pod and bags are his own pieces and sit on her, because his hidden body gets her proportions. LIVE

- A menu stops the world. Only what has bit 40 of the entity's flags goes on (0x140131760 sets it, with all children). Without it she stood there with her arms spread and in the suit of the last time. LIVE
- That Sam had no boots in the pictures of a Tomorrow player, and has them in everybody else's (LIVE): most likely the mod's doing, which hides the boots of the real Sam because she has her own, and he takes
  over what the real one wears. She has hers in the menu too now. LIVE
- The second Sam wears what the real one wears, and the mod takes the host's cap and mask off a guest's other character. While the tab for head or face is open the cap or mask in the block is what the cursor is
  on, so it is shown even if it is the host's. LIVE
- Her head is not Sam's: caps, masks and glasses sit 12 mm further forward and 25 mm higher on her (`bodies-gear.md`, 6). LIVE with all 10 caps, 12 glasses and 3 masks of the list; the Chiral Rodent Hat
  stays rather high.
