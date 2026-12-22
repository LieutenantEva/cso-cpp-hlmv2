# Server metadata (`data/csomv/metadata/`)

Captures of the data the CSO game server sends at login (hw.dll `Packet_Metadata`, vtable `0x18137FBB8`; the packet
handler is slot 2, `sub_180C489F0`). The first byte of a packet is the metadata index: indexes that name a game file
(`resource/item.csv`, `models/SkinWeaponInfo_server.json`, ..., set up in `sub_180C477E0`) arrive as file chunks
(`sub_180C4B7F0`); the others are binary records. No game file holds this data, so the viewer reads these captures.

The files are captured from the official client and written in the json layout (and under the file names) of the
CSNZ_Server project's metadata (`bin/Data/<name>.json` in https://github.com/JusicP/CSNZ_Server). They are newer
captures, not copies of that project's files.

## `WeaponPaints.json`

Metadata index 6: which weapons may take which weapon paints. hw.dll clears `WeaponPaintItemTable` (filled at start from
`resource/WeaponPaint/WeaponPaint_ItemID.csv`, of which the archives only have an old 9-weapon copy) and fills it from
the packet: u16 count, then per weapon u16 weapon item number, u16 n, n x u16 paint item numbers.

```json
{
  "Version": 1,
  "9259": { "Paints": [ 744, 9260 ] }
}
```

* `Version`: 1. Another version is reported and the file is not used.
* `"<weapon item number>"`: the weapon's Item.csv `;ID` (not its InGameID: M134 Blank is `;ID` 9259, InGameID 607).
* `Paints`: the paint item numbers (Item.csv `;ID`, also the paint id of `WeaponPaint_Texture.csv`) of that weapon.

The **Weapon Paint** tab leaves out a paint that any row lists for a weapon whose row does not list it; a paint no row
lists stays for every weapon whose model has its textures. Without this file the game's `WeaponPaint_ItemID.csv` is
used the same way. **Ignore item id mapping** (next to **Reload**) shows the left-out paints too, for weapons newer than
the capture.

The shipped capture lists 237 weapons and 105 paints. Weapons newer than the capture (for example vsk94w 760) have no
row, so they lose the listed paints until the file is replaced by a newer capture.
