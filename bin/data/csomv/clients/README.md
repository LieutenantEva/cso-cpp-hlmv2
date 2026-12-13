# Client configs (extracted from client.dll)

Some things the game shows on a view model are not in the model or in any game data file: the x64 `client.dll`
sets them up in weapon code. The viewer reads them from one json per model, `<model file stem>.client.json`:

* **`viewModelParts`**: a second model drawn over the view model (the "parts" model).
* **`uvScroll`**: texture scrolling, set per bodypart.

The viewer looks for `<model file stem>.client.json` in this order (first found wins, no other fallback):

1. next to the model (your own or edited configs win; not for a model opened from the game archives);
2. `data\csomv\clients\` in the viewer's folder (the release ships this folder; it is `bin\data\csomv\clients`
   in the repository).

To get this data from a `client.dll` yourself (after a game update, or for another weapon), see
[docs/client-dll-extraction.md](../../../../docs/client-dll-extraction.md).

The viewer reads these files and never writes them. On the CSO **View Model Parts** tab you can switch the parts'
states, sequence, skin, body, start frame and frame rate, and add or remove parts; the CSO **Textures** tab changes the
bodypart scroll speeds. These are live tweaks: edit the json to keep a change, then use **File > Reload Model**.

## Bodypart UV scroll

The client keeps a scroll speed for each of the first 15 bodyparts of the view model (`ISharedDataMgr`, hw.dll
`SharedDataMgr` table at `+9072`, 16 bytes per bodypart: `+0` body, `+4` render amount, `+8`/`+12` u/v speed).
Weapon code sets it with vfunc `+2088` (`SetBodyPartUVScroll(bodypart, u, v)`, hw.dll `sub_180B670B0`). Before
each bodypart is drawn, the renderer (`sub_1814EEF60`, called by StudioRenderFinal `sub_1814F3510`) calls
engine_studio_api `SetUVScroll(0, 0)`, then for the view model `SetUVScroll(u, v)` with that bodypart's speeds
(vfunc `+2096`). hw.dll then gives every mesh of the bodypart the texture offset `frac(realtime) * speed / 255`,
except chrome meshes (texture flag 2). So 255 scrolls one texture width per second, and a speed that is not a
multiple of 255 jumps back once a second, in game too.

Parts models are drawn with the view entity, so their bodyparts get the same speeds.

Every call in `client.dll` (a scan of all code for this vfunc found these 11 calls in 8 functions; `tools/scan_client_dll.py` repeats it):

| View model | Weapon classes | Function (how it is called) | Bodypart, u, v | What scrolls |
| --- | --- | --- | --- | --- |
| `v_halogun.mdl` | CHaloGun | `sub_1809418B0` (deploy, vfunc `+1152`) | 2, 255, 0 | `$20_halogun_blue.bmp` |
| `v_halogunex.mdl` | CHaloGunEX | `sub_180955300` (deploy) | 2, 255, 0 | `$20halogunex_ef_v.bmp` |
| `v_asusas12.mdl` | CASUSAS12 | `sub_1807D82C0` (deploy) | 1, 765, 0 and 2, 765, 0 | `$0b_asusas12_effect_blue_v.bmp` (purple in skin 1), `$20_asusas12_v.bmp` of the shoot mesh |
| `v_winggun.mdl` | CWingGun | `sub_180DE6190` (deploy) | 2, 55, 0 and 3, 255, 0 | `$20_winggun_gold.bmp`, the laser textures |
| `v_winggunex.mdl` | CWingGunEx | `sub_180DEC270` (deploy) | 2, 255, 0 and 3, 255, 0 | `$0b_winggunex_gold.bmp`, the laser textures |
| `v_swordbombard.mdl`, `v_swordbombard17th.mdl` | CKnifeHelperSwordBombard, ...17th | `sub_180A27190` (knife helper vfunc `+144`) | 3, 0, 255 | `$0b_swordbombard_vfx.bmp` |
| `v_y21s4janusa..d.mdl` | CY21S4JanusA..D | `sub_180E215F0` (deploy) | 2, 255, 0 | Janus D: `$0b_y21s4janus_eyed.bmp`; A has only 2 bodyparts, so nothing scrolls |
| `v_lockongun.mdl`, `v_y21s2lockongunma..md.mdl` | CLockOnGun, CY21S2LockOnGunMA..MD | `sub_1812BC820` (from deploy `sub_180C21410`) | 2, 255, 0 | `$0b_lockongun_lcd.bmp`, `$0b_y21s2lockongunma_eye.bmp` |

No call ever sets a speed back to 0, and no game data file has scroll speeds: weapons without a call here do not
scroll. The per-entity records (`+2496`/`+2504`, used by the satellite MG and the server's message 55) hold a
render amount and a fade for other entities, not a scroll.

## View model parts: where the game keeps a part

| Path | Used by | Fields |
| --- | --- | --- |
| `ISharedDataMgr::ViewModelParts` slots 0 and 1, edited through `std::function` lambdas (manager vtable `+2104`) | alteration ammogun, sfboomerang | record `+0` model index, `+4` sequence, `+8` body, `+12` skin, `+16` start frame, `+20` frame rate, `+24` start time |
| the view entity's own parts fields | leapstrikegun, linkattacksg, roboarm | `+932` model index, `+4080` sequence, `+4084` skin, `+4088` body, `+4092` frame, `+4096` frame rate, `+4100` start time |

The renderer copies a slot record into the entity fields (lambda `sub_1814F5A90`). It swaps the view entity's
skin (`+800`, a short) and body (`+852`) for the part's, and draws the part model with the same origin and angles.

The part's bones are set up with `StudioMergeBones` (renderer vtable `+88`, `sub_1814F2CC0`), not with an attachment:
after the main model, `StudioSaveBones` (`+80`, `sub_1814F3B30`) keeps its bone names and transforms. Each part bone
whose name matches one of them (`_stricmp`) copies that transform; the other bones are animated from the part's own
sequence and concatenated with their parent. Every parts model's root bone is named after a bone of its main view
model, so the part follows the weapon. The viewer does the same.

## Every parts model the client knows

| Weapon (class, id) | Main view model | Parts model | Config |
| --- | --- | --- | --- |
| alterationammogun (577) | `v_alterationammogun.mdl` | slot 0 `v_alterationammogun_parts01.mdl`, slot 1 `..._parts02.mdl` | `v_alterationammogun.client.json` |
| alterationammogunex (746) | not in the archives | slot 0 `v_alterationammogunex_parts01.mdl`, slot 1 `..._parts02.mdl` (not in the archives) | none |
| CKnifeHelperSFBoomerang, CKnifeHelperSFBoomerang4 | `v_sfboomerang.mdl` | `v_sfboomerang_parts.mdl` | `v_sfboomerang.client.json` |
| CKnifeHelperSFBoomerang1/2/3 | not in the archives | `v_sfboomerang1_parts.mdl` (not in the archives) | none |
| CKnifeHelperSFBoomerang6 | `v_sfboomerang6.mdl` | `v_sfboomerang6_parts.mdl` | `v_sfboomerang6.client.json` |
| CLeapStrikeGun (547) | `v_leapstrikegun.mdl` | `v_leapstrikegun_parts.mdl` | `v_leapstrikegun.client.json` |
| CLeapStrikeGunEX (609) | `v_leapstrikegunex.mdl` | `v_leapstrikegunex_parts.mdl` | `v_leapstrikegunex.client.json` |
| CLinkAttackSG | `v_linkattacksg.mdl` | `v_linkattacksg_parts.mdl` | `v_linkattacksg.client.json` |
| CRoboArm1/2 (743, 744) | `v_roboarm.mdl` | `v_roboarm_parts.mdl` (743 stays in idle) | `v_roboarm.client.json` |
| CRoboArm3 (745) | `v_roboarm3.mdl` | `v_roboarm3_parts.mdl` | `v_roboarm3.client.json` |

"Not in the archives" means the client precaches the name, but no `.nar`/`.pak` of the sample install has the file.

## Json format

```json
{
  "weapon": "text shown in the tab",
  "source": "where it comes from",
  "uvScroll": [
    { "bodypart": 2, "u": 255, "v": 0, "note": "shown in the tab" }
  ],
  "viewModelParts": [
    {
      "slot": 0,
      "model": "models/v_x_parts.mdl",
      "note": "shown in the tab",
      "enabled": true,
      "state": "Idle",
      "sequence": "idle", "body": 0, "skin": 0, "frame": 0, "frameRate": 1,
      "states": [
        { "name": "Idle", "sequence": "idle", "body": 0, "skin": 0, "frame": 0, "frameRate": 1, "note": "..." }
      ]
    }
  ]
}
```

Both sections are optional.

* `uvScroll`: `bodypart` 0-14, `u` and `v` in 1/255 texture per second (the game's integers).
* `model`: a path relative to the main model, or a game path (`models/...`), searched like the other game files.
* `sequence`: an index or a name; `-1` plays the main model's sequence and frame.
* `skin`: an index, or `"main"` for the main model's skin (the sfboomerang parts copy it).
* `frame`: the start frame; with `frameRate` 0 the part holds that frame (the alteration ammogun gauge).
* `states`: the game states found in the client code. Without `state` the part starts in the first state, unless
  the part sets `sequence` itself. A part without `states` is drawn with its part-level fields.
