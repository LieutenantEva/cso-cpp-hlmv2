"""Scan a CSO x64 client.dll for the bodypart UV scroll calls and the view model parts models of the viewer's
<model>.client.json files (bodypartEffects "uvScroll", viewModelParts "path"). The rest of the client data (events,
effects, variables, the parts' states) is read from the weapon code in a disassembler.

Static only: the file is read from disk, never loaded or run.

    python -I scan_client_dll.py <path to Bin/client.dll> [--vfunc auto | 0x830]

Prints:
  * every call through the vtable offset of ISharedDataMgr::SetBodyPartUVScroll, grouped by the function pointer
    global that returned the object, with the bodypart, u and v the caller loads into edx, r8d and r9d. The offset
    moves when a patch adds virtual functions (0x828 = +2088 in KR builds 10977 / 11002 and TW 10987, 0x830 in KR
    11016). By default it is found: of the 8-byte slots within 0x40 of 0x828, the one whose largest getter group has
    the most calls with all three as immediates (bodypart 0-14, |u|, |v| <= 4096); exit code 1 if no slot or two
    slots score best (then read it in the disassembler and pass --vfunc);
  * every "*_parts.mdl" string (the view model parts models the client precaches).

Needs: Python 3.9+, pefile, capstone (pip install pefile capstone).
See docs/client-dll-extraction.md.
"""

import argparse
import re
import struct
import sys

import capstone
import pefile
from capstone import x86_const as X


def section(pe, name):
    for s in pe.sections:
        if s.Name.rstrip(b"\0") == name:
            return s
    sys.exit(f"no {name.decode()} section")


def function_ranges(pe):
    """Function [begin, end) RVAs from the x64 exception directory (.pdata)."""
    d = pe.OPTIONAL_HEADER.DATA_DIRECTORY[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_EXCEPTION"]]
    raw = pe.get_data(d.VirtualAddress, d.Size)
    out = [struct.unpack_from("<III", raw, i) for i in range(0, len(raw) - 11, 12)]
    out.sort()
    return out


def primary_start(pe, unwind, start):
    """Follow chained unwind info (UNW_FLAG_CHAININFO) from a function chunk to the function start."""
    for _ in range(16):
        info = unwind.get(start)
        if info is None:
            return start
        head = pe.get_data(info, 4)
        if not head[0] >> 3 & 4:
            return start
        codes = head[2]
        start = struct.unpack_from("<I", pe.get_data(info + 4 + 2 * ((codes + 1) & ~1), 4))[0]
    return start


def containing(funcs, rva):
    lo, hi = 0, len(funcs) - 1
    while lo <= hi:
        mid = (lo + hi) // 2
        b, e = funcs[mid][:2]
        if rva < b:
            hi = mid - 1
        elif rva >= e:
            lo = mid + 1
        else:
            return b
    return None


class Vtables:
    """Finds the vtables (and so the classes, through MSVC RTTI) that hold a function."""

    def __init__(self, pe, image):
        self.pe, self.image = pe, image
        rdata = section(pe, b".rdata")
        self.lo = image + rdata.VirtualAddress
        self.hi = self.lo + rdata.Misc_VirtualSize
        self.data = rdata.get_data()
        self.where = {}
        for i, (q,) in enumerate(struct.iter_unpack("<Q", self.data[:len(self.data) & ~7])):
            self.where.setdefault(q, []).append(i * 8)

    def qword(self, off):
        return struct.unpack_from("<Q", self.data, off)[0]

    def class_of_col(self, col):
        """Class name from an x64 RTTI Complete Object Locator, or None if col is not one."""
        if not self.lo <= col < self.hi:
            return None
        off = col - self.lo
        sig, _, _, td = struct.unpack_from("<IIII", self.data, off)
        if sig != 1:
            return None
        try:
            name = self.pe.get_data(td + 16, 128).split(b"\0")[0]
        except Exception:
            return None
        if not name.startswith(b".?AV"):
            return None
        return name[4:].split(b"@")[0].decode(errors="replace")

    def slots(self, func_va):
        """[(class, vtable offset)] of every vtable slot holding func_va."""
        out = []
        for off in self.where.get(func_va, []):
            for back in range(8, 8 * 2048, 8):
                if off - back < 0:
                    break
                q = self.qword(off - back)
                if self.lo <= q < self.hi:
                    name = self.class_of_col(q)
                    if name:
                        out.append((name, back - 8))
                    break
        return out


# Argument registers of the Microsoft x64 convention (rcx is `this`).
ARGS = {"rdx": "bodypart", "r8": "u", "r9": "v"}


def reg64(md, reg):
    """Name of the 64 bit register a register belongs to: eax -> rax, r10d -> r10."""
    name = md.reg_name(reg)
    if name[0] == "e":
        return "r" + name[1:]
    if name[0] == "r" and name[-1] in "dwb" and name[1:-1].isdigit():
        return name[:-1]
    return name


def scan_function(md, code, base, start, end, vfunc, image):
    """Yield (getter global, call address, args) for each call through [obj+vfunc] in one function.

    The getter is the function pointer global (call [rip+global]) called most recently before; the
    args are the immediates last moved into edx/r8d/r9d (None when set from a register or memory:
    read those in the disassembler).
    """
    getter = None
    args = {}
    slot_regs = set()  # registers holding the vfunc pointer (mov reg, [obj+vfunc])
    for ins in md.disasm(code[start - base:end - base], start):
        ops = ins.operands
        # A jmp through the slot is a tail call (jmp r10 after the epilogue).
        if ins.id == X.X86_INS_CALL or (ins.id == X.X86_INS_JMP and ops and ops[0].type != X.X86_OP_IMM):
            target = ops[0] if ops else None
            through_slot = target is not None and (
                (target.type == X.X86_OP_REG and reg64(md, target.reg) in slot_regs) or
                (target.type == X.X86_OP_MEM and target.mem.base not in (0, X.X86_REG_RIP)
                 and target.mem.disp == vfunc))
            if through_slot:
                yield getter, ins.address, dict(args)
            elif target is not None and target.type == X.X86_OP_MEM and target.mem.base == X.X86_REG_RIP:
                getter = image + ins.address + ins.size + target.mem.disp
            args.clear()
            slot_regs.clear()
            continue
        if len(ops) != 2 or ops[0].type != X.X86_OP_REG:
            continue
        dst = reg64(md, ops[0].reg)
        src = ops[1]
        slot_regs.discard(dst)
        if ins.id == X.X86_INS_MOV and src.type == X.X86_OP_MEM and src.mem.disp == vfunc \
                and src.mem.base not in (0, X.X86_REG_RIP):
            slot_regs.add(dst)
        name = ARGS.get(dst)
        if name is None:
            continue
        if ins.id == X.X86_INS_MOV and src.type == X.X86_OP_IMM:
            args[name] = src.imm
        elif ins.id == X.X86_INS_XOR and src.type == X.X86_OP_REG and reg64(md, src.reg) == dst:
            args[name] = 0
        else:
            args[name] = None


AUTO_CENTER = 0x828   # KR builds 10977 / 11002, TW 10987
AUTO_RANGE = 0x40


def full_call(args):
    """Whether a call loads all of bodypart, u and v as immediates in SetBodyPartUVScroll's range."""
    if not all(isinstance(args.get(k), int) for k in ("bodypart", "u", "v")):
        return False
    return 0 <= args["bodypart"] <= 14 and abs(args["u"]) <= 4096 and abs(args["v"]) <= 4096


def collect_groups(md, pe, code, base, funcs, ends, unwind, image, vfunc):
    """Calls through [obj+vfunc]: {getter global: [(function start, call address, args)]}."""
    # An instruction with a ModRM byte in mod 10 (disp32) and the vfunc offset as displacement:
    # mov reg, [obj+vfunc] or call [obj+vfunc]. Only the functions holding one are disassembled.
    disp = re.escape(struct.pack("<I", vfunc))
    pattern = re.compile(b"[\x8b\xff][\x80-\xbf]" + disp)
    starts = sorted({f for f in (containing(funcs, base + m.start()) for m in pattern.finditer(code))
                     if f is not None})
    groups = {}
    for start in starts:
        for getter, call, args in scan_function(md, code, base, start, ends[start], vfunc, image):
            groups.setdefault(getter, []).append((primary_start(pe, unwind, start), call, args))
    return groups


def score(groups):
    """Full calls of the best getter group (calls with no getter do not count)."""
    return max((sum(full_call(a) for _, _, a in sites) for g, sites in groups.items() if g), default=0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dll")
    ap.add_argument("--vfunc", default="auto",
                    help="SetBodyPartUVScroll vtable offset, e.g. 0x830; default auto (see the module doc)")
    a = ap.parse_args()

    pe = pefile.PE(a.dll, fast_load=True)
    pe.parse_data_directories([pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_EXCEPTION"]])
    image = pe.OPTIONAL_HEADER.ImageBase
    text = section(pe, b".text")
    code = text.get_data()
    base = text.VirtualAddress
    funcs = function_ranges(pe)
    ends = {b: e for b, e, _ in funcs}
    unwind = {b: u for b, _, u in funcs}

    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    md.detail = True

    if a.vfunc == "auto":
        scored = []
        for vfunc in range(AUTO_CENTER - AUTO_RANGE, AUTO_CENTER + AUTO_RANGE + 8, 8):
            groups = collect_groups(md, pe, code, base, funcs, ends, unwind, image, vfunc)
            scored.append((score(groups), vfunc, groups))
        scored.sort(key=lambda t: -t[0])
        if scored[0][0] == 0 or scored[0][0] == scored[1][0]:
            print("SetBodyPartUVScroll slot not found: best slots %s. Find a call in the disassembler (a weapon's"
                  " bodypart scroll, e.g. CWingGun) and pass --vfunc." % ", ".join(
                      "%#x (%d)" % (v, n) for n, v, _ in scored[:3]))
            sys.exit(1)
        best, vfunc, groups = scored[0]
        print(f"SetBodyPartUVScroll slot: {vfunc:#x} (+{vfunc}), found: {best} full calls"
              f" (next best {scored[1][1]:#x}: {scored[1][0]})")
    else:
        vfunc = int(a.vfunc, 0)
        groups = collect_groups(md, pe, code, base, funcs, ends, unwind, image, vfunc)

    print(f"Calls through [obj+{vfunc:#x}], grouped by the function pointer global that returned obj.")
    print("SetBodyPartUVScroll is the group of the ISharedDataMgr getter; the others are other interfaces.\n")

    def fmt(args, k):
        return "?" if args.get(k) is None else str(args[k])

    vt = Vtables(pe, image)
    for getter, sites in sorted(groups.items(), key=lambda g: -len(g[1])):
        label = f"getter [{getter:X}]" if getter else "object not from a global getter"
        print(f"{label}: {len(sites)} call sites")
        for start, call, args in sites:
            print(f"  sub_{image + start:X}  call at {image + call:X}: "
                  f"bodypart {fmt(args, 'bodypart')}, u {fmt(args, 'u')}, v {fmt(args, 'v')}")
            slots = vt.slots(image + start)
            if slots and getter:
                names = sorted({f"{c} +{o}" for c, o in slots})
                more = f" (+{len(names) - 6} more)" if len(names) > 6 else ""
                print(f"      in vtables: {', '.join(names[:6])}{more}")
            elif getter:
                print("      in no vtable: find its callers in the disassembler")
        print()

    print("Parts model strings, and the functions that load them (lea reg, [rip+string]):")
    strings = {}
    for s in pe.sections:
        if s.Name.rstrip(b"\0") not in (b".rdata", b".data"):
            continue
        data = s.get_data()
        for m in re.finditer(rb"[\x20-\x7e]{4,}_parts\d*\.mdl\0", data):
            strings[image + s.VirtualAddress + m.start()] = m.group()[:-1].decode()
    refs = {}
    # lea r64, [rip+disp32]: REX.W (48 or 4C), 8D, ModRM mod 00 rm 101.
    for m in re.finditer(rb"[\x48\x4c]\x8d[\x05\x0d\x15\x1d\x25\x2d\x35\x3d]", code):
        target = image + base + m.start() + 7 + struct.unpack_from("<i", code, m.start() + 3)[0]
        if target in strings:
            start = containing(funcs, base + m.start())
            if start is not None:
                refs.setdefault(target, set()).add(primary_start(pe, unwind, start))
    for va, name in strings.items():
        print(f"  {va:X}  {name}")
        for start in sorted(refs.get(va, ())):
            slots = sorted({f"{c} +{o}" for c, o in vt.slots(image + start)})
            where = f"in vtables: {', '.join(slots[:6])}" if slots else "in no vtable"
            print(f"      sub_{image + start:X}  {where}")


if __name__ == "__main__":
    main()
