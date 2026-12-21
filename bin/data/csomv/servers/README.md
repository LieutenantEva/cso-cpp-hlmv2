# Server data (`<model file stem>.server.json`)

What the game's **mp.dll** (the server) weapon code does that shows in the view model: sounds it plays when it sends an
animation, such as the shotgun reload per shell insert, the launchers' fire sound and the flamethrower's timed fire sound.
The viewer reads the json of the open model from next to the model (not for a model opened from the archives), then from
this folder. No file: no server data.

The data is split by the game file it comes from:

* `clients/`: client.dll (fire sounds, shells, smoke, client effects). Its README describes the layout all files share.
* `engines/`: hw.dll (model variants, sprite origins).
* `servers/`: mp.dll (this folder).

## Layout

```json
{
  "metadata": { "version": 1, "type": "mp", "note": "where the data was read (addresses of the x64 mp.dll, build 10977)" },
  "models": {
    "models/v_xm1014.mdl": {
      "effects": [
        { "sequence": "insert", "eachSequenceLoop": true, "steps": [
          { "type": "sound", "path": ["weapons/reload1.wav", "weapons/reload3.wav"], "channel": 3, "pitch": [85, 116] } ] }
      ]
    }
  }
}
```

`metadata.version` and `type` are required (another version or type is not used, with a warning).

`effects` has the same format as the client data's (see `clients/README.md`, "Effects"); server files use `sound` steps: once
(mode 0), repeated on a timer (1) and stop (2). Each step's `note` names the mp.dll code. `when` tests the client json's
variables; the server files declare none of their own, though they could.

## In the viewer

The server's entries are added after the client's, so both run as one list when the view model's sequence changes. The CSO
**Events & Effects** tab lists them (source `mp`).

The shared shotgun reload (mp.dll `sub_181958D60`): at each shell insert with no own-sound flag, the weapon's sample or,
if none, `reload1.wav` / `reload3.wav` at random, on CHAN_ITEM, volume 1, attenuation 0.8, pitch 85 + RandomLong(0,31).
Weapons that pass "no sound" (M3, CM3Dragon, Bouncer, the rainbow gun) get no entry: their model events play the insert.
