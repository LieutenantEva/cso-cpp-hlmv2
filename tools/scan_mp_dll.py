"""Scan a CSO x64 mp.dll (the server) for the knife tables behind the melee jsons of bin/data/csomv/servers/:
per knife type (the player's knife type picks the CKnife helper, not the InGameID) the model table
(KR build 10977: off_182472DA0, 6 qwords: v model, p model, alternative v / p model, player animation extension,
deploy data) and the sound table (off_182475140, 21 qwords: [0] draw sample, then four groups of a count and four
samples: miss, hit wall, stab hit, slash hit).

Prints the rows, then checks each type against the data: a model no client, server or engine json names (not even as a
variant or modelPath), and a sample of the row that neither servers/<stem>.server.json nor clients/<stem>.client.json
names (nor any client or server json that names the model, nor those of the base model when it is an engine
variant: a texture skin folded into its base weapon's json). Some of those
are on purpose (a helper whose own code plays other samples, a type whose model is not in the game
files, a sample shared with another json): read them as a list to look at, not as errors.

Static only: the file is opened read only and never loaded or run.

    python -I scan_mp_dll.py <path to Bin/mp.dll> [--list] [--type N] [--data <data/csomv folder>] [--models <folder>]

--models: a folder of extracted v_*.mdl files; a sample the model itself names (a sound event of its sequences, mostly
the draw sound) then counts as played and is not listed.

The tables are found by their first row (models/v_knife.mdl, models/p_knife.mdl, models/v_knife_w.mdl; and
weapons/knife_deploy1.wav, 2, weapons/knife_slash1.wav) and read while the rows stay valid.

Needs: Python 3.9+ (standard library only).
"""

import argparse
import json
import os
import re
import struct
import sys

CSOMV_DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "bin", "data", "csomv")

MODEL_STRIDE = 6
SOUND_STRIDE = 21
SOUND_GROUPS = (("miss", 1), ("wall", 6), ("stab", 11), ("hit", 16))


class Image:
    def __init__(self, data):
        self.data = data
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0":
            raise ValueError("not a PE file")
        count, opt_size = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
        self.base = struct.unpack_from("<Q", data, pe + 24 + 24)[0]
        self.sections = []
        for i in range(count):
            s = pe + 24 + opt_size + i * 40
            vsize, va, rsize, raw = struct.unpack_from("<IIII", data, s + 8)
            self.sections.append((data[s:s + 8].rstrip(b"\0"), va, max(vsize, rsize), raw, rsize))

    def rva_to_offset(self, rva):
        for _, va, size, raw, rsize in self.sections:
            if va <= rva < va + size and rva - va < rsize:
                return raw + rva - va
        return None

    def offset_to_rva(self, off):
        for _, va, _, raw, rsize in self.sections:
            if raw <= off < raw + rsize:
                return va + off - raw
        return None

    def qword(self, rva):
        off = self.rva_to_offset(rva)
        return None if off is None or off + 8 > len(self.data) else struct.unpack_from("<Q", self.data, off)[0]

    def cstring(self, va):
        """The string a pointer (VA) points at, or None."""
        if va is None or not self.base <= va < self.base + 0x80000000:
            return None
        off = self.rva_to_offset(va - self.base)
        if off is None:
            return None
        end = self.data.find(b"\0", off, off + 512)
        if end < 0:
            return None
        text = self.data[off:end]
        return text.decode("latin-1") if all(0x20 <= c < 0x7F for c in text) else None

    def string_vas(self, text):
        out = set()
        needle = text.encode() + b"\0"
        start = 0
        while (off := self.data.find(needle, start)) >= 0:
            if off == 0 or self.data[off - 1] == 0:
                rva = self.offset_to_rva(off)
                if rva is not None:
                    out.add(self.base + rva)
            start = off + 1
        return out

    def find_row(self, first):
        """RVAs of the qword runs matching first: a list of sets of VAs or ints."""
        candidates = [struct.pack("<Q", va) for va in first[0]] if isinstance(first[0], set) else [struct.pack("<Q", first[0])]
        found = []
        for name, va, size, raw, rsize in self.sections:
            if name in (b".text", b".pdata", b".reloc"):
                continue
            block = self.data[raw:raw + rsize]
            for c in candidates:
                start = 0
                while (i := block.find(c, start)) >= 0:
                    start = i + 1
                    if i % 8:
                        continue
                    ok = True
                    for k, want in enumerate(first[1:], 1):
                        if i + k * 8 + 8 > len(block):
                            ok = False
                            break
                        v = struct.unpack_from("<Q", block, i + k * 8)[0]
                        if not (v in want if isinstance(want, set) else v == want):
                            ok = False
                            break
                    if ok:
                        found.append(va + i)
        return found


def read_models(img, rva):
    rows = []
    while True:
        q = [img.qword(rva + (len(rows) * MODEL_STRIDE + i) * 8) for i in range(MODEL_STRIDE)]
        s = [img.cstring(v) for v in q[:5]]
        if any(x is None for x in s) or not s[0].startswith("models/") \
                or not all(x == "" or x.startswith("models/") for x in s[1:4]):
            return rows
        rows.append({"v": s[0], "p": s[1], "altV": s[2], "altP": s[3], "anim": s[4], "deploy": q[5]})


def read_sounds(img, rva, limit):
    rows = []
    while len(rows) < limit:
        q = [img.qword(rva + (len(rows) * SOUND_STRIDE + i) * 8) for i in range(SOUND_STRIDE)]
        if any(v is None for v in q):
            return rows
        draw = img.cstring(q[0])
        groups = {}
        ok = draw is not None
        for name, at in SOUND_GROUPS:
            count = q[at]
            samples = [img.cstring(v) for v in q[at + 1:at + 5]]
            if not 0 <= count <= 4 or any(x is None for x in samples[:count]):
                ok = False
                break
            groups[name] = [x for x in samples[:count] if x]
        if not ok:
            return rows
        rows.append(dict(draw=draw, **groups))
    return rows


def load_data(folder):
    """{(kind, lower file name): lower text} of every clients/servers/engines json."""
    out = {}
    for kind in ("clients", "servers", "engines"):
        d = os.path.join(folder, kind)
        if os.path.isdir(d):
            for f in os.listdir(d):
                if f.lower().endswith(".json"):
                    out[(kind, f.lower())] = open(os.path.join(d, f), encoding="utf-8-sig").read().lower().replace("\\\\", "/")
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("mp_dll")
    ap.add_argument("--list", action="store_true", help="print every knife type's row")
    ap.add_argument("--type", type=int, help="print one knife type's row")
    ap.add_argument("--data", default=CSOMV_DATA, help="the data/csomv folder to check (default: the viewer's)")
    ap.add_argument("--models", help="folder of extracted v_*.mdl: samples the model names count as played")
    args = ap.parse_args()

    img = Image(open(args.mp_dll, "rb").read())

    v, p, vw = (img.string_vas("models/v_knife.mdl"), img.string_vas("models/p_knife.mdl"),
                img.string_vas("models/v_knife_w.mdl"))
    models_at = img.find_row([v, p, vw, p])
    sounds_at = img.find_row([img.string_vas("weapons/knife_deploy1.wav"), 2, img.string_vas("weapons/knife_slash1.wav")])
    if not models_at or not sounds_at:
        print("knife tables not found (model table candidates %d, sound table candidates %d)" % (len(models_at), len(sounds_at)))
        return 1

    # Other tables and later rows start like row 0 (types that use the default knife data): the table is the
    # candidate with the most valid rows.
    models_rva, models = max(((r, read_models(img, r)) for r in models_at), key=lambda x: len(x[1]))
    sounds_rva, sounds = max(((r, read_sounds(img, r, 4096)) for r in sounds_at), key=lambda x: len(x[1]))
    print("model table at RVA 0x%X: %d rows; sound table at RVA 0x%X: %d rows"
          % (models_rva, len(models), sounds_rva, len(sounds)))
    if len(models) != len(sounds):
        print("  the tables differ in length: types past %d are left out" % min(len(models), len(sounds)))
    models = models[:len(sounds)]

    for t, m in enumerate(models):
        if args.list or args.type == t:
            s = sounds[t] if t < len(sounds) else {}
            print("%3d  %s  %s  alt %s %s  anim %s" % (t, m["v"], m["p"], m["altV"], m["altP"], m["anim"]))
            if s:
                print("     draw %s | miss %s | wall %s | stab %s | hit %s"
                      % (s["draw"] or "-", ", ".join(s["miss"]) or "-", ", ".join(s["wall"]) or "-",
                         ", ".join(s["stab"]) or "-", ", ".join(s["hit"]) or "-"))

    # Later rows repeat earlier models; check each model once, with its first type.
    data = load_data(args.data)
    bases = {}
    for (kind, f), text in data.items():
        if kind == "engines":
            try:
                for path, entry in json.loads(text).get("models", {}).items():
                    if "basepath" in entry:
                        bases[path] = entry["basepath"]
            except ValueError:
                pass
    seen, unnamed, gaps = set(), [], []
    for t, m in enumerate(models):
        key = m["v"].lower()
        if key in seen:
            continue
        seen.add(key)
        stem = os.path.splitext(os.path.basename(key))[0]
        if not any(key in text for text in data.values()):
            unnamed.append((t, m["v"]))
            continue
        # The model's own jsons, those that name it, and for an engine variant (a texture skin) those of its base model:
        # a folded variant's sounds are in its base weapon's json.
        stems = {stem}
        if key in bases:
            stems.add(os.path.splitext(os.path.basename(bases[key]))[0])
        own = "".join(text for (kind, f), text in data.items()
                      if kind != "engines" and (key in text or any(f.startswith(x + ".") for x in stems)))
        s = sounds[t]
        samples = [s["draw"]] + s["miss"] + s["wall"] + s["stab"] + s["hit"]
        if args.models:
            mdl = os.path.join(args.models, os.path.basename(key))
            match = [f for f in os.listdir(args.models) if f.lower() == os.path.basename(key)]
            if match:
                own += open(os.path.join(args.models, match[0]), "rb").read().decode("latin-1").lower().replace("\\", "/")
        missing = sorted({x for x in samples if x and x.lower().replace("\\", "/") not in own
                          and x.lower().replace("\\", "/")[len("weapons/"):] not in own})
        if missing:
            gaps.append((t, stem, missing))

    print("check against %s: %d models, %d named by no json, %d with row samples no json of theirs names"
          % (os.path.normpath(args.data), len(seen), len(unnamed), len(gaps)))
    for t, model in unnamed:
        print("  named by no json: type %d %s" % (t, model))
    for t, stem, missing in gaps:
        print("  type %d %s: %s" % (t, stem, ", ".join(missing)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
