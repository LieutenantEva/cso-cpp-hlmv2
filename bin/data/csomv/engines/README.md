# Engine data (`<model file stem>.engine.json`)

Settings the game makes in **hw.dll** (the engine) code rather than in game data. The viewer reads the json of the open
model from next to the model (not for a model opened from the archives), then from this folder. No file: no engine data.

The data is split by the game file it comes from:

* `clients/`: client.dll (fire events, sounds, shells, client effects).
* `engines/`: hw.dll (this folder).
* `servers/`: mp.dll (reload, launcher and timed weapon sounds as `sequenceEffects`).

## Keys

* `version`: 1.
* `type`: `"hw"` (hw.dll), the schema type identifier. Another type is not used (warning); none is accepted.
* `model`: the base model's game path, e.g. `models/v_usas.mdl` (information).
* `source`: where the data was read (function addresses of the x64 KR hw.dll).
* `skinModels`: hw.dll's skin model table (`sub_1800BD130`), the entries whose base model is this model. Each:
  * `model`: the skin model's game path, a name without a file of its own, e.g. `models/v_19s1usas12.mdl`.
  * `texturePrefix`: put before each texture name of the base model, e.g. `@19s1usas12_`: `Usas12.bmp` is replaced by
    `models/texture/@19s1usas12_Usas12.bmp` when that file exists, else the texture stays. Empty: same textures.
  * `weaponIds` (optional): Item.csv InGameIDs whose resource name is the skin model's (`19s1usas12` -> 428).
  * `note` (optional).

## In the viewer

The Misc tab's **Skin model** choice (greyed out without engine data) draws the base model as one of its skin models. Weapon
paints and character hands still draw over the renamed textures, as in the game (the texture loader `sub_18096B610`
renames the textures when the skin model is loaded; StudioSetupSkin's hands and paint come later). Picking a client json
weapon id (Misc "Weapon") that a skin model lists picks that skin model; any other id picks none.

Not included: entries hw.dll appends at run time (`sub_180550D40`: zombie bomb variants and others).
