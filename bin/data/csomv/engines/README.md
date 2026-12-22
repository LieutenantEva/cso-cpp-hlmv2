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

## Weapon ids hw.dll loads (`../engine_weapondata.json`)

hw.dll's `weapons/*.json` loader (KR build 11002: `sub_180B5A880`) switches on `ingameID`; the default case logs
`Not Enabled %s.` and drops the record, so a weapon whose json ships before the hw.dll that enables it is not loaded (vsk94w
760 with build 10977). The viewer reads the enabled ids from the mounted install's `Bin/hw.dll` with the signatures
of `data/csomv/engine_weapondata.json` (the dll is opened for reading only), else takes the fallback ranges; the log says which. No file: every
record is loaded. `tools/scan_hw_dll.py` does the same scan from the command line and `--write` refreshes the fallback.

```json
{
  "metadata": { "version": 1, "type": "hw", "note": "..." },
  "anchorString": "Not Enabled %s.",
  "signatures": [
    {
      "name": "byte index + jump table (KR builds 10977, 11002)",
      "pattern": "05 ?? ?? ?? ?? 3D ?? ?? ?? ?? 0F 87 ?? ?? ?? ?? 48 98 48 8D 15 ?? ?? ?? ?? 0F B6 84 02 ?? ?? ?? ?? 8B 8C 82 ?? ?? ?? ?? 48 03 CA FF E1",
      "lowNegated": 1, "lastCase": 6, "defaultRel32": 12, "imageBaseRel32": 21, "indexTable": 29, "jumpTable": 36
    }
  ],
  "fallback": { "build": "KR hw.dll build 11002", "ranges": [[486, 486], [492, 492], [759, 760]] }
}
```

* `anchorString`: the default case's log string. A match counts only when the code at its default target (after one `jmp`)
  loads this string with a `lea r64, [rip+disp32]`.
* `signatures`: tried in order in `.text`; the first that matches exactly once is used. `pattern` is hex bytes, `??` any
  byte (the first byte must be given). The other keys are byte offsets of 4-byte fields in the match:
  * `lowNegated`: the `add r32, imm32` that subtracts the lowest id (`imm32` = minus that id).
  * `lastCase`: the `cmp r32, imm32` bound (number of ids - 1).
  * `defaultRel32`: the `ja rel32` to the default case.
  * `imageBaseRel32`: the `lea r64, [rip+rel32]` of the image base (must point at RVA 0).
  * `indexTable`, `jumpTable`: the disp32 (RVA) of the byte index table and of the table of 4-byte case RVAs.

  `*Rel32` fields are the last 4 bytes of their instruction (target = field address + 4 + value). An id is loaded when its
  jump table entry is not the default case.
* `fallback`: `build` (a label for the log) and inclusive `[first, last]` `ranges`, used when hw.dll is missing or no
  signature matches. A new compiler layout of the switch needs a new signature; a new weapon only a new hw.dll.

## In the viewer

The CSO **Weapon State** tab's **Variant** choice (greyed out without any) draws the model as one of its variants, and **In-game**
then lists that variant's weapon ids. Weapon paints and character hands still draw over the renamed textures, as in the game
(the texture loader `sub_18096B610` renames the textures when the variant is loaded; StudioSetupSkin's hands and paint come
later).

The entries hw.dll appends at run time from the game's `weapons/*.json` (`sub_180550D40`) are not in these files: the viewer
adds them from the mounted install.
