"""VU1 instruction-pair decoding for the ahead-of-time translator.

A line-by-line port of VU1Interpreter::decodeUpperUsage / decodeLowerUsage / decodeInstructionPair
(ps2xRuntime/src/lib/vu/ps2_vu1_core.cpp, VU1 unit). The generated code carries a table of these facts and
the runtime compares it with the interpreter's own decode before using a translated program, so a
divergence between this port and the C++ disables the program instead of producing wrong results.
"""
from dataclasses import dataclass, field

FMAC_LATENCY = 4
ACC_FORWARD_LATENCY = 1

# Pipeline enum values: must match VU1Interpreter::Pipeline (checked at activation through the facts table).
P_NONE, P_FMAC, P_LSU, P_FDIV, P_EFU, P_IALU, P_BRANCH, P_XGKICK = range(8)


def lane(c):
    return 8 >> c


@dataclass
class Usage:
    vf_read: list = field(default_factory=list)  # [(reg, lanes)], at most 2
    vf_write: tuple = (0, 0)
    vi_read: int = 0
    vi_write: int = 0
    acc_read: int = 0
    acc_write: int = 0
    latency: int = 0
    vf_latency: int = 0
    vi_latency: int = 0
    pipeline: int = P_NONE
    wait_q: bool = False
    wait_p: bool = False
    reads_clip: bool = False
    writes_clip: bool = False
    delays_next_branch_read: bool = False
    reserved: bool = False

    def add_vf_read(self, reg, lanes):
        if lanes == 0:
            return
        for k, (r, l) in enumerate(self.vf_read):
            if r == reg:
                self.vf_read[k] = (r, l | lanes)
                return
        if len(self.vf_read) < 2:
            self.vf_read.append((reg, lanes))

    def add_vf_write(self, reg, lanes):
        if reg == 0 or lanes == 0:
            return
        r, l = self.vf_write
        if r == 0:
            self.vf_write = (reg, lanes)
        elif r == reg:
            self.vf_write = (r, l | lanes)

    def vf_read_lanes(self, reg):
        for r, l in self.vf_read:
            if r == reg:
                return l
        return 0

    def vf_write_latency(self):
        return self.vf_latency or self.latency

    def vi_write_latency(self):
        return self.vi_latency or self.latency


def DEST(w): return (w >> 21) & 0xF
def FT(w): return (w >> 16) & 0x1F
def FS(w): return (w >> 11) & 0x1F
def FD(w): return (w >> 6) & 0x1F
def VIT(w): return (w >> 16) & 0xF
def VIS(w): return (w >> 11) & 0xF
def VID(w): return (w >> 6) & 0xF


def upper_special(w):
    return (w & 3) | ((w >> 4) & 0x7C)


def decode_upper(w):
    u = Usage(pipeline=P_FMAC, latency=FMAC_LATENCY)
    op = w & 0x3F
    dest, fs, ft, fd = DEST(w), FS(w), FT(w), FD(w)
    if op <= 0x2F:
        u.add_vf_read(fs, dest)
        u.add_vf_write(fd, dest)
        if op <= 0x1B:
            u.add_vf_read(ft, lane(op & 3))
        elif op >= 0x28:
            u.add_vf_read(ft, 0xE if op == 0x2E else dest)
        if op in (0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x21, 0x23, 0x25, 0x27, 0x29, 0x2D, 0x2E):
            u.acc_read = dest
        return u
    if op >= 0x3C:
        s = upper_special(w)
        writes_acc = s <= 0x0F or 0x18 <= s <= 0x1C or s == 0x1E or 0x20 <= s <= 0x2A or 0x2C <= s <= 0x2E
        if writes_acc:
            u.add_vf_read(fs, dest)
            if s <= 0x1B:
                u.add_vf_read(ft, lane(s & 3))
            elif 0x28 <= s <= 0x2E:
                u.add_vf_read(ft, 0xE if s == 0x2E else dest)
            u.acc_write = dest
            if 0x08 <= s <= 0x0F or s in (0x21, 0x23, 0x25, 0x27, 0x29, 0x2D):
                u.acc_read = dest
        elif 0x10 <= s <= 0x17 or s == 0x1D:
            u.add_vf_read(fs, dest)
            u.add_vf_write(ft, dest)
        elif s == 0x1F:
            u.add_vf_read(fs, 0xE)
            u.add_vf_read(ft, 0x1)
            u.writes_clip = True
        elif s not in (0x2F, 0x30):
            u.reserved = True
        return u
    u.reserved = True
    return u


EFU_LATENCY = {0x70: 11, 0x71: 18, 0x72: 18, 0x79: 18, 0x73: 24, 0x74: 54, 0x75: 54, 0x7D: 54,
               0x76: 12, 0x78: 12, 0x7A: 12, 0x7C: 29, 0x7E: 44}


def decode_lower(w):
    u = Usage()
    if w == 0 or w == 0x8000033C:
        return u
    op_hi = (w >> 25) & 0x7F
    vfT, vfS, viT, viS, viD, dest = FT(w), FS(w), VIT(w), VIS(w), VID(w), DEST(w)

    def rd(r):
        if r:
            u.vi_read |= 1 << r

    def wr(r):
        if r:
            u.vi_write |= 1 << r

    def set_(pipe, lat=0):
        u.pipeline, u.latency = pipe, lat

    if op_hi == 0x00:
        set_(P_LSU, 4); rd(viS); u.add_vf_write(vfT, dest); return u
    if op_hi == 0x01:
        set_(P_LSU, 1); rd(viT); u.add_vf_read(vfS, dest); return u
    if op_hi == 0x04:
        set_(P_LSU, 4); rd(viS); wr(viT); return u
    if op_hi == 0x05:
        set_(P_LSU, 1); rd(viS); rd(viT); return u
    if op_hi in (0x08, 0x09):
        set_(P_IALU, 1); u.delays_next_branch_read = True; rd(viS); wr(viT); return u
    if op_hi in (0x10, 0x12, 0x13):
        set_(P_IALU, 1); u.reads_clip = True; wr(1); return u
    if op_hi == 0x11:
        set_(P_FMAC, FMAC_LATENCY); u.writes_clip = True; return u
    if op_hi in (0x14, 0x16, 0x17):
        set_(P_IALU, 1); wr(viT); return u
    if op_hi == 0x15:
        set_(P_FMAC, FMAC_LATENCY); return u
    if op_hi in (0x18, 0x1A, 0x1B):
        set_(P_IALU, 1); rd(viS); wr(viT); return u
    if op_hi == 0x1C:
        set_(P_IALU, 1); u.reads_clip = True; wr(viT); return u
    if op_hi == 0x20:
        set_(P_BRANCH); return u
    if op_hi == 0x21:
        set_(P_BRANCH, 1); wr(viT); return u
    if op_hi == 0x24:
        set_(P_BRANCH); rd(viS); return u
    if op_hi == 0x25:
        set_(P_BRANCH, 1); rd(viS); wr(viT); return u
    if op_hi in (0x28, 0x29):
        set_(P_BRANCH); rd(viS); rd(viT); return u
    if op_hi in (0x2C, 0x2D, 0x2E, 0x2F):
        set_(P_BRANCH); rd(viS); return u
    if op_hi != 0x40:
        u.reserved = True
        return u

    direct = w & 0x3F
    if direct in (0x30, 0x31, 0x34, 0x35):
        set_(P_IALU, 1); u.delays_next_branch_read = True; rd(viS); rd(viT); wr(viD); return u
    if direct == 0x32:
        set_(P_IALU, 1); u.delays_next_branch_read = True; rd(viS); wr(viT); return u
    if direct < 0x3C:
        u.reserved = True
        return u
    s = upper_special(w)
    if s in (0x30, 0x31):
        set_(P_FMAC, 4); u.add_vf_read(vfS, 0xF if s == 0x31 else dest); u.add_vf_write(vfT, dest)
    elif s in (0x34, 0x36):
        set_(P_LSU, 4); u.vi_latency = 1; u.delays_next_branch_read = True; rd(viS); wr(viS); u.add_vf_write(vfT, dest)
    elif s in (0x35, 0x37):
        set_(P_LSU, 1); u.delays_next_branch_read = True; rd(viT); wr(viT); u.add_vf_read(vfS, dest)
    elif s == 0x38:
        set_(P_FDIV, 7); u.add_vf_read(vfS, lane((w >> 21) & 3)); u.add_vf_read(vfT, lane((w >> 23) & 3))
    elif s == 0x39:
        set_(P_FDIV, 7); u.add_vf_read(vfT, lane((w >> 23) & 3))
    elif s == 0x3A:
        set_(P_FDIV, 13); u.add_vf_read(vfS, lane((w >> 21) & 3)); u.add_vf_read(vfT, lane((w >> 23) & 3))
    elif s == 0x3B:
        set_(P_FDIV); u.wait_q = True
    elif s == 0x3C:
        set_(P_IALU, 1); u.delays_next_branch_read = True; u.add_vf_read(vfS, lane((w >> 21) & 3)); wr(viT)
    elif s == 0x3D:
        set_(P_FMAC, 4); rd(viS); u.add_vf_write(vfT, dest)
    elif s == 0x3E:
        set_(P_LSU, 4); rd(viS); wr(viT)
    elif s == 0x3F:
        set_(P_LSU, 1); rd(viS); rd(viT)
    elif s in (0x40, 0x41):
        set_(P_FMAC, 4); u.add_vf_write(vfT, dest)
    elif s in (0x42, 0x43):
        set_(P_IALU, 1); u.add_vf_read(vfS, lane((w >> 21) & 3))
    elif s == 0x64:
        set_(P_FMAC, 4); u.add_vf_write(vfT, dest)
    elif s in (0x68, 0x69):
        set_(P_IALU, 1); wr(viT)
    elif s == 0x6C:
        set_(P_XGKICK, 2); rd(viS)
    elif s in EFU_LATENCY:
        set_(P_EFU, EFU_LATENCY[s])
        if 0x70 <= s <= 0x73:
            u.add_vf_read(vfS, 0xE)
        elif s == 0x74:
            u.add_vf_read(vfS, 0xC)
        elif s == 0x75:
            u.add_vf_read(vfS, 0xA)
        elif s == 0x76:
            u.add_vf_read(vfS, 0xF)
        else:
            u.add_vf_read(vfS, lane((w >> 21) & 3))
    elif s == 0x7B:
        set_(P_EFU); u.wait_p = True
    else:
        u.reserved = True
    return u


@dataclass
class Pair:
    pc: int
    lower: int
    upper: int
    lu: Usage
    uu: Usage
    i_bit: bool
    e_bit: bool
    m_bit: bool
    d_bit: bool
    t_bit: bool
    shadow: int = 0
    suppressed: int = 0


def decode_pair(pc, lower, upper):
    p = Pair(pc, lower, upper, Usage(), decode_upper(upper),
             bool(upper & 0x80000000), bool(upper & 0x40000000), bool(upper & 0x20000000),
             bool(upper & 0x10000000), bool(upper & 0x08000000))
    if not p.i_bit:
        p.lu = decode_lower(lower)
    uw = p.uu.vf_write[0]
    if uw and (p.lu.vf_read_lanes(uw) or p.lu.vf_write[0] == uw):
        p.shadow = uw
        if p.lu.vf_write[0] == uw:
            p.suppressed = uw
    return p


def lower_name(w):
    """Short mnemonic for statistics and comments."""
    if w == 0 or w == 0x8000033C:
        return "NOP"
    op_hi = (w >> 25) & 0x7F
    names = {0x00: "LQ", 0x01: "SQ", 0x04: "ILW", 0x05: "ISW", 0x08: "IADDIU", 0x09: "ISUBIU", 0x10: "FCEQ",
             0x11: "FCSET", 0x12: "FCAND", 0x13: "FCOR", 0x14: "FSEQ", 0x15: "FSSET", 0x16: "FSAND", 0x17: "FSOR",
             0x18: "FMEQ", 0x1A: "FMAND", 0x1B: "FMOR", 0x1C: "FCGET", 0x20: "B", 0x21: "BAL", 0x24: "JR",
             0x25: "JALR", 0x28: "IBEQ", 0x29: "IBNE", 0x2C: "IBLTZ", 0x2D: "IBGTZ", 0x2E: "IBLEZ", 0x2F: "IBGEZ"}
    if op_hi in names:
        return names[op_hi]
    if op_hi != 0x40:
        return f"?{op_hi:02x}"
    direct = w & 0x3F
    d = {0x30: "IADD", 0x31: "ISUB", 0x32: "IADDI", 0x34: "IAND", 0x35: "IOR"}
    if direct in d:
        return d[direct]
    s = upper_special(w)
    sp = {0x30: "MOVE", 0x31: "MR32", 0x34: "LQI", 0x35: "SQI", 0x36: "LQD", 0x37: "SQD", 0x38: "DIV",
          0x39: "SQRT", 0x3A: "RSQRT", 0x3B: "WAITQ", 0x3C: "MTIR", 0x3D: "MFIR", 0x3E: "ILWR", 0x3F: "ISWR",
          0x40: "RNEXT", 0x41: "RGET", 0x42: "RINIT", 0x43: "RXOR", 0x64: "MFP", 0x68: "XTOP", 0x69: "XITOP",
          0x6C: "XGKICK", 0x7B: "WAITP"}
    return sp.get(s, f"EFU{s:02x}" if s in EFU_LATENCY else f"?40.{s:02x}")
