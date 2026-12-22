# Extracting engine data from hw.dll

`hw.dll` is the engine. The viewer takes four things from it, all in `bin/data/csomv/`:

* `engine_weapondata.json`: how to find the weapon ids the `weapons/*.json` loader enables. The viewer reads that list
  from the installed `Bin/hw.dll` each time it loads the weapon table.
* `engines/<model file name>.engine.json`: the static skin model table, model names that have no file of their own and
  are drawn with a base model and renamed textures (format: [bin/data/csomv/engines/README.md](../bin/data/csomv/engines/README.md)).
* `engines/<sprite file name>.engine.json`: what the sprite loader changes for one sprite (`flame3.spr`).
* `engine_handtextures.json`: how to find the hand texture table (the textures character hands replace). The viewer
  reads the table from the installed `Bin/hw.dll` when it loads the character hands.

`tools/scan_hw_dll.py` reads the first two and the hand table from a `hw.dll` and checks them against the json files. The sprite settings
are rare and are read in a disassembler. Tools, safety rules and the disassembler workflow are the same as in
[client-dll-extraction.md](client-dll-extraction.md): work on a copy, static analysis only, never run the copy.

## Builds

Builds are named by the GoldSrc build number of their `hw.dll`, e.g. **build 11002**: the days since Oct 24 1996 of
the compile time string in `hw.dll` (`"08:02:26 Dec  8 2026"`), as Valve's `build_number()` counts them. `client.dll` and
`mp.dll` carry no such string, so a set of dlls goes by its `hw.dll`. The script prints the number first, and the viewer
logs it with the weapon ids. The routine is ported from oxiKKK's goldsrc-buildnumber-extractor (MIT License,
[licenses/goldsrc-buildnumber-extractor](../licenses/goldsrc-buildnumber-extractor/LICENSE)).

## Required tools

| Tool | Needed for | Notes |
| --- | --- | --- |
| A CSO install | `Bin\hw.dll` (x64) | Copy it out of the install and work on the copy. |
| Python 3.9 or later | `tools/scan_hw_dll.py` | Standard library only. `--skins` also needs `capstone` (`pip install capstone`). |
| A disassembler (IDA Pro 9 with Hex-Rays, or Ghidra 11) | a new signature when the scan fails, sprite settings, checking the scan | See [client-dll-extraction.md](client-dll-extraction.md#required-tools). |

## 1. Weapon ids the loader enables

The loader (build 11002: `sub_180B5A880`) reads every `weapons/*.json` and switches on its `ingameID`. The default case
logs `Not Enabled %s.` and drops the record, so a new weapon's json can ship before the `hw.dll` that enables it (vsk94w,
760, was dropped by build 10977). The viewer drops the same records, so a weapon left out of the list loses its
In-game id and its skin variants.

```
python -I tools/scan_hw_dll.py <copy of hw.dll>
```

```
hw.dll build 11002 (08:02:26 Dec  8 2026)
signature "byte index + jump table (KR builds 10977, 11002)" at RVA 0xB5AD92: 256 ids enabled
486, 492, 494, 496-499, 502-507, 509-514, 521-554, 556-753, 755-757, 759-760
fallback ranges in the json: the same
```

How it finds the switch: each `signatures` entry of `engine_weapondata.json` is a byte pattern (`??` = any byte) and the
offsets of the values in a match: the lowest id, the case count, the default jump, the image base and the two tables
(byte index table, then the table of case addresses). A match counts only when the code at its default target loads the
`anchorString` (`Not Enabled %s.`), and only when exactly one place matches. An id is enabled when its jump table entry is
not the default case. The fields are described in the [engines README](../bin/data/csomv/engines/README.md#weapon-ids-hwdll-loads-engine_weapondatajson).

After a game patch:

* **The ranges differ** from the json's (`fallback ranges in the json: DIFFERENT`): run it again with `--write`. It
  stores the ids as the file's `fallback`, labelled `hw.dll build <N>` (`--build "<label>"` replaces the label). The
  viewer only uses the fallback when its own scan fails, but keep it current for installs without a readable `hw.dll`.
* **No signature matches** (exit code 1): the compiler laid the switch out differently. In the disassembler, find the
  string `Not Enabled %s.`, go to the function that uses it (the loader), and find the `switch` whose default case is
  that log call. Copy the bytes from the range check (`add eax, -<lowest id>` / `cmp eax, <count - 1>` / `ja default`) to
  the indirect `jmp`, replace the bytes that change between builds (immediates, displacements) by `??`, and add the
  pattern with its field offsets as a new entry in `signatures`. Keep the old entries: the viewer tries them in order.

The viewer opens `Bin/hw.dll` for reading only (shared, never written), so the scan is safe while the game or its
patcher runs. Its log line names the source: `weapon ids: scanned from ...\Bin\hw.dll (build 11002, signature ..., 256 ids)`,
or a warning and `fallback ranges of <label>` when the scan failed.

## 2. The static skin model table

`sub_1800BD130` (build 10977; 11002: `sub_1800BD250`) builds a table of 333 entries: an alias model name, the base model
it is drawn with, and a texture prefix (entry 0 is empty). Each alias is a variant in the base model's `.engine.json`
(`basePath`, `texturePrefix`).

```
python -I tools/scan_hw_dll.py <copy of hw.dll> --skins [--list]
```

```
hw.dll build 11002 (08:02:26 Dec  8 2026)
skin model table builder at RVA 0xBD250: 332 entries (entry 0 empty, not counted)
engines/*.engine.json: 332 names checked, 0 missing, 0 different, 52 only in the json (run-time entries such as v_zombibomb2_<skin>, or no longer in hw.dll)
```

`--list` prints every entry (`models/v_balrog1b.mdl  models/v_balrog1.mdl  @balrog1b_`). The table is not stored as data:
the function constructs each string inline, copying 8 or 16-byte chunks from `.rdata` into the string buffer, or (for most
entries) passes the literal to a string constructor. The script follows those copies with capstone and reads the
strings in order, three per entry. It finds the function among those with the most `models/*.mdl` literals, as the one
that decodes into such triples. The 52 names only in the json are the run-time `v_zombibomb2_<skin>` variants
(`sub_180550D40` adds them from `ZombieSkinItem.csv`), which the static table does not hold.

For each name reported **missing** or **different**, add or fix the variant in the base model's `.engine.json`. The
run-time skin models of the `weapons/*.json` records with a `texPrefix` (vsk94w: `v_vsk94w.mdl` drawn with `v_vsk94.mdl`
and `blank_` textures) need no json: the viewer derives them from the mounted install.

## 3. The hand texture table

The character hands code (`sub_180B7C4F0`) matches view model textures against a static table of 5 records (build
10977 `off_18175B0F0`, 11002 RVA `0x176B430`): a `gfx/tattoo` file suffix, the model texture it replaces, the texture
height that selects a coordinate size, that size and an offset.

```
python -I tools/scan_hw_dll.py <copy of hw.dll> --hands
```

```
hw.dll build 11002 (08:02:26 Dec  8 2026)
hand texture table at RVA 0x176B430: 5 records
  MaleLong.tga     cso_highq_hand__long_512.bmp   matchHeight 502, 512x512, offset 3 4
  MaleShort.tga    cso_highq_hand_512.bmp         matchHeight 505, 512x512, offset 2 1
  FemaleLong.tga   cso_girl_hand_long.bmp         matchHeight 505, 512x512, offset 4 3
  FemaleShort.tga  cso_girl_hand.bmp              matchHeight 506, 512x512, offset 2 1
  MaleOrg.tga      hand.bmp                       matchHeight 252, 256x256, offset 0 2
fallback records in the json: the same
```

How it finds the table: the 8-byte pointers to the `anchorString` (`MaleLong.tga`) in `engine_handtextures.json`; the
one that starts a record which checks out is in the table, and the scan walks back and forward from it record by record
(`layout`: record size, field offsets). The checks are in the [engines
README](../bin/data/csomv/engines/README.md#hand-texture-table-engine_handtexturesjson).

After a game patch:

* **The records differ** (`fallback records in the json: DIFFERENT`): run it again with `--write` (and `--build
  "<label>"` if you like); the viewer scans the install itself, the fallback is for installs without a readable `hw.dll`.
* **The scan fails** (exit code 1): `0 records name "MaleLong.tga"` means the record layout or the anchor changed. In
  the disassembler, find the string `MaleLong.tga`, follow its data reference to the table and set the new record size
  and field offsets (or a new anchor if the record was renamed) in `layout`.

## 4. Check in the viewer

Open a model the change touches. The CSO **Weapon State** tab lists the variants (**Variant**) and the weapon ids
(**In-game**); the log (`CSO Model Viewer.log` next to the viewer) has the weapon id source and the number of run-time
skin models. For the hand table, open a view model with hand textures: the `Loaded character hands` line ends with
`hand textures: scanned from ...\Bin\hw.dll (build <N>, table at RVA 0x..., 5 records)`, or the fallback and a warning.
