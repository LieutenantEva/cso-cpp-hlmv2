# Client configs (extracted from client.dll)

Some things the game shows and plays with a view model are not in the model or in any game data file: the x64 `client.dll`
sets them up in weapon code. The viewer reads them from one json per model, `<model file stem>.client.json`: fire sounds,
shells and smoke (`events`), what happens when a sequence starts (`effects`), texture scrolling and tint
(`bodypartEffects`) and second models drawn over the view model (`viewModelParts`). A part animates as an entity of its own:
its mdl events play (sounds, muzzle flashes, `#I` effect events at its own attachments).

The viewer looks for `<model file stem>.client.json` in this order (first found wins, no other fallback):

1. next to the model (your own or edited configs win; not for a model opened from the game archives);
2. `data\csomv\clients\` in the viewer's folder (the release ships this folder; it is `bin\data\csomv\clients`
   in the repository).

To get this data from a `client.dll` yourself (after a game update, or for another weapon), see
[docs/client-dll-extraction.md](../../../../docs/client-dll-extraction.md).

The viewer reads these files and never writes them. On the CSO **View Model Parts** tab you can switch the parts'
states, sequence, skin, body, start frame and frame rate, and add or remove parts; the CSO **Textures** tab changes the
bodypart scroll speeds. These are live tweaks: edit the json to keep a change, then use **File > Reload Model**.

## Bodypart UV scroll

The client keeps a scroll speed for each of the first 15 bodyparts of the view model (`ISharedDataMgr`, hw.dll
`SharedDataMgr` table at `+9072`, 16 bytes per bodypart: `+0` body, `+4` render amount, `+8`/`+12` u/v speed).
Weapon code sets it with vfunc `+2088` (`+2096` from KR build 11016; `SetBodyPartUVScroll(bodypart, u, v)`, hw.dll `sub_180B670B0`). Before
each bodypart is drawn, the renderer (`sub_1814EEF60`, called by StudioRenderFinal `sub_1814F3510`) calls
engine_studio_api `SetUVScroll(0, 0)`, then for the view model `SetUVScroll(u, v)` with that bodypart's speeds
(vfunc `+2096`). hw.dll then gives every mesh of the bodypart the texture offset `frac(realtime) * speed / 255`,
except chrome meshes (texture flag 2). So 255 scrolls one texture width per second, and a speed that is not a
multiple of 255 jumps back once a second, in game too.

Parts models are drawn with the view entity, so their bodyparts get the same speeds.

Every call in `client.dll` (a scan of all code for this vfunc found these 11 calls in 8 functions; `tools/scan_client_dll.py` repeats it):

| View model | Weapon classes | Function (how it is called) | Bodypart, u, v | What scrolls |
| --- | --- | --- | --- | --- |
| `v_halogun.mdl` | CHaloGun | `sub_1809418B0` (deploy, vfunc `+1152`) | 2, 255, 0 | `$20_halogun_blue.bmp` |
| `v_halogunex.mdl` | CHaloGunEX | `sub_180955300` (deploy) | 2, 255, 0 | `$20halogunex_ef_v.bmp` |
| `v_asusas12.mdl` | CASUSAS12 | `sub_1807D82C0` (deploy) | 1, 765, 0 and 2, 765, 0 | `$0b_asusas12_effect_blue_v.bmp` (purple in skin 1), `$20_asusas12_v.bmp` of the shoot mesh |
| `v_winggun.mdl` | CWingGun | `sub_180DE6190` (deploy) | 2, 55, 0 and 3, 255, 0 | `$20_winggun_gold.bmp`, the laser textures |
| `v_winggunex.mdl` | CWingGunEx | `sub_180DEC270` (deploy) | 2, 255, 0 and 3, 255, 0 | `$0b_winggunex_gold.bmp`, the laser textures |
| `v_swordbombard.mdl`, `v_swordbombard17th.mdl` | CKnifeHelperSwordBombard, ...17th | `sub_180A27190` (knife helper vfunc `+144`) | 3, 0, 255 | `$0b_swordbombard_vfx.bmp` |
| `v_y21s4janusa..d.mdl` | CY21S4JanusA..D | `sub_180E215F0` (deploy) | 2, 255, 0 | Janus D: `$0b_y21s4janus_eyed.bmp`; A has only 2 bodyparts, so nothing scrolls |
| `v_lockongun.mdl`, `v_y21s2lockongunma..md.mdl` | CLockOnGun, CY21S2LockOnGunMA..MD | `sub_1812BC820` (from deploy `sub_180C21410`) | 2, 255, 0 | `$0b_lockongun_lcd.bmp`, `$0b_y21s2lockongunma_eye.bmp` |

No call ever sets a speed back to 0, and no game data file has scroll speeds: weapons without a call here do not
scroll. The per-entity records (`+2496`/`+2504`, used by the satellite MG and the server's message 55) hold a
render amount and a fade for other entities, not a scroll.

## View model parts: where the game keeps a part

| Path | Used by | Fields |
| --- | --- | --- |
| `ISharedDataMgr::ViewModelParts` slots 0 and 1, edited through `std::function` lambdas (manager vtable `+2104`) | alteration ammogun, sfboomerang | record `+0` model index, `+4` sequence, `+8` body, `+12` skin, `+16` start frame, `+20` frame rate, `+24` start time |
| the view entity's own parts fields | leapstrikegun, linkattacksg, roboarm | `+932` model index, `+4080` sequence, `+4084` skin, `+4088` body, `+4092` frame, `+4096` frame rate, `+4100` start time |

The renderer copies a slot record into the entity fields (lambda `sub_1814F5A90`). It swaps the view entity's
skin (`+800`, a short) and body (`+852`) for the part's, and draws the part model with the same origin and angles.

The part's bones are set up with `StudioMergeBones` (renderer vtable `+88`, `sub_1814F2CC0`), not with an attachment:
after the main model, `StudioSaveBones` (`+80`, `sub_1814F3B30`) keeps its bone names and transforms. Each part bone
whose name matches one of them (`_stricmp`) copies that transform; the other bones are animated from the part's own
sequence and concatenated with their parent. Every parts model's root bone is named after a bone of its main view
model, so the part follows the weapon. The viewer does the same.

## Every parts model the client knows

| Weapon (class, id) | Main view model | Parts model | Config |
| --- | --- | --- | --- |
| alterationammogun (577) | `v_alterationammogun.mdl` | slot 0 `v_alterationammogun_parts01.mdl`, slot 1 `..._parts02.mdl` | `v_alterationammogun.client.json` |
| alterationammogunex (746) | not in the archives | slot 0 `v_alterationammogunex_parts01.mdl`, slot 1 `..._parts02.mdl` (not in the archives) | none |
| CKnifeHelperSFBoomerang, CKnifeHelperSFBoomerang4 | `v_sfboomerang.mdl` | `v_sfboomerang_parts.mdl` | `v_sfboomerang.client.json` |
| CKnifeHelperSFBoomerang1/2/3 | not in the archives | `v_sfboomerang1_parts.mdl` (not in the archives) | none |
| CKnifeHelperSFBoomerang6 | `v_sfboomerang6.mdl` | `v_sfboomerang6_parts.mdl` | `v_sfboomerang6.client.json` |
| CLeapStrikeGun (547) | `v_leapstrikegun.mdl` | `v_leapstrikegun_parts.mdl` | `v_leapstrikegun.client.json` |
| CLeapStrikeGunEX (609) | `v_leapstrikegunex.mdl` | `v_leapstrikegunex_parts.mdl` | `v_leapstrikegunex.client.json` |
| CLinkAttackSG | `v_linkattacksg.mdl` | `v_linkattacksg_parts.mdl` | `v_linkattacksg.client.json` |
| CRoboArm1/2 (743, 744) | `v_roboarm.mdl` | `v_roboarm_parts.mdl` (743 stays in idle) | `v_roboarm.client.json` |
| CRoboArm3 (745) | `v_roboarm3.mdl` | `v_roboarm3_parts.mdl` | `v_roboarm3.client.json` |

"Not in the archives" means the client precaches the name, but no `.nar`/`.pak` of the sample install has the file.

## Layout

```json
{
  "metadata": { "version": 1, "type": "client", "note": "where the data was read" },
  "models": {
    "models/v_balrog9.mdl": {
      "note": "...",
      "gameId": [4017, 4110],
      "variables": { },
      "events": [ ],
      "effects": [ ],
      "bodypartEffects": [ ],
      "viewModelParts": [ ]
    },
    "models/v_balrog9b.mdl": { "basePath": "models/v_balrog9.mdl", "gameId": [4029] }
  }
}
```

The engine (`engines/`, type `"hw"`) and server (`servers/`, type `"mp"`) files have the same frame. `metadata.version`
and `type` are required: a file of another version, or of another type than its folder's, is not used (a warning in the
log). Every other key is optional unless it says required. `note` is free text everywhere.

* `models`: the settings per **model path** (`/` as separator). An entry with `basePath` is a **variant**: a model name
  drawn with the base model (see `engines/README.md`). It uses the base's settings; a key it sets replaces the base's
  whole key.
* The three files are **combined per model path**: lists are put together (client entries first, then server, duplicates
  kept), and the sets (`gameId`, `weaponSkinTableIndex`, `precacheOnly`) without duplicates.

Keys of a model:

* `gameId`: a list, the weapon ids that use the model (`InGameID` in `Item.csv`). The Weapon State tab's **In-game** lists them,
  with those of the game's `weapons/*.json`; the first one is the default. `when` tests the picked one as `gameId`.
* `weaponClass`, `weaponSkinTableIndex`, `precacheOnly` (samples the class precaches but no handler plays): information,
  the viewer does not use them.
* `variables`, `events`, `effects`, `bodypartEffects`, `viewModelParts`: below.

## Variables and `when`

`variables`: the inputs the weapon's code branches on, by name, e.g. `bparam1` / `bparam2` (`event_args_t` +64 / +68: the
usp silencer), `mode` (which fire event the game sends), `hit` (what a melee attack hits).

```json
"hit": {
  "note": "...",
  "values": [
    { "value": 0, "name": "miss", "isDefault": true },
    { "value": 1, "name": "hit" },
    { "value": [0, 2], "name": "random" }
  ],
  "setBySequences": [ { "sequence": "knife_stab*", "value": 1 } ]
}
```

* `values` (required, at least one): a number or a text, or `[min, max]` for a whole number rolled once per shot. The one
  with `isDefault` is the default, else the first.
* `setBySequences`: the value while the current sequence is one of `sequence`; the first match wins.
* The value is the one picked in the Weapon State tab, else (Auto) that of `setBySequences`, else the default.
* Variables belong to the model that declares them. A `when` looks in its own model's first (a part's, an attached model's),
  then in the main model's.

`when`: `{ "<variable>": <value> }` or `{ "<variable>": { "<op>": <value>, "mod": n } }` with `op` one of `==`, `!=`, `<`,
`<=`, `>`, `>=` (`mod` takes the value modulo n first). All tests must hold, several operators on one variable too:
`{ "roll": { ">=": 2, "<=": 3 } }`. An undeclared variable never matches (logged). `gameId` is always there.

`sequence`, wherever it appears: a label (case ignored, `*` = any text) or an index (use it when the model repeats a
label), one or a list of them.

## Events

`events`: what a shot does. The game plays it from its fire event, once per bullet; the viewer uses the mdl's muzzle events
for it (5001, 5011 ... 5191), as the `weaponFire` entries change them.

Common keys: `type` (required), `name` (the client's fire event name, registered in `sub_180F56FA0`), `when`, `delay`
(seconds after the shot), `id` (only at that mdl event: dual weapons have one per gun; default -1 = any shot). All matching
entries run.

### `sound`

A sound only the client plays from its fire event (the server does not send it).

* `path` (required): one or a list, one of them at random.
* `channel` (default 0, CHAN_AUTO): as in hw.dll `S_StartDynamicSound` (`sub_1809C2E80`), a sound on a channel other than
  CHAN_AUTO cuts the sound playing on it, and the same sample on the same channel restarts within its first 5512 samples.
* `volume` (1), `pitch` (100, or `[min, max]`: the client adds `RandomLong`), `attenuation` (0.8; not used by the viewer).
* `pitchAddFrom`: the pitch is the first `pitch` number + this variable's value instead of a random one.

### `shell`

The shell the fire handler ejects for the local player. `EV_GetDefaultShellInfo` (`sub_1814460F0`) gives the velocity:
right * `side` * RandomFloat(50, 90) + up * RandomFloat(75, 175) + forward * RandomFloat(25, 150) (plus half the player's
velocity, none in the viewer). The handler then replaces the origin with a view model attachment and may scale the velocity.
`EV_EjectBrass` (`sub_181445FB0`) makes the tempent with efx `R_TempModel` (hw.dll `sub_18090DD10`): life 2 s, gravity,
world collision, a random body, angles at the view's yaw, and a random angular velocity (pitch +-512, yaw and roll +-256
deg/s) times the handler's spin. Client `HUD_TempEntUpdate` moves it each frame: origin += velocity, angles += angular
velocity, then the vertical speed loses gravity (800) * frame time.

* `path` (required): `models/pshell.mdl`, `rshell.mdl`, `shotgunshell.mdl`, `shell762.mdl`; one or a list (random).
* `mode`: 0 shell (default), 1 shotgun shell (the bounce sound's type; it needs a world).
* `attachment` (1): the view model attachment it starts at (the dual pistols use 2 and 3).
* `side` (`[1, -1]`): the sign of the sideways speed along the view's right, `[cl_righthand 0, other values]` or one
  number. The handler passes a right offset of -X or +X by `cl_righthand == 0` (offset > 0 gives -1) and some pass a
  reverse flag. The shells fly towards the screen's centre.
* `roll` (0): a quarter turn of the view's right / up vectors before the velocity is built, for guns the handler holds
  sideways (the infinity rapid fire): 1 = right becomes -up and up becomes right, -1 the other way. One number or
  `[cl_righthand 0, other values]`. `side` then applies along the turned right.
* `spinScale` (1): `EV_EjectBrass`'s angular velocity multiplier.
* `velocityScale` (1) and `upAdd` (0): what the handler does to the velocity after (`* scale`, then `+ upAdd` vertically).

The viewer places the shell at the attachment as drawn, moves it in the view model's frame and draws it at its own size, not
mirrored. There is no world, so shells do not bounce: they fall until their 2 s are over.

### `smoke`

The gun smoke the fire handler makes. Each step is one call of `sub_180ED95A0` (CS 1.6 `EV_HLDM_CreateSmoke`) from a view
model attachment along the view's forward. Almost every handler makes them only while `byte_182D1E8F8 == 1`: the client
command `gunsmoke` (`sub_18146B940`) toggles it, off at every start. In the viewer that is the `gunsmoke` cvar (Misc tab
**Gun Smoke**, greyed out when no entry obeys it).

* `obeyCvar` (true): only while `gunsmoke` is on; false = the handler makes it without that test (the cannon's
  `sub_180ED6810`, 1 in 6 shots; the musket's last six puffs).
* `attachment` (0): where the puffs start (the dual pistols' right gun uses 1, the silenced rifles' bare muzzle 2).
* `forwardPos` (0): the puffs start this far along the view's forward from it (the usp and the lugers: -3).
* `randomSizeScale`: `[min, max]`, one RandomFloat per shot added to every step's `sizeScale`.
* `steps` (required), each `"type": "puff"` with:
  * `mode` (3): 0 / 1 `sprites/black_smoke1-4.spr` (alpha blended, amount 200, grows by 1.025 per 1/100 s up to scale 9 / 1
    and fades by chance down to 75), 2 `wall_puff1-4.spr`, 3 `pistol_smoke1-2.spr`, 4 `rifle_smoke1-3.spr` (2-4: additive,
    amount 150, `kRenderFxFadeSlow`, after frame 7 the speed drops by 0.97 per 1/100 s and the puff rises, up to 70
    units/s). The sprite is picked at random from its set.
  * `forwardSpeed` (0): the game adds RandomLong(0, 5) when it is not 0.
  * `forwardVelocity` (0): the base velocity the handler passes is the view's forward * this; `sub_180ED95A0` adds 0.9 of
    it horizontally and 0.5 vertically (the musket: 90 / 110).
  * `sizeScale` (1): the sprite scale is this + RandomFloat(0, half of it).
  * `colorTint` (none): the render color, 0-255.
  * `fps` (10): sprite frames per second; the puff lives one pass of its frames.
  * `simulateWind` (false): it also drifts with the shared wind (`sub_180EE1770`) as it rises.

There is no world, so the puffs do not slide along walls (`sub_180EE0FB0`).

### `weaponFire`

What counts as a shot. The first matching entry wins; an entry whose `when` fails does not match.

* `sequence` (required).
* Neither `id` nor `overrideEventIndex`: **adds a shot** at each start of the sequence (and each start over), for models
  whose fire sequences have no muzzle event (`v_mg36xmas`, `v_chainsawex`): the game's fire event runs whatever the mdl
  holds. It counts as event 5001, and its flash is the one of the model's first muzzle event.
* Else it **changes the mdl's muzzle events**: `id` = those with this number (-1 = all of them), or `overrideEventIndex` =
  the event at this position (from 0, in the model file's order) in the sequence's event list.
* `mode`: 0 normal (default); 1 muzzle flash only: an extra flash of a shot, not a shot of its own (`v_mg3`: option 31 / 21
  at frame 0 and 125 at frame 1); 2 a shot without a muzzle flash; 3 the empty sound (`weapons/dryfire_pistol.wav`).
* `muzzleOptionAdd`: added to the muzzle option. `HUD_StudioEvent` (`sub_181443390`) turns the mdl's option into the
  engine's muzzle number: `atoi(option)`, + 10000 for the view entity (the viewer: Weapon Origin view), + this for some
  weapon ids (`dword_182FAF134`). Options starting with `#` go to the effect call instead.
* `delay`, `when`, `note`.

## Effects

`effects`: what a weapon's code does when the view model's animation changes (its think compares the animation with the
last one it handled). `sequence` (required) and `steps` (required), run in order when the sequence starts. With
`"eachSequenceLoop": true` also each time it starts over, for things the game does each time it sends the animation again (a
shotgun's `insert` per shell).

An entry and a step may have a `when`, checked when the sequence starts; a test that fails then does not run later in the
same sequence, as in the game. A step may have a `delay`: seconds until it runs, dropped when the sequence changes or
starts over.

```json
{ "sequence": ["shoot1", "shoot2"], "eachSequenceLoop": true, "steps": [
  { "type": "sound", "path": "weapons/y19s3_m79-1.wav", "when": { "gameId": 443 } },
  { "type": "sound", "path": "weapons/m79-1.wav", "when": { "gameId": { "!=": 443 } } } ] }
```

### `sound`

`path`, `channel`, `volume`, `pitch` and `attenuation` as for the event, and `mode`:

* 0 (default): plays once, one of `path` at random.
* 1: repeats one sample every `loopInterval` seconds (0 or less, the default: its length at the pitch it plays at), first
  at once. The weapon's idle sound (`sub_180F55D10` stores it, the weapon think `sub_180F55C80` plays it) or a sound the
  server repeats while firing. Sample and channel tell repeated sounds apart: several run at once, starting the same one
  again cuts it and starts over, or with `"loopNoCutting": true` leaves it running. It goes on over sequence changes until
  a mode 2 step.
* 2: stops the samples of `path` on `channel`, wherever they play from (mdl events too), and their repeats; without `path`
  every sound on the channel. The engine's StopSound (hw.dll `sub_180929550`), e.g. the water pistol's fire handler
  (`sub_180F48D20`) cutting its idle sound.

### `attach`

`ISharedDataMgr` +1680 (hw.dll `sub_180910070`). By `attachType`:

* `sprite` (command 0, type 0): sprites that follow attachments, additive (alpha with flag 0x80), amount 250. `path`
  (required), `leftHandPath` (used when `cl_righthand` is 0), `attachment` (0), `sizeScale` (1; the game's value / 1000),
  `fps` (10), `life` (seconds, less than 0 = until removed, the default), `skipIfLast` (false: not added when it is the
  sprite the last such step added) and `flags` (0): 1 one attachment (`attachment`; without it one sprite per attachment 0
  to `attachment` - 1), 4 keep the entity's other attach effects (without it they are removed first, except persistent
  ones), 8 view pass (drawn over the model, no depth test), 0x10 persistent, 0x20 play once, 0x40 random start frame.
* `model` (command 0, type 1): a model at the view origin with the view's angles. It first removes the previous one and the
  non-persistent sprites. `path` (required), `sequence` (required: one label, one index, or `[min, max]` for a random
  index), `frameRate` (1: a multiplier of the sequence's own fps), `life`, `skipIfLast` (nothing happens while that model
  shows). A looping sequence goes round, any other stops at its last frame. The model is **shown only while `when` holds**.
* `modelStandalone`: a model that runs by itself, whatever the weapon plays (the mgsm launcher). `path` (required) and
  `states` (required): each has a `when`, `name`, `sequence`, `skin` and `body` (0; -1 follows the main model),
  `startFrame` (0) and `frameRate` (1). The first state whose `when` holds plays from its start; if none holds the model
  is hidden.
* `spriteRemove`: `mode` 0 all attached sprites (default, command 1), 1 the non-persistent ones (command 2).

### `spawner`

The weapon's think making sprites on a timer until the sequence changes (`CBuffM249`, `sub_18087B430`). `spawnerType`
`"sprite"` (required), `path` (required, one or a list: random), `interval` (1 s), `fps` (10), `life` (1 s),
`randomGrowthRate` (`[min, max]`, scale per second) and `roundRobins`: lists of sprites, one list per interval in turn. Each
sprite has `startAttachment` (required) and `endAttachment` (it travels there over its life), one or a list (random), and
`startScale` (1).

## Bodypart effects

`bodypartEffects`: `bodypart` (required, 0-14), `type` (required) and an optional `when`, tested every frame.

* `uvScroll`: `u` and `v` in 1/255 texture per second (the game's integers, see above).
* `tint`: `color` (required, 0-255), `target` (0 = no tint, the default; 1 = full) and `speed` (1): while the entry holds the
  tint's strength moves to `target` by `speed` per real second. 0 = it does not change, less than 0 = at once. When no entry
  holds it stays.

## View model parts in the json

`viewModelParts`: `path` (required), `slot` (the game's slot, information) and `states` (required): the game states found in
the client code. Each has `name`, `sequence` (0; a label or an index, preferred since labels can repeat), `skin` (0),
`body` (0), `startFrame` (0) and `frameRate` (1; with 0 the part holds `startFrame`, the alteration ammogun gauge). -1 for
`sequence`, `skin` or `body` follows the main model. The part starts in the state with `isDefault`, else the first.

## Parts and attached models with their own json

A part and an attached model read their own `clients/<stem>.client.json` and `servers/<stem>.server.json` when the weapon's
data loads. Their `effects` run for the sequences **that model** plays, and their `variables` are listed under the model in
the Weapon State tab. The mgsm launcher (`ef_mgsm_launcher.client.json`) is one: its `launcher_shoot` plays `mgsm-2.wav`; which
state it is in comes from the weapon's `launcher` variable.

## In the viewer

* CSO **Weapon State** tab: the variant, the weapon id and the variables. A picked value is marked `*`; **Reset all** sets every
  variable back to Auto.
* CSO **Events & Effects** tab: the combined list of the client and server entries (read only), with the notes.
