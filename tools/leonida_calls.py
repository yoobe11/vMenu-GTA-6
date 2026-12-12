#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Developer aid: extract the native calls of Leonida's menu ELF with their argc and argument values.

Not shipped. Reads the git-ignored menu ELF (the PIE embedded in LeonidaLoader v0.6, .text 0x0-0xbcce7; menu vaddrs,
Ghidra address = vaddr + 0x100000) and contains no Leonida bytes. Needs capstone and pyelftools.

  python -I tools/leonida_calls.py calls <menu.elf> [--out DIR]
      every native call site -> DIR/calls.tsv, validation summary on stdout
  python -I tools/leonida_calls.py rows <menu.elf> [--doc docs/leonida-features.md] [--out DIR] [--nativedb JSON]
      calls.tsv plus DIR/rows.tsv: each Part C row with the call sites it reaches; then validation (c), the argc of
      ported rows against the NativeDB (default reference/scripthook-vi-nativedb/..., '' skips it)
  python -I tools/leonida_calls.py site <menu.elf> <vaddr>...
      one call site in full, with the reason for every '?'

Method (docs/leonida-features.md Part G):
- Linear capstone sweep of .text. Function entries = direct call targets, code pointers from .relr.dyn and
  rip-relative leas into .text. Predecessors = fall-through, direct jumps and jump tables (`lea; movsxd; add;
  jmp reg`, bounded by `cmp idx, N; ja`, else read up to the next referenced rodata address: a superset only adds
  predecessors, so it can only make values less determined).
- Forward pass per entry: rsp/rbp as offsets from the entry rsp (a separate space after `and rsp, imm`).
- Values are resolved backwards over the CFG (reaching definitions; every path must agree, else "?{a|b}" or "?"):
  registers through their defining instruction, stack bytes through the stores that wrote them (split stores are
  composed byte-wise), a call clobbers the caller-saved registers and defines rax/xmm0 (its return value), a
  native call defines its result buffer, a store through an unknown pointer or a call handed a pointer into the
  slot's frame makes the slot "?" (see Assumptions).
- The invoker is the function that calls `handler offset + 0x400000` with the context {args, ret, argc}; it is found
  by that shape (menu 0x5b9cf). A wrapper is any function whose native call takes the handler from one of its own
  incoming registers; its call sites are expanded by substituting the caller's values (fixpoint, so wrappers of
  wrappers work). argc is the edx value at the invoker as the caller set it (through r9d, r8d, ... for wrappers).
- Assumptions: a store through a named non-stack address (menu/game address, constant, a load, a stack-passed
  argument, a native or call result, or arithmetic on these with no unknown part) does not write the traced stack
  bytes; only an unknown address or one that may be the traced frame makes the slot "?". A callee handed a pointer
  into a frame writes at or above that pointer only. A 32-byte buffer zeroed by one 32-byte store and handed to
  the invoker as its result is its own object. Return values are summarised over `ret`s and tail calls; an
  indirect tail call or a jump out of the function to a non-entry makes the summary unknown. A native call (direct
  or through a wrapper) writes its result buffer: each wrapper records it as its own local buffer, a caller's
  register, or `p ? p : local` (null_select); an unknown result buffer makes the bytes "?". A stack address that
  escapes only through memory (a struct, a stack-passed argument of a non-native call) is not followed.
- Golden checks (GOLDEN, golden()): known values checked by hand; the run fails if one regresses.
- Rows (class PathWalk): data, path and helper links; see PathWalk.
"""
import argparse
import bisect
import collections
import json
import re
import struct
import sys
from pathlib import Path

from capstone import CS_ARCH_X86, CS_MODE_64, Cs
from capstone import x86_const as X
from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OUT = ROOT / "reference" / "leonida-calls"
DEFAULT_DOC = ROOT / "docs" / "leonida-features.md"
DEFAULT_DB = ROOT / "reference" / "scripthook-vi-nativedb" / "db_1794606036_natives.json"

# The two natives confirmed in Part B (PS5 handler offset -> name, Xbox argc).
KNOWN = {0x6C7C1D0: "PLAYER_PED_ID", 0x6AEEB50: "GET_ENTITY_COORDS"}

# ---------------------------------------------------------------------------------------------------------------
# registers

_GPR = {
    "rax": ("eax", "ax", "al", "ah"), "rbx": ("ebx", "bx", "bl", "bh"), "rcx": ("ecx", "cx", "cl", "ch"),
    "rdx": ("edx", "dx", "dl", "dh"), "rsi": ("esi", "si", "sil"), "rdi": ("edi", "di", "dil"),
    "rbp": ("ebp", "bp", "bpl"), "rsp": ("esp", "sp", "spl"),
}
REG = {}
for _c, _subs in _GPR.items():
    REG[_c] = (_c, 8)
    for _s in _subs:
        REG[_s] = (_c, 4 if _s.startswith("e") else 2 if len(_s) == 2 and _s[1] in "xip" else 1)
for _n in range(8, 16):
    REG["r%d" % _n] = ("r%d" % _n, 8)
    REG["r%dd" % _n] = ("r%d" % _n, 4)
    REG["r%dw" % _n] = ("r%d" % _n, 2)
    REG["r%db" % _n] = ("r%d" % _n, 1)
for _n in range(16):
    REG["xmm%d" % _n] = ("xmm%d" % _n, 16)
    REG["ymm%d" % _n] = ("xmm%d" % _n, 32)
REG["rip"] = ("rip", 8)
REG["rflags"] = ("rflags", 8)

CALLER_SAVED = {"rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11"} | {"xmm%d" % n for n in range(16)}
ARG_REGS = ("rdi", "rsi", "rdx", "rcx", "r8", "r9")
MEM_READ_ONLY = {"cmp", "test", "bt", "call", "jmp", "push", "vucomiss", "vucomisd", "vptest", "vtestps",
                 "vtestpd", "nop", "prefetcht0", "prefetcht1", "prefetcht2", "prefetchnta"}
TERMINATORS = {"ret", "jmp", "ud2", "hlt", "int3"}

# ---------------------------------------------------------------------------------------------------------------
# expressions (tuples)
#   ('c', value, width, isfloat)            constant bytes
#   ('frame', space, off)                   address of a stack byte (space = ('E', entry) or ('A', entry, idx))
#   ('g', addr)                             address inside the menu image (rip-relative)
#   ('abs', addr)                           absolute game address
#   ('gvar', addr, n)                       load of a writable menu global (.data/.bss): a menu variable
#   ('gmem', addr, n)                       load of absolute game memory
#   ('param', fn, reg)                      a register as the function got it
#   ('sparam', fn, off, n)                  a stack-passed argument of fn
#   ('pmem', base_expr, off, n)             load through a pointer that is not a stack address
#   ('nret', handler, site, off, n)         bytes of a native call's result buffer
#   ('ret', target, site, reg)              return value of a non-native call
#   ('op', name, a, b)                      arithmetic
#   ('cvt', kind, a)                        conversion
#   ('pcs', ((rel, n, e), ...))             bytes composed of pieces
#   ('alt', (e1, e2, ...))                  more than one value reaches here
#   ('loop', init, step)                    loop counter
#   ('?', reason)                           unknown
#   ('cyc',)                                internal: cycle marker


def C(v, w=8, f=False):
    return ("c", v & ((1 << (8 * w)) - 1), w, f)


def U(reason):
    return ("?", reason)


def is_c(e):
    return e[0] == "c"


def is_unknown(e):
    return e[0] in ("?", "cyc")


def f32(bits):
    return struct.unpack("<f", struct.pack("<I", bits & 0xFFFFFFFF))[0]


def f32bits(x):
    try:
        return struct.unpack("<I", struct.pack("<f", x))[0]
    except (OverflowError, struct.error):
        return None


def f64(bits):
    return struct.unpack("<d", struct.pack("<Q", bits & 0xFFFFFFFFFFFFFFFF))[0]


def f64bits(x):
    return struct.unpack("<Q", struct.pack("<d", x))[0]


def contains(e, pred):
    if pred(e):
        return True
    if isinstance(e, tuple):
        for x in e[1:]:
            if isinstance(x, tuple) and x and isinstance(x[0], (str, tuple)):
                if isinstance(x[0], str):
                    if contains(x, pred):
                        return True
                else:
                    for y in x:
                        if isinstance(y, tuple) and contains(y, pred):
                            return True
    return False


def has_param(e):
    return contains(e, lambda z: isinstance(z, tuple) and z and z[0] in ("param", "sparam"))


def combine(vals):
    """Merge the values of all reaching paths."""
    uniq = []
    for v in vals:
        if v[0] == "alt":
            for w in v[1]:
                if w not in uniq:
                    uniq.append(w)
        elif v not in uniq:
            uniq.append(v)
    if not uniq:
        return U("no path")
    if len(uniq) == 1:
        return uniq[0]
    def stepper(v):
        # ('op', add, ('cyc',) | ('loop', init, s), C(s)): one more step of a counter
        if v[0] == "op" and v[1] in ("add", "sub") and is_c(v[3]):
            st = v[3][1] if v[1] == "add" else -v[3][1]
            if v[2] == ("cyc",):
                return st, None
            if v[2][0] == "loop" and v[2][2] == st:
                return st, v[2][1]
        return None
    cyc = [v for v in uniq if contains(v, lambda z: z == ("cyc",)) or (stepper(v) and stepper(v)[1] is not None)]
    rest = [v for v in uniq if v not in cyc]
    if cyc and len(rest) == 1 and is_c(rest[0]):
        steps = set()
        for v in cyc:
            sp = stepper(v)
            if sp is not None and (sp[1] is None or sp[1] == rest[0]):
                steps.add(sp[0])
            else:
                steps = None
                break
        if steps is not None and len(steps) == 1 and rest[0][1] < 1 << 32:
            return ("loop", rest[0], steps.pop())
    for v in uniq:
        if v[0] == "?" or v == ("cyc",):
            return U("paths disagree, one is unknown (%s)" % (v[1] if v[0] == "?" else "loop"))
    if len(uniq) > 6:
        return U("%d different values reach here" % len(uniq))
    return ("alt", tuple(uniq))


def size(e):
    if not isinstance(e, tuple):
        return 0
    return 1 + sum(size(x) for x in e[1:] if isinstance(x, tuple))


def fold(name, a, b, w=8):
    for x in (a, b):
        if x[0] == "?":
            return U("computed from an unknown value")
    if a[0] == "alt" and len(a[1]) <= 6 and all(is_c(v) for v in a[1]):
        return combine([fold(name, v, b, w) for v in a[1]])
    if b[0] == "alt" and len(b[1]) <= 6 and all(is_c(v) for v in b[1]):
        return combine([fold(name, a, v, w) for v in b[1]])
    r = _fold(name, a, b, w)
    if r[0] == "op" and size(r) > 24:
        return U("long computation")
    return r


def _fold(name, a, b, w=8):
    if is_c(a) and is_c(b):
        x, y = a[1], b[1]
        m = (1 << (8 * w)) - 1
        if name in ("fadd", "fsub", "fmul", "fdiv", "fmin", "fmax"):
            p, q = f32(x), f32(y)
            try:
                r = {"fadd": p + q, "fsub": p - q, "fmul": p * q, "fdiv": p / q if q else None,
                     "fmin": min(p, q), "fmax": max(p, q)}[name]
            except OverflowError:
                r = None
            bits = f32bits(r) if r is not None else None
            return C(bits, 4, True) if bits is not None else ("op", name, a, b)
        if name in ("dadd", "dsub", "dmul", "ddiv"):
            p, q = f64(x), f64(y)
            r = {"dadd": p + q, "dsub": p - q, "dmul": p * q, "ddiv": p / q if q else None}[name]
            return C(f64bits(r), 8, True) if r is not None else ("op", name, a, b)

        def sx(v, ww):
            v &= (1 << (8 * ww)) - 1
            return v - (1 << (8 * ww)) if v >> (8 * ww - 1) else v
        ops = {"add": x + y, "sub": x - y, "and": x & y, "or": x | y, "xor": x ^ y, "mul": x * y,
               "shl": x << (y & 63), "shr": (x & m) >> (y & 63), "sar": sx(x, w) >> (y & 63)}
        if name in ops:
            return C(ops[name] & m, w)
    if name == "add" and is_c(b) and b[1] == 0:
        return a
    if name in ("add", "sub") and is_c(b) and a[0] in ("frame", "g", "abs"):
        k = b[1] if b[1] < (1 << 63) else b[1] - (1 << 64)
        k = k if name == "add" else -k
        if a[0] == "frame":
            return ("frame", a[1], a[2] + k)
        return (a[0], a[1] + k)
    if name == "add" and is_c(a) and b[0] in ("frame", "g", "abs"):
        return fold("add", b, a, w)
    return ("op", name, a, b)


def space_addr(a):
    """(space, offset) when a is the address of tracked memory: a stack byte, or memory behind a pointer the function
    got as an argument (space ('P', fn, reg)); else None."""
    if a[0] == "frame":
        return a[1], a[2]
    if a[0] == "param":
        return ("P", a[1], a[2]), 0
    if a[0] == "op" and a[1] == "add" and a[2][0] == "param" and is_c(a[3]):
        k = a[3][1]
        return ("P", a[2][1], a[2][2]), k - (1 << 64) if k >= 1 << 63 else k
    return None


def space_token(space):
    """Predicate: does an expression mention the base of this space?"""
    if space[0] == "P":
        tok = ("param", space[1], space[2])
        return lambda z: z == tok
    return lambda z: isinstance(z, tuple) and len(z) == 3 and z[0] == "frame" and z[1] == space


def trunc(e, w):
    if is_c(e):
        return C(e[1], w, e[3] and w == e[2])
    return e


def extract(e, k, n):
    """Bytes [k, k+n) of value e."""
    t = e[0]
    if t == "c":
        return C(e[1] >> (8 * k), n, e[3] and k == 0 and n == e[2])
    if t == "nret":
        return ("nret", e[1], e[2], e[3] + k, n)
    if t == "gvar":
        return ("gvar", e[1] + k, n)
    if t == "gmem":
        return ("gmem", e[1] + k, n)
    if t == "pmem":
        return ("pmem", e[1], e[2] + k, n)
    if t == "sparam":
        return ("sparam", e[1], e[2] + k, n)
    if t == "pcs":
        out = []
        for rel, w, v in e[1]:
            lo, hi = max(rel, k), min(rel + w, k + n)
            if lo < hi:
                out.append((lo - k, hi - lo, extract(v, lo - rel, hi - lo)))
        if len(out) == 1 and out[0][0] == 0 and out[0][1] == n:
            return out[0][2]
        return compose(out, n)
    if t == "alt":
        return combine([extract(v, k, n) for v in e[1]])
    if t in ("?", "cyc"):
        return e
    if k == 0:
        return e
    return U("bytes %d.. of a computed value" % k)


def compose(pieces, n):
    pieces = sorted(pieces)
    if all(is_c(v) for _, _, v in pieces) and sum(w for _, w, _ in pieces) == n:
        val = 0
        for rel, w, v in pieces:
            val |= (v[1] & ((1 << (8 * w)) - 1)) << (8 * rel)
        isf = len(pieces) == 1 and pieces[0][2][3]
        return C(val, n, isf)
    return ("pcs", tuple(pieces))


# ---------------------------------------------------------------------------------------------------------------
# instructions


class Op:
    __slots__ = ("t", "reg", "w", "imm", "base", "index", "scale", "disp", "seg", "hi8")


class Ins:
    __slots__ = ("addr", "size", "mn", "ops", "text", "target", "jt", "wregs")


def _canon(name):
    return REG.get(name, (name, 8))


class Menu:
    def __init__(self, path):
        self.path = path
        data = Path(path).read_bytes()
        self.data = data
        elf = ELFFile(open(path, "rb"))
        self.segs = [(s["p_vaddr"], s["p_offset"], s["p_filesz"], s["p_memsz"], s["p_flags"])
                     for s in elf.iter_segments() if s["p_type"] == "PT_LOAD"]
        self.secs = {s.name: (s["sh_addr"], s["sh_size"]) for s in elf.iter_sections() if s.name}
        tx = elf.get_section_by_name(".text")
        self.text_lo, self.text_hi = tx["sh_addr"], tx["sh_addr"] + tx["sh_size"]
        self.ro = [self.secs[n] for n in (".rodata", ".data.rel.ro", ".text") if n in self.secs]
        self.rw = [self.secs[n] for n in (".data", ".bss", ".got") if n in self.secs]
        relr = elf.get_section_by_name(".relr.dyn")
        self.relocs = [r["r_offset"] for r in relr.iter_relocations()] if relr is not None else []
        self._disasm(tx.data(), tx["sh_addr"])
        self._cfg()
        self._stack()
        self.memo = {}
        self.busy = set()
        self.sites = {}
        self.wrappers = {}
        self.steps = 0

    # -- image ---------------------------------------------------------------------------------------------------
    def read(self, va, n):
        for v, o, fs, ms, _ in self.segs:
            if v <= va and va + n <= v + fs:
                return self.data[o + va - v:o + va - v + n]
        return None

    def readonly(self, va):
        return any(a <= va < a + s for a, s in self.ro)

    def writable(self, va):
        return any(a <= va < a + s for a, s in self.rw)

    # -- disassembly ---------------------------------------------------------------------------------------------
    def _disasm(self, code, base):
        md = Cs(CS_ARCH_X86, CS_MODE_64)
        md.detail = True
        md.skipdata = True
        ins = []
        for i in md.disasm(code, base):
            x = Ins()
            x.addr, x.size, x.mn = i.address, i.size, i.mnemonic
            x.text = (i.mnemonic + " " + i.op_str).strip()
            x.target = None
            x.jt = None
            ops = []
            if i.id != 0:
                for o in i.operands:
                    p = Op()
                    p.t, p.w = o.type, o.size
                    p.reg = p.base = p.index = p.seg = None
                    p.imm = p.disp = 0
                    p.scale = 1
                    p.hi8 = False
                    if o.type == X.X86_OP_REG:
                        p.reg = _canon(i.reg_name(o.reg))
                        p.hi8 = i.reg_name(o.reg) in ("ah", "bh", "ch", "dh")
                    elif o.type == X.X86_OP_IMM:
                        p.imm = o.imm
                    elif o.type == X.X86_OP_MEM:
                        p.base = _canon(i.reg_name(o.mem.base))[0] if o.mem.base else None
                        p.index = _canon(i.reg_name(o.mem.index))[0] if o.mem.index else None
                        p.scale = o.mem.scale
                        p.disp = o.mem.disp
                        p.seg = i.reg_name(o.mem.segment) if o.mem.segment else None
                    ops.append(p)
                try:
                    x.wregs = {_canon(i.reg_name(r))[0] for r in i.regs_access()[1]}
                except Exception:  # capstone may not know the access of a rare instruction
                    x.wregs = set()
            else:
                x.wregs = set()
            x.ops = ops
            if (x.mn == "call" or x.mn.startswith("j")) and ops and ops[0].t == X.X86_OP_IMM:
                x.target = ops[0].imm
            ins.append(x)
        self.ins = ins
        self.addr = [x.addr for x in ins]
        self.idx = {a: k for k, a in enumerate(self.addr)}

    def mem_addr_static(self, k, op):
        """Absolute target of a rip-relative or absolute operand, else None."""
        x = self.ins[k]
        if op.base == "rip" and op.index is None:
            return ("g", x.addr + x.size + op.disp)
        if op.base is None and op.index is None and op.seg is None:
            return ("abs", op.disp & 0xFFFFFFFFFFFFFFFF)
        return None

    # -- control flow ----------------------------------------------------------------------------------------------
    def _jump_table(self, k):
        """Targets of `movsxd rA, [rT + rI*4]; add rA, rT; jmp rA` with `lea rT, [rip + table]`.

        The entry count comes from the `cmp rI, N; ja` bound when it is in the same straight line; otherwise entries
        are read up to the next table or constant the code references. Extra entries can only add predecessors
        (more paths, so more "?"), never remove a real one; entries must land on an instruction of the same
        function range."""
        x = self.ins[k]
        ra = x.ops[0].reg[0]
        rt = ri = None
        for j in range(k - 1, max(-1, k - 8), -1):
            y = self.ins[j]
            if (y.mn == "movsxd" and y.ops[0].reg[0] == ra and y.ops[1].t == X.X86_OP_MEM and y.ops[1].scale == 4
                and y.ops[1].index is not None and y.ops[1].disp == 0):
                rt, ri = y.ops[1].base, y.ops[1].index
                mj = j
                break
        if rt is None:
            return None
        tb = None
        for j in range(mj - 1, max(-1, mj - 40), -1):
            y = self.ins[j]
            if y.mn in TERMINATORS or y.mn.startswith("ret"):
                break
            if y.ops and y.ops[0].t == X.X86_OP_REG and y.ops[0].reg[0] == rt:
                if y.mn == "lea" and y.ops[1].base == "rip" and y.ops[1].index is None:
                    tb = y.addr + y.size + y.ops[1].disp
                break
        if tb is None:
            return None
        bound = None
        for j in range(mj - 1, max(0, mj - 40), -1):
            y = self.ins[j]
            if y.mn in TERMINATORS or y.mn.startswith("ret") or y.mn == "call":
                break
            if y.mn in ("ja", "jae"):
                for c in range(j - 1, max(-1, j - 5), -1):
                    pc = self.ins[c]
                    if (pc.mn == "cmp" and len(pc.ops) == 2 and pc.ops[1].t == X.X86_OP_IMM
                        and pc.ops[0].t == X.X86_OP_REG and pc.ops[0].reg[0] == ri):
                        bound = pc.ops[1].imm + (1 if y.mn == "ja" else 0)
                        break
                    if pc.mn not in ("push", "pop", "mov", "lea"):
                        break
                break
        e = bisect.bisect_right(self._entry_sorted, x.addr)
        f_lo = self._entry_sorted[e - 1] if e else self.text_lo
        f_hi = self._entry_sorted[e] if e < len(self._entry_sorted) else self.text_hi
        if bound is None:
            r = bisect.bisect_right(self._ro_refs, tb)
            limit = self._ro_refs[r] if r < len(self._ro_refs) else tb + 1024
            bound = min((limit - tb) // 4, 256)
            exact = False
        else:
            exact = True
        if not (0 < bound <= 512):
            return None
        raw = self.read(tb, 4 * bound)
        if raw is None:
            return None
        out = []
        for n in range(bound):
            t = (tb + struct.unpack_from("<i", raw, 4 * n)[0]) & 0xFFFFFFFFFFFFFFFF
            if t not in self.idx or not (f_lo <= t < f_hi):
                if exact:
                    return None
                break
            out.append(t)
        return out or None

    def _cfg(self):
        n = len(self.ins)
        preds = [[] for _ in range(n)]
        entries = {self.text_lo}
        for x in self.ins:
            if x.mn == "call" and x.target is not None and x.target in self.idx:
                entries.add(x.target)
        for r in self.relocs:
            q = self.read(r, 8)
            if q is not None:
                v = struct.unpack("<Q", q)[0]
                if v in self.idx:
                    entries.add(v)
        for k, x in enumerate(self.ins):
            if x.mn == "lea" and len(x.ops) == 2 and x.ops[1].t == X.X86_OP_MEM and x.ops[1].base == "rip":
                t = x.addr + x.size + x.ops[1].disp
                if t in self.idx:
                    entries.add(t)
        self.entries = entries
        self.entry_idx = {self.idx[a] for a in entries}
        self._entry_sorted = sorted(entries)
        ro = set()
        for x in self.ins:
            for o in x.ops:
                if o.t == X.X86_OP_MEM and o.base == "rip":
                    t = x.addr + x.size + o.disp
                    if not (self.text_lo <= t < self.text_hi):
                        ro.add(t)
        self._ro_refs = sorted(ro)
        for k, x in enumerate(self.ins):
            if k + 1 < n and not self.is_term(x):
                preds[k + 1].append(k)
            if x.target is not None and x.mn != "call" and x.target in self.idx:
                if not (x.mn == "jmp" and x.target in entries):
                    preds[self.idx[x.target]].append(k)
            if x.mn == "jmp" and x.ops and x.ops[0].t == X.X86_OP_REG:
                tg = self._jump_table(k)
                if tg:
                    x.jt = tg
                    for t in set(tg):
                        preds[self.idx[t]].append(k)
        self.preds = preds

    @staticmethod
    def is_term(x):
        return x.mn in TERMINATORS or x.mn.startswith("ret")

    def succs(self, k):
        x = self.ins[k]
        out = []
        if not self.is_term(x) and k + 1 < len(self.ins):
            out.append(k + 1)
        if x.target is not None and x.mn != "call" and x.target in self.idx:
            if not (x.mn == "jmp" and x.target in self.entries):
                out.append(self.idx[x.target])
        if x.jt:
            out += [self.idx[t] for t in set(x.jt)]
        return out

    # -- stack pointer tracking ---------------------------------------------------------------------------------------
    def _stack(self):
        n = len(self.ins)
        UNK = ("unk",)
        sp = [None] * n
        bp = [None] * n
        owner = [None] * n
        for e in sorted(self.entry_idx):
            ea = self.addr[e]
            work = [(e, (("E", ea), 0), None)]
            while work:
                k, s, b = work.pop()
                s = UNK if s is None else s
                b = UNK if b is None else b
                if owner[k] is None:
                    owner[k] = ea
                    sp[k], bp[k] = s, b
                elif owner[k] != ea:
                    if (sp[k], bp[k]) == (UNK, UNK):
                        continue
                    sp[k], bp[k] = UNK, UNK
                else:
                    ns = sp[k] if sp[k] == s else UNK
                    nb = bp[k] if bp[k] == b else UNK
                    if (ns, nb) == (sp[k], bp[k]):
                        continue
                    sp[k], bp[k] = ns, nb
                s2, b2 = self._step(k, None if sp[k] == UNK else sp[k], None if bp[k] == UNK else bp[k], owner[k])
                for t in self.succs(k):
                    if t in self.entry_idx and t != e:
                        continue
                    work.append((t, s2, b2))
        self.sp = [None if v == UNK else v for v in sp]
        self.bp = [None if v == UNK else v for v in bp]
        self.owner = owner
        self.fn_ins = collections.defaultdict(list)
        for k, f in enumerate(owner):
            if f is not None:
                self.fn_ins[f].append(k)

    def _step(self, k, s, b, owner):
        x = self.ins[k]
        mn, ops = x.mn, x.ops

        def add(v, d):
            return None if v is None else (v[0], v[1] + d)
        if mn == "push":
            return add(s, -8), b
        if mn == "pop":
            nb = None if (ops and ops[0].t == X.X86_OP_REG and ops[0].reg[0] == "rbp") else b
            return add(s, 8), nb
        if mn == "leave":
            return add(b, 8), None
        if ops and ops[0].t == X.X86_OP_REG and ops[0].reg[0] == "rsp":
            if mn in ("sub", "add") and ops[1].t == X.X86_OP_IMM:
                return add(s, -ops[1].imm if mn == "sub" else ops[1].imm), b
            if mn == "and" and ops[1].t == X.X86_OP_IMM:
                return (("A", owner, k), 0), b
            if mn == "lea" and ops[1].base == "rbp" and ops[1].index is None:
                return add(b, ops[1].disp), b
            if mn == "mov" and ops[1].t == X.X86_OP_REG and ops[1].reg[0] == "rbp":
                return b, b
            return None, b
        if ops and ops[0].t == X.X86_OP_REG and ops[0].reg[0] == "rbp":
            if mn == "mov" and ops[1].t == X.X86_OP_REG and ops[1].reg[0] == "rsp":
                return s, s
            if mn == "lea" and ops[1].base == "rsp" and ops[1].index is None:
                return s, add(s, ops[1].disp)
            return s, None
        if "rsp" in x.wregs and mn not in ("call", "ret") and not mn.startswith("ret"):
            return None, b
        return s, b

    # -- value resolution -------------------------------------------------------------------------------------------
    def walk(self, i, match, budget=6000):
        """Backward over the CFG from before instruction i. match(k) -> None (keep going) or a result."""
        out = []
        seen = set()
        stack = [i]
        steps = 0
        while stack:
            cur = stack.pop()
            if cur in self.entry_idx:
                out.append(("entry", cur))
                continue
            ps = self.preds[cur]
            if not ps:
                out.append(("nopred", cur))
                continue
            for q in ps:
                if q in seen:
                    continue
                seen.add(q)
                steps += 1
                if steps > budget:
                    out.append(("budget", q))
                    return out
                r = match(q)
                if r is not None:
                    out.append(r)
                else:
                    stack.append(q)
        self.steps += steps
        return out

    def _cached(self, key, fn):
        if key in self.memo:
            return self.memo[key]
        if key in self.busy:
            return ("cyc",)
        self.busy.add(key)
        try:
            v = fn()
        finally:
            self.busy.discard(key)
        self.memo[key] = v
        return v

    def val(self, reg, i):
        """Value of canonical register reg just before instruction i."""
        if reg == "rsp":
            s = self.sp[i]
            return ("frame", s[0], s[1]) if s is not None else U("rsp not tracked here")
        if reg == "rbp" and self.bp[i] is not None:
            s = self.bp[i]
            return ("frame", s[0], s[1])
        return self._cached(("r", reg, i), lambda: self._val(reg, i))

    def _val(self, reg, i):
        def match(q):
            x = self.ins[q]
            if x.mn == "call" or (x.mn == "jmp" and x.target in self.entries):
                if reg in ("rax", "xmm0") or reg in CALLER_SAVED:
                    return ("def", q)
                return None
            if reg in x.wregs:
                return ("def", q)
            return None
        vals = []
        for r in self.walk(i, match):
            if r[0] == "def":
                vals.append(self.defval(reg, r[1]))
            elif r[0] == "entry":
                vals.append(("param", self.addr[r[1]], reg))
            elif r[0] == "nopred":
                vals.append(U("block at 0x%x has no known predecessor" % self.addr[r[1]]))
            else:
                vals.append(U("search budget"))
        return combine(vals)

    def opval(self, k, op, w=None):
        """Value of a source operand of instruction k (before k)."""
        if op.t == X.X86_OP_IMM:
            return C(op.imm, w or op.w or 8)
        if op.t == X.X86_OP_REG:
            r, rw = op.reg
            if op.hi8:
                return U("high-byte register at 0x%x" % self.addr[k])
            v = self.val(r, k)
            return extract(v, 0, rw) if rw < 8 else v
        return self.load(k, op)

    def addr_of(self, k, op):
        st = self.mem_addr_static(k, op)
        if st is not None:
            return st
        a = None
        if op.base is not None:
            a = self.val(op.base, k)
        if op.index is not None:
            iv = self.val(op.index, k)
            iv = fold("mul", iv, C(op.scale)) if op.scale != 1 else iv
            a = iv if a is None else fold("add", a, iv)
        if a is None:
            return C(op.disp)
        return fold("add", a, C(op.disp)) if op.disp else a

    def load(self, k, op, n=None, isf=False):
        n = n or op.w
        return self.load_at(k, self.addr_of(k, op), n, isf)

    def load_at(self, k, a, n, isf=False):
        sa = space_addr(a)
        if sa is not None:
            v = self.memval(sa[0], sa[1], n, k)
        elif a[0] == "g":
            if self.readonly(a[1]):
                raw = self.read(a[1], n)
                if raw is None:
                    return U("read outside the image")
                v = C(int.from_bytes(raw, "little"), n)
            else:
                v = ("gvar", a[1], n)
        elif a[0] == "abs":
            v = ("gmem", a[1], n)
        elif a[0] in ("?", "cyc"):
            v = U("address unknown")
        elif a[0] == "alt":
            v = combine([self.load_at(k, b, n) for b in a[1]])
        else:
            base, off = a, 0
            if a[0] == "op" and a[1] == "add" and is_c(a[3]):
                base, off = a[2], a[3][1]
                if off >= 1 << 63:
                    off -= 1 << 64
            v = ("pmem", base, off, n)
        if isf and is_c(v) and v[2] in (4, 8):
            v = C(v[1], v[2], True)
        return v

    def store_info(self, k):
        """(address expr, width, rep) of the memory written by instruction k, or None."""
        x = self.ins[k]
        if x.mn == "push":
            s = self.sp[k]
            return (("frame", s[0], s[1] - 8) if s is not None else U("rsp"), 8, False)
        if x.mn == "call" or x.mn.startswith("j") or x.mn.startswith("ret"):
            return None
        if not x.ops or x.ops[0].t != X.X86_OP_MEM:
            if x.mn.startswith("rep") or x.mn in ("stosb", "stosd", "stosq", "movsb", "movsq"):
                return (self.val("rdi", k), 1 << 30, True)
            return None
        base_mn = x.mn.split()[-1]
        if base_mn in MEM_READ_ONLY:
            return None
        rep = x.mn.startswith("rep")
        w = x.ops[0].w if not rep else 1 << 30
        if rep:
            return (self.val("rdi", k), w, True)
        op = x.ops[0]
        if op.seg is not None:
            return (U("segment store"), w, False)
        if op.index is not None and op.base not in (None, "rip"):
            sa = space_addr(fold("add", self.val(op.base, k), C(op.disp)))
            if sa is not None:
                rng = self.loop_range(k, op.index)
                if rng is not None:
                    return (("srange", sa[0], sa[1] + rng[0] * op.scale, sa[1] + rng[1] * op.scale + w), w, False)
        return (self.addr_of(k, op), w, False)

    def loop_range(self, k, reg):
        """(min, max) of a counted-loop index reg at instruction k inside the loop body, or None.

        Accepted shapes only (reg's reaching definitions at k are one constant init and one increment):
          bottom-tested: body T..; inc/add reg, s; cmp reg, B; jne/jb/jl T   (T <= k)
          top-tested:    H: cmp reg, B; je/jae/jge EXIT; body; inc/add reg, s; jmp H   (H < k)
        The body then sees init, init+s, ... < B."""
        v = self.val(reg, k)
        if v[0] != "loop" or not is_c(v[1]) or not (0 < v[2] < 1 << 32):
            return None
        init = v[1][1]
        if init >= 1 << 63:
            init -= 1 << 64
        f = self.owner[k]

        def is_cmp(j):
            y = self.ins[j]
            if (y.mn == "cmp" and len(y.ops) == 2 and y.ops[0].t == X.X86_OP_REG and y.ops[0].reg[0] == reg
                and y.ops[1].t == X.X86_OP_IMM):
                return y.ops[1].imm
            return None
        for d in range(k + 1, min(k + 40, len(self.ins))):
            y = self.ins[d]
            if self.owner[d] != f:
                return None
            if y.ops and y.ops[0].t == X.X86_OP_REG and y.ops[0].reg[0] == reg and (
                    y.mn == "inc" or (y.mn == "add" and y.ops[1].t == X.X86_OP_IMM and y.ops[1].imm == v[2])):
                if d + 2 < len(self.ins):
                    b = is_cmp(d + 1)
                    j = self.ins[d + 2]
                    if (b is not None and j.mn in ("jne", "jb", "jl") and j.target is not None
                        and j.target <= self.addr[k]):
                        lo_t = j.target
                        if b > init and all(self.addr[t] >= lo_t for t in (k,)):
                            return init, b - 1
                    j = self.ins[d + 1]
                    if j.mn == "jmp" and j.target is not None and j.target < self.addr[k] and j.target in self.idx:
                        h = self.idx[j.target]
                        b = is_cmp(h)
                        e = self.ins[h + 1]
                        if (b is not None and e.mn in ("je", "jae", "jge") and e.target is not None
                            and e.target > self.addr[d] and b > init):
                            return init, b - 1
                return None
            if y.mn.startswith("ret") or (y.mn == "jmp" and y.target is not None and y.target > self.addr[d]):
                return None
        return None

    def storeval(self, k, w):
        x = self.ins[k]
        mn = x.mn
        ops = x.ops
        if mn == "push":
            return self.opval(k, ops[0], 8) if ops[0].t != X.X86_OP_MEM else self.load(k, ops[0], 8)
        if mn == "mov":
            return trunc(self.opval(k, ops[1], w), w)
        if mn == "and" and ops[1].t == X.X86_OP_IMM and ops[1].imm == 0:
            return C(0, w)
        if mn == "or" and ops[1].t == X.X86_OP_IMM and (ops[1].imm & ((1 << (8 * w)) - 1)) == (1 << (8 * w)) - 1:
            return C(-1, w)
        if mn in ("vmovss", "movss", "vmovd", "movd"):
            return extract(self.opval(k, ops[1]), 0, 4) if not is_c(self.opval(k, ops[1])) else \
                C(self.opval(k, ops[1])[1], 4, mn.endswith("ss") or self.opval(k, ops[1])[3])
        if mn in ("vmovsd", "movsd", "vmovq", "movq", "vmovlps", "vmovlpd", "movlps", "movlpd"):
            v = self.opval(k, ops[1])
            return extract(v, 0, 8)
        if mn in ("vmovhps", "vmovhpd"):
            return extract(self.opval(k, ops[1]), 8, 8)
        if mn in ("vmovups", "vmovaps", "vmovupd", "vmovapd", "vmovdqu", "vmovdqa", "movups", "movaps",
                  "movdqu", "movdqa"):
            return extract(self.opval(k, ops[1]), 0, w)
        if mn in ("vextractps", "vpextrd") and ops[2].t == X.X86_OP_IMM:
            return extract(self.opval(k, ops[1]), 4 * (ops[2].imm & 3), 4)
        if mn in ("inc", "dec", "add", "sub") and ops[0].t == X.X86_OP_MEM:
            return U("read-modify-write %s at 0x%x" % (mn, x.addr))
        return U("%s store at 0x%x" % (mn, x.addr))

    def memval(self, space, off, n, i):
        return self._cached(("m", space, off, n, i), lambda: self._memval(space, off, n, i))

    def _memval(self, space, off, n, i):
        lo, hi = off, off + n
        tok = space_token(space)

        def match(q):
            x = self.ins[q]
            if x.mn == "call" or (x.mn == "jmp" and x.target in self.entries):
                return self._call_writes(q, space, lo, hi)
            si = self.store_info(q)
            if si is None:
                return None
            a, w, rep = si
            if a[0] == "srange":
                if a[1] == space and a[2] < hi and a[3] > lo:
                    return ("taint", q)
                return None
            sa = space_addr(a)
            if sa is not None:
                if sa[0] != space:
                    return None
                if sa[1] < hi and sa[1] + w > lo:
                    return ("store", q, sa[1], w, rep)
                return None
            if self.named_nonstack(a, space):
                return None
            if a[0] == "alt" and not any(tok(b) or (space_addr(b) or (None,))[0] == space for b in a[1]):
                if not any(is_unknown(b) for b in a[1]):
                    return None
            return ("taint", q)
        vals = []
        for r in self.walk(i, match):
            if r[0] == "store":
                _, q, a, w, rep = r
                if rep:
                    vals.append(U("string store at 0x%x" % self.addr[q]))
                    continue
                v = self.storeval(q, w)
                if a <= lo and a + w >= hi:
                    vals.append(extract(v, lo - a, n))
                    continue
                pieces = []
                c_lo, c_hi = max(a, lo), min(a + w, hi)
                pieces.append((c_lo - lo, c_hi - c_lo, extract(v, c_lo - a, c_hi - c_lo)))
                if lo < c_lo:
                    pieces.append((0, c_lo - lo, self.memval(space, lo, c_lo - lo, q)))
                if c_hi < hi:
                    pieces.append((c_hi - lo, hi - c_hi, self.memval(space, c_hi, hi - c_hi, q)))
                vals.append(compose(pieces, n))
            elif r[0] in ("nret", "val"):
                vals.append(r[1])
            elif r[0] == "entry":
                if space[0] == "P":
                    vals.append(("pmem", ("param", space[1], space[2]), lo, n))
                elif space[0] == "E" and lo >= 8:
                    vals.append(("sparam", space[1], lo, n))
                else:
                    vals.append(U("stack bytes not written in the function"))
            elif r[0] == "taint":
                vals.append(U("store through an unresolved pointer at 0x%x" % self.addr[r[1]]))
            elif r[0] == "callw":
                vals.append(U(r[1]))
            elif r[0] == "nopred":
                vals.append(U("block at 0x%x has no known predecessor" % self.addr[r[1]]))
            else:
                vals.append(U("search budget"))
        return combine(vals)

    def named_nonstack(self, a, space):
        """Assumption (Part G): a named value that is not a stack address (menu/game address, constant, a load, a
        stack-passed argument, a native or call result, arithmetic on these with no unknown part) does not point
        into the stack space being traced."""
        if a[0] in ("g", "abs", "gvar", "gmem", "sparam", "pmem", "nret", "ret", "c"):
            return True
        tok = space_token(space)
        return a[0] == "op" and not contains(a, lambda z: isinstance(z, tuple) and z and (
            z[0] in ("?", "cyc", "alt") or tok(z)))

    def null_select(self, f, k, reg):
        """If reg before instruction k of f is Leonida's `p ? p : local` (test p, p; then cmove from a buffer in f's
        own frame, or cmovne from p), return (p's register name as f got it, the local buffer's address); else None.
        Straight-line code only."""
        def back(j):
            ps = self.preds[j]
            if len(ps) != 1 or ps[0] != j - 1 or self.owner[j - 1] != f:
                return None
            return j - 1
        r, j = reg, k
        for _ in range(16):
            j = back(j)
            if j is None:
                return None
            x = self.ins[j]
            if r not in x.wregs:
                continue
            ops = x.ops
            if x.mn == "mov" and len(ops) == 2 and ops[1].t == X.X86_OP_REG and ops[0].reg[1] == 8 and \
                    ops[1].reg[1] == 8:
                r = ops[1].reg[0]
                continue
            if x.mn not in ("cmove", "cmovne") or ops[1].t != X.X86_OP_REG or ops[0].reg[1] != 8:
                return None
            t = j
            for _ in range(8):
                t = back(t)
                if t is None or "rflags" in self.ins[t].wregs:
                    break
            if t is None:
                return None
            tx = self.ins[t]
            if not (tx.mn == "test" and tx.ops[0].t == X.X86_OP_REG and tx.ops[1].t == X.X86_OP_REG and
                    tx.ops[0].reg == tx.ops[1].reg and tx.ops[0].reg[1] == 8):
                return None
            pv = self.val(tx.ops[0].reg[0], t)
            if pv[0] != "param" or pv[1] != f:
                return None
            before, src = self.val(r, j), self.val(ops[1].reg[0], j)
            local = lambda v: v[0] == "frame" and v[1][1] == f
            if x.mn == "cmove" and before == pv and local(src):
                return pv[2], src
            if x.mn == "cmovne" and local(before) and src == pv:
                return pv[2], before
            return None
        return None

    def _call_writes(self, q, space, lo, hi):
        """Does the call at q write stack bytes [lo, hi) of space?"""
        x = self.ins[q]
        native = x.target in self.native_targets()
        info = self.site_info(q) if native else None
        if native and info is None:
            return ("callw", "native call at 0x%x inside a loop of the search" % self.addr[q])
        if info is not None:
            # the native writes its result buffer (any candidate of it) and memory behind pointer arguments; the
            # args array itself is only read
            for d in info:
                cands, sure = [], False
                for c in d.get("ret_cands") or [d["ret"]]:
                    if c[0] == "nullsel":
                        # `p ? p : local` in the function being searched: p's buffer, or f's own one when p is null
                        cands += [("param", c[1], c[2]), c[3]]
                    else:
                        cands.append(c)
                hit = None
                for c in cands:
                    if c[0] == "local":
                        continue  # the wrapper's own buffer
                    sa = space_addr(c)
                    if sa is None:
                        if self.named_nonstack(c, space):
                            continue
                        return ("callw", "result buffer of the native call at 0x%x is unknown" % self.addr[q])
                    if sa[0] != space or not (sa[1] < hi and sa[1] + 32 > lo):
                        continue
                    if not (sa[1] <= lo and hi <= sa[1] + 32) or hit is not None:
                        return ("callw", "native result buffer of the call at 0x%x" % self.addr[q])
                    hit = sa[1]
                    # bytes read through the pointer p of `p ? p : local` mean p was not null: written for sure
                    sure = c[0] == "param" and sa[0][0] == "P"
                if hit is not None:
                    nr = ("nret", d["handler"], self.addr[q], lo - hit, hi - lo)
                    if len(cands) == 1 or sure:
                        return ("nret", nr)
                    # written on some paths only: the result or the bytes as they were
                    return ("val", combine([nr, self.memval(space, lo, hi - lo, q)]))
                n = argc_val(d["argc"])
                for v in d.get("slots", [])[:n if n is not None else None]:
                    for c in (v[1] if v[0] == "alt" else (v,)):
                        sa = space_addr(c)
                        if sa is not None and sa[0] == space and sa[1] <= lo < sa[1] + 0x100:
                            return ("callw", "pointer argument of the native call at 0x%x" % self.addr[q])
            if x.target not in self.wrappers:
                return None
            # a wrapper may also write through its pointer arguments itself: checked below like any call
        writers = []
        for r in ARG_REGS:
            v = self.val(r, q)
            cand = v[1] if v[0] == "alt" else (v,)
            hits = [c for c in cand if (space_addr(c) or (None,))[0] == space and space_addr(c)[1] <= lo]
            if not hits:
                continue
            if all(space_addr(c)[1] in self.ret_buffers(self.owner[q]).get(space, ()) and
                   lo >= space_addr(c)[1] + 32 for c in hits):
                continue  # a native result buffer below the bytes: a 32-byte object of its own
            if len(cand) > 1 or x.target is None or x.target not in self.entries:
                return ("callw", "buffer passed to the call at 0x%x" % self.addr[q])
            base = space_addr(hits[0])[1]
            summ = self.out_summary(x.target, r, lo - base, hi - lo)
            if summ is None or contains(summ, lambda z: isinstance(z, tuple) and z and z[0] in ("?", "cyc")):
                return ("callw", "buffer passed to the call at 0x%x (not resolved in the callee)" % self.addr[q])
            if summ == ("pmem", ("param", x.target, r), lo - base, hi - lo):
                continue
            writers.append(summ)
        if not writers:
            return None
        if len(writers) > 1:
            return ("callw", "two buffers passed to the call at 0x%x may cover the bytes" % self.addr[q])
        return ("val", self.subst(writers[0], x.target, q))

    def ret_buffers(self, f):
        """Stack offsets used as a native call's result buffer in f AND zeroed there by one 32-byte store:
        Leonida's per-call 32-byte result object. {space: {offset}}"""
        def go():
            if f is None:
                return {}
            rets = set()
            for k in self.fn_ins.get(f, []):
                x = self.ins[k]
                if x.target == self.invoker and x.mn in ("call", "jmp"):
                    sa = space_addr(self.val("rcx", k))
                    if sa is not None:
                        rets.add(sa)
            zeros = set()
            for k in self.fn_ins.get(f, []):
                x = self.ins[k]
                if (x.mn in ("vmovups", "vmovaps", "vmovdqu", "vmovdqa") and x.ops and x.ops[0].t == X.X86_OP_MEM
                    and x.ops[0].w == 32 and x.ops[1].t == X.X86_OP_REG):
                    a = self.addr_of(k, x.ops[0])
                    sa = space_addr(a)
                    if sa in rets and self.val(x.ops[1].reg[0], k) == C(0, 16) or (
                            sa in rets and is_c(self.val(x.ops[1].reg[0], k)) and self.val(x.ops[1].reg[0], k)[1] == 0):
                        zeros.add(sa)
            out = collections.defaultdict(set)
            for sp, off in zeros:
                out[sp].add(off)
            return dict(out)
        v = self._cached(("rbuf", f), go)
        return {} if v == ("cyc",) else v

    def out_summary(self, f, reg, off, n):
        """Bytes [off, off+n) behind f's pointer argument reg when f returns (in terms of f's incoming values)."""
        def go():
            ks = self.fn_ins.get(f, [])
            if len(ks) > 3000:
                return None
            vals = []
            for k in ks:
                x = self.ins[k]
                if x.mn.startswith("ret"):
                    vals.append(self.memval(("P", f, reg), off, n, k))
                elif x.mn.startswith("j") and self.exit_jump(f, x):
                    return None
            return combine(vals) if vals else None
        return self._cached(("out", f, reg, off, n), go)

    # -- instruction semantics ---------------------------------------------------------------------------------------
    def defval(self, reg, q):
        x = self.ins[q]
        mn, ops = x.mn, x.ops
        if mn == "call" or (mn == "jmp" and x.target in self.entries):
            if reg not in ("rax", "xmm0"):
                return U("clobbered by the call at 0x%x" % x.addr)
            return self.retval(q, reg)
        if not ops or ops[0].t != X.X86_OP_REG or ops[0].reg[0] != reg:
            if mn == "pop" and ops and ops[0].t == X.X86_OP_REG and ops[0].reg[0] == reg:
                pass
            elif mn in ("cdq", "cqo", "cdqe", "cwde"):
                return U(mn)
            else:
                return U("%s at 0x%x" % (mn, x.addr))
        dw = ops[0].reg[1]
        if ops[0].hi8:
            return U("high-byte register write at 0x%x" % x.addr)
        if mn.startswith("set") and dw == 1 and ops[0].reg is not None:
            prev = self.val(reg, q)
            if is_c(prev):
                hi = prev[1] & ~0xFF
                return combine([C(hi, prev[2]), C(hi | 1, prev[2])])
            return U("setcc into an unknown register at 0x%x" % x.addr)
        if dw in (1, 2) and mn not in ("movzx", "movsx"):
            return U("partial register write at 0x%x" % x.addr)
        src = ops[1] if len(ops) > 1 else None
        two = len(ops) == 2
        if mn == "pop":
            s = self.sp[q]
            return self.memval(s[0], s[1], 8, q) if s is not None else U("rsp not tracked")
        if mn in ("mov", "movabs"):
            v = self.opval(q, src, dw)
            return trunc(v, 8) if is_c(v) and src.t == X.X86_OP_IMM and dw == 8 else (
                C(v[1], 8, v[3]) if is_c(v) and dw == 4 else v)
        if mn == "movzx":
            v = self.opval(q, src)
            return C(v[1], 8) if is_c(v) else v
        if mn in ("movsx", "movsxd"):
            v = self.opval(q, src)
            if is_c(v):
                sw = src.w if src.t == X.X86_OP_MEM else src.reg[1]
                val = v[1] & ((1 << (8 * sw)) - 1)
                if val >> (8 * sw - 1):
                    val -= 1 << (8 * sw)
                return C(val, 8)
            return v
        if mn == "lea":
            v = self.addr_of(q, src)
            return trunc(v, 4) if dw == 4 and is_c(v) else v
        if mn in ("xor", "sub", "vxorps", "vxorpd", "vpxor", "xorps", "pxor", "vpsubd") and \
                all(o.t == X.X86_OP_REG and o.reg[0] == reg for o in ops):
            return C(0, dw if dw <= 8 else dw)
        if mn in ("xor", "sub") and two and src.t == X.X86_OP_REG and src.reg[0] == reg:
            return C(0, 8)
        if mn in ("add", "sub", "and", "or", "xor", "shl", "shr", "sar", "imul") and two:
            a = self.val(reg, q)
            b = self.opval(q, src, dw)
            if mn == "and" and is_c(b) and b[1] == 0:
                return C(0, 8)
            if mn == "or" and is_c(b) and (b[1] & ((1 << (8 * dw)) - 1)) == (1 << (8 * dw)) - 1:
                return C(-1, dw)
            name = "mul" if mn == "imul" else mn
            r = fold(name, a, b, dw)
            return C(r[1], 8) if is_c(r) and dw == 4 else r
        if mn == "imul" and len(ops) == 3:
            r = fold("mul", self.opval(q, ops[1]), self.opval(q, ops[2]), dw)
            return C(r[1], 8) if is_c(r) and dw == 4 else r
        if mn in ("inc", "dec"):
            r = fold("add" if mn == "inc" else "sub", self.val(reg, q), C(1), dw)
            return C(r[1], 8) if is_c(r) and dw == 4 else r
        if mn == "neg":
            r = fold("sub", C(0), self.val(reg, q), dw)
            return C(r[1], 8) if is_c(r) and dw == 4 else r
        if mn.startswith("cmov"):
            return combine([self.opval(q, src), self.val(reg, q)])
        # SSE / AVX, low lane
        if reg.startswith("xmm"):
            return self._xmm(reg, q, x, mn, ops)
        if mn in ("vmovd", "movd", "vmovq", "movq"):
            return self.opval(q, src)
        if mn in ("vcvttss2si", "cvttss2si", "vcvttsd2si"):
            v = self.opval(q, src)
            if is_c(v):
                fv = f32(v[1]) if "ss" in mn else f64(v[1])
                try:
                    return C(int(fv), 8)
                except (OverflowError, ValueError):
                    return U("conversion")
            return ("cvt", "f2i", v)
        return U("%s at 0x%x" % (mn, x.addr))

    def _xmm(self, reg, q, x, mn, ops):
        n = len(ops)
        last = ops[-1]
        if mn in ("vmovss", "movss"):
            if n == 2 and ops[1].t == X.X86_OP_MEM:
                return self.load(q, ops[1], 4, True)
            if n == 2:
                return self.opval(q, ops[1])
            return extract(self.opval(q, ops[2]), 0, 4) if not is_c(self.opval(q, ops[2])) else \
                C(self.opval(q, ops[2])[1], 4, True)
        if mn in ("vmovsd", "movsd") or mn in ("vmovq", "movq"):
            if ops[1].t == X.X86_OP_MEM:
                return self.load(q, ops[1], 8, mn.endswith("sd"))
            return extract(self.opval(q, last), 0, 8)
        if mn in ("vmovd", "movd"):
            v = self.opval(q, ops[1])
            return C(v[1], 4) if is_c(v) else extract(v, 0, 4)
        if mn in ("vmovups", "vmovaps", "vmovupd", "vmovapd", "vmovdqu", "vmovdqa", "movups", "movaps",
                  "movdqa", "movdqu"):
            if ops[1].t == X.X86_OP_MEM:
                return self.load(q, ops[1], ops[1].w)
            return self.opval(q, ops[1])
        if mn in ("vbroadcastss",) and ops[1].t == X.X86_OP_MEM:
            return self.load(q, ops[1], 4, True)
        if mn in ("vcvtsi2ss", "cvtsi2ss", "vcvtsi2sd", "cvtsi2sd"):
            v = self.opval(q, last)
            dbl = mn.endswith("sd")
            if is_c(v):
                sw = last.w if last.t == X.X86_OP_MEM else last.reg[1]
                iv = v[1] & ((1 << (8 * sw)) - 1)
                if iv >> (8 * sw - 1):
                    iv -= 1 << (8 * sw)
                return C(f64bits(float(iv)), 8, True) if dbl else C(f32bits(float(iv)), 4, True)
            return ("cvt", "i2d" if dbl else "i2f", v)
        if mn in ("vcvtss2sd", "vcvtsd2ss"):
            v = self.opval(q, last)
            if is_c(v):
                if mn == "vcvtss2sd":
                    return C(f64bits(f32(v[1])), 8, True)
                b = f32bits(f64(v[1]))
                return C(b, 4, True) if b is not None else U("conversion")
            return ("cvt", "f2d" if mn == "vcvtss2sd" else "d2f", v)
        fops = {"vmulss": "fmul", "vaddss": "fadd", "vsubss": "fsub", "vdivss": "fdiv", "vminss": "fmin",
                "vmaxss": "fmax", "vmulsd": "dmul", "vaddsd": "dadd", "vsubsd": "dsub", "vdivsd": "ddiv"}
        if mn in fops and n == 3:
            w = 8 if mn.endswith("sd") else 4
            a = self.opval(q, ops[1]) if ops[1].t != X.X86_OP_MEM else self.load(q, ops[1], w, True)
            b = self.opval(q, ops[2]) if ops[2].t != X.X86_OP_MEM else self.load(q, ops[2], w, True)
            a, b = extract(a, 0, w), extract(b, 0, w)
            return fold(fops[mn], a, b, w)
        if mn in ("vxorps", "vxorpd", "vpxor") and n == 3:
            a = self.opval(q, ops[1]) if ops[1].t != X.X86_OP_MEM else self.load(q, ops[1], 16)
            b = self.opval(q, ops[2]) if ops[2].t != X.X86_OP_MEM else self.load(q, ops[2], 16)
            if is_c(a) and is_c(b):
                return C(a[1] ^ b[1], max(a[2], b[2]))
            if is_c(b) and (b[1] & 0xFFFFFFFF) == 0x80000000:
                return ("op", "fneg", extract(a, 0, 4), C(0, 4))
            return U("%s at 0x%x" % (mn, x.addr))
        return U("%s at 0x%x" % (mn, x.addr))

    # -- calls -------------------------------------------------------------------------------------------------------
    def retval(self, q, reg):
        x = self.ins[q]
        t = x.target
        if t is None:
            return U("return of an indirect call at 0x%x" % x.addr)
        if t in self.native_targets():
            info = self.site_info(q)
            if info and len(info) == 1 and reg == "rax":
                d = info[0]
                if d.get("rax") is not None:
                    return d["rax"]
            return ("ret", t, x.addr, reg)
        summ = self.ret_summary(t, reg)
        if summ is not None and not is_unknown(summ):
            return self.subst(summ, t, q)
        return ("ret", t, x.addr, reg)

    def exit_jump(self, f, x):
        """How jump x leaves function f: "tail" (a direct jump to a function entry), a reason string (an indirect
        jump that is not a known jump table, or a direct jump to code outside f that is not an entry), or None (a
        jump inside f)."""
        if x.target is None:
            return None if x.jt else "indirect tail call at 0x%x" % x.addr
        if x.target in self.entries and x.target != f:
            return "tail"
        k = self.idx.get(x.target)
        if k is None or self.owner[k] != f:
            return "jump out of the function at 0x%x" % x.addr
        return None

    def ret_summary(self, f, reg):
        def go():
            ek = self.idx.get(f)
            if ek is None:
                return None
            vals = []
            for k in range(ek, len(self.ins)):
                if self.owner[k] != f:
                    if k > ek + 4000:
                        break
                    continue
                x = self.ins[k]
                if x.mn.startswith("ret"):
                    vals.append(self.val(reg, k))
                elif x.mn.startswith("j"):
                    ex = self.exit_jump(f, x)
                    if ex == "tail":
                        vals.append(self.retval(k, reg))
                    elif ex:
                        vals.append(U(ex))
                if len(vals) > 24:
                    return None
            return combine(vals) if vals else None
        return self._cached(("ret", f, reg), go)

    def subst(self, e, f, q):
        """Rewrite e (in terms of fn f's incoming values) at the call site q of f."""
        if not isinstance(e, tuple) or not e:
            return e
        t = e[0]
        if t == "param" and e[1] == f:
            return self.val(e[2], q)
        if t == "sparam" and e[1] == f:
            s = self.sp[q]
            if s is None:
                return U("rsp not tracked at the call")
            return self.memval(s[0], s[1] + e[2] - 8, e[3], q)
        if t == "pmem":
            b = self.subst(e[1], f, q)
            if b is e[1]:
                return e
            return self.load_at(q, fold("add", b, C(e[2])) if e[2] else b, e[3])
        if t == "nret":
            return ("nret", self.subst(e[1], f, q), e[2], e[3], e[4])
        if t in ("op", "cvt", "alt", "pcs", "loop"):
            if t == "op":
                return fold(e[1], self.subst(e[2], f, q), self.subst(e[3], f, q))
            if t == "cvt":
                return ("cvt", e[1], self.subst(e[2], f, q))
            if t == "alt":
                return combine([self.subst(v, f, q) for v in e[1]])
            if t == "pcs":
                return compose([(r, w, self.subst(v, f, q)) for r, w, v in e[1]], sum(w for _, w, _ in e[1]))
            return e
        if t == "frame" and e[1][1] == f:
            return U("address in the callee's frame")
        return e

    def native_targets(self):
        return self._ntargets

    def find_invoker(self):
        """The function that calls (rdi + 0x400000) with rdi = handler offset (shape of menu 0x5b9cf)."""
        cands = []
        for k, x in enumerate(self.ins):
            if x.mn == "add" and len(x.ops) == 2 and x.ops[1].t == X.X86_OP_IMM and x.ops[1].imm == 0x400000 \
                    and x.ops[0].t == X.X86_OP_REG:
                r = x.ops[0].reg[0]
                for j in range(k + 1, min(k + 6, len(self.ins))):
                    y = self.ins[j]
                    if y.mn == "call" and y.ops and y.ops[0].t == X.X86_OP_REG and y.ops[0].reg[0] == r:
                        f = self.owner[k]
                        h = self.val(r, k)
                        if f is not None and h == ("param", f, "rdi"):
                            cands.append(f)
        cands = sorted(set(cands))
        if len(cands) != 1:
            raise SystemExit("invoker not found uniquely: %s" % [hex(c) for c in cands])
        return cands[0]

    def site_info(self, q):
        """Descriptors for the native call(s) made by the call instruction q (to the invoker or a wrapper)."""
        v = self._cached(("site", q), lambda: self._site_info(q))
        return None if v == ("cyc",) else v

    def _site_info(self, q):
        t = self.ins[q].target
        if t == self.invoker:
            d = {
                "handler": trunc(self.val("rdi", q), 4),
                "argc": trunc(self.val("rdx", q), 4),
                "argsp": self.val("rsi", q),
                "ret": self.val("rcx", q),
                "via": (),
                "site": self.addr[q],
                "inner": self.addr[q],
            }
            d["handler"] = C(d["handler"][1], 4) if is_c(d["handler"]) else d["handler"]
            d["argc"] = C(d["argc"][1], 4) if is_c(d["argc"]) else d["argc"]
            f = self.owner[q]
            ns = self.null_select(f, q, "rcx") if f is not None else None
            d["ret_cands"] = ([("nullsel", f, ns[0], ns[1])] if ns else
                              list(d["ret"][1] if d["ret"][0] == "alt" else (d["ret"],)))
            self._fill_slots(d, q)
            if d["ret"][0] == "frame" and is_c(d["handler"]):
                d["rax"] = None
            return [d]
        if t in self.wrappers:
            out = []
            for w in self.wrappers[t]:
                d = {"via": (t,) + w["via"], "site": self.addr[q], "inner": w["inner"]}
                for key in ("handler", "argc", "argsp", "ret"):
                    d[key] = self.subst(w[key], t, q)
                    if key in ("handler", "argc") and is_c(d[key]):
                        d[key] = C(d[key][1], 4)
                d["slots"] = [self.subst(s, t, q) for s in w["slots"]]
                d["ret_cands"] = self._ret_cands(w, t, q)
                d["rax"] = self.subst(w["rax"], t, q) if w.get("rax") is not None else None
                out.append(d)
            return out
        return None

    def _ret_cands(self, w, t, q):
        """Where the native call of wrapper t's descriptor w writes its result, seen from the call at q."""
        out = []
        for c in w["ret_cands"]:
            if c[0] == "local":
                out.append(c)
                continue
            if c[0] == "nullsel":
                v = self.val(c[2], q)
                if is_c(v) and v[1] == 0:
                    out.append(("local", c[1]))
                    continue
                if is_c(v) or v[0] in ("frame", "g", "abs"):
                    out.append(v)
                    continue
                out += list(v[1]) if v[0] == "alt" else [v]
                out.append(("local", c[1]))
                continue
            v = self.subst(c, t, q)
            out += list(v[1]) if v[0] == "alt" else [v]
        return out

    def _fill_slots(self, d, q):
        ap = d["argsp"]
        argc = d["argc"]
        n = argc[1] if is_c(argc) and argc[1] <= 32 else 16
        d["slots"] = []
        if is_c(ap) and ap[1] == 0:
            d["slots"] = [U("args pointer is null")] * n if n else []
        elif space_addr(ap) is not None:
            sp, base = space_addr(ap)
            d["slots"] = [self.memval(sp, base + 8 * s, 8, q) for s in range(n)]
        elif ap[0] in ("sparam", "pmem", "gvar"):
            d["slots"] = [self.load_at(q, fold("add", ap, C(8 * s)) if s else ap, 8) for s in range(n)]
        else:
            d["slots"] = [U("args pointer unknown")] * n

    def native_calls(self):
        for k, x in enumerate(self.ins):
            if x.target in self._ntargets and (x.mn == "call" or x.mn == "jmp"):
                yield k

    def analyse(self):
        """Find the invoker and the wrappers (fixpoint), then every call site."""
        self._ntargets = set()
        self.invoker = self.find_invoker()
        wset = set()
        for _ in range(16):
            self._build_wrappers(wset)
            new = set()
            for k in self.native_calls():
                f = self.owner[k]
                if f is None or f == self.invoker or f in wset:
                    continue
                if any(has_param(d["handler"]) for d in self.site_info(k) or []):
                    new.add(f)
            if not new:
                break
            wset |= new
        else:
            raise SystemExit("wrapper fixpoint did not settle")
        sites = []
        for k in self.native_calls():
            f = self.owner[k]
            seen = set()
            for d, path in self.split_site(k):
                d = dict(d)
                internal = f in self.wrappers and has_param(d["handler"])
                d["func"] = f
                d["k"] = k
                d["tail"] = self.ins[k].mn == "jmp"
                d["path"] = path
                key = (d["handler"], d["argc"], tuple(d["slots"]), d["via"])
                if internal or key in seen:
                    continue
                seen.add(key)
                sites.append(d)
        self.all_sites = sites
        return sites

    def handlers_at(self, k):
        t = self.ins[k].target
        if t == self.invoker:
            h = trunc(self.val("rdi", k), 4)
            return (C(h[1], 4) if is_c(h) else h,)
        return tuple(self.subst(w["handler"], t, k) for w in self.wrappers.get(t, ()))

    def split_site(self, k, depth=0):
        """site_info(k); a site whose handler differs by incoming edge (the compiler merged two calls) is split at the
        nearest join before it, one record per edge, so each record holds the values of its own path. Only splits
        that separate the handler are made; a handler chosen by cmov stays "?{a|b}"."""
        infos = self.site_info(k) or []
        if depth >= 3 or not any(d["handler"][0] == "alt" for d in infos):
            return [(d, ()) for d in infos]
        j = k
        while j not in self.entry_idx and len(self.preds[j]) == 1:
            j = self.preds[j][0]
        if j in self.entry_idx or not (2 <= len(self.preds[j]) <= 8):
            return [(d, ()) for d in infos]
        orig, saved = self.preds[j], self.memo
        # cached values that a backward walk through j could reach: everything forward of j
        fwd, todo = {j}, [j]
        while todo:
            c = todo.pop()
            for t in self.succs(c):
                if t not in fwd:
                    fwd.add(t)
                    todo.append(t)
        keep = {key: v for key, v in saved.items() if not (
            (key[0] in ("r", "site") and key[-1] in fwd) or (key[0] == "m" and key[4] in fwd))}
        out = []
        try:
            hs = []
            for p in orig:
                self.preds[j] = [p]
                self.memo = dict(keep)
                hs.append(self.handlers_at(k))
            if len(set(hs)) < 2:
                return [(d, ()) for d in infos]
            for p in orig:
                self.preds[j] = [p]
                self.memo = dict(keep)
                for d, path in self.split_site(k, depth + 1):
                    out.append((d, ((self.addr[j], self.addr[p]),) + path))
        finally:
            self.preds[j] = orig
            self.memo = saved
        return out

    def _build_wrappers(self, wset):
        """(Re)build every wrapper descriptor, callees first, from a clean cache."""
        self.memo.clear()
        self.wrappers = {}
        self._ntargets = {self.invoker} | set(wset)
        deps = {f: {self.ins[k].target for k in self.fn_ins[f] if self.ins[k].target in wset} - {f} for f in wset}
        order, done = [], set()

        def visit(f, stack=()):
            if f in done:
                return
            if f in stack:
                raise SystemExit("recursive wrappers at 0x%x" % f)
            for g in sorted(deps[f]):
                visit(g, stack + (f,))
            done.add(f)
            order.append(f)
        for f in sorted(wset):
            visit(f)
        for f in order:
            # entries cached while f was not a wrapper yet are stale
            self.memo.clear()
            self.wrappers[f] = self._make_wrapper(f)
        self.memo.clear()

    def _make_wrapper(self, f):
        descs = []
        saved = self.wrappers.pop(f, None)
        for k in self.fn_ins[f]:
            x = self.ins[k]
            if x.target not in self._ntargets or not (x.mn == "call" or x.mn == "jmp") or x.target == f:
                continue
            for d in self.site_info(k) or []:
                if not has_param(d["handler"]):
                    continue
                w = dict(d)
                ri = self._ret_index(f, k)
                w["rax"] = self.val("rax", ri) if ri is not None else None
                if w["rax"] is not None and is_unknown(w["rax"]):
                    w["rax"] = None
                if d["ret"][0] == "frame" and d["ret"][1][1] == f:
                    w["ret"] = U("result buffer local to wrapper 0x%x" % f)
                w["ret_cands"] = [("local", f) if c[0] == "frame" and c[1][1] == f else c for c in d["ret_cands"]]
                descs.append(w)
        if saved is not None:
            self.wrappers[f] = saved
        return descs

    def _ret_index(self, f, k):
        """The ret that follows the native call k in wrapper f (straight line only)."""
        for j in range(k + 1, min(k + 40, len(self.ins))):
            x = self.ins[j]
            if x.mn.startswith("ret"):
                return j
            if x.mn == "call" or x.mn.startswith("j"):
                return None
        return None


# ---------------------------------------------------------------------------------------------------------------
# rendering


def hx(v):
    return "0x%x" % v


def render(e, top=True):
    t = e[0]
    if t == "c":
        v, w, isf = e[1], e[2], e[3]
        if isf and w == 4:
            return "%s (0x%08x)" % (fmtf(f32(v)), v)
        if isf and w == 8:
            return "%s (double 0x%016x)" % (repr(f64(v)), v)
        if w > 8:
            return "0" if v == 0 else "bytes 0x%x" % v
        if v >> 32 == 0:
            sv = v - (1 << 32) if v >> 31 else v       # natives read int slots as 32 bits
        else:
            sv = v - (1 << (8 * w)) if v >> (8 * w - 1) else v
        if abs(sv) < 0x10000:
            return str(sv)
        s = "%d (0x%x)" % (sv, v)
        if v >> 32 == 0 and (0x30000000 <= v < 0x50000000 or 0xB0000000 <= v < 0xD0000000):
            s += " [as float %s]" % fmtf(f32(v))
        return s
    if t == "frame":
        return "&stack[%s%+#x]" % (e[1][0], e[2])
    if t == "g":
        return "&menu 0x%x" % e[1]
    if t == "abs":
        return "&game 0x%x" % e[1]
    if t == "gvar":
        return "var 0x%x%s" % (e[1], "" if e[2] in (4, 8) else " (%d bytes)" % e[2])
    if t == "gmem":
        return "game[0x%x]" % e[1]
    if t == "param":
        return "%s of menu 0x%x" % (e[2], e[1])
    if t == "sparam":
        return "stack arg +%#x of menu 0x%x" % (e[2], e[1])
    if t == "pmem":
        return "[%s%+#x]" % (render(e[1], False), e[2])
    if t == "nret":
        h = e[1][1] if is_c(e[1]) else None
        name = KNOWN.get(h)
        rng = "" if (e[3] == 0 and e[4] == 8) else "[%d..%d)" % (e[3], e[3] + e[4])
        if name:
            return "%s result%s" % (name, rng)
        if h is not None:
            return "ps5:0x%x result%s (call at 0x%x)" % (h, rng, e[2])
        return "result%s of the native call at 0x%x" % (rng, e[2])
    if t == "ret":
        return "return of menu 0x%x (call at 0x%x)" % (e[1], e[2]) if e[1] is not None else "return value"
    if t == "op":
        sym = {"add": "+", "sub": "-", "mul": "*", "and": "&", "or": "|", "xor": "^", "shl": "<<", "shr": ">>",
               "sar": ">>", "fadd": "+", "fsub": "-", "fmul": "*", "fdiv": "/", "dadd": "+", "dsub": "-",
               "dmul": "*", "ddiv": "/"}.get(e[1])
        if e[1] == "fneg":
            return "-(%s)" % render(e[2], False)
        if sym:
            return "(%s %s %s)" % (render(e[2], False), sym, render(e[3], False))
        return "%s(%s, %s)" % (e[1], render(e[2], False), render(e[3], False))
    if t == "cvt":
        return {"i2f": "float(%s)", "i2d": "double(%s)", "f2d": "double(%s)", "d2f": "float(%s)",
                "f2i": "int(%s)"}[e[1]] % render(e[2], False)
    if t == "pcs":
        parts = list(e[1])
        if len(parts) == 2 and parts[0][0] == 0 and parts[1][2] == C(0, parts[1][1]):
            return render(parts[0][2], top)
        return "{" + ", ".join("[%d..%d)=%s" % (r, r + w, render(v, False)) for r, w, v in parts) + "}"
    if t == "alt":
        return "?{" + " | ".join(render(v, False) for v in e[1]) + "}"
    if t == "loop":
        return "loop index (from %s, step %+d)" % (render(e[1], False), e[2] if e[2] < 1 << 63 else e[2] - (1 << 64))
    return "?"


def fmtf(x):
    if x != x:
        return "nan"
    s = repr(float("%.7g" % x))
    return s + "f"


def why(e, out, label):
    if e[0] == "?":
        out.append("%s: %s" % (label, e[1]))
    elif e[0] == "alt":
        for v in e[1]:
            why(v, out, label)
    elif e[0] == "pcs":
        for r, w, v in e[1]:
            why(v, out, "%s[%d..%d)" % (label, r, r + w))
    elif e[0] == "op":
        why(e[2], out, label)
        why(e[3], out, label)


def handler_str(e):
    if is_c(e):
        h = e[1]
        n = KNOWN.get(h)
        return "0x%x%s" % (h, " (%s)" % n if n else "")
    return render(e)


def argc_val(e):
    return e[1] if is_c(e) else None


def site_row(m, d):
    hs = handler_str(d["handler"])
    ac = str(argc_val(d["argc"])) if argc_val(d["argc"]) is not None else render(d["argc"])
    n = argc_val(d["argc"])
    slots = d["slots"][:n] if n is not None else []
    args = "; ".join("a%d=%s" % (s, render(v)) for s, v in enumerate(slots)) if n is not None else "?"
    reasons = []
    why(d["argc"], reasons, "argc")
    why(d["handler"], reasons, "handler")
    for s, v in enumerate(slots):
        why(v, reasons, "a%d" % s)
    via = " > ".join(hx(v) for v in d["via"]) or "-"
    path = "; ".join("join 0x%x from 0x%x" % jp for jp in d.get("path", ())) or "-"
    return [hx(d["site"]), hx(d["func"]) if d["func"] is not None else "?", via, path, hs, ac, args,
            " | ".join(reasons)]


CALLS_HEADER = ["site", "function", "via_wrappers", "path", "handler", "argc", "args", "unknown_why"]


def run_calls(menu_path, out_dir, quiet=False):
    m = Menu(menu_path)
    sites = m.analyse()
    out_dir.mkdir(parents=True, exist_ok=True)
    rows = []
    for d in sorted(sites, key=lambda d: (d["site"], d["via"])):
        rows.append(site_row(m, d))
    with open(out_dir / "calls.tsv", "w", encoding="utf-8", newline="\n") as f:
        f.write("# generated by tools/leonida_calls.py from %s; menu vaddrs; '?' = not determinable\n"
                % Path(menu_path).name)
        f.write("\t".join(CALLS_HEADER) + "\n")
        for r in rows:
            f.write("\t".join(r) + "\n")
    if not quiet:
        report(m, sites)
    bad = golden(m, sites)
    total = len(GOLDEN) + 2 + len(GOLDEN_PED)
    print("golden checks: %d of %d pass" % (total - len(bad), total))
    for b in bad:
        print("    FAIL " + b)
    if bad:
        sys.exit("golden checks failed: value extraction regressed (calls.tsv written, rows not)")
    return m, sites


# Known values, each checked by hand in the disassembly: (site, argc, {slot: constant}).
GOLDEN = [
    (0xA9C5, 3, {2: 0x47C35000}),        # Infinite breath on: 100000.0f
    (0xA033, 4, {2: 0x11, 3: 0}),        # Clean player: ps5:0x6c55e90 (ped, 17, 0)
    (0x9B76, 3, {2: 0x3F800000}),        # Infinite stamina on: (ped, 1.0f)
    (0x3EFAC, 5, {3: 0, 4: 0x3F800000}),  # Apply damage pack: ps5:0x6c4a760
]


# a0/a1 are PLAYER_PED_ID's result, written into the caller's buffer by wrapper 0x9b479 (`rcx ? rcx : local`) at
# 0x3ee34; before fix round 2 the tool missed that write and showed the buffer's earlier zeroing (a0 = a1 = 0)
GOLDEN_PED = [0x3F757, 0x3F7F0, 0x453B2, 0x45407]


def golden(m, sites):
    """Regression checks on extracted values; returns the failures."""
    bad = []
    by = collections.defaultdict(list)
    for d in sites:
        by[d["site"]].append(d)
    for site, argc, slots in GOLDEN:
        ds = by.get(site, [])
        if len(ds) != 1:
            bad.append("0x%x: %d call descriptors, want 1" % (site, len(ds)))
            continue
        d = ds[0]
        if argc_val(d["argc"]) != argc:
            bad.append("0x%x: argc %s, want %d" % (site, render(d["argc"]), argc))
        for i, want in slots.items():
            v = d["slots"][i] if i < len(d["slots"]) else U("missing")
            if not (is_c(v) and v[1] & 0xFFFFFFFFFFFFFFFF == want):
                bad.append("0x%x: a%d = %s, want 0x%x" % (site, i, render(v), want))
    # an indirect tail call is not a return value: menu 0x5bae8 ends in `jmp rax` (game code) on one path, so its
    # return is not the constant 0 of its other path (0x779be a0), and neither is 0x69650's (r13 at 0xd2f4)
    ret_of = lambda f: (lambda z: isinstance(z, tuple) and len(z) == 4 and z[0] == "ret" and z[1] == f)
    ds = by.get(0x779BE, [])
    if not (len(ds) == 1 and ds[0]["slots"] and contains(ds[0]["slots"][0], ret_of(0x5BAE8))):
        bad.append("0x779be: a0 does not list the return of menu 0x5bae8")
    for site in GOLDEN_PED:
        ds = by.get(site, [])
        ok = len(ds) == 1 and len(ds[0]["slots"]) >= 2 and all(
            v[0] == "nret" and v[1] == C(0x6C7C1D0, 4) and v[3] == 8 * i and v[4] == 8
            for i, v in enumerate(ds[0]["slots"][:2]))
        if not ok:
            bad.append("0x%x: a0/a1 = %s, want PLAYER_PED_ID's result" % (
                site, "; ".join(render(v) for v in ds[0]["slots"][:2]) if len(ds) == 1 else "%d sites" % len(ds)))
    v = m.val("r13", m.idx[0xD2F4])
    if is_c(v) or not contains(v, ret_of(0x69650)):
        bad.append("r13 at 0xd2f4 = %s, want the return of menu 0x69650" % render(v))
    return bad


def report(m, sites):
    p = print
    p("invoker: menu 0x%x" % m.invoker)
    p("wrappers (%d): %s" % (len(m.wrappers), " ".join(hx(w) for w in sorted(m.wrappers))))
    callers = collections.Counter()
    for k, x in enumerate(m.ins):
        if x.target in m.wrappers and x.mn in ("call", "jmp"):
            callers[x.target] += 1
    for w in sorted(m.wrappers):
        ds = m.wrappers[w]
        p("  0x%x: %d native call(s); handler %s, argc %s, args %s; %d call sites" % (
            w, len(ds), ";".join(render(d["handler"]) for d in ds), ";".join(render(d["argc"]) for d in ds),
            ";".join(render(d["argsp"]) for d in ds), callers[w]))
    hs = [d for d in sites if is_c(d["handler"])]
    p("call sites: %d (direct invoker %d, through wrappers %d); handler known %d; distinct handlers %d" % (
        len(sites), sum(1 for d in sites if not d["via"]), sum(1 for d in sites if d["via"]), len(hs),
        len({d["handler"][1] for d in hs})))
    known_argc = [d for d in sites if is_c(d["argc"])]
    p("argc determined: %d of %d" % (len(known_argc), len(sites)))
    tot = det = 0
    for d in known_argc:
        for v in d["slots"][:d["argc"][1]]:
            tot += 1
            det += 0 if contains(v, lambda z: isinstance(z, tuple) and z and z[0] in ("?", "cyc", "alt")) else 1
    p("argument slots fully determined: %d of %d" % (det, tot))
    # (a) confirmed natives
    for h, want in ((0x6C7C1D0, 0), (0x6AEEB50, 3)):
        ss = [d for d in hs if d["handler"][1] == h]
        c = collections.Counter(render(d["argc"]) if not is_c(d["argc"]) else d["argc"][1] for d in ss)
        p("(a) %s 0x%x: %d sites, argc %s (want %d)" % (KNOWN[h], h, len(ss), dict(c), want))
    # (b) consistency: every site of a handler, including each alternative of a site whose handler is "?{a|b}"
    by = collections.defaultdict(list)
    for d in sites:
        h = d["handler"]
        if is_c(h):
            by[h[1]].append((d, ""))
        elif h[0] == "alt" and all(is_c(v) for v in h[1]):
            for v in h[1]:
                by[v[1]].append((d, "shared"))
    conflicts, unk, dyn = [], [], []
    for h, ss in sorted(by.items()):
        vals = collections.Counter(d["argc"][1] for d, _ in ss if is_c(d["argc"]))
        if len(vals) > 1:
            conflicts.append((h, ss))
        elif not vals:
            unk.append(h)
        if any(d["argc"][0] == "alt" for d, _ in ss):
            dyn.append(h)
    p("(b) handlers: %d; one argc at every site where it is known %d; conflicting %d; argc never determined %d; "
      "with a site whose argc depends on the path %d" % (len(by), len(by) - len(conflicts) - len(unk), len(conflicts),
                                                        len(unk), len(dyn)))

    def lab(d, tag):
        return "%s@0x%x%s%s" % (d["argc"][1] if is_c(d["argc"]) else render(d["argc"]), d["site"],
                                "(via %s)" % hx(d["via"][0]) if d["via"] else "", "(%s)" % tag if tag else "")
    for h, ss in conflicts:
        p("    conflict 0x%x: %s" % (h, ", ".join(lab(d, t) for d, t in ss)))
    for h in unk:
        p("    argc unknown 0x%x: %s" % (h, ", ".join(lab(d, t) for d, t in by[h])))
    for h in dyn:
        if h not in unk:
            p("    path-dependent argc 0x%x: %s" % (h, ", ".join(lab(d, t) for d, t in by[h])))
    nh = [d for d in sites if not is_c(d["handler"])]
    p("sites whose handler is not one constant: %d" % len(nh))
    for d in nh:
        p("    0x%x (function 0x%x): handler %s, argc %s" % (d["site"], d["func"] or 0, render(d["handler"]),
                                                            render(d["argc"])))


# ---------------------------------------------------------------------------------------------------------------
# rows (Part C) -> call sites


def parse_partc(doc):
    rows = []
    text = Path(doc).read_text(encoding="utf-8")
    start = text.find("## Part C")
    end = text.find("## Part D")
    for line in text[start:end].splitlines():
        if not line.startswith("| ") or line.startswith("| Menu path") or line.startswith("|---"):
            continue
        cells = [c.strip() for c in line.strip().strip("|").split(" | ")]
        if len(cells) < 7:
            continue
        path, label, port, nat, gfun, key, notes = cells[:7]
        m = re.match(r"(.*?) \*\((\w+)\)\*$", label)
        kind = m.group(2) if m else ""
        lab = m.group(1) if m else label
        hand = [int(h, 16) for h in re.findall(r"ps5:0x([0-9a-f]+)/", nat)]
        var = want = None
        mp = re.match(r"pending 0x([0-9a-f]+) == (\d+)", notes)
        mv = re.match(r"var 0x([0-9a-f]+)", notes)
        if mp:
            var, want = int(mp.group(1), 16), int(mp.group(2))
        elif mv:
            var = int(mv.group(1), 16)
        rows.append(dict(path=path, label=lab, kind=kind, handlers=hand, var=var, want=want,
                         more="(+" in nat, notes=notes))
    return rows


class PathWalk:
    """Links a Part C row to call sites (Part G). Three kinds of link:

    data   a call argument is computed from the row's variable (from the argument values above).
    path   value-guided walk from each read of the row's variable: the row's value (the pending id of an action,
           1 = on and 0 = off for a toggle, 1 for an int or list) is followed through cmp/test/setcc/and chains,
           register and stack copies and jump tables; an undecided branch is followed both ways. The walk ends at
           the immediate post-dominator of the first conditional branch after the read (straight-line blocks
           followed, at most 6: where the code guarded by the variable ends), at a return, or after 3000 steps.
           With no such branch, or when the guarded code runs to the function's end, only the straight-line
           blocks from the read are walked. Native calls met on the way are linked.
    helper native calls inside a function called on the path (one level down).
    """

    def __init__(self, m, sites):
        self.m = m
        self.site_by_k = collections.defaultdict(list)
        for d in sites:
            self.site_by_k[d["k"]].append(d)
        self.wrapper_set = set(m.wrappers) | {m.invoker}
        self.reads = collections.defaultdict(list)
        for k, x in enumerate(m.ins):
            for op in x.ops:
                if op.t == X.X86_OP_MEM and op.base == "rip":
                    self.reads[x.addr + x.size + op.disp].append(k)
        self.callee_memo = {}
        self.pdom_memo = {}
        self.blocks_memo = {}

    # -- post-dominators -------------------------------------------------------------------------------------------
    def _blocks(self, f):
        if f in self.blocks_memo:
            return self.blocks_memo[f]
        m = self.m
        ks = m.fn_ins.get(f, [])
        own = set(ks)
        leaders = {m.idx[f]} if f in m.idx else set()
        for k in ks:
            x = m.ins[k]
            nx = m.succs(k)
            if x.mn.startswith("j") or m.is_term(x):
                for t in nx:
                    leaders.add(t)
                if k + 1 in own:
                    leaders.add(k + 1)
        bof, blocks, cur = {}, [], None
        for k in ks:
            if k in leaders or cur is None or k - 1 != blocks[-1][-1]:
                blocks.append([k])
            else:
                blocks[-1].append(k)
            bof[k] = len(blocks) - 1
            cur = k
        succ = []
        for bl in blocks:
            last = bl[-1]
            ss = sorted({bof[t] for t in m.succs(last) if t in own})
            if not ss and not [t for t in m.succs(last)]:
                ss = ["X"]
            elif not ss:
                ss = ["X"]
            succ.append(ss)
        self.blocks_memo[f] = (blocks, bof, succ)
        return blocks, bof, succ

    def pdom(self, f):
        if f in self.pdom_memo:
            return self.pdom_memo[f]
        blocks, bof, succ = self._blocks(f)
        succ = [list(ss) for ss in succ]
        n = len(blocks)
        preds = collections.defaultdict(list)
        for b in range(n):
            for t in succ[b]:
                preds[t].append(b)
        # blocks that cannot reach the exit (endless loops) get an edge to it
        reach = set()
        todo = ["X"]
        while todo:
            c = todo.pop()
            for p in preds[c]:
                if p not in reach:
                    reach.add(p)
                    todo.append(p)
        for b in range(n):
            if b not in reach:
                succ[b] = list(succ[b]) + ["X"]
                preds["X"].append(b)
        order, seen = [], {"X"}
        stack = [("X", iter(preds["X"]))]
        while stack:
            node, it = stack[-1]
            nxt = next(it, None)
            if nxt is None:
                order.append(node)
                stack.pop()
            elif nxt not in seen:
                seen.add(nxt)
                stack.append((nxt, iter(preds[nxt])))
        num = {v: i for i, v in enumerate(order)}
        ipd = {"X": "X"}

        def inter(a, b):
            while a != b:
                while num[a] < num[b]:
                    a = ipd[a]
                while num[b] < num[a]:
                    b = ipd[b]
            return a
        changed = True
        rpo = [v for v in reversed(order) if v != "X"]
        while changed:
            changed = False
            for b in rpo:
                new = None
                for t in succ[b]:
                    if t in ipd and t in num:
                        new = t if new is None else inter(t, new)
                if new is not None and ipd.get(b) != new:
                    ipd[b] = new
                    changed = True
        res = (blocks, bof, ipd)
        self.pdom_memo[f] = res
        return res

    def guard_bound(self, start):
        """Where the code guarded by the variable read at start ends. From the read's block, straight-line blocks
        (one successor each, at most 6) are followed to the first conditional branch or jump table. Returns
        (bound, chain): bound = first instruction of that branch block's immediate post-dominator, or None when
        there is no such branch or the guarded code runs to the function's end; chain = the instructions from the
        read's block to that branch (the walk is kept inside them when bound is None)."""
        m = self.m
        f = m.owner[start]
        if f is None:
            return None, set()
        blocks, bof, ipd = self.pdom(f)
        succ = self._blocks(f)[2]
        b = bof.get(start)
        chain, done = set(), set()
        for _ in range(6):
            if b is None or b == "X" or b in done:
                break
            done.add(b)
            chain.update(blocks[b])
            last = blocks[b][-1]
            x = m.ins[last]
            if (x.mn.startswith("j") and x.mn != "jmp") or x.jt:
                p = ipd.get(b)
                if p is None or p == "X":
                    return None, chain
                return blocks[p][0], chain
            if len(succ[b]) != 1:
                break
            b = succ[b][0]
        return None, chain

    # -- walking ---------------------------------------------------------------------------------------------------
    def callee_sites(self, f, depth):
        key = (f, depth)
        if key in self.callee_memo:
            return self.callee_memo[key]
        self.callee_memo[key] = []
        m = self.m
        out = []
        if f not in m.idx or f in self.wrapper_set:
            return out
        for k in m.fn_ins.get(f, []):
            x = m.ins[k]
            if k in self.site_by_k:
                out += self.site_by_k[k]
            elif x.mn == "call" and x.target is not None and depth > 0:
                out += self.callee_sites(x.target, depth - 1)
        self.callee_memo[key] = out
        return out

    def explore(self, start, want, maxsteps=3000):
        m = self.m
        x0 = m.ins[start]
        st = {}
        c0 = None
        if x0.ops and x0.ops[0].t == X.X86_OP_REG and x0.mn in ("mov", "movzx", "movsx", "movsxd"):
            w = x0.ops[1].w
            st[x0.ops[0].reg[0]] = want & ((1 << (8 * w)) - 1) if w < 4 else want
        elif x0.mn == "cmp" and x0.ops[1].t == X.X86_OP_IMM:
            c0 = (want, x0.ops[1].imm if x0.ops[1].imm < 1 << 31 else x0.ops[1].imm - (1 << 32))
        elif x0.mn == "test" and x0.ops[0].t == X.X86_OP_MEM and x0.ops[1].t == X.X86_OP_IMM:
            c0 = (want & x0.ops[1].imm, 0)
        else:
            return None
        bound, chain = self.guard_bound(start)
        # no guard found, or the guarded code runs to the function's end: only the straight-line chain is taken
        limit = chain if bound is None else None
        direct, helper = [], []
        work = [(start + 1, dict(st), c0)]
        seen = set()
        steps = 0
        while work and steps < maxsteps:
            i, st, cmpv = work.pop()
            while i < len(m.ins) and steps < maxsteps:
                steps += 1
                if bound is not None and i == bound:
                    break
                if limit is not None and i not in limit:
                    break
                if m.owner[i] != m.owner[start]:
                    break
                key = (i, tuple(sorted(st.items())), cmpv)
                if key in seen:
                    break
                seen.add(key)
                x = m.ins[i]
                if x.mn.startswith("ret") or x.mn in ("int3", "ud2"):
                    break
                if i in self.site_by_k:
                    direct += self.site_by_k[i]
                elif x.mn == "call" and x.target is not None and x.target not in self.wrapper_set:
                    ss = self.callee_sites(x.target, 1)
                    if ss and len({d["handler"] for d in ss}) <= 25:
                        helper += [(d, x.target) for d in ss]
                if x.mn == "call":
                    for r in ("rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11"):
                        st.pop(r, None)
                ops = x.ops
                mn = x.mn
                d0 = ops[0] if ops else None
                s1 = ops[1] if len(ops) > 1 else None

                def rk(op):
                    if op is None:
                        return None
                    if op.t == X.X86_OP_REG:
                        return op.reg[0]
                    if op.t == X.X86_OP_MEM and op.base in ("rsp", "rbp") and op.index is None:
                        return "%s%+d" % (op.base, op.disp)
                    return None
                kd, ks = rk(d0), rk(s1)
                if mn == "movsxd" and s1 is not None and s1.t == X.X86_OP_MEM and s1.index in st and s1.scale == 4:
                    st["__jt"] = st[s1.index]
                newcmp = "keep"
                if mn.startswith("set") and kd is not None and d0.t == X.X86_OP_REG:
                    t = self.cond(mn[3:], cmpv)
                    if t is None:
                        st.pop(kd, None)
                    else:
                        st[kd] = 1 if t else 0
                elif mn in ("mov", "movzx", "movsx", "movsxd") and kd is not None:
                    if ks is not None and ks in st:
                        v = st[ks]
                        if mn == "movzx":
                            v &= 0xFF if (s1.t == X.X86_OP_REG and s1.reg[1] == 1) or s1.w == 1 else 0xFFFF
                        st[kd] = v
                    elif s1 is not None and s1.t == X.X86_OP_IMM:
                        st[kd] = s1.imm
                    else:
                        st.pop(kd, None)
                elif mn == "lea" and kd is not None:
                    if s1.base in st and s1.index is None:
                        st[kd] = st[s1.base] + s1.disp
                    else:
                        st.pop(kd, None)
                elif mn in ("add", "sub", "and", "or", "xor") and kd in st and s1.t == X.X86_OP_IMM:
                    v, c = st[kd], s1.imm
                    v = {"add": v + c, "sub": v - c, "and": v & c, "or": v | c, "xor": v ^ c}[mn] & 0xFFFFFFFF
                    st[kd] = v - (1 << 32) if v & 0x80000000 else v
                    newcmp = (st[kd], 0)
                elif mn in ("and", "or", "xor", "add", "sub") and kd in st and ks in st:
                    v, c = st[kd], st[ks]
                    v = {"add": v + c, "sub": v - c, "and": v & c, "or": v | c, "xor": v ^ c}[mn] & 0xFFFFFFFF
                    st[kd] = v - (1 << 32) if v & 0x80000000 else v
                    newcmp = (st[kd], 0)
                elif mn == "and" and kd in st and st[kd] == 0:
                    newcmp = (0, 0)
                elif mn == "xor" and kd is not None and ks == kd:
                    st[kd] = 0
                    newcmp = (0, 0)
                elif mn in ("shr", "sar", "shl") and kd in st and s1.t == X.X86_OP_IMM:
                    st[kd] = st[kd] << s1.imm if mn == "shl" else st[kd] >> s1.imm
                    newcmp = (st[kd], 0)
                elif mn in ("inc", "dec") and kd in st:
                    st[kd] += 1 if mn == "inc" else -1
                    newcmp = (st[kd], 0)
                elif kd is not None and kd in st and mn not in ("cmp", "test", "push", "bt") and \
                        not mn.startswith("j"):
                    st.pop(kd, None)
                    newcmp = None
                if mn == "cmp" and s1 is not None:
                    a = st.get(kd) if kd is not None else None
                    if a is None and d0.t == X.X86_OP_MEM and i == start:
                        a = want
                    b = s1.imm if s1.t == X.X86_OP_IMM else st.get(ks)
                    if a is not None and b is not None:
                        w = d0.reg[1] if d0.t == X.X86_OP_REG else d0.w
                        if w == 1:
                            a &= 0xFF
                            b &= 0xFF
                        elif b >= 1 << 31:
                            b -= 1 << 32
                        cmpv = (a, b)
                    else:
                        cmpv = None
                elif mn == "test":
                    a = st.get(kd)
                    b = st.get(ks) if s1.t != X.X86_OP_IMM else s1.imm
                    cmpv = (a & b, 0) if a is not None and b is not None else None
                elif newcmp != "keep":
                    cmpv = newcmp
                elif mn in ("sub", "add", "and", "or", "xor", "dec", "inc", "neg", "shl", "shr", "sar", "imul") or \
                        mn.startswith(("bt", "vucomis", "ucomis", "vcomis")):
                    cmpv = None
                if mn.startswith("j") and x.target is not None:
                    tgt, cc = x.target, mn
                    if cc == "jmp":
                        if tgt in m.idx and tgt not in m.entries:
                            i = m.idx[tgt]
                            continue
                        break
                    t = self.cond(cc[1:], cmpv)
                    if t is None:
                        work.append((m.idx.get(tgt, len(m.ins)), dict(st), cmpv))
                        i += 1
                        continue
                    if t:
                        if tgt in m.idx:
                            i = m.idx[tgt]
                            continue
                        break
                    i += 1
                    continue
                if mn == "jmp" and x.jt:
                    v = st.get("__jt")
                    if v is not None and 0 <= v < len(x.jt):
                        i = m.idx[x.jt[v]]
                        continue
                    for t in set(x.jt):
                        work.append((m.idx[t], dict(st), None))
                    break
                if mn == "jmp":
                    break
                i += 1
        return direct, helper, steps >= maxsteps

    @staticmethod
    def cond(cc, cmpv):
        if cmpv is None:
            return None
        a, b = cmpv
        ua, ub = a & 0xFFFFFFFF, b & 0xFFFFFFFF
        return {"e": a == b, "z": a == b, "ne": a != b, "nz": a != b, "g": a > b, "ge": a >= b, "l": a < b,
                "le": a <= b, "a": ua > ub, "ae": ua >= ub, "b": ua < ub, "be": ua <= ub}.get(cc)

    def row_links(self, row):
        """[(kind, label, site descriptor, helper)]"""
        m = self.m
        var = row["var"]
        if var is None:
            return [], False
        if row["want"] is not None:
            values = [(row["want"], "")]
        elif row["kind"] == "toggle":
            values = [(1, "on"), (0, "off")]
        else:
            values = [(1, "value 1")]
        out = []
        capped = False
        for k in self.reads.get(var, []):
            x = m.ins[k]
            if x.mn not in ("mov", "movzx", "movsx", "movsxd", "cmp", "test"):
                continue
            if x.mn in ("mov", "movzx", "movsx", "movsxd") and not (
                    x.ops[0].t == X.X86_OP_REG and x.ops[1].t == X.X86_OP_MEM):
                continue
            for v, lab in values:
                r = self.explore(k, v)
                if r is None:
                    continue
                direct, helper, cap = r
                capped |= cap
                out += [("path", lab, d, None) for d in direct]
                out += [("helper", lab, d, h) for d, h in helper]
        return out, capped


def data_links(sites, var):
    hit = lambda z: isinstance(z, tuple) and len(z) == 3 and z[0] == "gvar" and var <= z[1] < var + 4
    return [d for d in sites if any(contains(v, hit) for v in d["slots"][:argc_val(d["argc"]) or 0])]


def run_rows(m, sites, doc, out_dir):
    rows = parse_partc(doc)
    pw = PathWalk(m, sites)
    stats = collections.Counter()
    lines = []
    for r in rows:
        partc = set(r["handlers"])
        links = collections.OrderedDict()
        if r["var"] is not None:
            for d in data_links(sites, r["var"]):
                links.setdefault((d["site"], d["via"], d["path"]), ["data", set(), d, None])
            got, capped = pw.row_links(r)
            for kind, lab, d, h in got:
                key = (d["site"], d["via"], d.get("path", ()))
                if key in links:
                    if lab:
                        links[key][1].add(lab)
                    if links[key][0] == "helper" and kind == "path":
                        links[key][0] = "path"
                    continue
                links[key] = [kind, {lab} if lab else set(), d, h]
            if capped:
                stats["capped"] += 1
        linked = set()
        for _, _, d, _ in links.values():
            hd = d["handler"]
            # a handler chosen between constants (cmov or paths) links each of them
            linked.update(v[1] for v in (hd[1] if hd[0] == "alt" else (hd,)) if is_c(v))
        cells = []
        for kind, labs, d, h in links.values():
            row = site_row(m, d)
            conf = "high" if kind in ("data", "path") else "medium"
            tag = kind + ("(" + "/".join(sorted(labs)) + ")" if labs else "")
            cells.append("%s %s %s%s: %s argc %s (%s)" % (
                conf, tag, row[0], " in helper 0x%x" % h if h else "", row[4], row[5], row[6]))
            stats[conf] += 1
        for h in r["handlers"]:
            if h not in linked:
                cells.append("low handler 0x%x: in Part C, no call site linked" % h)
                stats["low"] += 1
        stats["rows"] += 1
        stats["rows_var"] += 1 if r["var"] is not None else 0
        stats["rows_with_sites"] += 1 if links else 0
        stats["rows_with_high"] += 1 if any(v[0] in ("data", "path") for v in links.values()) else 0
        stats["partc_handlers"] += len(partc)
        stats["partc_handlers_linked"] += len(partc & linked)
        stats["extra_handlers"] += len(linked - partc)
        var = ("pending 0x%x == %d" % (r["var"], r["want"]) if r["want"] is not None else
               "var 0x%x" % r["var"]) if r["var"] is not None else "-"
        lines.append([r["path"], r["label"], r["kind"], var, " || ".join(cells) or "-"])
        r["high"] = [(kind, d) for kind, _, d, _ in links.values() if kind in ("data", "path")]
    with open(out_dir / "rows.tsv", "w", encoding="utf-8", newline="\n") as f:
        f.write("# generated by tools/leonida_calls.py; one line per Part C row. Links: 'high data' = an argument "
                "is computed from the row's variable; 'high path(on|off|value)' = native call on the value-guided "
                "path from a read of the variable; 'medium helper' = inside a function called on that path; "
                "'low' = Part C lists the handler but no call site was linked\n")
        f.write("\t".join(["menu_path", "label", "kind", "variable", "calls"]) + "\n")
        for l in lines:
            f.write("\t".join(l) + "\n")
    print("rows: %(rows)d (with a variable %(rows_var)d); with linked call sites %(rows_with_sites)d, with a high "
          "link %(rows_with_high)d; links high %(high)d, medium %(medium)d, low (handler only) %(low)d; walks "
          "stopped by the step cap %(capped)d" % stats)
    print("Part C handlers per row: %d, of which linked to a site %d; handlers linked that Part C does not list %d"
          % (stats["partc_handlers"], stats["partc_handlers_linked"], stats["extra_handlers"]))
    return rows, lines


PORTED = re.compile(r"\*\*PC \((8[0-9a-z]*)\): ported\*\* with (.*?)(?=\*\*PC |$)")
NAMED = re.compile(r"([A-Z][A-Z0-9_]+) `0x([0-9A-F]{16})`")


def argc_check(rows, db_path):
    """Validation (c): a row ported (Task 8x) with exactly one native, whose links reach exactly one handler with
    one known argc, PLAYER_PED_ID and GET_ENTITY_COORDS left out. The links used are the row's data links (an
    argument computed from the row's variable) if it has any, else its high path links. That argc is compared with
    the NativeDB vi.argc (argument cells; an entity handle is two cells, as on the PS5 side)."""
    raw = json.loads(Path(db_path).read_text(encoding="utf-8"))
    db = {int(k, 16): e for ns in raw.values() for k, e in ns.items()}
    out = collections.Counter()
    for r in rows:
        mp = PORTED.search(r["notes"])
        if not mp:
            continue
        out["ported"] += 1
        names = NAMED.findall(mp.group(2))
        high = r.get("high", [])
        use = [d for kind, d in high if kind == "data"] or [d for kind, d in high if kind == "path"]
        hs = {}
        for d in use:
            h = d["handler"][1] if is_c(d["handler"]) else None
            if h not in KNOWN:
                hs.setdefault(h, set()).add(argc_val(d["argc"]))
        why = None
        if len(names) != 1:
            why = "%d natives named" % len(names)
        elif len(hs) != 1:
            why = "%d Leonida handlers on its links" % len(hs)
        else:
            (h, argcs), = hs.items()
            if h is None:
                why = "handler not one constant"
            elif len(argcs) != 1 or None in argcs:
                why = "argc not one known value"
        if why:
            out["skip"] += 1
            print("  (c) skip  %s > %s: %s" % (r["path"], r["label"], why))
            continue
        name, hh = names[0]
        e = db.get(int(hh, 16))
        vi = (e or {}).get("vi") or {}
        if vi.get("argc") is None:
            out["skip"] += 1
            print("  (c) skip  %s > %s: no NativeDB argc for %s" % (r["path"], r["label"], name))
            continue
        a = argcs.pop()
        res = "agree" if a == vi["argc"] else "DISAGREE"
        out[res.lower()] += 1
        print("  (c) %-8s %s > %s: ps5:0x%x argc %d vs %s 0x%s vi.argc %d (%s)" % (
            res, r["path"], r["label"], h, a, name, hh, vi["argc"], vi.get("confidence")))
    print("(c) rows ported (8x) with a named native: %d; compared %d: agree %d, disagree %d; skipped %d" % (
        out["ported"], out["agree"] + out["disagree"], out["agree"], out["disagree"], out["skip"]))
    return out


def main(argv):
    sys.setrecursionlimit(20000)
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("calls")
    c.add_argument("elf")
    c.add_argument("--out", default=str(DEFAULT_OUT))
    r = sub.add_parser("rows")
    r.add_argument("elf")
    r.add_argument("--doc", default=str(DEFAULT_DOC))
    r.add_argument("--out", default=str(DEFAULT_OUT))
    r.add_argument("--nativedb", default=str(DEFAULT_DB), help="NativeDB JSON for validation (c); '' skips it")
    s = sub.add_parser("site")
    s.add_argument("elf")
    s.add_argument("addr", nargs="+")
    a = ap.parse_args(argv)
    sys.stdout.reconfigure(encoding="utf-8")
    if a.cmd == "calls":
        run_calls(a.elf, Path(a.out))
    elif a.cmd == "rows":
        m, sites = run_calls(a.elf, Path(a.out))
        rows, _ = run_rows(m, sites, a.doc, Path(a.out))
        if a.nativedb:
            argc_check(rows, a.nativedb)
    else:
        m = Menu(a.elf)
        sites = m.analyse()
        want = {int(x, 16) for x in a.addr}
        for d in sites:
            if d["site"] in want:
                print("\t".join(site_row(m, d)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
