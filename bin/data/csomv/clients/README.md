# Client configs (extracted from client.dll)

Some things the game shows on a view model are not in the model or in any game data file: the x64 `client.dll`
sets them up in weapon code. The viewer reads them from one json per model, `<model file stem>.client.json`:

* **`viewModelParts`**: a second model drawn over the view model (the "parts" model).
* **`uvScroll`**: texture scrolling, set per bodypart.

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
Weapon code sets it with vfunc `+2088` (`SetBodyPartUVScroll(bodypart, u, v)`, hw.dll `sub_180B670B0`). Before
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

## Json format

```json
{
  "type": "client",
  "weapon": "text shown in the tab",
  "source": "where it comes from",
  "uvScroll": [
    { "bodypart": 2, "u": 255, "v": 0, "note": "shown in the tab" }
  ],
  "viewModelParts": [
    {
      "slot": 0,
      "model": "models/v_x_parts.mdl",
      "note": "shown in the tab",
      "enabled": true,
      "state": "Idle",
      "sequence": "idle",
      "states": [
        { "name": "Idle", "sequence": 0, "note": "..." },
        { "name": "Gauge", "sequence": 0, "frame": 66, "frameRate": 0, "note": "..." }
      ]
    }
  ]
}
```

Both sections are optional.

* `uvScroll`: `bodypart` 0-14, `u` and `v` in 1/255 texture per second (the game's integers).
* `model`: a path relative to the main model, or a game path (`models/...`), searched like the other game files.
* `sequence`: an index (preferred: names can repeat in a model) or a name (first match, case ignored); `-1` plays the main model's sequence and frame.
* `skin`: an index, or `"main"` for the main model's skin (the sfboomerang parts copy it).
* `frame`: the start frame; with `frameRate` 0 the part holds that frame (the alteration ammogun gauge).
* Defaults: `sequence` 0, `body` 0, `skin` 0, `frame` 0, `frameRate` 1. Each state starts from these defaults (not
  from the part-level fields), so a state lists only the keys that differ; the shipped files leave the defaults out.
* `states`: the game states found in the client code. Without `state` the part starts in the first state, unless
  the part sets `sequence` itself. A part without `states` is drawn with its part-level fields.

## Fire data

What the client does when a weapon fires, beyond the mdl. All keys are optional; values equal to the viewer's default
are left out (`volume` 1.0).

* `version`: schema version of the file (1).
* `type`: the schema type identifier, `"client"` (client.dll). The engine and server files use `"hw"` and `"mp"`; a file
  with another type than its folder's is not used (a warning in the log), a file without `type` is read as before.
* `weaponIds`: the client's weapon ids for this model (`InGameID` in `item.csv`, matched by weapon name), the base
  weapon first. Classes without a model of their own (texture skins, Zhc copies) have their own id here. With two or
  more, the viewer adds the variable `weaponId` (Misc tab "Weapon", labelled from the install's Item.csv, default the
  first id), which `when` can test where the fire code differs by weapon, e.g. `{ "weaponId": 538 }` (y23s1sfsmg) on
  `v_sfsmg`.
* Muzzle flashes come from the mdl: client events 5001, 5011 ... 5191 (attachment (event - 5000) / 10).
  `HUD_StudioEvent` (`sub_181443390`) turns the option into the engine's muzzle number: `atoi(option)`, + 10000 for
  the view entity (the viewer: Weapon Origin view), + `muzzleOptionAdd`. Options starting with `#` go to the effect
  call instead. The json has only what `HUD_StudioEvent` changes per weapon id (`dword_182FAF134`, = `InGameID`):
  `muzzleOptionAdd` (a number, or `[ { "when": { ... }, "add": n } ]`, first match) and `muzzleSkipEvents` (events
  the client ignores). Weapons without such a branch have neither key.
* `sounds`: sounds only the client plays from its fire event (the server does not send them). `event` is the client
  fire event name (registered by name in `sub_180F56FA0`), then `sample`, `channel`, `volume`, `attenuation`, `pitch`
  as `[min, max]` (the client adds `RandomLong`), optional `when`, `pitchAdd`, `muzzleEvent` (plays only at that
  muzzle event) and `note`. A sound plays at every muzzle event whose `when` holds. `channel` (default 0,
  CHAN_AUTO) is the engine channel: as in hw.dll `S_StartDynamicSound` (`sub_1809C2E80`), a sound on a channel other
  than CHAN_AUTO cuts the sound playing on that channel, and the same sample on the same channel restarts within its
  first 5512 samples. `attenuation` is recorded for reference; the viewer does not use it.
* `shotSequences`: `[ "shoot*" ]`: sequence labels (`*` = any text, case ignored) whose start, and each start over of the loop, is a shot, for models whose fire sequences have no muzzle event (`v_mg36xmas`, `v_chainsawex`): the game's fire event plays the sound and ejects the shell whatever the mdl holds, so the viewer runs the sounds, shells and smoke as for a muzzle event 5001 (their `muzzleEvent`, if any, must be 0 or 5001).
  An entry may also be an object `{ "sequence": "fire_change", "forceDrawMuzzleFlash": true }` (`forceDrawMuzzleFlash` default false): the fire event of a sequence without a muzzle event of its own still flashes, so the viewer also draws the flash of the model's first muzzle event (lowest sequence index, with its option; `cl_zombie` still applies).
* `variables`: the inputs the fire handler branches on, by name. Each has `note`, `default` (number or string),
  `values` (settable values, plain or `{ "value": 1, "label": "silenced" }`, listed in the Misc tab's "Fire state"),
  `random` (`[min, max]`, rolled once per shot) and `bySequence` (`[ { "label": "*_unsil", "value": 0 } ]`: the value
  while the current sequence label matches, `*` = any text, case ignored). A shot's value: the roll if `random`,
  else the Misc tab's pick, else the first matching `bySequence` rule, else `default`. Names: `bparam1` / `bparam2`
  (`event_args_t` +64 / +68, e.g. the usp silencer), `mode` (which fire event the game sends, e.g. the dual deagle's
  left or right gun). `weaponId` is built in, not declared: see `weaponIds`.
* `when`: `{ "<variable>": <value> }` or `{ "<variable>": { "<op>": <value>, "mod": n } }` with `op` one of `==`,
  `!=`, `<`, `<=`, `>`, `>=` (`mod` takes the value modulo n first); all entries must hold, several operators on one
  variable too (a range: `{ "roll": { ">=": 2, "<=": 3 } }` on `v_rainbowgun`). An undeclared variable never matches
  (logged).
* `pitchAdd` on a sound: the pitch is `pitch[0]` + that variable's value instead of a random one.
* `shotSkipEvents`: `[ { "sequence": 1, "event": 1 } ]`, the muzzle events that are an extra flash of a shot, not a
  shot of their own: they flash but play no fire sound, eject no shell and make no gun smoke. `sequence` is the
  sequence's index in the model, or its name (a label, case ignored, `*` = any text: `{ "sequence": "shoot*", "event": 1 }`; use the integer when the model repeats a name, e.g. `v_svd`, `v_linkattacksg`, `v_y21s4janusc`),
  and `event` the event's 0-based index in that sequence's event list, in the model file's order (an address that
  tells two events with the same option apart). `note` is free
  text (the converted files name the sequence, frame, event number and option). The game plays the sound and the
  shell from the fire event, once per bullet; the viewer stands in the muzzle events for it, which is right for
  bursts and miniguns (one event per bullet) but not for a second flash, e.g. `v_mg3` (option 31 / 21 at frame 0 and
  125 at frame 1): `{ "sequence": 1, "event": 1 }` and `{ "sequence": 2, "event": 1 }`.
* `precacheOnly`: samples the weapon class precaches but no client fire handler plays.

## Shells

`shells`: the shell the fire handler ejects for the local player, at the same muzzle events and with the same `when`
and `muzzleEvent` as `sounds`. `EV_GetDefaultShellInfo` (`sub_1814460F0`) gives the velocity: right * `side` *
RandomFloat(50, 90) + up * RandomFloat(75, 175) + forward * RandomFloat(25, 150) (plus half the player's velocity,
none in the viewer). The handler then replaces the origin with a view model attachment and may scale the velocity.
`EV_EjectBrass` (`sub_181445FB0`) makes the tempent with efx `R_TempModel` (hw.dll `sub_18090DD10`): life 2 s,
gravity, world collision, a random body, angles at the view's yaw, and for a sound type a random angular velocity
(pitch +-512, yaw and roll +-256 deg/s) times the handler's spin. Client `HUD_TempEntUpdate` moves it each frame:
origin += velocity, angles += angular velocity, then the vertical speed loses gravity (800) * frame time.

* `model`: `models/pshell.mdl`, `models/rshell.mdl`, `models/shotgunshell.mdl`, `models/shell762.mdl`.
* `attachment`: the view model attachment the shell starts at (1 for most guns; the dual pistols use 2 and 3).
* `side`: the sign of the sideways speed along the view's right, `[cl_righthand 0, other values]` or one number for
  both. The handler passes a right offset of -X or +X by `cl_righthand == 0` (the sign flips the speed: offset > 0
  gives -1) and some pass a reverse flag. The shells fly towards the screen's centre.
* `roll`: a quarter turn of the view's right / up vectors before the velocity is built, for guns the handler holds
  sideways (the infinity rapid fire): `1` = right becomes -up and up becomes right, `-1` = right becomes up and up
  becomes -right, `0` (default) none. `[cl_righthand 0, other values]` or one number for both. The handlers only
  ever swap the two vectors, so there are no other angles; `side` then applies along the turned right.
* `spin`: `EV_EjectBrass`'s angular velocity multiplier.
* `bounce`: the sound type (default 1 = shell, 2 = shotgun shell, 0 = no spin). The bounce sound needs a world.
* `sequence`: the tempent's sequence, one number or `[min, max]` for `RandomLong(min, max)` (default 0).
* `velocityScale` and `upAdd`: what the handler does to the velocity after (`* scale`, then `+ upAdd` vertically).
* `note`: the handler and its arguments.

The viewer places the shell at the attachment as drawn, moves it in the view model's frame and draws it at its own
size, not mirrored. There is no world, so shells do not bounce: they fall until their 2 s are over.

## Smoke

`smoke`: the gun smoke the fire handler makes for the local player, at the same muzzle events as `shells` (with
`event`, `when` and `muzzleEvent` like them). Each puff is one call of `sub_180ED95A0` (CS 1.6
`EV_HLDM_CreateSmoke`) from a view model attachment along the view's forward. Almost every handler makes them only
while `byte_182D1E8F8 == 1`: the client command `gunsmoke` (`sub_18146B940`) toggles it, off at every start. In the
viewer that is the `gunsmoke` cvar (Misc tab "Gun Smoke").

* `attachment`: the view model attachment the puffs start at (the dual pistols' right gun uses 1, the silenced
  rifles' muzzle 0 and their bare muzzle 2).
* `obey_cvar`: `true` (default) = only while `gunsmoke` is on; `false` = the handler makes it without that test
  (the cannon's `sub_180ED6810`, 1 in 6 shots; the musket's last six puffs).
* `forward`: the puffs start this far along the view's forward from the attachment (default 0; the usp and the
  lugers: -3).
* `randomScale`: `[min, max]`, one RandomFloat per shot added to every puff's `scale` (the usp and the lugers: 0.1 to
  0.25 for puffs of s, s + 0.1 and s).
* `puffs`: one entry per call, in order:
  * `type`: 0 / 1 `sprites/black_smoke1-4.spr` (alpha blended, amount 200, grows by 1.025 per 1/100 s up to scale 9
    / 1 and fades by chance down to 75), 2 `wall_puff1-4.spr`, 3 `pistol_smoke1-2.spr`, 4 `rifle_smoke1-3.spr`
    (types 2-4: additive, amount 150, `kRenderFxFadeSlow`, after frame 7 the speed drops by 0.97 per 1/100 s and the
    puff rises, up to 70 units/s). The sprite is picked at random from its set.
  * `speed`: along the forward; the game adds RandomLong(0, 5) when it is not 0 (plus 0.9 / 0.5 of the player's
    velocity, none in the viewer).
  * `scale`: the sprite scale is this + RandomFloat(0, half of it).
  * `color`: the render color.
  * `framerate`: sprite frames per second; the puff lives one pass of its frames.
  * `wind`: `true` = it also drifts with the shared wind (`sub_180EE1770`) as it rises.
  * `forwardVelocity`: the base velocity the handler passes is the view's forward * this (plus the player's velocity);
    `sub_180ED95A0` adds 0.9 of it horizontally and 0.5 vertically (the musket: 90 / 110).
* `note`: the handler and its condition.

There is no world, so the puffs do not slide along walls (`sub_180EE0FB0`). The musket makes two puffs behind the
gunsmoke test and six more every shot (`obey_cvar` false). The "Gun Smoke" checkbox is greyed when no entry obeys the
cvar.

## Sequence effects

`sequenceEffects`: what a weapon's client code does when the view model's animation changes (its think compares the
animation with the last one it handled). Each entry has `sequences` (labels, `*` = any text, case ignored) and
`steps`, run in order when the current sequence becomes one of them. The viewer runs them when the sequence changes,
and once for the first sequence after loading. With `"everyLoop": true` an entry also runs each time its sequence starts
over (the frame goes back), for things the game does each time it sends the animation again (a shotgun's `insert`
per shell).

An entry and a step may have a `when` (the same tests as a sound's, see "Fire data"): the entry runs only if its test
holds, a step only if its own does. They are checked when the entry runs (its sequence starts, or starts over with
`everyLoop`), with the variables' values at that moment (the Misc picks, `bySequence` rules, a new random roll); a
test that fails then does not run later in the same sequence, as in the game. Server files test the client json's
variables (`weaponId` is always there); an undeclared variable never matches and is logged.

```json
{ "sequences": [ "shoot1", "shoot2" ], "everyLoop": true, "steps": [
  { "sound": "weapons/y19s3_m79-1.wav", "when": { "weaponId": 443 } },
  { "sound": "weapons/m79-1.wav", "when": { "weaponId": { "!=": 443 } } } ] }
```

The server data (`servers/<stem>.server.json`, mp.dll) uses the same format for what the server's weapon code plays
(reload inserts, launcher fire sounds, timed fire sounds); the viewer adds its entries after these, as one list. The
`sound` step and the `loopSound` `channel` / `volume` / `pitch` keys below are meant for those files.

* `{ "attach": "<sprite>", "attachment": n, "scale": s, "fps": f, "flags": x, "life": t }`: `ISharedDataMgr` +1680
  command 0, type 0 (hw.dll `sub_180910070`): sprites that follow attachments, additive (alpha with flag 0x80),
  amount 250, animated at `fps`, `scale` = the game's value / 1000, `life` in seconds (0 or absent = until removed).
  Flags: 1 one attachment (`attachment`; without it one sprite per attachment 0 to `attachment` - 1), 4 keep the
  entity's other attach effects (without it they are removed first, except persistent ones), 8 view pass, 0x10
  persistent, 0x20 play once (removed after the last frame, else loops), 0x40 random start frame. Optional
  `leftHandSprite` (used instead when `cl_righthand` is 0) and `skipIfLast` (not added when it is the sprite the last
  such step added; the weapon remembers it until it is deployed, the viewer until the model is loaded again).
* `{ "attach": "<model>", "model": true, "sequence": [min, max], "speedMultiplier": m, "life": t }`: the same `+1680` call with
  type 1 (hw.dll `sub_180910070` case 1): a model entity at the view origin with the view's angles (the view model's
  origin here), no velocity, spin or gravity, playing `sequence` (an index, `[min, max]` for `RandomLong`, or a name / a list of names, one at random; indices are preferred since a name can repeat) from frame 0
  at the sequence's own fps times `speedMultiplier` (default 1, the game passes 1; not a frames-per-second value, unlike the sprite form's `fps`) for `life` seconds, a looping sequence (an idle) going round and any other stopping at its last frame. The model's own animation events (muzzle flash at its attachment, sound events) run while it plays. Like the sprite
  form it first removes the entity's non-persistent attach effects. The m1887xmas ornaments (`xmas_empty.mdl`, sequences
  shoot1-8) are one: `[0, 8]`, `life` 0.9 (client.dll `sub_180F19070`).
* `{ "remove": "nonPersistent" }` or `{ "remove": "all" }`: +1680 command 2 or 1.
* `{ "loopSound": "<sample>", "interval": t, "repeat": true, "continue": false }`: the weapon's idle sound
  (`sub_180F55D10` stores it; the weapon think `sub_180F55C80` plays it as a local sound, volume 1, attenuation 0.8,
  pitch 100, when its time comes, then again `interval` seconds later while `repeat`). Setting it stops the new sample
  and plays it now; a sample already playing from before plays on. `continue`: keep a running idle sound of the
  same sample instead. Optional `channel` (default 0), `volume` (default 1) and `pitch` (`[ min, max ]`, a new pitch
  each play, or one number; default 100) make it a sound the server's weapon code repeats on a timer while firing,
  e.g. the flamethrower's `flamegun-1.wav` every 0.9 s on CHAN_WEAPON; `{ "stopSound": true }` stops it on its
  channel.
* `{ "stopSound": true }`: stops the idle sound. `{ "stopSound": [ "<sample>", ... ] }` (or one sample) instead stops
  those samples on `channel` (default 0, CHAN_AUTO), wherever they play from, mdl events included: the engine's
  StopSound (hw.dll `sub_180929550`, which stops every sound of that entity with that channel and sample), e.g. the
  water pistol's fire handler (`sub_180F48D20`) cutting its idle sound (played by mdl event 5004 on CHAN_AUTO).
* `{ "sound": [ "<sample>", ... ], "volume": 1, "pitch": [ min, max ] }`: plays one of the samples (picked at random;
  a single string is fine too) at a random pitch in the range (one number = fixed, default 100). Used for sounds the
  server's weapon code plays, e.g. the shotgun reload (mp.dll `sub_181958D60`): each shell insert plays
  `reload1.wav` or `reload3.wav` on CHAN_ITEM, volume 1, attenuation 0.8, pitch 85 + RandomLong(0,31), unless the
  weapon passes its own sound or none (the M3 passes none: its mdl plays `m3_insertshell.wav`). `channel` (default
  0) is used as for `sounds`; `attenuation` is kept as a note.
