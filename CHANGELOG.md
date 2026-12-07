# Changelog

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

