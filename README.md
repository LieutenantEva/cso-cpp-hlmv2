# CSO Model Viewer

A model viewer for Counter-Strike Online, based on Half-Life Model Viewer 2.10. It opens studio models of versions 10,
20 and 21 (ICE encrypted) and 2026, with their `.seq` animation files, and draws them as the game does: texture
materials, environment maps, bound sprites, view model parts, weapon paints and character hands. See
[CHANGELOG.md](CHANGELOG.md) for what each version adds.

## Game files

Most of what the game shows on a model is not stored in the `.mdl`: it comes from other game files (materials,
shaders, cube maps, sprites, hand textures, tables). The viewer reads them like the game, so it needs those files
either in the game's archives (see below), next to the model, or in the viewer's `data` folder.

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
  sounds) from the archives only. A model opened from disk takes them from its folder and the viewer's `data` folder
  first, then from the archives, so a model and its files can be tried out before they are packed (see below). Loose
  files inside the install's `Data` folder do not override the archives.

The readers are in [src/libs/csoarchive](src/libs/csoarchive/README.md) (portable C++17, with a command line tool).

### Where files are searched

A game file such as `shader/env.txt` or `models/v_ak47.json` is looked for, and the first one found is used:

1. next to the opened model, by its file name only (`<model folder>/env.txt`);
2. in the viewer's `data` folder at its game path (`data/shader/env.txt`): your own files, outside any archive root;
3. in `data/<archive root>/` at its game path, per archive root in the game's order: `fixtrike`, the locale root
   (`lstrike/locale_<locale>`, with a CSO install mounted), `lstrike/common`, `fstrike`, `estrike`, `dstrike`,
   `cstrike`, `valve`, `resource`. Files extracted with `csopak` / `nartools` keep their root folder, so extract into
   `data` (`common_00000.pak` -> `data/lstrike/common/...`, `fstrike.nar` -> `data/fstrike/...`);
4. only if none of these has it, in the game archives, when the active game configuration is a CSO install.

So files on disk override the game's archives: a model and its files can be tried out without repacking. A model
opened from the game archives skips steps 1 to 3. A file that is opened explicitly (File > Load Model) is used as
picked.

Encrypted game files (`.cso` tables and `.jsoo` json, TEA) have top priority. Only when the encrypted file is found
at none of these steps (not even in the archives) is a plain file of the same name, `.csv` or `.json`, looked for
the same way, and read without decryption. So a plain `tattoo.csv` is used without the game's `tattoo.cso`, for
example with no CSO install; to override the game's table, put an encrypted `tattoo.cso` in `data`. The game itself
has no such fallback.

The viewer's `data` folder (`<folder of CSOMV.exe>/data`) is not the install's `Data` folder (the `.nar` files and
`Data/Packer`): that one is only read through the archives. The viewer ships no game files; `data` only holds what you
extract or make, and the viewer's own json in `data/csomv/`.

### The viewer's `data` folder

```
CSOMV.exe
data/
  csomv/
    engine_handtextures.json             hand texture table: how to read it from hw.dll, fallback records (shipped)
    engine_weapondata.json               weapon ids hw.dll loads: signatures, fallback ranges (shipped)
    clients/<model>.client.json          fire sounds, shells, smoke, effects, view model parts (client.dll; shipped)
    servers/<model>.server.json          weapon sounds the server plays (mp.dll; shipped)
    engines/<model>.engine.json          model variants: skin models (hw.dll; shipped)
    engines/<sprite>.spr.engine.json     sprite origins the engine changes (hw.dll; shipped)
    weaponpaints/<model>.weaponpaint.json  weapon paints (converter output, optional)
  <game path>                            your own game files, e.g. data/materials/common.json
  lstrike/common/<game path>             extracted from common_*.pak / tbl_*.pak, e.g. materials/common.json
  fstrike/<game path>, cstrike/...       extracted from the .nar files
```

`<model>` is the model's file name without extension (`v_ak47`); any model name works, no `v_` prefix is needed. Game
files the viewer reads: `materials/common.json`, `shader/@000.txt`-`@008.txt`, `shader/env.txt`,
`gfx/env/<cube>{rt,bk,lf,ft,up,dn}.tga`, `gfx/tattoo/*`, `models/<model>.json`, `models/$<name>.tga`,
`models/texture/#WWWHHH<name>.bmp`, `sprites/*.spr`, `resource/WeaponPaint/texture/*.bmp` and the tables below.

### Materials (`materials/common.json`)

Texture names carry the render state: a `$` prefix `$` b1 b2, where b1 bit 0 is back face culling and bit 1 depth
writes, and b2 is `0` (no blending), `a` (alpha blending) or `b` (additive). Every `$` texture is drawn fullbright.
Blended textures are drawn after all solid meshes of the model.

The game overrides some of them in `lstrike/common/materials/common.json` (`tbl_00000.pak`), found like any game file
(`common.json` next to the model, `data/materials/`, `data/lstrike/common/materials/`, then the archives). Its
`Materials` entries, keyed
`models/<path>.mdl/<texture name>`, set `CullMode` (`Front`, `Back`, `Off`) and `BlendMode` (`Opaque`, `Translucent`,
`Additive`). An entry is used when the loaded model's path ends with the key's model path; otherwise it is matched by
the model's file name, so a model copied to any folder still gets its entries.

### Shaders and environment maps (`shader/`, `gfx/env/`)

"Gold chrome" textures have a `@NNN` token in their name (`$20@003...`, `@004...`). The token selects
`shader/@NNN.txt`, whose `env` row names a cube map in `shader/env.txt`; the cube's faces are
`gfx/env/<name>{rt,bk,lf,ft,up,dn}.tga`. The texture is drawn as lit texture times the reflected cube map, like the
game's `mdlrender.fs`.

* With a CSO install they come from the archives. Without one, extract `shader/@000.txt`-`@008.txt`, `shader/env.txt`
  and the 9 retail cubes in `gfx/env/` into `data/<archive root>/`; cubes with the same name in several roots are then
  taken in the game's order, like the game. `red` and `crom` are only in `gfx_*.pak`.
* Without the `.txt` files the retail cube names of `@000`-`@008` are used. Without the TGA files the texture is drawn
  without the map.
* The **First Person View Angles** box in the **Model Display** tab (Weapon Origin view) turns the view like the game
  does, to see how the chrome reflects at different angles.

### Model JSON and sprites (`models/`, `sprites/`)

The game keeps a model's JSON (`bindSpr`, `bindTex`, `fadeTex`, `colorTex`, `uvScroll`) as `models/<model name>.json`
(295 of them in `tbl_00000.pak`). The viewer reads `models/<name>.json` through the search above, so `<name>.json`
next to the model comes first. Sprites named by `bindSpr` are found the same way (archives, or `sprites/` under
`data`). Some effects need it: `v_radiant.mdl`'s `$0a_radiant_v_round.bmp` is only a stand-in that draws as a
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

### Client, server and engine data (`data/csomv/clients/`, `servers/`, `engines/`)

Much of what a weapon plays and shows is set up by the game's code, not by game data: fire sounds, shells, gun smoke, sprites
and sounds of a sequence, view model parts (a second model drawn over the view model), bodypart UV scroll (`client.dll`),
reload and launcher sounds (`mp.dll`), and model names drawn with another model (`hw.dll`). The viewer reads them from
`<model>.client.json`, `.server.json` and `.engine.json`: next to the model first (not for a model opened from the archives),
then in `data/csomv/`. There is no other fallback. A view model part or an attached model reads its own client and server files too, and a
sprite's `<sprite>.spr.engine.json` (the origin hw.dll gives `flame3.spr`) is read from `data/csomv/engines/` only. The formats, and where the data comes from, are in the READMEs of
[clients](bin/data/csomv/clients/README.md), [servers](bin/data/csomv/servers/README.md) and
[engines](bin/data/csomv/engines/README.md).

The CSO **Weapon State** tab picks the model variant, the weapon id and the state the effects see (mode, ammo...); **Events &
Effects** lists what the data plays. The json is read only: the CSO **View Model Parts** and **Textures** tabs change
the parts and the scroll speeds live, without saving; **File > Reload Model** reads the json again. To change a
setup for good, edit the json (or put a copy next to the model).

### Weapon paints (`data/csomv/weaponpaints/`)

The **Weapon Paint** tab lists the weapon paints the game can put on the loaded model; picking one replaces the model
textures it lists with the paint's images (view model parts are painted from their own rows). Paints the Misc tab's
weapon may not take (see [server metadata](bin/data/csomv/metadata/README.md)) are left out unless **Ignore item id
mapping**, next to **Reload**, is checked. The first of these is used:

1. `<model>.weaponpaint.json` next to the model (not for a model opened from the archives);
2. `data/csomv/weaponpaints/<model>.weaponpaint.json` (where the converter writes, see [Tools](#tools));
3. the game's tables (`resource/WeaponPaint/WeaponPaint_Texture.csv`, `resource/Item.csv`,
   `resource/cso_<language>.txt`), each found in `data/`, `data/<archive root>/`, then the archives.

The images are game files (`resource/WeaponPaint/texture/*.bmp` in `resource_00002.pak`-`resource_00008.pak` and the
`.nar` archives), found like any game file.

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

Which weapons may take a paint: the game server sends that list (hw.dll `Packet_Metadata`, metadata index 6: per weapon
item number, Item.csv `;ID`, its paint item numbers), and it replaces `resource/WeaponPaint/WeaponPaint_ItemID.csv`, of
which only an old copy with 9 weapons is in the archives. The viewer reads a capture of that list from
`data/csomv/metadata/WeaponPaints.json` (shipped, see its [README](bin/data/csomv/metadata/README.md)), else the game's
`WeaponPaint_ItemID.csv`. A paint the list names stays only on the weapons (the **Weapon State** tab's in-game id) whose
row has it, e.g. `WeaponPaintTranslucent` (9260) on M134 Blank (607) but not on M134 (59); a paint it never names stays
on every weapon whose model has its textures.

### Character hands (`gfx/tattoo/`)

In game, the view model's hand textures (`cso_highq_hand__long_512`, `cso_highq_hand_512`, `cso_girl_hand_long`,
`cso_girl_hand`, `hand`, also with `#WWWHHH`) show the player's character or tattoo:
`gfx/tattoo/<resource>_<type>.tga`. The **Character Hands** tab picks the character. The hand textures and their types
(`MaleLong`, `MaleShort`, `FemaleLong`, `FemaleShort`, `MaleOrg`: file suffix, coordinate size) are hw.dll's table, read
from the mounted install's `Bin/hw.dll` (read only) as `data/csomv/engine_handtextures.json` describes, else that
file's fallback records ([engines README](bin/data/csomv/engines/README.md)). The list of characters and tattoos is
shared by all models and comes from the game's tables (`gfx/tattoo/tattoo.cso`, `resource/Item.csv`,
`resource/cso_<language>.txt`), each found in `data/`, `data/<archive root>/`, then the archives. The images
are in `gfx_00012.pak` (122 files) and `gfx/tattoo/` in `cstrike.nar`,
`dstrike.nar`, `estrike.nar` and `fstrike.nar`; most are 8-bit colour-mapped TGAs.

## Tools

* **`tools/gen_skin_configs.py`**: the weapon paint converter. It builds `data/csomv/weaponpaints/*.weaponpaint.json`
  from `WeaponPaint_Texture.csv`, with names from `Item.csv` and `cso_koreana.txt`. Files that exist are kept (they may
  be hand edited); `--overwrite` replaces them. A CSO install game configuration does not need them: the viewer reads
  the same table from the archives. Character hands need no converter output.

  ```
  python -I tools/gen_skin_configs.py [--overwrite] <extracted game files> bin
  ```

  `<extracted game files>` must hold, at their game paths, `lstrike/common/resource/WeaponPaint/WeaponPaint_Texture.csv`
  (`tbl_00000.pak`), and `lstrike/locale_kr/resource/Item.csv` and `cso_koreana.txt` (`kr2_00000.pak`). The last
  argument is the viewer's folder (`bin/`); the files go to its `data/csomv/`.
* **`tools/scan_client_dll.py`**: reads an x64 `client.dll` (static only) and lists the bodypart UV scroll calls with
  their values and weapon classes, and the view model parts models with the functions that load them: the
  `bodypartEffects` scroll entries and `viewModelParts` models of `bin/data/csomv/clients/*.client.json`. The rest of
  the client, server and engine data (fire events, sequence effects, variables, variants) is read from the decompiled
  dlls by hand. Guide, with the tools it needs: [docs/client-dll-extraction.md](docs/client-dll-extraction.md).

  ```
  python -I tools/scan_client_dll.py <copy of Bin/client.dll>
  ```
* **`tools/scan_hw_dll.py`**: reads an x64 `hw.dll` (the engine; static only, opened read only) and prints its GoldSrc
  build number (days since Oct 24 1996 of its compile time string; builds are named by it). By default it then prints
  the weapon ids its `weapons/*.json` loader enables, with the signatures of `bin/data/csomv/engine_weapondata.json`:
  the same scan the viewer makes of the mounted install's `Bin/hw.dll` at load. After a game patch, `--write` stores the
  ids as the file's fallback ranges (used when no signature matches), labelled "hw.dll build <N>" (`--build` replaces
  the label); a new layout of the switch needs a new signature in the file ([engines
  README](bin/data/csomv/engines/README.md)). `--skins` rebuilds the static skin model table (alias, base model, texture
  prefix) from the code that builds it and compares it with `bin/data/csomv/engines/*.engine.json` (`--list` prints it).
  `--hands` reads the hand texture table as the viewer does, with `bin/data/csomv/engine_handtextures.json`, and
  compares it with the file's fallback records (`--write` refreshes them).
  Standard library only; `--skins` needs `capstone`. Guide: [docs/hw-dll-extraction.md](docs/hw-dll-extraction.md).

  ```
  python -I tools/scan_hw_dll.py <copy of Bin/hw.dll> [--write [--build "<label>"]]
  python -I tools/scan_hw_dll.py <copy of Bin/hw.dll> --skins [--list]
  python -I tools/scan_hw_dll.py <copy of Bin/hw.dll> --hands [--write [--build "<label>"]]
  ```
* **`tools/scan_mp_dll.py`**: reads an x64 `mp.dll` (the server; static only, opened read only) and prints the knife tables
  per knife type: models (v, p, alternative v / p, player animation) and the samples CKnife's shared code plays (draw,
  miss, wall, stab, slash hit). It then lists knife models no json names and row samples none of the model's jsons name
  (with `--models <extracted v_*.mdl folder>`, samples the model's own sequence events play are not listed). Helpers
  that play other samples from their own code are not in the tables. Standard library only. Guide:
  [docs/mp-dll-extraction.md](docs/mp-dll-extraction.md).

  ```
  python -I tools/scan_mp_dll.py <copy of Bin/mp.dll> [--list] [--type N] [--models <folder>]
  ```

## Building

CMake project for 32-bit Windows (Visual Studio 2019 or later, or Ninja with the MSVC x86 tools). Clone with
submodules (`git submodule update --init --recursive`: OpenAL and wxWidgets in `external/`). The viewer is built as
`bin/CSOMV.exe`.

# License

This includes code copyrighted by Id Software and Valve Software, included in their SDK. It is included without the intend to infringe on any rights.
All code is redistributed freely.

All of the code in this repository may be used in other projects provided that the author(s) is/are credited.
