# Game configurations

The toolchain supports the use of game configurations. These allow the tools to access game and mod specific content.
They are edited in **Tools > Options > Game Configurations**; the **Active Configuration** is the one the viewer uses.

A configuration works in one of two ways, depending on its base path:

* **CSO install**: the base path is a Counter-Strike Online install. Files are read straight from the game's `.nar` and
  `.pak` archives, as the game finds them. See [CSO install](#cso-install).
* **GoldSrc game**: any other base path. Since the SteamPipe update, GoldSource games use a new directory structure for
  addon, hd and downloaded content; this configuration enables the toolchain to access game content in these
  directories.

## Available options

A single game configuration currently contains the following options:

Option | Description
------ | -----------
Name | Each configuration has a name. This name is unique and identifies the configuration.
Base path | The base path points to the root game directory, for example "common\Half-Life", or to a CSO install folder (the one that holds `Data`).
Game directory | The game directory. Typically this is "valve". Not used (greyed out) for a CSO install.
Mod directory | The mod directory. This can be left empty if the configuration is meant to be used for the game itself. Not used (greyed out) for a CSO install.
Locale (CSO install) | Only for a CSO install: the locale of the language files, for example "kr" for `lstrike/locale_kr` (packages) and `cstrike_kr.nar`. The list holds the locales found in the install's archives; any other value can be typed. Leave it empty to use the common files only.

## CSO install

A base path is a CSO install when it has a `Data` folder that holds `Data/Packer` (the `.pak` packages) or at least one
`.nar` file. `Bin` is not needed. The panel then shows *"CSO install: files come from the game's .nar / .pak archives,
game and mod directories are not used."*

When the configuration becomes active:

* Only the archive indexes are read (about 0.2 s for the 130 packages and 6 NARs of a KR install, 72,821 files). A file
  is read when it is needed and copied to `%TEMP%/CSOMV-archives/<install>`, so every loader reads it like a plain file.
* A file is found like the game finds it (FileSystem_Nar.dll as hw.dll sets it up): per search folder in the order
  `fixtrike`, [`lstrike/locale_<locale>`, `cstrike_<locale>.nar`], `lstrike/common`, `fstrike`, `estrike`, `dstrike`,
  `cstrike`, `valve`, `resource`; packages before NARs in each folder, and the first package by file name wins a
  duplicate; then the loose file under `Data`. Loose files in `Data` do not override the archives.
* File > **Load Model from Game Archives** (Ctrl+G) lists every file the game can see, and opens or extracts them.
* A model opened from the archives takes its related files (`.seq`, `T.mdl`, textures, materials, environment maps,
  sprites, sounds) from the archives only. A model opened from disk takes them from its folder and the viewer's `data`
  folder first, then from the archives (see "Where files are searched" in the README).
* `materials/common.json`, the sounds of animation events, the **Character Hands** tab's characters (`gfx/tattoo/tattoo.cso`,
  `resource/Item.csv`) and the weapon paints (`WeaponPaint_Texture.csv`) are read from the archives (a copy in the viewer's
  `data` folder overrides them); no extracted copies or converted json files are needed. Changing the configuration reads these tables again.
* The game's `weapons/*.json` (weapon ids and model variants that hw.dll adds at run time, shown in the **Weapon State**
  tab) are listed from the archives only, as hw.dll lists them.

The locale also picks the language of the item titles, from `resource/cso_<language>.txt`: `kr` = `koreana`, `na` =
`english`, `tw` = `tchinese`, `cn` = `schinese`, `jp` = `japanese`. Only `kr` has been checked against a real install.

The command line tool `csoarc` (`src/libs/csoarchive`) shows the same view of an install: `csoarc mount <install root>`
lists the mounted archives, search folders and locales, and `csoarc find <install root> <locale> <name>` tells which
archive a file comes from.
