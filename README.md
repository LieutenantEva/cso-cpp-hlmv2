# CSO Model Viewer

A model viewer for Counter-Strike Online, based on Half-Life Model Viewer 2.10. It opens studio models of versions 10,
20 and 21 (ICE encrypted) and 2026, with their `.seq` animation files, and draws them as the game does: texture
materials, environment maps, bound sprites, view model parts, weapon paints and character hands. See
[CHANGELOG.md](CHANGELOG.md) for what each version adds.

## Game files

Most of what the game shows on a model is not stored in the `.mdl`: it comes from other game files (materials,
shaders, cube maps, sprites, hand textures, tables). The viewer reads them like the game, so it needs those files
either in the game's archives (see below), in an extracted game tree around the model, or in a copy next to the viewer.

### Game archives (`.nar` / `.pak`)

The viewer reads a CSO install directly. In Tools > Options > Game Configurations, set the **base path** to the install
folder, the one that holds `Data` (with the `.nar` files) and `Data/Packer` (with the `.pak` files); `Bin` is not needed.
Such a base path is recognised by that layout: the game and mod directories are then not used, and **Locale** sets the
language files (`kr` for `lstrike/locale_kr` and `cstrike_kr.nar`; empty for the common files only). Its list holds the
locales found in the install's archives; another value can be typed. Other base paths
keep the GoldSrc behaviour.

* Only the archive indexes are read when the configuration becomes active (about 0.2 s for the 72,821 files of a KR
  install); a file is read when it is needed and copied to a cache folder (`%TEMP%/CSOMV-archives/<install>`), so the
  loaders read it like any other file.
* File > **Load Model from Game Archives** (Ctrl+G) lists the files the game can see, filtered by type and by words of
  their path; Open loads a model, Extract saves any file. Load Previous/Next Model step through the models of the same
  archive folder.
* A file is found like the game finds it: per search folder in the game's order (`fixtrike`, the locale files,
  `lstrike/common`, `fstrike`, `estrike`, `dstrike`, `cstrike`, `valve`, `resource`), packages before NARs, then the
  loose file under `Data`.
* A model opened from the archives takes its files (`.seq`, `T.mdl`, textures, materials, environment maps, sprites,
  sounds) from the archives only. A model opened from disk takes them from the folders around it first, then from the
  archives, so a model and its files can be tried out before they are packed. Loose files inside the install's `Data`
  folder do not override the archives.

The readers are in [src/libs/csoarchive](src/libs/csoarchive/README.md) (portable C++17, with a command line tool).

### Where files are searched

A game file such as `shader/env.txt` or `gfx/env/goldft.tga` is looked for:

1. in the model's folder and up to 7 parent folders, each time directly and below the game's mod folders in the game's
   search order: `lstrike/common/`, `fstrike/`, `estrike/`, `dstrike/`, `cstrike/`, `valve/`. So a model opened from an
   extracted game tree (`<game>/cstrike/models/v_ak47.mdl`) finds everything without any setup. A model opened from the
   game archives skips this step;
2. in the game archives, when the active game configuration is a CSO install;
3. then in the viewer's **current directory**, with the same mod folders. Start `CSOMV.exe` from its own folder to use
   the copies kept next to it.

Some files are looked for next to the model first, under their plain name (noted below), so a single model can get its
own version.

### Folder layout next to the viewer

```
CSOMV.exe
materials/common.json            material overrides (CullMode, BlendMode)
shader/@000.txt ... @008.txt     environment map materials
shader/env.txt                   environment map cube names
gfx/env/<cube>{rt,bk,lf,ft,up,dn}.tga
gfx/tattoo/<resource>_<type>.tga character and tattoo hands
models/<model name>.json         bindSpr, bindTex, fadeTex, colorTex, uvScroll
models/$<name>.tga               images that replace "$" textures
models/texture/#WWWHHH<name>.bmp hand textures and other #WWWHHH textures
sprites/*.spr                    sprites bound by the model JSON
client/<model>_client.json       view model parts, bodypart UV scroll (bin/client in this repository)
weaponpaint/<model>_weaponpaint.json
resource/WeaponPaint/texture/*.bmp
character_hands.json
```

### Materials (`materials/common.json`)

Texture names carry the render state: a `$` prefix `$` b1 b2, where b1 bit 0 is back face culling and bit 1 depth
writes, and b2 is `0` (no blending), `a` (alpha blending) or `b` (additive). Every `$` texture is drawn fullbright.
Blended textures are drawn after all solid meshes of the model.

The game overrides some of them in `lstrike/common/materials/common.json` (`tbl_00000.pak`). With a CSO install game
configuration it is read from the archives; otherwise copy it to `materials/common.json` in the viewer's current
directory (it is only read from there). Its `Materials` entries, keyed
`models/<path>.mdl/<texture name>`, set `CullMode` (`Front`, `Back`, `Off`) and `BlendMode` (`Opaque`, `Translucent`,
`Additive`). An entry is used when the loaded model's path ends with the key's model path; otherwise it is matched by
the model's file name, so a model copied to any folder still gets its entries.

### Shaders and environment maps (`shader/`, `gfx/env/`)

"Gold chrome" textures have a `@NNN` token in their name (`$20@003...`, `@004...`). The token selects
`shader/@NNN.txt`, whose `env` row names a cube map in `shader/env.txt`; the cube's faces are
`gfx/env/<name>{rt,bk,lf,ft,up,dn}.tga`. The texture is drawn as lit texture times the reflected cube map, like the
game's `mdlrender.fs`.

* Copy `shader/@000.txt`-`@008.txt` and `shader/env.txt` and the 9 retail cubes in `gfx/env/`. When cubes with the
  same name exist in several mod folders, take them in the game's search order (lstrike/common, fstrike, estrike,
  dstrike, cstrike, valve). `red` and `crom` are only in `gfx_*.pak`.
* Without the `.txt` files the retail cube names of `@000`-`@008` are used. Without the TGA files the texture is drawn
  without the map.
* The **First Person View Angles** box in the **Model Display** tab (Weapon Origin view) turns the view like the game
  does, to see how the chrome reflects at different angles.

### Model JSON and sprites (`models/`, `sprites/`)

The game keeps a model's JSON (`bindSpr`, `bindTex`, `fadeTex`, `colorTex`, `uvScroll`) as `models/<model name>.json`
(295 of them in `tbl_00000.pak`). The viewer reads `<model>.json` next to the model first, then `models/<name>.json`
through the search above. Sprites named by `bindSpr` are found the same way, so keep `sprites/` next to the viewer or
in the game tree. Some effects need it: `v_radiant.mdl`'s `$0a_radiant_v_round.bmp` is only a stand-in that draws as a
black square without the JSON and `sprites/ef_radiant_v_round.spr`.

### External textures (`models/`, `models/texture/`)

* **`$` textures**: like the game, a texture whose name starts with `$` is replaced by `<model folder>/<name>.tga`
  (the name with its extension changed to `tga`), then `models/<name>.tga` through the search. The game has 160 of
  them (for example `models/$0a_ef_sfboomerang6_smoke.tga`).
* **`#WWWHHH` textures** (hands, for example `#512512CSO_Girl_Hand_long.bmp`): a small placeholder in the model. The
  image is read from the model's folder first (with and without the `#WWWHHH` part), then from `models/texture/<name>`.
  BMP, TGA and DDS (BC7 or uncompressed) are read; a `.dds` name also finds a `.bmp` or `.tga`. The hand images are in
  `c/d/e/fstrike.nar` and `models_00009`/`00010`/`00022.pak`, under `models/texture`.

### Player animations (`.seq`)

Player models keep most of their sequences in `<model>1.seq`, `<model>2.seq`, ... next to the model. Keep them next to
the `.mdl`: they are loaded in order until one is missing and added after the model's own sequences.

### Client configs (`client/`)

Some view model effects are set up by `client.dll` code, not by game data: the view model parts (a second model drawn
over the view model) and the bodypart UV scroll. The viewer reads them from `<model file name>_client.json`, next to the
model first, then `client/` through the search. All the setups found in the x64 `client.dll` are in
[bin/client](bin/client) (see its [README](bin/client/README.md) for the format and where each comes from); the
**Client Data** tab edits them and saves a json next to the model.

### Weapon paints (`weaponpaint/`)

The **Weapon Paint** tab lists the weapon paints the game can put on the loaded model; picking one replaces the model
textures it lists with the paint's images (view model parts are painted from their own rows). With a CSO install as
game configuration, the paints come from the game's tables (`resource/WeaponPaint/WeaponPaint_Texture.csv`,
`resource/Item.csv`, `resource/cso_<language>.txt`) unless a `<model file name>_weaponpaint.json` is next to the model
or in `weaponpaint/` of its folders. Otherwise they are in `<model file name>_weaponpaint.json`, next to the model
first, then `weaponpaint/` through the search, made with the converter (see [Tools](#tools)). The images are game files (`resource/WeaponPaint/texture/*.bmp` in
`resource_00002.pak`-`resource_00008.pak` and the `.nar` archives), found next to the model by file name or by their
game path.

```json
{
  "model": "v_ak47.mdl",
  "paints": [
    { "id": 745, "name": "WeaponPaint1", "title": "레드썬더 도색도안",
      "textures": [ { "index": 0, "file": "resource/WeaponPaint/texture/ak47_redlight_v.bmp" } ] }
  ]
}
```

`index` is the model texture (0-based) that the image replaces. A `$` in the image name sets the `$` render state and an
`@NN` token the environment map, as in model texture names.

### Character hands (`character_hands.json`, `gfx/tattoo/`)

In game, the view model's hand textures (`cso_highq_hand__long_512`, `cso_highq_hand_512`, `cso_girl_hand_long`,
`cso_girl_hand`, `hand`, also with `#WWWHHH`) show the player's character or tattoo:
`gfx/tattoo/<resource>_<type>.tga`. The **Hands** tab picks the character. With a CSO install as game configuration,
the list comes from the game's tables (`gfx/tattoo/tattoo.cso`, `resource/Item.csv`, `resource/cso_<language>.txt`)
unless a `character_hands.json` is in the model's folder or its parents. Otherwise the list and hw.dll's hand table are
in `character_hands.json` (the model's folder and its parents, then next to the viewer), made with the converter (see
[Tools](#tools)). The images are in `gfx_00012.pak` (122 files) and `gfx/tattoo/` in `cstrike.nar`,
`dstrike.nar`, `estrike.nar` and `fstrike.nar`; most are 8-bit colour-mapped TGAs.

## Tools

* **`tools/gen_skin_configs.py`**: the weapon paint and tattoo converter. It builds `weaponpaint/*_weaponpaint.json`
  from `WeaponPaint_Texture.csv` and `character_hands.json` from `gfx/tattoo/tattoo.cso` (TEA encrypted) and hw.dll's
  hand table, with names from `Item.csv` and `cso_koreana.txt`:

  ```
  python -I tools/gen_skin_configs.py <extracted game files> bin
  ```

  `<extracted game files>` must hold, at their game paths, `lstrike/common/resource/WeaponPaint/WeaponPaint_Texture.csv`
  and `lstrike/common/gfx/tattoo/tattoo.cso` (`tbl_00000.pak`), and `lstrike/locale_kr/resource/Item.csv` and
  `cso_koreana.txt` (`kr2_00000.pak`). Optional `pak_list.txt` / `nar_list.txt` (listings of every archive) note which
  tattoo files exist. The output folder is the viewer's folder (`bin/`) or a game tree.
* **`tools/scan_client_dll.py`**: reads an x64 `client.dll` (static only) and lists the bodypart UV scroll calls with
  their values and weapon classes, and the view model parts models with the functions that load them: the data of
  `bin/client/*_client.json`. Guide, with the tools it needs: [docs/client-dll-extraction.md](docs/client-dll-extraction.md).

  ```
  python -I tools/scan_client_dll.py <copy of Bin/client.dll>
  ```

## Building

CMake project for 32-bit Windows (Visual Studio 2019 or later, or Ninja with the MSVC x86 tools). Clone with
submodules (`git submodule update --init --recursive`: OpenAL and wxWidgets in `external/`). The viewer is built as
`bin/CSOMV.exe`.

# License

This includes code copyrighted by Id Software and Valve Software, included in their SDK. It is included without the intend to infringe on any rights.
All code is redistributed freely.

All of the code in this repository may be used in other projects provided that the author(s) is/are credited.
