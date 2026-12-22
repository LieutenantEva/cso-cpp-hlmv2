# Extracting server data from mp.dll

The `<model file name>.server.json` files in `bin/data/csomv/servers/` (format: [bin/data/csomv/servers/README.md](../bin/data/csomv/servers/README.md))
hold what `mp.dll`'s weapon code plays: reload and launcher sounds, timed weapon sounds, and every melee sound. Most of
it is read from the weapon code in a disassembler, as for `client.dll` ([client-dll-extraction.md](client-dll-extraction.md):
same tools, same rules: work on a copy, static analysis only, never run the copy). `tools/scan_mp_dll.py` reads the one
part that is plain data, the knife tables, and checks the melee jsons against them.

Builds are named by their `hw.dll` build number ([hw-dll-extraction.md](hw-dll-extraction.md#builds)): `mp.dll` has no
build string of its own.

## Required tools

| Tool | Needed for | Notes |
| --- | --- | --- |
| A CSO install | `Bin\mp.dll` (x64), the models in `Data\` | Copy `mp.dll` out of the install and work on the copy. |
| Python 3.9 or later | `tools/scan_mp_dll.py` | Standard library only. |
| A disassembler (IDA Pro 9 with Hex-Rays, or Ghidra 11) | the helpers' own code: sounds, timing, modes | See [client-dll-extraction.md](client-dll-extraction.md#required-tools). |
| `csoarc` or the viewer's **Load Model from Game Archives** (Ctrl+G) | the view models, for `--models` and to name sequences | `csoarc get <install> <locale\|-> models/v_x.mdl v_x.mdl` |

## How melee weapons work

Every melee weapon is `CKnife` (`weapon_knife`) with a helper class picked by the player's **knife type** (not the
InGameID; build 10977: `sub_1814428A0`, a switch and a registry of helpers). Per knife type two tables hold the data
`CKnife`'s shared code uses:

| Table | Row | Build 10977 / 11002 |
| --- | --- | --- |
| models | 6 qwords: v model, p model, alternative v / p model, player animation extension, deploy data | `off_182472DA0` / `off_1823F4770` |
| sounds | 21 qwords: `[0]` draw sample, then four groups of a count and four samples: miss `[1..5]`, hit wall `[6..10]`, stab hit `[11..15]`, slash hit `[16..20]` | `off_182475140` / `off_1823F6B40` |

A helper may play other samples from its own code (combo steps, modes, charge sounds, a sound table of its own): those
are not in the rows and are read in the disassembler, starting from the helper's vtable (find it from the RTTI name,
e.g. `.?AVCKnifeHelperLightningmelee@@`) and its precache slot, which lists every sample the helper uses.

## 1. Run the scanner

```
python -I tools/scan_mp_dll.py <copy of mp.dll> [--list] [--type N] [--models <folder of extracted v_*.mdl>]
```

It finds both tables by their first row (`models/v_knife.mdl`, `models/p_knife.mdl`, `models/v_knife_w.mdl`; and
`weapons/knife_deploy1.wav`, count 2, `weapons/knife_slash1.wav`) and reads rows while they stay valid. Other tables
start the same way, so it keeps the candidate with the most valid rows. Output for build 11002 with `--type 137 --models`,
shortened:

```
model table at RVA 0x23F4770: 191 rows; sound table at RVA 0x23F6B40: 191 rows
137  models/v_lightningmelee.mdl  models/p_lightningmelee_a.mdl  alt models/v_lightningmelee.mdl models/p_lightningmelee_b.mdl  anim katana
     draw - | miss - | wall weapons/mastercombat_wall.wav | stab - | hit weapons/dualsword_hit1.wav, weapons/dualsword_hit2.wav, weapons/dualsword_hit3.wav
check against ...\bin\data\csomv: 159 models, 0 named by no json, 22 with row samples no json of theirs names
  type 28 v_janus9: weapons/janus9_wood1.wav, weapons/janus9_wood2.wav
  ...
```

`--type N` prints one knife type's row, `--list` all of them. The zombie claws come after the weapons, and a new weapon
moves them: build 11002 put lightningmelee at 137, so the default knife row went from 137 to 138 and the claws from
138-189 to 139-190. Type numbers in older notes can be off by that much.

## 2. Read the check

The check lists two things for each knife model (once, with its first type):

* **named by no json**: no client, server or engine json names the model, not even as a variant or a `modelPath`. A new
  weapon: write its jsons (step 3).
* **row samples no json of theirs names**: a sample of the row that neither the model's own jsons, nor a json naming it,
  nor (for an engine variant) its base model's jsons name. With `--models`, samples the model's own sequence events play
  (mostly the draw sound) are not listed.

Read the list as places to look, not as errors. Some are on purpose: a helper whose code plays other samples than its
row, a type whose model is not in the game files, a weapon whose json was decided by hand (see the `note` in its json).

## 3. Write a melee json

1. Take the row from `--type N`: the hit and wall samples are the `CKnife` damage code's, for the `hit` variable
   (`0` miss, `1` hit, `2` wall) of the client json.
2. Read the helper's slots in the disassembler: deploy, primary and secondary attack, think. Note which weapon animation
   each sends (the view model's sequence index), which sample it plays on which channel, and the timers.
3. List the model's sequences and their events (open it in the viewer, **Sequences** tab): sounds the model plays itself
   need no step.
4. Write `servers/<model>.server.json` with a step per sound on the sequence that plays it (`when: { "hit": N }` for
   the result sounds), and `clients/<model>.client.json` with the `gameId`, the variables and the client's own effects.
   `bin/data/csomv/servers/v_lightningmelee.server.json` is a recent example: a combo, a second mode, and the parts
   that were not found named in its `note`.
5. Open the model in the viewer: **Events & Effects** lists what the jsons play, **Weapon State** sets the variables.
