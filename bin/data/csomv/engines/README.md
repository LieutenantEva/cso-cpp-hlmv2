# Engine data (`<model file stem>.engine.json`)

Settings the game makes in **hw.dll** (the engine) code rather than in game data. The viewer reads the json of the open
model from next to the model (not for a model opened from the archives), then from this folder. No file: no engine data.

The data is split by the game file it comes from:

* `clients/`: client.dll (fire sounds, shells, smoke, client effects). Its README describes the layout all files share.
* `engines/`: hw.dll (this folder).
* `servers/`: mp.dll (reload, launcher and timed weapon sounds).

## Layout

```json
{
  "metadata": { "version": 1, "type": "hw", "note": "where the data was read" },
  "models": {
    "models/v_usas.mdl": { "gameId": [1] },
    "models/v_19s1usas12.mdl": {
      "basePath": "models/v_usas.mdl",
      "gameId": [428],
      "texturePrefix": "@19s1usas12_"
    }
  }
}
```

`metadata.version` and `type` are required (another version or type is not used, with a warning).

`models` holds hw.dll's skin model table (`sub_1800BD130`): the base model and its **variants**, each a model name without a
file of its own that is drawn with the base model.

* `basePath`: the base model of a variant. Not given: the entry is a model itself.
* `texturePrefix`: put before each texture name of the base model, e.g. `@19s1usas12_`: `Usas12.bmp` is replaced by
  `models/texture/@19s1usas12_Usas12.bmp` when that file exists, else the texture stays. Not given: same textures.
* `gameId`: Item.csv InGameIDs whose resource name is the model's (`19s1usas12` -> 428), always a list; combined with those
  of the client and server data.
* `note`.

## Sprites (`<sprite file name>.engine.json`)

What hw.dll's sprite loader changes for one sprite name. The file name keeps the sprite's extension
(`flame3.spr.engine.json`); only this folder is searched. It applies wherever the viewer draws that sprite as an effect or
muzzle flash, for every weapon, and is read when the sprite is loaded.

```json
"sprites": { "sprites/flame3.spr": { "origin": [-32, 120] } }
```

* The key is the sprite's game path. Another path (upper and lower case and `\` or `/` are the same) is not used.
* `origin`: `[x, y]` in pixels, replaces the origin of every frame. As in the .spr file: `x` is the frame's left edge, `y`
  its top edge above the origin; a centered 64x128 frame has `[-32, 64]`. Not given: the file's own origin.

`flame3.spr` is the only name `sub_180937730` compares.

## In the viewer

The CSO **Weapon State** tab's **Variant** choice (greyed out without any) draws the model as one of its variants, and **In-game**
then lists that variant's weapon ids. Weapon paints and character hands still draw over the renamed textures, as in the game
(the texture loader `sub_18096B610` renames the textures when the variant is loaded; StudioSetupSkin's hands and paint come
later).

The entries hw.dll appends at run time from the game's `weapons/*.json` (`sub_180550D40`) are not in these files: the viewer
adds them from the mounted install.
