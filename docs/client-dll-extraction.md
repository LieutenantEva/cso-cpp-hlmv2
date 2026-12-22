# Extracting client configs from client.dll

The `<model file name>.client.json` files in `bin/data/csomv/clients/` (format: [bin/data/csomv/clients/README.md](../bin/data/csomv/clients/README.md))
hold view model data that no game file has: `client.dll` sets it up in weapon code. This guide explains how to get that
data from a `client.dll` yourself, for example after a game update or for a weapon the viewer does not cover yet.

The values are numbers compiled into x64 code, so they are read from the disassembly. Part of the work is a script
(`tools/scan_client_dll.py`, for the bodypart UV scroll and the parts models); everything else (fire events, sequence
effects, variables, the parts models' states) needs someone to read the weapon code in a disassembler.

The same reading gives the two other data folders, each with a guide and a script of its own:
[mp-dll-extraction.md](mp-dll-extraction.md) for `bin/data/csomv/servers/` (what `mp.dll`'s weapon code plays;
`tools/scan_mp_dll.py` reads the knife tables) and [hw-dll-extraction.md](hw-dll-extraction.md) for
`bin/data/csomv/engines/` and `bin/data/csomv/engine_weapondata.json` (`hw.dll`'s skin model table and the weapon ids its
loader enables; `tools/scan_hw_dll.py`). Builds are named by their `hw.dll` build number, e.g. build 11002
([hw-dll-extraction.md](hw-dll-extraction.md#builds)). The guide below is about `client.dll`.

## Required tools

| Tool | Needed for | Notes |
| --- | --- | --- |
| A CSO install | `Bin\client.dll` (x64), the models in `Data\` | Copy `client.dll` out of the install and work on the copy. |
| Python 3.9 or later, with `pefile` and `capstone` | `tools/scan_client_dll.py` | `pip install pefile capstone`. |
| A disassembler with an x64 decompiler: **IDA Pro 9** with the Hex-Rays x64 decompiler, or **Ghidra 11** (free) | the parts models' states, and checking the scan | The analysis behind `bin/data/csomv/clients/` was done in IDA Pro 9 with Hex-Rays. Ghidra, or rizin/Cutter, works too: you need xrefs, vtables and a decompiler. |
| `csoarc` (this repository, `src/libs/csoarchive`), or the viewer's **Load Model from Game Archives** (Ctrl+G) | the models, to turn sequence and bodypart numbers into names | `csoarc get <install> <locale\|-> models/v_x.mdl v_x.mdl` |
| This viewer | checking the result | Open the model; the CSO **Model Info**, **Weapon State**, **Events & Effects**, **View Model Parts** and **Textures** tabs show what the json sets. |

Optional: an LLM agent with disassembler access (for example Claude Code with an IDA or Ghidra MCP server) speeds up
reading the weapon code. It does the same reading as a person and is not required.

**Not usable:** debuggers, Frida, Cheat Engine or anything else that attaches to the running game. The client is
protected by the NGS anti-cheat, so all of this is static analysis of a copy of the file. Do not run the copy.

## What comes from where

| Json field | In client.dll | How to get it |
| --- | --- | --- |
| `uvScroll` | `ISharedDataMgr::SetBodyPartUVScroll(bodypart, u, v)` (vtable `+2088` = `0x828`; `+2096` = `0x830` from KR build 11016), called with constant arguments, mostly from a weapon's deploy | `tools/scan_client_dll.py`: complete |
| `viewModelParts[].model` | `models/v_*_parts*.mdl` strings, loaded by the weapon's precache | `tools/scan_client_dll.py`: complete |
| `viewModelParts[].states` (sequence, body, skin, frame, frame rate) | the weapon's deploy / update code and the `std::function` lambdas that edit the parts slots | disassembler, by hand |
| `events` (`sound`, `shell`, `smoke`, `weaponFire`) | the weapon's fire event handler, registered by name in `sub_180F56FA0` | disassembler, by hand |
| `effects` (`sound`, `attach`, `spawner` steps) | the weapon's think / update code that compares the view model's animation with the last one it handled | disassembler, by hand |
| `variables` | what those handlers branch on (event args, random rolls, the weapon's mode or state) | disassembler, by hand |
| `bodypartEffects` `tint` | the weapon's update code that sets a bodypart's render color | disassembler, by hand |

## 1. Run the scanner

```
python -I tools/scan_client_dll.py <copy of client.dll>
```

It reads the file only (no loading) and takes about 30 seconds for the 41 MB x64 `client.dll` (most of it finding the
vtable offset). Output for the sample KR install (build 10977), shortened:

```
SetBodyPartUVScroll slot: 0x828 (+2088), found: 11 full calls (next best 0x7e8: 0)
Calls through [obj+0x828], grouped by the function pointer global that returned obj.
...

getter [182C37D88]: 11 call sites
  sub_1807D82C0  call at 1807D82F1: bodypart 1, u 765, v 0
      in vtables: ?$CSimpleWpn +1152, CASUSAS12 +1152
  sub_1809418B0  call at 1809418E0: bodypart 2, u 255, v 0
      in vtables: ?$CSimpleWpn +1152, CHaloGun +1152
  ...
  sub_1812BC820  call at 1812BC890: bodypart 2, u 255, v 0
      in no vtable: find its callers in the disassembler

object not from a global getter: 11 call sites
  ...

Parts model strings, and the functions that load them (lea reg, [rip+string]):
  181BC56C8  models/v_roboarm_parts.mdl
      sub_180B103F0  in vtables: ?$CSimpleWpn +32, CRoboArm1 +32, CRoboArm2 +32, CRoboArm3 +32
```

What it does:

* It finds every call through the vtable offset: `mov reg, [obj+offset]` then `call reg`, a tail call `jmp reg`, or
  `call [obj+offset]`. It groups the calls by the function pointer global that returned `obj`. **The group whose calls
  pass constant bodyparts 0-14 is `SetBodyPartUVScroll`** (in the sample build the getter global is `182C37D88`). Other
  groups are other interfaces that happen to have a method at the same offset; ignore them.
* The offset moves when a patch adds virtual functions to `ISharedDataMgr` (`0x828` in KR builds 10977 and 11002 and TW
  10987, `0x830` in KR 11016). So the script tries every 8-byte slot within `0x40` of `0x828` and keeps the one whose
  largest getter group has the most calls with all three arguments constant (bodypart 0-14, u and v within 4096). In
  every build so far one slot has all 11 and every other slot none. The first line names the slot and the runner-up.
* The bodypart, u and v are the constants last loaded into `edx`, `r8d` and `r9d` (Microsoft x64 calling convention;
  `rcx` is the manager). `?` means the value comes from a register or memory: read that call in the disassembler.
* The class names come from MSVC RTTI: the script finds each vtable that holds the function and reads the class name
  from the RTTI locator in front of it. `+1152` is the weapon's deploy slot, `+1168` its update slot, `+32` its
  precache; the knife helpers use other slots (`+144` for the sword bombard). `?$CSimpleWpn` is the template base class
  and `?$_Func_impl_no_alloc` a `std::function` lambda.
* Function chunks are followed back to the function start through the `.pdata` unwind chain, so the `sub_` addresses are
  the ones IDA shows.

The addresses are for the sample build. A new `client.dll` moves them, and the script finds them again. If no slot in
the range scores, or two score the same (exit code 1, `SetBodyPartUVScroll slot not found`), the offset moved further:
open a known weapon's deploy (for example in the `CHaloGun` vtable, found from the RTTI name `.?AVCHaloGun@@`, the slot
the script lists for it: `+1152`, `+1160` from build 11016), read the offset of the call that passes `2, 255, 0`, and
run the script with `--vfunc <offset>`.

## 2. Write the UV scroll entries

For each call in the `SetBodyPartUVScroll` group, take the weapon from the class name and its view model from the
class's precache (the `models/v_*.mdl` strings it loads). Then add to the model's entry in
`<view model file name>.client.json`:

```json
"bodypartEffects": [
  { "type": "uvScroll", "bodypart": 2, "u": 255, "note": "bodypart \"weapon\": $20_halogun_blue.bmp" }
]
```

`u` and `v` are the game's integers (255 = one texture width per second). Open the model to name the bodypart and the
texture that scrolls. Several classes can share one deploy (Janus A-D): give every view model its own json. A call that
is not in a vtable (`sub_1812BC820`, lockongun) is a helper: its callers in the disassembler tell which weapons use it.

## 3. Find the parts models' states (disassembler)

The scanner lists each parts model and the functions that load its name, usually the precache (`+32`). The rest is
reading code. Decompile only the functions you need: a Hex-Rays pass over the whole `client.dll` takes more than half
an hour.

1. **Precache** (`+32`): the parts model names and which weapon ids use which (`CRoboArm3` takes table entry 6 when
   the weapon id is 745).
2. **Deploy** (`+1152`) and **update** (`+1168`), and for knife helpers their own slots: how the part is set up and
   changed. The game keeps a part in one of two places:
   * an `ISharedDataMgr` slot (alteration ammogun, sfboomerang), edited through `std::function` lambdas passed to the
     manager's vtable `+2104` (`0x838`). The slot record holds `+0` model index, `+4` sequence, `+8` body, `+12` skin,
     `+16` start frame, `+20` frame rate, `+24` start time. The scanner shows these lambdas as `?$_Func_impl_no_alloc`.
   * the view entity's own fields (leapstrikegun, linkattacksg, roboarm): `+932` model index, `+4080` sequence, `+4084`
     skin, `+4088` body, `+4092` frame, `+4096` frame rate, `+4100` start time.
3. Each place the code writes these fields is a state: note the condition (mode on, attack, reload), the values, and
   how long it lasts. Sequence numbers are indexes into the parts model: write the index (`"sequence": 3`), since a
   model can repeat a label, and open the parts model to name the state after its sequence (`"name": "change_start"`).
   A label (`"sequence": "change_start"`) also works where the model has it only once.
4. A sequence of `-1` means the part plays the main model's sequence and frame; a frame rate of 0 holds the start frame
   (the alteration ammogun gauge); a skin copied from the main model is `"skin": -1`.

Write the result as `viewModelParts` (format in [bin/data/csomv/clients/README.md](../bin/data/csomv/clients/README.md#view-model-parts-in-the-json)), with
the functions you read in the `note` of `metadata`, so the next update can be checked against them. `bin/data/csomv/clients/v_roboarm.client.json`
is a complete example.

## 4. Check in the viewer

Put the json next to the model, or in `bin/data/csomv/clients/` to ship it, and open the model. The CSO **Model Info** tab shows
which json was read, **View Model Parts** lists the parts and their states, **Textures** the scrolling bodyparts,
**Events & Effects** everything the client and server data plays, and **Weapon State** sets the variables `when` tests;
switch the states (after editing the json, **File > Reload Model** reads it again) and compare with the game's look (videos or
screenshots, since the game itself cannot be inspected while it runs).

## Keeping the databases

An IDA (`.i64`) or Ghidra database of `client.dll` takes a long time to build. Keep it next to your copy of the file
and build a new one only for a new `client.dll`. Run any script that changes the database on a copy of it first.
