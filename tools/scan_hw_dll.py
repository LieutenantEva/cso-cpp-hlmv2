"""Scan a CSO x64 hw.dll (the engine) for the data of bin/data/csomv/engines/:

* weapon ids (default): the ids its weapons/*.json loader enables, the case labels of the switch on "ingameID" whose
  default branch logs "Not Enabled %s." and drops the record. Uses the signatures of bin/data/csomv/engine_weapondata.json, the file
  the viewer reads for the same scan (it falls back to the file's "fallback" ranges when no signature matches). With
  --write, the ids replace that "fallback" (with --build as its label). Exit code 1 when no signature matches: add one
  to the json (the fields are described in bin/data/csomv/engines/README.md).
* --skins: the static skin model table (KR build 10977 sub_1800BD130: alias model, base model, texture prefix per entry,
  entry 0 empty), rebuilt from the code that constructs its strings, compared with the "basePath" variants of
  engines/*.engine.json. The run-time entries (weapons/*.json texPrefix records, v_zombibomb2_<skin>) are not in it.
  --list prints every entry.
* --hands: the hand texture table the character hands code uses (build 11002 RVA 0x176B430, 40 byte records: file
  name, texture name, matchHeight, width, height, offset x, y), found with the anchorString and layout of
  bin/data/csomv/engine_handtextures.json as the viewer does, compared with the file's "fallback" records. With --write
  the records replace that "fallback".

Prints the GoldSrc build number first (days since Oct 24 1996 of the compile time string in hw.dll): builds are named
by it, e.g. "build 11002".

Static only: the file is opened read only and never loaded or run.

    python -I scan_hw_dll.py <path to Bin/hw.dll> [--json <engine_weapondata.json>] [--write [--build "KR hw.dll build 11002"]]
    python -I scan_hw_dll.py <path to Bin/hw.dll> --skins [--list]
    python -I scan_hw_dll.py <path to Bin/hw.dll> --hands [--json <engine_handtextures.json>] [--write [--build "..."]]

Needs: Python 3.9+; --skins also needs capstone (pip install capstone).
"""

import argparse
import json
import os
import re
import struct
import sys

CSOMV_DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "bin", "data", "csomv")
DEFAULT_JSON = os.path.join(CSOMV_DATA, "engine_weapondata.json")
DEFAULT_HANDS_JSON = os.path.join(CSOMV_DATA, "engine_handtextures.json")


class Image:
    """The sections of a PE file, for RVA <-> file offset."""

    def __init__(self, data):
        self.data = data
        if data[:2] != b"MZ":
            raise ValueError("not a PE file")
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        if data[pe:pe + 4] != b"PE\0\0":
            raise ValueError("not a PE file")
        count, opt_size = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
        self.sections = []
        for i in range(count):
            s = pe + 24 + opt_size + i * 40
            name = data[s:s + 8].rstrip(b"\0")
            vsize, va, rsize, raw = struct.unpack_from("<IIII", data, s + 8)
            self.sections.append((name, va, max(vsize, rsize), raw, rsize))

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

    def section(self, name):
        for s in self.sections:
            if s[0] == name:
                return s
        return None

    def read(self, rva, size):
        off = self.rva_to_offset(rva)
        return None if off is None or off + size > len(self.data) else self.data[off:off + size]


MONTHS = ("Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec")
MONTH_DAYS = (31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31)


def goldsrc_build(data):
    """(build number, "HH:MM:SS Mon DD YYYY") of hw.dll's compile time string, or (None, None): the engine's build number
    is the days since Oct 24 1996. Ported from build_number() of oxiKKK's goldsrc-buildnumber-extractor (MIT License,
    Copyright (c) 2025 oxiKKK: licenses/goldsrc-buildnumber-extractor/LICENSE)."""
    m = re.search(rb"\d{2}:\d{2}:\d{2}\s+(Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec)\s+(\d{1,2})\s+(\d{4})", data)
    if not m:
        return None, None
    month = MONTHS.index(m.group(1).decode())
    y = int(m.group(3)) - 1900
    d = sum(MONTH_DAYS[:month]) + int(m.group(2)) - 1 + int((y - 1) * 365.25)
    if y % 4 == 0 and month > 1:
        d += 1
    return d - 34995, m.group(0).decode()


def compile_pattern(text):
    return re.compile(b"".join(b"." if t == "??" else re.escape(bytes([int(t, 16)])) for t in text.split()), re.S)


def references(img, rva, string_rvas, span=96):
    """Whether code at rva (after one leading jmp) has a lea r64, [rip+disp32] of one of string_rvas."""
    for _ in range(2):
        code = img.read(rva, span)
        if code is None:
            return False
        for i in range(len(code) - 7):
            if code[i] in (0x48, 0x4C) and code[i + 1] == 0x8D and (code[i + 2] & 0xC7) == 0x05:
                if rva + i + 7 + struct.unpack_from("<i", code, i + 3)[0] in string_rvas:
                    return True
        if code[0] == 0xE9:
            rva += 5 + struct.unpack_from("<i", code, 1)[0]
        elif code[0] == 0xEB:
            rva += 2 + struct.unpack_from("<b", code, 1)[0]
        else:
            return False
    return False


def decode(img, rva, sig):
    """The enabled ids of the switch matched at rva, or None if a field does not check out."""
    def i32(field):
        return struct.unpack("<i", img.read(rva + sig[field], 4))[0]

    def rel(field):
        return rva + sig[field] + 4 + i32(field)

    low = -i32("lowNegated")
    count = (i32("lastCase") & 0xFFFFFFFF) + 1
    default = rel("defaultRel32")
    if rel("imageBaseRel32") != 0 or not 0 < count <= 0x10000:
        return None
    index = img.read(i32("indexTable"), count)
    if index is None:
        return None
    slots = max(index) + 1
    table = img.read(i32("jumpTable"), slots * 4)
    if table is None:
        return None
    targets = struct.unpack("<%dI" % slots, table)
    return default, [low + i for i in range(count) if targets[index[i]] != default]


def scan(img, spec):
    anchor = spec["anchorString"].encode() + b"\0"
    string_rvas = set()
    start = 0
    while (off := img.data.find(anchor, start)) >= 0:
        rva = img.offset_to_rva(off)
        if rva is not None:
            string_rvas.add(rva)
        start = off + 1
    if not string_rvas:
        return None, "no \"%s\" string" % spec["anchorString"]

    text = img.section(b".text")
    if text is None:
        return None, "no .text section"
    _, va, _, raw, rsize = text
    code = img.data[raw:raw + rsize]

    for sig in spec["signatures"]:
        found = []
        for m in compile_pattern(sig["pattern"]).finditer(code):
            rva = va + m.start()
            result = decode(img, rva, sig)
            if result and references(img, result[0], string_rvas):
                found.append((rva, result[1]))
        if len(found) == 1:
            return (sig["name"], found[0][0], found[0][1]), None
        if len(found) > 1:
            print("signature \"%s\": %d matches, skipped" % (sig["name"], len(found)), file=sys.stderr)
    return None, "no signature matched once"


def ranges(ids):
    out = []
    for i in ids:
        if out and i == out[-1][1] + 1:
            out[-1][1] = i
        else:
            out.append([i, i])
    return out


def write_fallback(path, rs, build):
    """Replaces the "fallback" object, keeping the rest of the file as written (CRLF, layout)."""
    raw = open(path, "rb").read()
    text = raw.decode("utf-8")
    nl = "\r\n" if "\r\n" in text else "\n"
    items = ["[%d, %d]" % (a, b) for a, b in rs]
    lines, line = [], "      "
    for k, item in enumerate(items):
        piece = item + (", " if k + 1 < len(items) else "")
        if len(line) + len(piece) > 120:
            lines.append(line.rstrip())
            line = "      "
        line += piece
    lines.append(line.rstrip())
    block = ('"fallback": {' + nl + '    "build": ' + json.dumps(build) + "," + nl + '    "ranges": [' + nl
             + nl.join(lines) + nl + "    ]" + nl + "  }")
    new, n = re.subn(r'"fallback"\s*:\s*\{.*?\]\s*\]\s*\}', lambda m: block, text, count=1, flags=re.S)
    if n != 1:
        sys.exit("no \"fallback\" object in %s" % path)
    json.loads(new)
    open(path, "wb").write(new.encode("utf-8"))


# --- the hand texture table (--hands) ---------------------------------------------------------------------------

HAND_FIELDS = ("recordSize", "file", "texture", "matchHeight", "width", "height", "offsetX", "offsetY")


def image_base(img):
    pe = struct.unpack_from("<I", img.data, 0x3C)[0]
    magic = struct.unpack_from("<H", img.data, pe + 24)[0]
    if magic == 0x20B:
        return struct.unpack_from("<Q", img.data, pe + 24 + 24)[0]
    if magic == 0x10B:
        return struct.unpack_from("<I", img.data, pe + 24 + 28)[0]
    return 0


def image_string(img, base, va):
    """The printable NUL terminated string at a virtual address (at most 128 characters), else None."""
    if va <= base or va - base > 0x7FFFFFFF:
        return None
    off = img.rva_to_offset(va - base)
    if off is None:
        return None
    end = img.data.find(b"\0", off, off + 130)
    if end <= off:
        return None
    raw = img.data[off:end]
    return raw.decode("ascii") if all(0x20 <= c <= 0x7E for c in raw) else None


def hand_record(img, base, rva, lay):
    """The record at an RVA as the fallback's dict, if it looks like one (same checks as the viewer), else None."""
    off = img.rva_to_offset(rva) if rva >= 0 else None
    if off is None or img.rva_to_offset(rva + lay["recordSize"] - 1) != off + lay["recordSize"] - 1:
        return None
    ptr = lambda f: struct.unpack_from("<Q", img.data, off + lay[f])[0]
    num = lambda f: struct.unpack_from("<i", img.data, off + lay[f])[0]
    file, texture = image_string(img, base, ptr("file")), image_string(img, base, ptr("texture"))
    if not file or not texture or len(file) <= 4 or not file.lower().endswith(".tga"):
        return None
    rec = {"file": file, "texture": texture, "matchHeight": num("matchHeight"), "width": num("width"),
           "height": num("height"), "offset": [num("offsetX"), num("offsetY")]}
    if not all(0 < rec[k] <= 16384 for k in ("matchHeight", "width", "height")):
        return None
    if not all(-4096 <= v <= 4096 for v in rec["offset"]):
        return None
    return rec


def scan_hands(img, spec):
    """(table RVA, records) or (None, error)."""
    lay = spec.get("layout", {})
    if any(not isinstance(lay.get(k), int) or lay[k] < 0 for k in HAND_FIELDS) or not spec.get("anchorString"):
        return None, "no valid layout / anchorString in the json"
    base = image_base(img)
    needle = spec["anchorString"].encode("ascii") + b"\0"
    found = []
    i = img.data.find(needle)
    while i >= 0:
        rva = img.offset_to_rva(i) if i == 0 or img.data[i - 1] == 0 else None
        if rva is not None:
            ref = img.data.find(struct.pack("<Q", base + rva))
            while ref >= 0:
                r = img.offset_to_rva(ref)
                if r is not None and r % 8 == 0 and hand_record(img, base, r - lay["file"], lay) and r - lay["file"] not in found:
                    found.append(r - lay["file"])
                ref = img.data.find(struct.pack("<Q", base + rva), ref + 1)
        i = img.data.find(needle, i + 1)
    if len(found) != 1:
        return None, "%d records name \"%s\"" % (len(found), spec["anchorString"])
    first = found[0]
    for _ in range(64):
        if not hand_record(img, base, first - lay["recordSize"], lay):
            break
        first -= lay["recordSize"]
    records, rva = [], first
    while len(records) < 64:
        rec = hand_record(img, base, rva, lay)
        if not rec:
            break
        records.append(rec)
        rva += lay["recordSize"]
    return first, records


def write_hand_fallback(path, records, build):
    """Replaces the "fallback" object (the file's last key), keeping the rest as written (CRLF, layout)."""
    text = open(path, "rb").read().decode("utf-8")
    nl = "\r\n" if "\r\n" in text else "\n"
    rows = [("      { \"file\": %s, \"texture\": %s, \"matchHeight\": %d, \"width\": %d, \"height\": %d, \"offset\": [%d, %d] }"
             % (json.dumps(r["file"]), json.dumps(r["texture"]), r["matchHeight"], r["width"], r["height"], *r["offset"]))
            for r in records]
    block = ('"fallback": {' + nl + '    "build": ' + json.dumps(build) + "," + nl + '    "handTextures": [' + nl
             + ("," + nl).join(rows) + nl + "    ]" + nl + "  }" + nl)
    start, end = text.find('"fallback"'), text.rstrip().rfind("}")
    if start < 0 or end < start:
        sys.exit("no \"fallback\" object in %s" % path)
    new = text[:start] + block + text[end:]
    old, parsed = json.loads(text), json.loads(new)
    if {k: v for k, v in old.items() if k != "fallback"} != {k: v for k, v in parsed.items() if k != "fallback"}:
        sys.exit("\"fallback\" is not the last key of %s: not written" % path)
    open(path, "wb").write(new.encode("utf-8"))


# --- the static skin model table (--skins) ---------------------------------------------------------------------

def function_ranges(img):
    """Function [begin, end) RVAs from the x64 exception directory (.pdata)."""
    pe = struct.unpack_from("<I", img.data, 0x3C)[0]
    opt = pe + 24
    rva, size = struct.unpack_from("<II", img.data, opt + 112 + 3 * 8)
    raw = img.read(rva, size) or b""
    return sorted({struct.unpack_from("<II", raw, i) for i in range(0, len(raw) - 11, 12)})


def decode_skin_strings(img, begin, end):
    """The strings the function constructs, in order: std::string objects filled inline from .rdata chunks or
    immediates and ended by a "mov byte ptr [...+len], 0", or built from a literal by a call with rdx = the literal and
    rcx = a stack slot. None for a string that could not be read."""
    import capstone
    from capstone import x86_const as X

    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    md.detail = True
    code = img.read(begin, end - begin)
    if code is None:
        return []

    def name(reg):
        n = md.reg_name(reg)
        if n[0] == "r" and n[-1] in "dwb" and n[1:-1].isdigit():
            return n[:-1]
        return {"eax": "rax", "ecx": "rcx", "edx": "rdx", "ebx": "rbx", "esi": "rsi", "edi": "rdi", "ax": "rax",
                "cx": "rcx", "dx": "rdx", "al": "rax", "cl": "rcx", "dl": "rdx"}.get(n, n)

    regs, heap, stack, slots, strings = {}, {}, {}, [], []
    objects = 0

    def key_of(op):
        m = op.mem
        if m.base == X.X86_REG_RIP or m.index or not m.base:
            return None
        b = name(m.base)
        if b in ("rbp", "rsp"):
            return ("s", b, m.disp)
        v = regs.get(b)
        return ("h", v[1], m.disp) if v and v[0] == "obj" else None

    for ins in md.disasm(code, begin):
        ops, mn = ins.operands, ins.mnemonic
        if mn == "lea" and ops[1].mem.base == X.X86_REG_RIP:
            regs[name(ops[0].reg)] = ("addr", ins.address + ins.size + ops[1].mem.disp)
            continue
        if mn == "lea" and ops[1].mem.base and name(ops[1].mem.base) in ("rbp", "rsp"):
            regs[name(ops[0].reg)] = ("slot", ops[1].mem.disp)
            continue
        if mn == "call":
            a, c = regs.get("rdx"), regs.get("rcx")
            if a and a[0] == "addr" and c and c[0] == "slot":
                b = img.read(a[1], 512)
                strings.append(b[:b.index(b"\0")] if b and b"\0" in b else None)
            for r in ("rax", "rcx", "rdx", "r8", "r9", "r10", "r11"):
                regs.pop(r, None)
            objects += 1
            heap[objects] = bytearray()
            regs["rax"] = ("obj", objects)
            continue
        if len(ops) != 2:
            continue
        d, s = ops
        val = None
        if s.type == X.X86_OP_MEM and s.mem.base == X.X86_REG_RIP:
            b = img.read(ins.address + ins.size + s.mem.disp, s.size)
            val = ("blob", b) if b is not None else None
        elif s.type == X.X86_OP_IMM:
            val = ("blob", struct.pack("<q", s.imm)[:d.size])
        elif s.type == X.X86_OP_REG:
            if mn in ("xorps", "pxor") and d.type == X.X86_OP_REG and s.reg == d.reg:
                regs[name(d.reg)] = ("zero",)
                continue
            val = regs.get(name(s.reg))
        if d.type == X.X86_OP_REG:
            if mn.startswith("mov"):
                regs[name(d.reg)] = val
            else:
                regs.pop(name(d.reg), None)
            continue
        if d.type != X.X86_OP_MEM or not mn.startswith("mov"):
            continue
        key = key_of(d)
        if key is None or val is None:
            continue
        if val[0] == "zero":
            if key[0] == "s" and d.size == 16:
                slots.append((key[1], key[2]))
            continue
        if val[0] != "blob":
            continue
        data = val[1][:d.size]
        if d.size == 1 and data == b"\0":
            if key[0] == "h":
                strings.append(bytes(heap[key[1]][:key[2]]))
            else:
                starts = [o for b, o in slots if b == key[1] and 0 <= key[2] - o < 16]
                strings.append(bytes(stack.get((key[1], max(starts) + i), 0) for i in range(key[2] - max(starts)))
                               if starts else None)
            continue
        if key[0] == "s":
            for i, c in enumerate(data):
                stack[(key[1], key[2] + i)] = c
        else:
            buf = heap[key[1]]
            if len(buf) < key[2] + len(data):
                buf.extend(b"\0" * (key[2] + len(data) - len(buf)))
            buf[key[2]:key[2] + len(data)] = data
    return strings


def scan_skins(img):
    """(function RVA, [(alias, base, prefix), ...]) of the skin model table builder, or (None, reason)."""
    import bisect

    funcs = function_ranges(img)
    starts = [f[0] for f in funcs]
    literals = set()
    for m in re.finditer(rb"models/[ -~]{3,200}?\.mdl\0", img.data):
        rva = img.offset_to_rva(m.start())
        if rva is not None:
            literals.add(rva)

    text = img.section(b".text")
    _, va, _, raw, rsize = text
    code = img.data[raw:raw + rsize]
    counts = {}
    for m in re.finditer(rb"[\x48\x4c]\x8d[\x05\x0d\x15\x1d\x25\x2d\x35\x3d]", code):
        rva = va + m.start()
        if rva + 7 + struct.unpack_from("<i", code, m.start() + 3)[0] in literals:
            k = bisect.bisect_right(starts, rva) - 1
            if k >= 0 and funcs[k][0] <= rva < funcs[k][1]:
                counts[funcs[k]] = counts.get(funcs[k], 0) + 1

    # The builder is one of the functions with the most model literals; it is the one that decodes as a table.
    for (begin, end), _ in sorted(counts.items(), key=lambda x: -x[1])[:5]:
        strings = decode_skin_strings(img, begin, end)
        if len(strings) < 6 or len(strings) % 3 or any(s is None for s in strings) or any(strings[:3]):
            continue
        entries = [tuple(s.decode("latin-1") for s in strings[i:i + 3]) for i in range(3, len(strings), 3)]
        if all(a.startswith("models/") and b.startswith("models/") for a, b, _ in entries):
            return begin, entries
    return None, "no function decodes as the skin model table"


def compare_skins(entries, engines_dir):
    data = {}
    for f in sorted(os.listdir(engines_dir)):
        if not f.lower().endswith(".engine.json"):
            continue
        root = json.load(open(os.path.join(engines_dir, f), encoding="utf-8-sig"))
        for path, entry in root.get("models", {}).items():
            if "basePath" in entry:
                data.setdefault(path.lower(), (entry["basePath"].lower(), entry.get("texturePrefix", ""), f))

    first = {}
    for alias, base, prefix in entries:
        first.setdefault(alias.lower(), (base.lower(), prefix))  # hw.dll keeps the first of a duplicated name

    missing = sorted(a for a in first if a not in data)
    differ = sorted((a, first[a], data[a][:2], data[a][2]) for a in first if a in data and first[a] != data[a][:2])
    extra = sorted(a for a in data if a not in first)
    return len(first), missing, differ, extra


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("hw_dll")
    ap.add_argument("--json", help="engine_weapondata.json, with --hands engine_handtextures.json (default: the viewer's)")
    ap.add_argument("--engines", default=os.path.join(CSOMV_DATA, "engines"), help="with --skins: the engines/ folder to compare")
    ap.add_argument("--write", action="store_true", help="store the ids (with --hands: the records) as the json's fallback")
    ap.add_argument("--build", help="label of the fallback (with --write; default \"hw.dll build <its build number>\")")
    ap.add_argument("--skins", action="store_true", help="the static skin model table, compared with engines/*.engine.json")
    ap.add_argument("--list", action="store_true", help="with --skins: print every entry")
    ap.add_argument("--hands", action="store_true", help="the hand texture table, compared with engine_handtextures.json")
    args = ap.parse_args()

    img = Image(open(args.hw_dll, "rb").read())
    build, stamp = goldsrc_build(img.data)
    print("hw.dll build %s (%s)" % (build, stamp) if build is not None else "hw.dll build: no compile time string")

    if args.skins:
        begin, entries = scan_skins(img)
        if begin is None:
            print("%s: %s" % (args.hw_dll, entries))
            return 1
        print("skin model table builder at RVA 0x%X: %d entries (entry 0 empty, not counted)" % (begin, len(entries)))
        if args.list:
            for alias, base, prefix in entries:
                print("%s\t%s\t%s" % (alias, base, prefix))
        n, missing, differ, extra = compare_skins(entries, args.engines)
        print("engines/*.engine.json: %d names checked, %d missing, %d different, %d only in the json (run-time entries such "
              "as v_zombibomb2_<skin>, or no longer in hw.dll)" % (n, len(missing), len(differ), len(extra)))
        for a in missing:
            print("  missing: %s -> %s %s" % (a, *[e for e in entries if e[0].lower() == a][0][1:]))
        for a, dll, js, f in differ:
            print("  different: %s: hw.dll %s, %s %s" % (a, dll, f, js))
        for a in extra:
            if "zombibomb2_" not in a:
                print("  only in the json: %s" % a)
        return 0

    if args.hands:
        path = args.json or DEFAULT_HANDS_JSON
        spec = json.load(open(path, encoding="utf-8-sig"))
        rva, records = scan_hands(img, spec)
        if rva is None:
            print("%s: %s" % (args.hw_dll, records))
            return 1
        print("hand texture table at RVA 0x%X: %d records" % (rva, len(records)))
        for r in records:
            print("  %-16s %-30s matchHeight %d, %dx%d, offset %d %d" % (r["file"], r["texture"], r["matchHeight"], r["width"],
                                                                         r["height"], *r["offset"]))
        fallback = spec.get("fallback", {}).get("handTextures", [])
        print("fallback records in the json: %s" % ("the same" if fallback == records else "DIFFERENT"))
        if args.write:
            label = args.build or ("hw.dll build %d" % build if build is not None else None)
            if not label:
                sys.exit("no build number in the hw.dll: give --build")
            write_hand_fallback(path, records, label)
            print("wrote the fallback to %s" % path)
        return 0

    args.json = args.json or DEFAULT_JSON
    spec = json.load(open(args.json, encoding="utf-8-sig"))

    result, error = scan(img, spec)
    if result is None:
        print("%s: %s" % (args.hw_dll, error))
        return 1

    name, rva, enabled = result
    rs = ranges(enabled)
    print("signature \"%s\" at RVA 0x%X: %d ids enabled" % (name, rva, len(enabled)))
    print(", ".join("%d-%d" % (a, b) if a != b else str(a) for a, b in rs))

    fallback = [list(r) for r in spec.get("fallback", {}).get("ranges", [])]
    print("fallback ranges in the json: %s" % ("the same" if fallback == rs else "DIFFERENT"))

    if args.write:
        label = args.build or ("hw.dll build %d" % build if build is not None else None)
        if not label:
            sys.exit("no build number in the hw.dll: give --build")
        write_fallback(args.json, rs, label)
        print("wrote the fallback to %s" % args.json)
    return 0


if __name__ == "__main__":
    sys.exit(main())
