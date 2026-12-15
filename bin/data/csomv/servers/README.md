# Server data (`<model file stem>.server.json`)

What the game's **mp.dll** (the server) weapon code does that shows in the view model: sounds it plays when it sends an
animation, such as the shotgun reload per shell insert, the launchers' fire sound and the flamethrower's timed fire sound.
The viewer reads the json of the open model from next to the model (not for a model opened from the archives), then from
this folder. No file: no server data.

The data is split by the game file it comes from:

* `clients/`: client.dll (fire events, sounds, shells, client effects).
* `engines/`: hw.dll (skin models).
* `servers/`: mp.dll (this folder).

## Keys

* `version`: 1.
* `type`: `"mp"` (mp.dll), the schema type identifier. Another type is not used (warning); none is accepted.
* `model`: the model's game path, e.g. `models/v_xm1014.mdl` (information).
* `source`: where the data was read (function addresses of the x64 mp.dll, build 10977).
* `sequenceEffects`: the same format as the client data's (see `clients/README.md`, "Sequence effects"); server files
  use `sound`, `loopSound` (with `channel`, `volume`, `pitch` for a sound repeated on a timer) and `stopSound` steps.
  Each step's `note` names the mp.dll code. Entries and steps may have a `when`; it tests the client json's
  `variables` (`weaponId` is always there), as server files declare none of their own.

## In the viewer

The server's entries are added after the client json's `sequenceEffects` when the model loads, so both run as one list
when the view model's sequence changes (client entries first). The Misc tab's **Server data** column lists them (the
file and its source are in the tooltip); greyed out without server data.

The shared shotgun reload (mp.dll `sub_181958D60`): at each shell insert with no own-sound flag, the weapon's sample or,
if none, `reload1.wav` / `reload3.wav` at random, on CHAN_ITEM, volume 1, attenuation 0.8, pitch 85 + RandomLong(0,31).
Weapons that pass "no sound" (M3, CM3Dragon, Bouncer, the rainbow gun) get no entry: their model events play the insert.
