# Changelog

### V4.1

#### Weapon paints

* **Server paint lists**: `data/csomv/metadata/WeaponPaints.json` (new, shipped) is a capture of the weapon paint lists the game server sends (hw.dll `Packet_Metadata` index 6, which replaces `WeaponPaint_ItemID.csv`: the archives only have an old copy with 9 weapons). The Weapon Paint tab now leaves out a listed paint for every weapon whose row lacks it (237 weapons listed): `WeaponPaintTranslucent` (9260) is offered for M134 Blank (607) and the other blank weapons, no longer for M134 (59). Without the file the game's csv is used as before; another `Version` than 1 is reported and not used.
* **Ignore item id mapping** (new checkbox next to **Reload**, Weapon Paint tab): lists the paints the weapon's paint list leaves out too, for weapons newer than the capture (vsk94w 760 has no row). The line under the list still counts them, marked "shown: item id mapping ignored". Shared by every model, not saved.

#### Engine data

* **Weapon ids read from hw.dll**: hw.dll's `weapons/*.json` loader only keeps the ids its switch on `ingameID` has a case for (a new weapon's json can ship before the hw.dll that enables it). The viewer used to have that list built in; it now scans the mounted install's `Bin/hw.dll` (opened read only, never written) with the signatures of `data/csomv/engine_weapondata.json` (new): a byte pattern plus field offsets, counted only when the switch's default case logs "Not Enabled %s.". Without a match or a hw.dll it uses the file's fallback ranges, with a warning. The log names the source and the hw.dll's **GoldSrc build number** (from its compile time string, as oxiKKK's goldsrc-buildnumber-extractor reads it; license in `licenses/goldsrc-buildnumber-extractor/`). Builds are named by it: the samples are build 10977, the 2026-12 patch build 11002.
* **Hand texture table read from hw.dll**: the 5 hand texture records (`MaleLong` ... `MaleOrg`: texture name, `gfx/tattoo` suffix, coordinate size) were built into the viewer. They are now read from the mounted install's `Bin/hw.dll` (read only) with the anchor and record layout of `data/csomv/engine_handtextures.json` (new), else from the file's fallback records; the log says which. Same table in builds 10977, 11002 and 11016.
* **`character_hands.json` is gone**: while it existed it hid newer game tables. The viewer reads the characters and tattoos from the game's tables only (`gfx/tattoo/tattoo.cso`, `Item.csv`, `cso_<language>.txt`, also from `data/`), and `tools/gen_skin_configs.py` writes the weapon paint json only. Delete an old `data/csomv/character_hands.json`: it is not read.
* **hw.dll build 11016** (KR 2026-12-22 patch) enables 763 (mp7a1Ddn) and 764 (linkattacksgdn): new fallback ranges, and engine files for the variants' base models (`DMP7A1dn` -> `DMP7A1`, `linkattacksgdn` -> `linkattacksg`, drawn with the base textures). Neither v_ model is in the archives yet.

#### Server data

* **lightningmelee** (knife type 137 of build 11002; build 10977 predates it, so its json was a stub): the client json has the idle loop (idle1 / idle2 with `gaugeFull` / idle3 on the B-mode sequences); the server json (new) has the deploy draw, the slash1 / slash2 combo with the draw and `slash_end.wav` after it (variable `drawAfter`), the B-mode shot and the knife row's hit / wall sounds (dualsword_hit1-3, mastercombat_wall; ASSUMED on each attack). Not found: the B-mode switch, and what plays exp1-3 / exp_idle and the Bhit models.
* **giantknife** (snap blade, TW 4032; knife type 38, only in the TW dlls of build 10987): server json (new) and client json from the TW mp.dll / client.dll. Primary: midslash2 / midslash3 (an attack at once and again 0.4 s later), midslash1 every fifth swing (one attack, double damage); every body in the cone plays giantknife_midslash1/2, else a trace (giantknife_miss, mastercombat_wall). Secondary: stab, a single-target trace 0.4 s later. The six giantknife*.spr belong to the HUD, not the view model.

#### Tools

* **`tools/scan_hw_dll.py`** (new): prints a hw.dll's GoldSrc build number and the weapon ids its loader enables, with the same signatures as the viewer; `--write` refreshes the fallback ranges after a patch, `--skins` checks `engines/*.engine.json` against hw.dll's static skin model table. Guide: `docs/hw-dll-extraction.md`.
* **`tools/scan_mp_dll.py`** (new): reads mp.dll's knife model and sound tables per knife type and lists the knife models and row samples the melee jsons leave out. Guide: `docs/mp-dll-extraction.md`.
* **`tools/scan_hw_dll.py --hands`**: reads the hand texture table as the viewer does and compares it with `engine_handtextures.json`'s fallback records (`--write` refreshes them).
* **`tools/scan_client_dll.py` finds the SetBodyPartUVScroll slot itself**: KR build 11016 moved it from `+0x828` to `+0x830` (one more virtual function), so the fixed default found no calls. It now tries the slots within `0x40` of `0x828` and keeps the one whose calls pass constant bodypart, u and v; `--vfunc` still overrides. KR 10977, 11002, 11016 and TW 10987 give the same 11 calls and values, so the client jsons stand.

#### Fixes

* **VSK94w (760) loads**: hw.dll build 11002 enables id 760, which the built-in list (build 10977) dropped. VSK94w is now a variant of `v_vsk94.mdl` (`v_vsk94w.mdl`, `blank_` textures) with its own In-game id.

### V4.0

#### Tabs: Weapon State and Events & Effects

* The control panel has **two root tabs**. **GoldSrc**: Display, Model Data, Flags, Bodyparts, Bones, Attachments, Hitboxes, Textures, Sequences. **CSO**: Model Info, Weapon State, Events & Effects, View Model Parts, Textures, Weapon Paint, Character Hands, Misc. The last open tab is remembered as before.
* **Weapon State** (new): which weapon the model stands for. **Variant** picks a model name drawn with this model (hw.dll's skin models: renamed textures), **In-game** the weapon id (named from `Item.csv`). Below them the inputs of the weapon's code: **Model** (the weapon, a part or an attached model), **Variable** and its **Value**, with the variable's note. **Auto** follows the sequence, else the default; a picked value is marked `*` on the value's variable and model, and **Reset all** goes back to Auto everywhere.
* **Events & Effects** (new): a read-only list of everything the client (client.dll) and server (mp.dll) data plays for the model, its parts and its attached models: what triggers it, its condition and settings, and the full note of the selected row.
* **Stop Sounds** (Events panel of the Sequences tab) stops every playing sound and the weapon's idle sound.
* **Restart Sequence** also restarts the view model parts and the sequence's effects (attached models), not only the frame.
* **Hand-view orientation** (Misc tab) replaces the Left Hand View checkbox: a dropdown for the game's `cl_righthand`, as CS 1.6 describes it. CSO gun models are made left handed, melee weapon models right handed. **-1: Default** (the viewer's start): guns left, knife right, every model as stored. **0: Left**: every weapon left, melee weapons mirrored. **1: Right**: every weapon right, guns mirrored, as CSO draws its weapons. A mirrored model is drawn without backface culling, as the game does. A console value outside -1 to 1 shows as the nearest item.
* **Named modes and channels** (Events & Effects tab): the settings column shows each `mode` by name in place of its number: sound once / repeat / stop, shell / shotgun shell, the puff smoke sets (black smoke to scale 9 / 1, wall puff, pistol smoke, rifle smoke), `weaponFire` normal / flash only / shot without flash / empty sound, `spriteRemove` all / non-persistent. A sound's `channel` shows its CHAN_* name (auto, weapon, voice, item, body, stream, static). Smoke puffs inside an event are named too, `when` tests stay as written, and numbers without a name stay numbers.

#### Data json: one layout for the three files

* The shipped `clients/`, `servers/` and `engines/` json files have **one layout**: `metadata` (version, type, note) and `models`, the settings per model path. **The old layout is not read any more** (a warning in the log): convert your own files, see the README in each folder. Names in the older notes below (`sequenceEffects`, `shotSequences`, `muzzleSkipEvents`, `weaponId`...) are the old layout's.
* The files of a model are **combined**: events and effects are put together (client first), weapon ids are one set. A **variant** (`basePath`) uses the settings of its base model and can replace any of them.
* `weaponFire` events say what a shot is, in place of five separate lists; the empty sound, extra flashes and shots of sequences without a muzzle event are its modes.
* **Several repeated sounds** can run at once, told apart by sample and channel; one without an interval repeats at its own length. Every step and event can have a `delay`.
* **Attached models** are shown only while their `when` holds, and a standalone one (the mgsm launcher) plays the state that holds. Bodypart scroll and tint can depend on variables.
* **Every CSO view model has data**: the `v_` models without a json got one (109 client, 78 server, 55 engine files): the zombie claw skins (`v_knife_<skin>`, `_host`; class from `ZombieSkinItem.csv` / `ZombieSkinBase.csv`), the zombie bomb skins, gun skins (`d3a3` / `d3f3`, `paintgs18`, `scar_limit` / `xm8_limit`, ...), `c4`, `sbmine`, `patroldrone`, `scHandF`, the transform gun slash models and the emote view models. Copies of a base weapon's data whose game code is not found are marked ASSUMED in their note. Only the Half-Life models (`v_gauss`, `v_357`, `v_egon`...) are left without.

#### Client effects

* **Muzzle flash styles**: a view model muzzle option with a style digit (thousands) makes the moving sprites the engine makes instead of a flash, such as the guitar's **music notes** (`v_guitar`: notes circling up on every fifth shot and on reload, a treble clef on draw). Styles 1 and 4 circle and rise for 1 s on every fifth shot, style 2 rises for 0.8 s, style 3 stays for 0.5 s; other styles draw the plain flash, as hw.dll does.
* **Muzzle flashes from the model**: every muzzle event (5001, 5011 ... 5191) now flashes as the game does, from the event's own option, also on models without client data (e.g. `v_357`, `v_dbarrel`'s second barrel, player models); the client json `muzzle` list is gone (it only repeated the model). +10000 (view model styles) applies in the Weapon Origin view. Per weapon offsets the client adds are the json's `muzzleOptionAdd` / `muzzleSkipEvents`. Fire sounds play at every muzzle event of the model.
* **Data-driven fire sounds**: the client json's free-text sound `condition` is replaced by `variables` (the fire handler's inputs: event args `bparam1`/`bparam2`, random rolls, the weapon's mode) and a `when` test per sound; the viewer no longer has any weapon rule of its own (the silencer guess, sequence labels with `unsil`, is now a `bySequence` rule in the json). The Weapon State tab lists the settable variables (e.g. silenced / not silenced, m134 normal / ex, scar L / H / A); "Auto" follows the sequence, else the json's default. Random picks (m4a1, galil, famas unsil-1/-2, anaconda ana-1/-2) now play one sample per shot instead of all of them, and the dual kriss plays one gun per shot. Mappings checked against the client.dll handlers.
* **Special effect events** (`#` options): a client event (5000 and up) whose option starts with `#`, such as `v_ignitebomb`'s fuse fire `#I331 S0.03 R0 F0 P30 T999 A1 L0 O0 X0 U`, now draws the sprite the engine draws for it (hw.dll `R_MuzzleFlash2`), read from the option alone: `I` sprite `muzzleflash<I>.spr`, `S` scale, `R` roll, `F` random start frame, `P` frame rate, `T` life (998 and more with `A` and no `L`: one play of the frames), `A` animate, `L` loop, `D` alpha blend instead of additive, `X` follow that attachment, `U` drawn over the model. It starts at attachment (event - 5000) / 10 and replaces the event's numeric muzzle flash. `E` (alternate sprite for a per-entity value the viewer does not have), `H`, `Q` and `O` are read and left out.
* **Repeated client events dropped**: like the client (`HUD_StudioEvent` first calls `sub_181441A10`), a client event (5000 and up) with the same event number and frame as one less than 1/30 s old is ignored, so a model that has the same muzzle event twice on a frame (`v_ump45`: two 5001 at frame 0 in each shoot sequence) flashes and sounds once per shot instead of twice. The 1/30 s is game time at the animation speed (Sequences tab), so a faster or slower animation drops the same events as the game; the FPS setting does not change it.
* **Ejected shells**: guns whose client json has `shells` now eject their shell at each shot, as the game's fire handler does for the local player: `EV_GetDefaultShellInfo`'s random velocity (sideways towards the screen's centre by `cl_righthand`, up, forward), the handler's start attachment and velocity scale, and `EV_EjectBrass` / `R_TempModel`'s random spin and body, 2 s life and gravity (no world to bounce on). Done for the 28 restart files with a fire event so far (m3, scout, awp and awp_xmas eject nothing when firing).
* **Shots without muzzle events**: client json `shotSequences` marks sequences whose start (and each loop) is a shot, for view models whose fire sequences have no 5001 event (v_mg36xmas, v_chainsawex): the fire sound, shell and gun smoke now play there too.
* **Weapon sequence effects**: a client json `sequenceEffects` list runs when the view model's sequence changes, as some weapons' client think does: sprites that follow attachments (the engine's attach effect, with its flags: one attachment, keep others, persistent, play once, random frame), their removal, and the weapon's repeating idle sound. `v_stickybomb` shows its red / green idle sparkles and the transform and hand sprites of each colour change with its idle sound; `v_y20s1grenade` repeats its idle sound every second until it is thrown.
* **Extra muzzle flashes are no shot**: client json `shotSkipOptions` lists muzzle options that only flash (the `125` second flash of `v_mg3` / `v_mg3desert` at frame 1); they no longer play the fire sound and eject a shell a second time.
* **Sideways-held guns' shells**: client json shell key `roll` (quarter turn of the view's right / up vectors, per `cl_righthand`) for handlers that swap those vectors before ejecting; `v_infinity` / `v_infinityex1` rapid fire (the `SP_shoot_*` sequences) now throws its shells up / down as the game does, single shots stay sideways.
* **Effect sprites' origin**: a sprite is drawn around its frame's own origin like hw.dll does, not always centered. A sprite can have engine data (`engines/<name>.spr.engine.json`, key `origin`): `flame3.spr.engine.json` holds the origin hw.dll uses for that name ([-32, 120] instead of the file's [-32, 64]), so the flames of `v_vulcanus9` stand on the blade's attachments as in game.
* **Shotgun reload sound**: `sequenceEffects` gained a `sound` step (one of several samples at random, with a pitch range) and `everyLoop` (run again each time the sequence starts over). `v_xm1014` and `v_anniv24xm1014` now play `reload1.wav` / `reload3.wav` at each `insert`, pitch 85-116, as the game's server weapon code does per shell (the client has the same code with the sound left out, so it was only precached). `v_m3`'s reload sounds come from its model events as before.
* **Sound channels**: sounds play on the game's engine channels (CHAN_AUTO, CHAN_WEAPON, CHAN_ITEM...) and follow hw.dll's channel picker: a sound on a named channel cuts the sound already on it (a CHAN_WEAPON fire sound cuts the previous shot's), CHAN_AUTO sounds overlap, and StopSound stops a sample only on its channel. Client json `channel` values are used now; mdl events use the channel their game handler plays on.
* **Timed server sounds**: a `sequenceEffects` `loopSound` step may give its own `channel`, `volume` and `pitch` range, for sounds the server's weapon code repeats on a timer while a sequence runs. `v_flamethrower` uses it: `flamegun-1.wav` every 0.9 s on CHAN_WEAPON during `shoot1`, then `flamegun-2.wav` at `shoot_end`.
* **Stopping a named sample**: a `sequenceEffects` `stopSound` step may name samples (`"stopSound": [ "weapons/waterpistol_idle.wav" ]`); they are stopped on the step's `channel` (default CHAN_AUTO) wherever they play from, mdl events included, as the game's StopSound does. `v_waterpistol` uses it: each shot cuts the idle sound, as its fire handler does. `"stopSound": true` still stops the idle sound.

#### Engine data

* **Skin models** (`data/csomv/engines/<model file stem>.engine.json`, settings made in hw.dll code; client.dll data stays in `clients/`): hw.dll's table of 333 model names without a file of their own (`v_19s1usas12.mdl` is `v_usas.mdl` with its textures renamed to `@19s1usas12_<texture name>`, white gold `v_m4a1wg_sr.mdl` is `v_m4a1.mdl` with `@sm4a1wg_`...) is extracted per base model (284 files, `v_`, `p_`, `w_`, `s_` and `d_` models). The Weapon State tab's **Variant** choice draws one: each texture whose renamed file exists in `models/texture/` is replaced, as the game's texture loader does; weapon paints and character hands still draw over it. Picking a weapon id that a skin model lists (e.g. M4A1 white gold 394) picks that skin model. Greyed out for models without engine data.
* **The weapon leads the paints**: the Weapon Paint tab's list is refilled for the Weapon State tab's weapon. Generic paints (those `resource/WeaponPaint/WeaponPaint_ItemID.csv` lists, keyed by the weapon's Item.csv `;ID`, not its InGameID) stay only for the weapons whose row lists them (M4A1 22 keeps WeaponPaint1-3, Eagle, Galaxy...; white gold 394 does not). With a skin model the paints are looked up as hw.dll `sub_1806FB640` does: under the skin model's name, else under the name in the model's header. Any model (and view model part) whose file name has no paints now also gets those of its header's name, as the game does (a renamed or copied model). A line under the list says what was left out.
* **Zombie bomb skins**: hw.dll also adds `v_zombibomb2_<skin>` as a variant (`@frogvari_` textures) of each `v_zombibomb_<skin>` / `_host` model of its zombie bomb table; 55 more engine files hold them.

#### Server data

* **Server json** (`data/csomv/servers/<model file stem>.server.json`, what mp.dll's weapon code plays; looked up like the client json: next to the model, then `data/csomv/servers/`): the server's `sequenceEffects` moved out of the client jsons, same format. 14 files: the shotgun insert reloads (`v_xm1014`, `v_anniv24xm1014`, `v_ksg12`, `v_m1887`, `v_m1887g`, `v_spas12`, `v_spas12desert`, `v_spas12ex`, `v_spas12ex2`), the launchers' fire sound (`v_m79`, `v_m79g`, `v_at4`, `v_at4ex`) and the flamethrower's timed fire sound. The viewer adds them after the client's entries, so both run as one list; what plays is unchanged. The Events & Effects tab lists them per sequence.
* **Schema type identifier**: every data json names its game file with a `type` key: `"client"` (client.dll, `clients/`), `"hw"` (hw.dll, `engines/`) or `"mp"` (mp.dll, `servers/`); all 1491 shipped files have it. A json whose type is not its kind's (e.g. a server file saved as `<stem>.client.json`) is not used and the log says why; a json without `type` is read as before.
* **Conditional sequence effects**: a `sequenceEffects` entry and each of its steps may have a `when`, the same tests as the fire sounds' (e.g. `{ "weaponId": 443 }` or `{ "weaponId": { "!=": 443 } }`), checked when the entry runs with the variables' values at that moment. Server files test the client json's variables. For weapons that share a model but play other sequence sounds (no shipped file uses it yet).

#### Fixes

* **Muzzle flash sprite numbers**: the engine loads `sprites/muzzleflash<index + 1>.spr`, so an option's sprite digit 1 is `muzzleflash2.spr` (the viewer showed `muzzleflash1.spr`, one sprite too low, e.g. a flame instead of the water gun's splash).
* **Sprites that are not square** (such as the 128x96 `rifle_smoke1-3.spr` of the gun smoke) are drawn right: the frame loader read the pixels column for row, which only works for square frames, so these showed as horizontal white streaks (and read past the frame data).
* **Model variants with Korean texture names**: picking a variant of a model with a Korean texture name (`v_m134`) closed the viewer. Texture names stored as cp949 bytes are now looked up in the game archives only.
* **View model parts follow the weapon's clock**: they stop when the sequence stops or the animation speed is 0, like the attached models.
* **Sample names with backslashes** in model events (`v_charger5` / `v_bunkerbuster` 5004 `"\weapons\charger5_clipout.wav"`) play: names are normalized to `/` with no leading or repeated separators.
* **Effect sprites whose spawn attachment does not exist** start at their `X` (follow) attachment (`v_rocketpistol` reload).
* **Archive browser**: names that are not valid UTF-8 (NAR cp949 names, PAK unpaired surrogates) no longer show empty or garbled.
* **`.seq` files made for fewer bones than the model**: playing one of their sequences closed the viewer (`v_emotion13.seq` has 75 bones per animation, `v_emotion1.mdl` 77: the `empty` and `buffclass25s5ct_*` emotes). Read with the model's bone count, the headers of the extra bones were animation values that pointed past the loaded data. Each file's run-length data is now checked against the model's bone count; when it doesn't fit, the largest bone count that does is taken, the extra bones get no animation (default pose) and a warning names the file. A file that fits no bone count is skipped like a malformed one.
* **Melee weapons mirrored by Left Hand View**: unchecked (`cl_righthand 1`), every model was mirrored, also melee weapons, whose view models are made right handed (gun models are made left handed), so knives showed in the left hand. In game every weapon is then right handed: melee weapons are now drawn as stored. A melee weapon is one whose Weapon State **In-game** weapon has `Item.csv` **Category** 11 (KR and TW: InGameIDs 4000-4133); a model without a weapon id, or without `Item.csv`, counts as a gun.
* **Attach step names in camelCase**: the `attachType` values `sprite_remove` and `model_standalone` were the only type values not in camelCase; they are now `spriteRemove` and `modelStandalone`, and sprite removal reads `mode` (0 all attached sprites, 1 the non-persistent ones) like every other step, in place of `removeType`. The old names are not read: rename them in your own client jsons.

### V3.0

#### Tabs: GoldSrc and CSO

* The control panel has **two root tabs**. **GoldSrc**: Display, Model Data, Flags, Bodyparts, Bones, Attachments, Hitboxes, Textures, Sequences. **CSO**: Model Info, Misc, View Model Parts, Textures, Weapon Paint, Character Hands. The last open tab is remembered as before.
* **Model Info** (new): the model file, whether it came from disk or the game archives, its version, and the client data found (`<model>.client.json`: weapon, source, number of view model parts, bodypart UV scroll).
* **Misc** (new): **Bone scaling** (the CSO Scale Fix list, moved from the Sequences tab, see below) and **Left Hand View**, the game's `cl_righthand` (saved like other settings). Checked is `cl_righthand 0`, the default: CSO models are made left handed and are drawn as stored. Unchecked (`1`) mirrors the model like the game's right handed view model, for every model and in both views, and draws it without backface culling as hw.dll does; the Display tab's **Backface Culling** is then greyed out (its value is kept). `cl_righthand -1` (guns left, knives right) shows as checked: the viewer can't tell knives apart yet, a weapon type may come from the client data later.
* **View Model Parts** (was the Client Data tab) holds the parts only. The client json is read only: **Save JSON...** and **Reload** are gone, changes are live tweaks.
* **CSO Textures** (new): the texture view of the Textures tab, showing what the game draws (a weapon paint or hand texture replaces the model's), with the texture's `$` state, `@NNN` environment map and cube, `common.json` material and replacement file; an **Env map preview** (another `@NNN`, or none; texture names stay as they are); the per-texture **UV scroll** (moved from the GoldSrc Textures tab) and the **bodypart UV scroll** (moved from Client Data).
* **File > Reload Model** (Ctrl+R), below Load Next Model: reads the model again with its texture file, client json, view model parts, weapon paints and the hands table, and drops the live tweaks; the view stays. It asks first if the model was changed.
* **CSO live tweaks** (view model parts, UV scroll, env map preview) count as changes to the model: reloading or loading another model asks first. They are never saved; Save Model writes the `.mdl` only.
* **First Person View Angles** sits next to the field of view controls on the Display tab.

#### File lookup and the viewer's `data` folder

* **One lookup for every game file** (materials, shaders, cube maps, sprites, model JSON, textures, view model parts, paint images, sounds with a CSO install): the file name next to the opened model, then the viewer's `data/<game path>`, then `data/<archive root>/<game path>` per root in the game's order (`fixtrike`, `lstrike/locale_<locale>`, `lstrike/common`, `fstrike`, ... `resource`), and only then the archives of the CSO install. Files on disk so override the archives: extract with `csopak` / `nartools` into `data` (the root folder is kept) to edit or try out a file. A model opened from the archives still takes its files from the archives only. The old search through up to 7 parent folders of the model and the viewer's current directory is gone.
* **`materials/common.json`** is found the same way (for example `data/lstrike/common/materials/common.json` without an install); it is no longer read from `materials/` in the current directory.
* **The viewer's own json** moved to `data/csomv/`, and the file names drop the underscore: `data/csomv/clients/<model>.client.json` (was `client/<model>_client.json`; the shipped configs are in `bin/data/csomv/clients`), `data/csomv/weaponpaints/<model>.weaponpaint.json` (was `weaponpaint/<model>_weaponpaint.json`) and `data/csomv/character_hands.json`. Client and paint json next to the model still come first and use the new names. A json written by the converter now comes before the game's paint table, and `character_hands.json` before the game's hands tables, so delete them to use newer game tables.
* **Game tables** (`tattoo.cso`, `Item.csv`, `cso_<language>.txt`, `WeaponPaint_Texture.csv`) are read per file from `data/` first, and also work without an install mounted.
* **Plain fallback for encrypted files**: when a `.cso` or `.jsoo` file is found nowhere (next to the model, `data/`, the archives), its plain `.csv` or `.json` twin is looked up the same way and read instead. The encrypted file always has priority, wherever it is. `tools/gen_skin_configs.py` does the same for `tattoo.cso`. This is the viewer's own; the game reads only the encrypted file.
* **`tools/gen_skin_configs.py`** takes the viewer's folder and writes into its `data/csomv/`. It keeps existing files (they may be hand edited) unless `--overwrite` is given.

#### Fixes

* **Display scaling**: the viewer is per-monitor DPI aware (PerMonitorV2), so Windows no longer stretches it into a blurry bitmap at 125%, 150% and above. Text and controls are drawn sharp at the display's scale and resize when the window moves to a monitor with another scale; the number fields, the Options dialog and the control bar's minimum height scale with it.
* **Weapon paint on textures with a `bindSpr` sprite** (such as texture 0 of `v_jumpspirit`, whose model JSON binds `ef_jumpspirit_body.spr` in every sequence) is shown: the sprite frame no longer replaces the paint image. As in hw.dll's StudioSetupSkin, a texture replaced by a weapon paint or a character hand texture also ignores the model JSON's `fadeTex` and `colorTex`.
* **CSO Scale Fix** list (now **Bone scaling** on the CSO Misc tab), for broken knees and wrong poses in later player sequences (such as `roll` of `buffclass23s2tr`): client.dll reads their animation values with fixed scales (position 1/256, rotation 1/10240) instead of the bone's scales. **Player** does so from sequence 198 on, **Shop** from sequence 14 on and is picked for `-shop` models; **Default** keeps the bone's scales.

### V2.21

#### Fixes

* **Large CSO installs** are now mounted completely. The readers kept one stream open per archive and ran into the MSVC runtime's limit of 512 streams: an x86 NA install (608 packages) mounted 509 packages and no NARs. Archive files are now opened for each read.
* **Cut-out pixels in replacement textures** stay transparent: palette index 255 of an 8-bit BMP loaded in place of a masked texture gets alpha 0 and is made black, so filtering doesn't bring the key color into the edges.
* **Forearm-only tattoos** (images smaller than 512x512, such as `tiger` and `tttiger22`) are no longer stretched over the whole hand texture; they go on the bottom left of a 512x512 copy of the model's own skin. This differs from hw.dll, which pastes at the same position but uses the tattoo file itself as the image underneath.
* **View model parts no longer turn white** while the Attachments, Bones or Hitboxes tab, the wireframe overlay or an `r_show*` overlay is on. The tab's selection is marked on the main model only, and its markers are drawn on top of the parts.
* The QC strings of the **Attachments** and **Hitboxes** tabs accept bone 0.

### V2.2

#### Game archives (`.nar` / `.pak`)

* **CSO install as game configuration**: a base path that holds `Data` (`.nar` files) and `Data/Packer` (`.pak` files) is read directly. Game and mod directories are then not used; the new **Locale** field selects `lstrike/locale_<locale>` and `cstrike_<locale>.nar`; its list holds the locales the install has (the `lstrike/locale_<loc>` folders in the package indexes and the `cstrike_<loc>.nar` files), and any other value can be typed. Only the archive indexes are read when the configuration becomes active (0.2 s for a KR install, 130 packages and 6 NARs); files are read on demand and copied to `%TEMP%/CSOMV-archives/<install>`, so every loader keeps reading plain files.
* **Game lookup order**, as hw.dll sets it up in FileSystem_Nar.dll: search folders `fixtrike`, [`lstrike/locale_<loc>`, `cstrike_<loc>`], `lstrike/common`, `fstrike`, `estrike`, `dstrike`, `cstrike`, `valve`, `resource`; packages before NARs in each, the first package (by file name) wins a duplicate; then the loose file under `Data`.
* **Load Model from Game Archives** (File menu, Ctrl+G): lists the 72,821 files the game can see, filtered by type and by words of the path; Open loads a model with its `T.mdl`, sequence group and `.seq` files (each found with the game lookup, as Mod_LoadModel opens them), Extract saves any file. Previous/Next Model walk the models of the same archive folder.
* **Load priority**: a model opened from the archives takes every related file from the archives only; a model opened from disk takes them from the folders around it first, then from the archives, then from the viewer's folder. Loose files inside the install's `Data` folder don't override the archives. `materials/common.json` comes from the archives when they are mounted.
* **Readers**: `src/libs/csoarchive`, portable C++17 readers ported from the FileSystem_Nar.dll mirror (cso-cpp-filesystemnar), with an own SNOW 2.0 implementation. Checked byte for byte against the mirror on every retail entry (72,821 files, 17.8 GB) in x64 GCC and x86 MSVC builds; the Linux build (GCC 14) gives the same results on a subset. `csoarc` (built with the library on its own) lists, extracts and looks up files. Their bzip2 1.0.2 and zlib 1.2.11 sources are credited in the About box, with their licences in `licenses/bzip2` and `licenses/zlib`.

#### Sound events

* Animation events 5005, 5007, 5008, 5009, 5010 and 5012 now play sounds too, like 1004, 1008 and 5004, when their options name a `.wav` file; events of these ids with other options (numbers, sprite settings) are ignored. 5005 and 5012 write a volume before the path (`070weapons\x.wav`, `300weapons\cannonex_dragon_idle.wav`), read as client.dll's `HUD_StudioEvent` does: 5012 skips 3 digits and plays at `d0 + d1 × 0.1` (the third digit counts 0 in the game), at most 1, so `040` = 0.4, `070` = 0.7, `100` and up = 1; 5005 always skips 3 characters and plays at full volume (its volume is computed from the character codes, which always clamps to 1); 5010 plays at 0.2; 5004 plays its option as written, as in the game. The ids were found by scanning every model in the game archives: 8,431 sound events, all with one of these ids.
* Event 5008 is not a file name: as client.dll reads it, the option's number picks a footstep (0 and 3 a random `zombi/boss_footstep_1/2.wav`, 1 and 2 `zombi/oberon/knife_walk1/2.wav`, 4 `boss_footstep_1.wav`). A file name there reads as 0.
* Event 5002 draws a spark shower (the option is the particle count) at attachment 0. Their life and gravity are approximations: the engine's tables are not decoded.
* Event 5013 only sets a client global for the local player (nothing to show) and 5050 plays a game sentence ("%!mrad_emotion_hi"): the sentence table is not available, so it only logs. Events below 5000 are server side (monster scripts, shared events) and the client never sees them.
* Sounds are found in the game archives when the active configuration is a CSO install.

#### Weapon paints and character hands from the game tables

* With a CSO install as configuration, the **Hands** tab's list is read from the game's own tables, no converter needed: `gfx/tattoo/tattoo.cso` (decrypted like hw.dll; plain `tattoo.csv` if missing), names from `resource/Item.csv`, titles from `resource/cso_<language>.txt` of the configured locale, and the available hand types from the archive index. Same result as `tools/gen_skin_configs.py` on the KR install (76 characters, 19 tattoos). Order: `character_hands.json` in the model's folders, then the game tables, then `character_hands.json` next to the viewer. Changing the configuration reads the table again.
* The **Weapon Paint** tab reads the game's table the same way: `resource/WeaponPaint/WeaponPaint_Texture.csv` (the first row of a model, texture index and paint id is kept, like hw.dll), names from `resource/Item.csv`, titles from `resource/cso_<language>.txt`. Same result as `tools/gen_skin_configs.py` on the KR install (753 models, 1,676 model paints). Order: `<model file name>_weaponpaint.json` next to the model or in `weaponpaint/` of its folders, then the game tables, then `weaponpaint/` in the game tree or next to the viewer. The table is read once per configuration; **Reload** reads it again.

#### Documentation and tools

* **`tools/scan_client_dll.py`** and **[docs/client-dll-extraction.md](docs/client-dll-extraction.md)**: how to get the `bin/client/*_client.json` data from a `client.dll` yourself, and the tools it needs. The script reads the x64 `client.dll` without loading it: every `SetBodyPartUVScroll` call (tail calls included) with its bodypart, u and v, and the weapon classes from MSVC RTTI; every `*_parts.mdl` string and the functions and classes that load it. On the KR client it finds the same 11 calls and 12 parts models as `bin/client/README.md`, in about 8 seconds. The parts' states are still read by hand in a disassembler.
* `README.md` has a **Game archives** section (setting up a CSO install, the Locale, the archive browser, the lookup order and load priority) and notes where materials, weapon paints and character hands come from with a CSO install.
* [docs/game-configurations.md](docs/game-configurations.md) describes the CSO install mode: how a base path is recognised as an install, the Locale option and its language mapping, the game's lookup order, the archive cache and what is read from the archives.
* [src/libs/csoarchive/README.md](src/libs/csoarchive/README.md) documents the readers and the `csoarc` tool.

### V2.0

#### Game rendering fixes (checked against hw.dll)

* **Blended meshes over the whole model**: the game draws a model in two passes, first the solid meshes of every bodypart, then the blended ones (`$0a`/`$0b` names, additive textures, `common.json` Translucent/Additive), see hw.dll's view model draw `0x180940A70` (transparent pass flag `dword_183B3DC28`) and mesh filter `0x1809AAF50`. The viewer sorted the meshes only within each bodypart, so an effect in an early bodypart was painted over by the solid bodyparts drawn after it, even where it is in front of them. Now the effects are drawn after all solid meshes and still depth tested against them: the yellow ball, red lights and blue glow of `v_satellitemg` and the rings of `v_radiant` show in front of the gun, as in the game.
* **Fullbright `$` textures**: every texture whose name starts with `$` (so all `$20@NNN` environment map textures) is drawn without model lighting, as the game does (render colour as vertex colour). Names that start with `@` without a `$` prefix stay lit.
* **Bound sprites** (`bindSpr`): a non-looped sprite without `endFrame` now stops at its last frame instead of returning to the first one (for example the `v_divinespearex` attack sprites: 10 frames on a 26 frame sequence). The game's default end frame is the sprite's last frame index.
* **Model JSON and bound sprites found like game files**: the game keeps a model's JSON (`bindSpr`, `bindTex`, `fadeTex`, `colorTex`) as `models/<model name>.json` (295 of them in `tbl_00000.pak`), not always next to the model. The viewer now reads `<model>.json` next to the model first, then `models/<name>.json` in the game folders (also under `lstrike/common/`) and next to the viewer; `bindSpr` sprites are searched the same way. This matters for effects whose texture in the model is only a stand-in: in `v_radiant.mdl`, `$0a_radiant_v_round.bmp` and `$0a_radiant_v_ball.bmp` are 8-bit images on black, drawn as black squares without the JSON. In game `models/v_radiant.json` binds `sprites/ef_radiant_v_round.spr` / `ef_radiant_v_ball.spr` to them (version 3 sprites, DXT5 frames with alpha), and the `$0a` alpha blending removes the background. Put `models/v_radiant.json` and the `sprites/ef_radiant_v_*.spr` files next to the viewer (or keep the game folder layout) to see it.
* **Scrolling textures**: scrolling is set per **bodypart** by the client's weapon code, not per texture and not in any game data: every mesh of a scrolled bodypart moves by `fraction of the current time * speed / 255` per axis, except chrome meshes, as in the game (so a speed that is not a multiple of 255 jumps back once a second). The speeds of all 9 setups in the x64 `client.dll` (halogun(ex), asusas12, winggun(ex), swordbombard(17th), Y21S4 Janus A-D, lockongun and the Y21S2 lockonguns) are in `bin/client/`, for example `v_halogunex_client.json` scrolls bodypart 2 (`$20halogunex_ef_v.bmp`) one texture width per second, and `v_asusas12_client.json` bodyparts 1 and 2 three per second. A view model without such a setup doesn't scroll in game either. The model JSON's own `uvScroll` and the Textures tab's UV scroll still work per texture.
* **`$` textures replaced by a TGA**: like the game, a texture whose name starts with `$` is replaced by `<folder of the model>/<texture name>.tga` (the name with its last three letters changed to `tga`), and the TGA's size becomes the texture's size. The game has 160 of them, for example `models/$0a_ef_sfboomerang6_smoke.tga`, a fully transparent image: it hides the smoke mesh that showed as a black rectangle in `v_sfboomerang6.mdl`'s `idle`. The TGA is looked for next to the model, then as `models/<name>` in the game folders and next to the viewer.
* **Hand textures and other `#WWWHHH` textures**: a texture whose name contains `#` followed by 6 digits (for example `#512512CSO_Girl_Hand_long.bmp`) is a small placeholder in the model. The game loads the real image from `models/texture/<name>` and uses the size in the name for the texture coordinates; the viewer now does the same (BMP or TGA, searched like the environment map files). If the file can't be found the placeholder is kept and a warning is printed.
  * Version 2026 models have them too (for example `#512512CSO_HighQ_Hand__Long_512.dds` in `v_lightningmelee.mdl`, a 4x1 placeholder, so the hands were drawn black). Their image is now replaced the same way; their texture coordinates are normalized, so only the image changes.
  * The viewer looks in the **model's own folder first** (the game doesn't): `<name>`, then the name without `#WWWHHH` (`CSO_Girl_Hand_long.bmp`). So a hand texture can be put right next to the model. A `.dds` name also finds a `.bmp` or `.tga` file (the archives hold BMPs), and DDS files (BC7 or uncompressed) can be read too.
* **View model parts**: some weapons draw a second model over the view model (`v_roboarm_parts.mdl`, `v_sfboomerang_parts.mdl`, `v_alterationammogun_parts01.mdl`, ...). The game chooses it in client code, so the viewer reads it from the `viewModelParts` section of `<model file name>_client.json` next to the model, for example `v_roboarm_client.json`:

  ```json
  { "viewModelParts": [ { "model": "v_roboarm_parts.mdl", "sequence": "idle", "body": 0, "skin": 0, "frameRate": 1.0 } ] }
  ```

  `model` is looked up next to the model, then as a game path (also below `models/`). `sequence` is an index or a name; `-1` uses the main model's sequence and frame. A fixed sequence plays from the moment the main sequence was set, looping if the sequence loops. Parts use the main model's position, angles and controllers, and their bones are merged onto the main model's bones by name, as the client's `StudioMergeBones` does: a part bone with the name of a main model bone (case ignored) takes that bone's animated transform, and the other part bones are animated by the part's own sequence below it. Every parts model's root bone is named after a main model bone (`alterationammo_root`, `root_leapstrikegun`, `linkattacksg_root`, `Bone011`/`Bone002`, `sfboomerang_root`/`boomerang_R`), so a part follows the weapon instead of staying at the model origin.

#### CSO player model `.seq` files

* Player models keep most of their sequences in extra files next to the model: `<model>1.seq`, `<model>2.seq`, ... (for example `707.mdl` has 111 sequences of its own and 250 more in `7071.seq`-`70713.seq`; version 2026 models such as `stonedeimos2_host.mdl` have them too). They are now loaded and their sequences are added after the model's own, as hw.dll's model loader does (`0x180936AD0` opens the files in order until one is missing, `0x180933D70` merges them).
* File layout: `int numseq; int seqindex;`, then the events and pivots of each sequence, then the animations, and `numseq` sequence descriptions (176 bytes each, as in the model) at `seqindex`, the end of the file. The event, pivot and animation offsets stored in the descriptions are those of the model the file was split from, so they are recomputed the way the engine does: the events and pivots follow the 8 byte header in sequence order, the first animation follows them, and each next animation starts where the difference of the stored animation offsets says.
* A file that doesn't match this layout is skipped with a warning, together with the files after it. Saving a model writes all sequences, the merged ones included, into the saved `.mdl`.
* **32-bit animation offsets**: a sequence with flag `0x2` stores its animation offsets as six 32-bit values (24-byte `mstudioanim_t`) instead of six 16-bit ones, for animations with more than 64 KiB of data, as hw.dll reads them. They are now played, validated (version 2026) and relocated (`.seq` files) with that size; for example `emotion01`-`04` of `buffclass26s4tr3.seq` failed with "malformed animation data".

#### Client Data tab and the client's configs

* New **Client Data** tab: lists the view model parts of the loaded model, and for the selected part sets the game **State**, **Sequence** (or follow the main model), **Skin** (or the main model's skin), **Body**, **Start frame** and **Frame rate**, with **Show part**, **Restart** and the current frame. **Add Part...** and **Remove** change the list. **Bodypart UV scroll** shows and changes the scroll speed of each bodypart (scrolled ones are marked with `*`). **Reload** reads the json again, and **Save JSON...** writes `<model file name>_client.json`.
* All the client-side setups found in the x64 `client.dll` are in `bin/client/`, one `<model file name>_client.json` per view model: the view model parts (alteration ammogun, sfboomerang, sfboomerang6, leapstrikegun(ex), linkattacksg, roboarm, roboarm3), with the states the client code switches between, for example the alteration ammogun's ammo gauge, its mode change and the sfboomerang A/B mode, and the bodypart UV scroll speeds. `bin/client/README.md` lists every parts model and scroll setup the client has and where it comes from.
* The viewer finds `<model file name>_client.json` next to the model first, then in `client/` in the game tree or next to the viewer, so the extracted configs work with no setup: they are in `bin/client` next to the built `CSOMV.exe`; copy that folder next to the viewer elsewhere.
* Json keys: `viewModelParts` with `states` (named states with `sequence`, `body`, `skin`, `frame`, `frameRate`, `note`), `state` (the one to start in), `skin: "main"`, `frame` (start frame; with `frameRate` 0 it holds that frame), `slot`, `note`, `enabled`; `uvScroll` (`bodypart`, `u`, `v`, `note`); top-level `weapon` and `source`.

#### Weapon paints (Weapon Paint tab)

* New **Weapon Paint** tab: lists the weapon paints (도색도안) the game can put on the loaded model, with item id, name and Korean title. Picking one draws the paint's images instead of the model textures it lists, as the game does for a weapon with that paint; **None** shows the model's textures. The tab shows each replaced texture, the image used or `[not found]`, and the json file; **Reload** reads it again. The chosen paint stays when another model with that paint is loaded.
* **View model parts are painted too**: a part model (`viewModelParts` of `<model file name>_client.json`) gets the selected paint from its own table, `<part file name>_weaponpaint.json` (found like the main model's), since the game draws the parts with the view entity (client.dll `sub_1814F0310`) and its paint table is keyed by the drawn model's file name; for example `v_leapstrikegunex_parts.mdl` and `v_linkattacksg_parts.mdl` have their own rows in `WeaponPaint_Texture.csv`. The tab lists the part's replaced textures below the main model's.
* The paints of a model are in `<model file name>_weaponpaint.json` (719 models, 103 paints in the retail game), made from the game's `resource/WeaponPaint/WeaponPaint_Texture.csv` (`tbl_00000.pak`) by `tools/gen_skin_configs.py`. The viewer reads the json next to the model, then `weaponpaint/` in the game tree or next to the viewer: generate them into the viewer's folder (`bin/`). The images (`resource/WeaponPaint/texture/*.bmp`) are game files, found next to the model by name or by their game path. See "Weapon paints" in `README.md`.
* As in hw.dll (`WeaponPaintItemTable`, used from the skin bind `0x1809A3D70`): the texture coordinates keep the model texture's size; a `$` in the image name sets the `$` render state and an `@NN` token the environment map (`weaponpaintgoldtiger_$20@004_...` is gold chrome).

#### Character hands (Hands tab)

* New **Hands** tab: pick a character or tattoo (with a filter) and the view model's hand textures (`cso_highq_hand__long_512`, `cso_highq_hand_512`, `cso_girl_hand_long`, `cso_girl_hand`, `hand`, also with `#WWWHHH`) are replaced by its `gfx/tattoo/<resource>_<type>.tga`, as the game does for the player's character. If the character has no file of the matched type, the other types are tried in the game's order. The tab shows each hand texture of the model and the file it got. The choice stays when another model is loaded.
* The list and hw.dll's hand table are in the shared `character_hands.json` (76 characters, 19 tattoos in the retail game, from `gfx/tattoo/tattoo.cso`, which is TEA encrypted, with names from `Item.csv`), made by `tools/gen_skin_configs.py`: generate it next to `CSOMV.exe`, or keep it in the game tree. See "Character hands" in `README.md`.
* A hand texture whose height is the table's height for it (for example 252 for `hand.bmp`) gets the table's coordinate size (256 x 256), like hw.dll's `0x180B7C4F0`.

#### TGA images

* 8-bit colour-mapped TGA files (types 1 and 9) can be read: most `gfx/tattoo` hand images are stored that way.

#### Control panels

* **Model Data**, **Attachments** and **Hitboxes**: the number boxes (origin, scale, hitbox minimum/maximum) have a fixed width. They sized themselves for the longest number of their range (over 300 digits), which made these tabs much wider than the window. The Hitboxes QC string box is narrower (360 pixels).
* **Bones**: the bone and bone controller details are listed in one column each, so the tab fits the window.
* The panel with the tabs is as tall as the tallest tab (plus room for a horizontal scroll bar), so no tab is cut off at the bottom; it was fixed at 140 pixels.

#### Documentation and tools

* `README.md` explains which game files the viewer uses and where it looks for them: materials (`materials/common.json`), shaders and environment maps (`shader/`, `gfx/env/`), model JSONs and sprites, external textures, `.seq` files, client configs, weapon paints and character hands, with the folder layout to keep next to the viewer.
* `tools/gen_skin_configs.py`: the weapon paint and tattoo converter, which builds the weapon paint tables and `character_hands.json` from the game's tables.
* `bin/client/`: the client configs extracted from `client.dll`, with a README.

### V1.03

#### CSO MDL versions 20 and 21

* The model viewer can open "IDST version 20" and "IDST version 21" models (Counter-Strike Online). These are version 10 models whose texture pixels + palettes and vertex positions are ICE encrypted (key set 0 for version 20, key set 1 for version 21).
* They are decrypted when loaded, as the game does, and then handled like version 10 models. Saving writes a plain version 10 file.
* The format is documented in `src/tools/hlmv/engine/shared/studiomodel/StudioIce.h`.

#### CSO texture materials

Textures are drawn with the render state the game derives from them:

* **Texture name prefix** `$` b1 b2: b1 bit 0 = back face culling, bit 1 = depth writes; b2 `0` = no blending, `a` = alpha blending, `b` = additive (`(ONE, ONE)`, or `(SRC_ALPHA, ONE)` when the next character is `a`). Previously only `$0b_` was recognized. Blended textures are unlit and drawn after the solid ones, like additive textures. Face culling is only ever turned off this way, never on when culling is disabled in the viewer.
* **`common.json` material overrides**: if `materials/common.json` exists in the viewer's current directory (copy it from the game's `lstrike/common/materials/common.json`, in `tbl_00000.pak`), its `Materials` entries for the model (key `models/<path>.mdl/<texture name>`) apply `CullMode` (`Front`, `Back`, `Off`) and `BlendMode` (`Opaque`: no alpha test, depth writes; `Translucent`: alpha blended; `Additive`). By default an entry is used when the loaded model's path ends with the model path of the key (the game's folder layout); otherwise the loaded model's own location is the fallback, matched by its file name, so a model copied to any folder still gets its entries.
* **Environment maps** ("gold chrome", names like `$20@003...` or `@004...`): the token `@NNN` selects `shader/@NNN.txt`, whose `env` row names a cube map in `shader/env.txt`, loaded from `gfx/env/<name>{rt,bk,lf,ft,up,dn}.tga` with the game's face orientation. The texture is drawn as lit texture times the reflected cube map, as in the game's `mdlrender.fs`. Files are searched in the model's directory and its parents, also below `lstrike/common`, `fstrike`, `estrike`, `dstrike`, `cstrike` and `valve` (the game's search order), so an extracted game tree works as it is, and then in the viewer's current directory (so `shader\` and `gfx\env\` can be placed next to the viewer). Without the `.txt` files the cube names of the retail game (`@000`-`@008`) are used; without the TGA files the texture is drawn without the map.

#### First person view angles simulator

* The **Model Display** tab has a **First Person View Angles** box: with **Simulate** checked and the **Weapon Origin** view selected, the camera and the view model turn together by the given pitch (positive looks down, limited to ±89 like the game), yaw and roll, as the game builds its view. The model stays in place on screen while world space effects change: environment map chrome reflects a different part of the cube map, and the lighting direction changes. Classic chrome stays the same on the model, as it does in game.
* Dragging with the left mouse button in the 3D view looks around like the game's mouse look (right turns right, down looks down). **Reset** sets all three angles back to 0.
* The model's own origin and angles settings are not changed.

### V1.02

* Add uncompressed DDS texture support (thanks @tryanotherusername).

### V1.01

* Fix crashes due to smaller studiomodel limits.

### V1.00

* Based on Half-Life Model Viewer 2.10

#### CSO MDL version 2026

* The model viewer can open and display "IDST version 2026" models (newer Counter-Strike Online clients) directly, without converting them.
* Vertices keep their blended bone weights and textures stay true color (BC7).
* The format is documented in `src/tools/hlmv/engine/shared/studiomodel/StudioV2026.h`.
* Version 2026 models can be saved. Everything the viewer edits is written back to the 2026 file, including bone and mesh scaling and replaced textures.
* Textures are exported as BC7 `.dds` files, which is the format stored in the model (`.bmp` is available too). They can be imported from `.dds` files (BC7 is used as it is, uncompressed files are compressed by a simple built in encoder) and from `.bmp` files.

Note: For the best quality import textures that were compressed with a dedicated tool as BC7 DDS files.

Limitations:

* Palette remapping (recoloring) does nothing for version 2026 models because their textures have no palette.
* Scaling only the bones or only the meshes of a model with vertices that are blended between bones can't be saved exactly.

