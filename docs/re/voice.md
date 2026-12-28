# Voices and the sounds of a player in Death Stranding 2

Marks: **P** = proven (code read), **V** = seen in the running game, **D** = read in the game's data, **G** = guess. Addresses are of DS2.exe at image base 0x140000000.
Bindings: `tools/re/bindings/voice.json`. Code: `native/mod/features/players_voice.cpp`, the rules without a game in `players_voice_rules.hpp`.

## 1. From a situation to a sound (P)

Everything out of Sam's mouth is a sentence, breath, groans and tunes too. It never comes as a sound of its own.

| Step | Where |
|---|---|
| ask for a line | export `PlayVoice` -> 0x140D958C0 (name or hash, ...). Local player entity +0x5730 = voice manager |
| the manager | +0x30 `DSSituationSentenceGroupResource` (group 31126), +0x38 `DSSentenceSituationPriorityResource`, +0x200 its lock; queue 0x140DB4F10 |
| talk | `MsgDSStartTalk` -> `DSTalkComponent` (0x1403510D0); one sentence at once: vt+0x68 = 0x140351BE0 (component, sentence, 0), but the player's other components may forbid it (`MsgCanExpressTalk`), and in the open world they do (V) |
| a line begins | **0x140388380** (talk, u8* out): makes the sound, starts it, then decides on the subtitle. For every speaker of the game |
| a line ends | 0x140387F40 (talk), played to its end or cut |

- Hash of a situation: CRC32-C, start 0, not inverted, `& 0x7FFFFFFF`.
- Group +0x20 `{i32 count, i32 room, ptr}` of `DSSentenceSituationResource` (+0x20 the same of `DSPlayerSentenceResource`, whose +0x20 is the `SentenceResource`; +0x30 the hash).
- Priority resource +0x30 `{count, room, ptr}` of `DSSentenceSituationPriorityInfoResource`: +0x20 hash, +0x31 MusicKind (0 none, 1 whistle, 2 harmonica).
- Talk: +0x48 Guid of the speaker, +0x68 flags (bit 0: no subtitle; bit 31 is free, the mod marks its own bit 0 with it), +0xC8 -> `{SentenceResource*, sound wrapper*, ...}`, +0xD8 wrapper.
  Wrapper vt+0x58 (this, u8 out[2], f32 dt) -> {was started, still runs}.
- `DSTalkComponent`: +0x40 its representation, whose +0x48 is the speaker's Guid; +0x48 the entity.
- `SentenceResource`: +0x10 Guid, +0x30 ShowSubtitles, +0x33 IsShout, +0x34 IsGrowl, +0x35 IsBreath, +0x38 sound, +0x48 text, +0x50 `VoiceResource` (+0x10 Guid).

**A line's time runs only while its sound loads or plays.** Stopping the Wwise event would leave whoever waits for the line waiting. So a muted line plays, at volume 0.

## 2. Whose voice (D)

Sam's `VoiceResource` is archive group 74411/0, in memory Guid{0xE346704DE77D4370, 0xE9C7516360D4A994} (the archive tool prints it as e77d4370-704d-e346-94a9-d4606351c7e9). In his group are about 1900 sentences: 657 with words, 483 breath, tunes. Two more
voices speak from it: 74323/0 (74 lines without words) and 76657/0 (12 lines). They are not Sam and stay as they are.
Whistled tunes and those of the harmonica are sentences with Sam's voice as well; only MusicKind of their situation tells them apart.

## 3. Wwise (P)

The game object's id is the address of the `SoundInstance`. Speech is posted with one external source (the file in the listener's language), everything else with none.

| What | Where |
|---|---|
| every sound from a description | 0x142696990 (sound system, 0, SoundResource*, how) |
| PostEvent | 0x142868030; one caller 0x1426C1FD0 |
| level of an instance | the game's update 0x1426C1D40 writes it anew: SetGameObjectOutputBusVolume 0x14286DC80 and SetGameObjectAuxSendValues 0x14286DB80 |
| instance | +0x08 references, +0x20 place (3 f64), vt+0x38 plays, +0x48 loads, +0x90 start, +0x138 (0x32) stop with a fade |

Because the game writes the level again and again, setting it once is not enough: both setters are hooked for the instances that must be silent, and the level is set to 0 before the first post.
That alone is not silence: the sends written into the sounds themselves go on, about 25 dB below the voice (V). The rest is done in the callback of the levels.

**The callback of the levels** (flag 0x10 of a post; made by 0x142877D50, once per audio frame for every way of the voice to the ear, straight or as an echo) is given the mixer's own numbers:
info +0x18 the matrix (rows of 8 floats, one per channel going in; none when the sound has several places), +0x20 / +0x24 the channels in and out, +0x28 -> the way's +4, +0x30 -> its +0xC. The mixer
(0x142908B70) fades from `[+0] * [+8]`, the last frame, to `[+4] * [+0xC]`, this one, and both are written anew before each callback. So a factor on `[+4]` there is exact, for the straight way and
the echoes, and the next callback shows in `[+0]` what was really mixed (`mixed` in `voice posts`).

**Every preset of a sound has an event of its own, and the event's number is also the name of its source** (`ExternalSourceCookie`, D). Speech has 0x5DAAD607 for most lines; 44 kinds of
breath, shouts and tunes have others, between 11 dB quieter and 4 dB louder.

**Sam has one voice in the whole game.** All these events are in one bank (archive group 1604, version 150) and end in the bus 0xB2D84013, whose greatest number of voices is 1 and which stops the oldest (D). Four friends who
spoke at once were one voice, the last (V), and a friend's breath would have cut the player's own. So friends speak with 0x1AC17E30 of the same bank: its bus 0x70129E50 lies beside Sam's under 0xB1B8A708 and
has no limit, it takes any file, has no effect on it, and fades as Sam's do (dB at 1, 3, 8, 15, 30, 50 m: -0.2 -0.7 -1.9 -3.0 -4.7 -7.6; Sam -0.2 -0.7 -1.9 -4.0 -5.5 -8.0; D). It is up to 4 dB quieter from behind. The
difference in loudness to Sam's own event is made up for in the callback above, from the table in `players_voice_rules.hpp`.

## 4. The sounds of moving (P)

`SoundComponentRep` plays all sounds of an entity at **0x1401EF500** (rep, SoundResource*, u8 how, helper*, u8): how 0 once, 1 begin, 2 end. Rep +0x20 = component, +0x48 of that = entity.
The player's `DSCustomSoundComponent` gets `MsgAnimationSoundEvent` (0x141CDC690: +0x10 index, +0x14 how, +0x18 the sound, +0x20 the helper): cloth, straps, hands, landing. Two kinds of index never
arrive there: voice (`MsgDSVoiceTriggerEvent`) and the impacts of feet and hands (0x140E07DF0), which are made from the materials (0x1403BEA60).

The number of an event becomes a sound in a hash map that every game has with its Sam (0x1421F222F): `MorphemeAnimationManager` (component of the entity) +0xB8 its listener for events, +0x38 resource, +0x80 `MorphemeEventMappingsResource`, +0x40
`{entries, i32, i32 room}`; entry 0x90: +8 SoundResource*, +0x70 number, +0x80 not 0 = in use. `FindObjectByUUID` does not know these sounds (V).

## 5. What the mod does

What others hear of a friend is off by default (`friends` under `[voice]` in `st2.ini`); what was seen working and what is open is in [../live-voice.md](../live-voice.md).

| | the player's own game | everybody else's, with `friends` on |
|---|---|---|
| plays Sam | nothing changed | his lines from the group above at his head, his moving sounds at his middle |
| plays somebody with `no_sam_voice` (`characters.hpp`) | Sam's lines silent, those of the group without subtitle; other lines of his (story) keep theirs. Harmonica, steps, gear, weapons sound | nothing of the mouth; harmonica and moving sounds |
| a scene, a private room | Sam's voice sounds: Sam is seen there | nothing |

- Told are ids, not sounds: event 170 `{sentence, session ms}` (no sentence: he stopped in the middle), event 171 `{sound, session ms, how}`. Every game plays its own copy, in its own language.
- They are played when his body arrives at that moment, and not at all when more than 1 s late. One mouth: a new line ends the one before.
- Only lines of Sam's own group are told. What he says otherwise belongs to the story, and each game plays that itself.
- Friends' lines have no subtitle.

## 6. The command

`voice state` | `off|on` (off = as before 0.5.0) | `trace on|off` | `posts [n]` what Wwise was given, for whom, how loud and how long | `lines` what anybody began to say and what became of it | `ids breath|spoken|harmonica [n]` lines for a player without a game to say | `say <hash>`, `say breath|spoken|whistle|harmonica <n>` asks as
the game does; whether he speaks, and what, stays the game's choice.
Tests: `tests/live/voice_alone.py` (one game and players without one), `tests/live/voice.py` (two games).
