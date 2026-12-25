"""Stage 3 of the VU1 ahead-of-time translator: whole blocks of straight-line C++ per program.

Included by vu1_aot.py. The emitted code runs inside VU1Interpreter::run() (see the "Stage 3" helpers in
ps2_vu1_core.cpp) and must give exactly the interpreter's results; PS2X_VU1_DIFF=arch checks every run.

Per block (a run of pairs entered only at its first pair):
  * stall checks only where the generator cannot prove the inputs ready: every pair issues at least one
    cycle after the previous one, so a value written d pairs earlier in the block with latency L <= d is
    ready, and values from before the block (latency <= 4) are ready from the block's fourth pair on.
    FDIV/EFU/XGKICK conditions are always checked (they depend on long latencies).
  * the upper FMAC instruction as 4-lane SSE (vu1s3::fmac decides whether the fast rules cover every
    destination lane; otherwise the interpreter's scalar code runs for that instruction);
  * lower instructions specialised; rare ones call VU1Interpreter::execLower;
  * branches resolved to direct jumps (JR through a switch over block starts).
Unsupported pairs (reserved, D/T bits, a branch in a delay slot, an E-bit in a delay slot) end the block:
the interpreter runs them.
"""
import struct
import os as _os
CENSUS = _os.environ.get("VU1_S3_CENSUS") == "1"
# Upper-bound experiments (round 32, TEST ONLY, results inexact): VU1_S3_EXP=noguard,nostall applied to the program
# named in VU1_S3_EXP_PROG. noguard: FMAC flags from the sign only, no "ordinary value" guard (never takes the exact
# path); nostall: no per-pair stall check for register dependencies (DIV/EFU/XGKICK waits kept).
EXP = set(x for x in _os.environ.get("VU1_S3_EXP", "").split(",") if x)
EXP_PROG = _os.environ.get("VU1_S3_EXP_PROG", "")
# Write horizon in stage-3 code (2026-12-25, generator option, default off): VU1_S3_HORIZON=1 emits, for each pair
# that writes a register, the cycle the interpreter's queued write would land (s2NoteLanding), so a program that
# ends with such a write in flight ends on the interpreter's cycle. Stage 2 always does this (vu1_aot_shared.h).
# Off by default: chat's tests found no stage-3 case where it changes anything (99,300 offline runs and 7.3 million
# translated pairs with sliced resumes, 0 mismatches either way), and it adds a compare per writing pair.
HORIZON = _os.environ.get("VU1_S3_HORIZON") == "1"

from vu1_decode import (decode_pair, lower_name, upper_special, lane, FT, FS, FD, VIT, VIS, VID, DEST,
                        P_BRANCH, P_FDIV, P_EFU, P_XGKICK, P_LSU, FMAC_LATENCY)

PC_MASK = 0x3FFF


def imm11(w):
    v = w & 0x7FF
    return v - 0x800 if v & 0x400 else v


def comps(dest):
    """VU dest bits (x = 8) -> component bit mask (x = bit 0)."""
    return sum(1 << c for c in range(4) if dest & lane(c))


def norm_const(bits):
    e = (bits >> 23) & 0xFF
    if e == 0:
        return bits & 0x80000000
    if e == 0xFF:
        return (bits & 0x80000000) | 0x7F7FFFFF
    return bits


def is_branch(p):
    return not p.i_bit and p.lu.pipeline == P_BRANCH


def branch_info(p):
    """(kind, static target or None). kind: 'b' always, 'c' conditional, 'j' register."""
    w = p.lower
    op = (w >> 25) & 0x7F
    tgt = (p.pc + 8 + imm11(w) * 8) & PC_MASK
    if op in (0x20, 0x21):
        return "b", tgt
    if op in (0x24, 0x25):
        return "j", None
    return "c", tgt


# ---------------------------------------------------------------------------------------------- upper
# Fast copies (see _program_s3): program name -> leader pcs, from config/vu1_s3_fast.txt ("name 0xpc" per line).
def _load_fast_blocks():
    import os
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "config", "vu1_s3_fast.txt")
    res = {}
    if os.path.exists(path):
        for line in open(path):
            line = line.split("#")[0].split()
            if len(line) >= 2:
                res.setdefault(line[0], set()).add(int(line[1], 16))
                BLOCK_IDS.setdefault((line[0], int(line[1], 16)), len(BLOCK_IDS))
                if len(line) >= 3:
                    BLOCK_MODE[(line[0], int(line[1], 16))] = line[2]
    return res


# Block timing (PS2X_VU1_BLOCK_STATS=1): listed blocks get ids in list order; programs with a listed block mark
# every block start, so the time from a listed block's start to the next block start is charged to it.
BLOCK_IDS = {}
BLOCK_MODE = {}   # optional third column: "regs" = the fast copy keeps VF/ACC in locals (_regs_block below)
FAST_BLOCKS = _load_fast_blocks()


def _regs_block(code):
    """Block prototype (2026-12-17): rewrite a fast copy so VF registers and ACC live in local __m128 values for the
    whole block. Loaded from vu.m_state at entry; written back (only the ones the block writes) before every goto
    out of the copy and before an interpreter call (execUpper/execLower), reloaded after such a call. Every other
    access form is rewritten below; anything left over is an error, so the generator never emits a half-done copy."""
    import re
    text = "\n".join(code)
    regs = sorted({int(x) for x in re.findall(r"vu\.m_state\.vf\[(\d+)\]", text)})
    has_acc = "vu.m_state.acc" in text
    written = set()
    out = []
    VF = r"vu\.m_state\.vf\[(\d+)\]"

    def spill():
        w = [f"_mm_storeu_ps(vu.m_state.vf[{r}], bf{r});" for r in sorted(written) if r != -1]
        if -1 in written:
            w.append("_mm_storeu_ps(vu.m_state.acc, bacc);")
        return " ".join(w)

    def reload():
        w = [f"bf{r} = _mm_loadu_ps(vu.m_state.vf[{r}]);" for r in regs]
        if has_acc:
            w.append("bacc = _mm_loadu_ps(vu.m_state.acc);")
        return " ".join(w)

    for i, line in enumerate(code):
        if i == 0:
            out.append(line)  # the LF_ label
            decl = [f"bf{r} = _mm_loadu_ps(vu.m_state.vf[{r}]);" for r in regs]
            if has_acc:
                decl.append("bacc = _mm_loadu_ps(vu.m_state.acc);")
            out.append("        " + " ".join(decl))
            continue
        l = line
        # writes
        m = re.search(r"_mm_storeu_ps\(" + VF + r", (.*)\);\s*$", l)
        if m:
            written.add(int(m.group(1)))
            l = l[:m.start()] + f"bf{m.group(1)} = {m.group(2)};"
        m = re.search(r"_mm_storeu_ps\(vu\.m_state\.acc, (.*)\);\s*$", l)
        if m:
            written.add(-1)
            l = l[:m.start()] + f"bacc = {m.group(1)};"
        def lane_set(mm):
            written.add(int(mm.group(1)))
            return f"bf{mm.group(1)} = vu1s3::setLane<{mm.group(2)}>(bf{mm.group(1)}, {mm.group(3)});"
        l = re.sub(VF + r"\[(\d)\] = ([^;]+);", lane_set, l)
        l = re.sub(r"vu1s3::ftoiV<(\d+)>\(" + VF + r"\)", r"vu1s3::ftoiVV<\1>(bf\2)", l)
        def smask(mm):
            written.add(int(mm.group(2)))
            return f"bf{mm.group(2)} = vu1s3::blendMaskV<{mm.group(1)}>(bf{mm.group(2)}, {mm.group(3)}); }}"
        l = re.sub(r"vu1s3::storeMask<(\d+)>\(" + VF + r", (.*?)\); \}", smask, l)
        l = re.sub(r"vu1s3::clipFlags\(" + VF + ", " + VF + r"\)", r"vu1s3::clipFlagsV(bf\1, bf\2)", l)
        l = re.sub(r"std::memcpy\((\w+), " + VF + r", 16\);", r"_mm_storeu_ps(\1, bf\2);", l)
        l = re.sub(r"std::memcpy\(([^;]+?), &" + VF + r"\[(\d)\], 4\);",
                   r"{ const float ln_ = vu1s3::getLane<\3>(bf\2); std::memcpy(\1, &ln_, 4); }", l)
        # reads
        l = re.sub(r"_mm_loadu_ps\(" + VF + r"\)", r"bf\1", l)
        l = l.replace("_mm_loadu_ps(vu.m_state.acc)", "bacc")
        # interpreter calls see vu.m_state
        l = re.sub(r"(vu\.exec(?:Upper|Lower)\([^)]*\);)", lambda mm: "{ " + spill() + " " + mm.group(1) + " " + reload() + " }", l)
        if "s3Div(" in l or "aotPair" in l:
            raise ValueError("regs block: interpreter-state call not handled: " + l.strip())
        # gotos out of the copy
        l = re.sub(r"(goto (?:L_|LX_|s3_exit)\w*;)", lambda mm: "{ " + spill() + " " + mm.group(1) + " }", l)
        if re.search(r"vu\.m_state\.(vf|acc)", l.replace("_mm_storeu_ps(vu.m_state.vf[", "").replace("_mm_loadu_ps(vu.m_state.vf[", "").replace("_mm_storeu_ps(vu.m_state.acc", "").replace("_mm_loadu_ps(vu.m_state.acc", "")):
            raise ValueError("regs block: access form not handled: " + line.strip())
        if re.search(r"\breturn\b", l):
            raise ValueError("regs block: return inside the copy: " + line.strip())
        out.append(l)
    return out, regs, has_acc

NORM_SKIP = True  # plan step d2 (2026-12-16); runtime off switch PS2X_VU1_S3_NORMSKIP=0


def upper_simd(w, known=None):
    """(kind, prodsum, lines computing r/p/left/right as __m128) for the 4-lane path, or None.
    known(reg, comps) -> True when those components of reg ('acc' for ACC) are known to hold values norm()
    leaves unchanged (plan step d2): the load then skips norm()."""
    op = w & 0x3F
    special = op >= 0x3C
    code = upper_special(w) if special else op
    fs, ft = FS(w), FT(w)
    dc = [c for c in range(4) if DEST(w) & lane(c)]
    allc = [0, 1, 2, 3]
    vec_t = code in (0x28, 0x2C, 0x2A, 0x29, 0x2D, 0x2E)
    shuf = code == 0x2E

    def ld(src, reg, need):
        if known is not None and known(reg, need):
            return f"vu1s3::known(_mm_loadu_ps({src}), {sum(1 << c for c in need)})"
        return f"vu1s3::norm(_mm_loadu_ps({src}))"
    S = ld(f"vu.m_state.vf[{fs}]", fs, allc if shuf else dc)
    T = ld(f"vu.m_state.vf[{ft}]", ft, (allc if shuf else dc) if vec_t else [code & 3])
    A = ld("vu.m_state.acc", "acc", dc)
    L = ["const __m128 s = " + S + ";"]

    def bc():
        c = code & 3
        return [f"const __m128 t0 = {T};", f"const __m128 t = _mm_shuffle_ps(t0, t0, _MM_SHUFFLE({c}, {c}, {c}, {c}));"]

    if code <= 0x03:
        return 1, False, L + bc() + ["const __m128 r = _mm_add_ps(s, t);", "const __m128 p = r, left = s, right = t;"]
    if code <= 0x07:
        return 1, False, L + bc() + ["const __m128 r = _mm_sub_ps(s, t);", "const __m128 p = r, left = s, right = t;"]
    if code <= 0x0F:
        f = "_mm_add_ps" if code <= 0x0B else "_mm_sub_ps"
        return 3, True, L + bc() + [f"const __m128 acc = {A};", "const __m128 p = _mm_mul_ps(s, t);",
                                    f"const __m128 r = {f}(acc, p);", "const __m128 left = s, right = t;"]
    if 0x18 <= code <= 0x1B:
        return 2, False, L + bc() + ["const __m128 r = _mm_mul_ps(s, t);", "const __m128 p = r, left = s, right = t;"]
    if code in (0x1C, 0x1E):
        src = "vu.m_state.q" if code == 0x1C else "vu.m_state.i"
        return 2, False, L + [f"const __m128 t = vu1s3::norm1({src});", "const __m128 r = _mm_mul_ps(s, t);",
                              "const __m128 p = r, left = s, right = t;"]
    if code in (0x28, 0x2C):
        f = "_mm_add_ps" if code == 0x28 else "_mm_sub_ps"
        return 1, False, L + [f"const __m128 t = {T};", f"const __m128 r = {f}(s, t);", "const __m128 p = r, left = s, right = t;"]
    if code == 0x2A:
        return 2, False, L + [f"const __m128 t = {T};", "const __m128 r = _mm_mul_ps(s, t);", "const __m128 p = r, left = s, right = t;"]
    if code in (0x29, 0x2D):
        f = "_mm_add_ps" if code == 0x29 else "_mm_sub_ps"
        return 3, True, L + [f"const __m128 t = {T};", f"const __m128 acc = {A};", "const __m128 p = _mm_mul_ps(s, t);",
                             f"const __m128 r = {f}(acc, p);", "const __m128 left = s, right = t;"]
    if code == 0x2E:
        if DEST(w) & 1:
            return None  # the scalar rules treat the w lane separately
        sh = ["const __m128 left = _mm_shuffle_ps(s, s, _MM_SHUFFLE(3, 0, 2, 1));",
              f"const __m128 t = {T};", "const __m128 right = _mm_shuffle_ps(t, t, _MM_SHUFFLE(3, 1, 0, 2));"]
        if special:  # OPMULA
            return 2, False, L + sh + ["const __m128 r = _mm_mul_ps(left, right);", "const __m128 p = r;"]
        return 3, True, L + sh + [f"const __m128 acc = {A};", "const __m128 p = _mm_mul_ps(left, right);",
                                  "const __m128 r = _mm_sub_ps(acc, p);"]
    return None


def upper_native(w):
    """Native code for upper instructions without FMAC flags (MAX/MINI, ITOF, FTOI, ABS, CLIP), or None.
    The helpers in vu1s3 (ps2_vu1_core.cpp) compute exactly what execUpper does; PS2X_VU1_S3_NATIVE_UPPER=0
    falls back to execUpper at run time."""
    op = w & 0x3F
    special = op >= 0x3C
    code = upper_special(w) if special else op
    fs, ft, fd = FS(w), FT(w), FD(w)
    m = comps(DEST(w))
    S, T = f"vu.m_state.vf[{fs}]", f"vu.m_state.vf[{ft}]"
    expr = None
    if not special:
        dst = fd
        if 0x10 <= code <= 0x17:
            expr = f"vu1s3::maxMinV<{'true' if code <= 0x13 else 'false'}, {code & 3}>({S}, {T}, vu.m_state.i)"
        elif code in (0x1D, 0x1F):
            expr = f"vu1s3::maxMinV<{'true' if code == 0x1D else 'false'}, 4>({S}, {T}, vu.m_state.i)"
        elif code in (0x2B, 0x2F):
            expr = f"vu1s3::maxMinV<{'true' if code == 0x2B else 'false'}, 5>({S}, {T}, vu.m_state.i)"
    else:
        dst = ft
        k = (0, 4, 12, 15)[code & 3]
        if 0x10 <= code <= 0x13:
            expr = f"vu1s3::itofV<{k}>({S})"
        elif 0x14 <= code <= 0x17:
            expr = f"vu1s3::ftoiV<{k}>({S})"
        elif code == 0x1D:
            expr = f"vu1s3::absV({S})"
        elif code == 0x1F:
            nat = f"vu.queueClip(vu1s3::clipFlags({S}, {T}));"
    if expr is not None:
        nat = f"vu1s3::storeMask<{m}>(vu.m_state.vf[{dst}], {expr});"
    elif not (special and code == 0x1F):
        return None
    return (f"vu.m_currentUpperInstruction = 0x{w:08x}u; "
            f"if (__builtin_expect(vu1s3::g_nativeUpper, 1)) {{ {nat} }} else {{ vu.execUpper(0x{w:08x}u); }}")


def upper_is_nop(w):
    return (w & 0x3F) >= 0x3C and upper_special(w) in (0x2F, 0x30)


# ---------------------------------------------------------------------------------------------- lower
def vf_assign(reg, dest, src, suppressed):
    """Assign src[c] (expression with {c}) to vf[reg] dest lanes; vf0 and suppressed writes dropped."""
    if reg == 0 or reg == suppressed:
        return []
    return [f"vu.m_state.vf[{reg}][{c}] = {src.format(c=c)};" for c in range(4) if dest & lane(c)]


def store_code(addr_expr, words_expr, dest):
    out = [f"const uint32_t addr = ({addr_expr}) & (a.dataSize - 1u);",
           "if (addr + 16u <= a.dataSize)", "{",
           "    s3Xg(vu, cyc);"]
    out += [f"    std::memcpy(a.vuData + addr + {4 * c}u, &{words_expr.format(c=c)}, 4);" for c in range(4) if dest & lane(c)]
    out.append("}")
    return out


def lower_code(p, branch_vi):
    """C++ lines for the lower instruction, or None to use the generic call. branch_vi(reg) -> expression."""
    w = p.lower
    if p.i_bit or w in (0, 0x8000033C):
        return []
    op = (w >> 25) & 0x7F
    vfT, vfS, viT, viS, viD, dest = FT(w), FS(w), VIT(w), VIS(w), VID(w), DEST(w)
    sup = p.suppressed
    i11 = imm11(w)
    if op == 0x00:  # LQ
        return [f"const uint32_t addr = (static_cast<uint32_t>(vu.m_state.vi[{viS}] + ({i11})) * 16u) & (a.dataSize - 1u);",
                "if (addr + 16u <= a.dataSize)", "{", "    float tmp[4];", "    std::memcpy(tmp, a.vuData + addr, 16);"] + \
               ["    " + x for x in vf_assign(vfT, dest, "tmp[{c}]", sup)] + ["}"]
    if op == 0x01:  # SQ
        return store_code(f"static_cast<uint32_t>(vu.m_state.vi[{viT}] + ({i11})) * 16u", "vu.m_state.vf[%d][{c}]" % vfS, dest)
    if op in (0x04,):  # ILW
        c = next(c for c in range(4) if dest & lane(c)) if dest else 3
        if viT == 0:
            return []
        return [f"const uint32_t addr = (static_cast<uint32_t>(vu.m_state.vi[{viS}] + ({i11})) * 16u) & (a.dataSize - 1u);",
                "if (addr + 16u <= a.dataSize)", "{", "    uint32_t v;", f"    std::memcpy(&v, a.vuData + addr + {c * 4}u, 4);",
                f"    vu.m_state.vi[{viT}] = static_cast<int16_t>(v & 0xFFFFu);", "}"]
    if op == 0x05:  # ISW
        return ["const uint32_t val = static_cast<uint32_t>(static_cast<uint16_t>(vu.m_state.vi[%d] & 0xFFFF));" % viT] + \
            store_code(f"static_cast<uint32_t>(vu.m_state.vi[{viS}] + ({i11})) * 16u", "val", dest)
    if op in (0x08, 0x09):  # IADDIU / ISUBIU
        imm = (w & 0x7FF) | ((w >> 10) & 0x7800)
        if viT == 0:
            return []
        sign = "+" if op == 0x08 else "-"
        return [f"vu.m_state.vi[{viT}] = static_cast<int16_t>(vu.m_state.vi[{viS}] {sign} {imm});"]
    if op in (0x10, 0x12, 0x13):  # FCEQ / FCAND / FCOR
        imm = w & 0xFFFFFF
        expr = {0x10: f"(vu.m_state.clip & 0xFFFFFFu) == {imm}u", 0x12: f"(vu.m_state.clip & {imm}u) != 0u",
                0x13: f"(vu.m_state.clip | {imm}u) == 0xFFFFFFu"}[op]
        return ["s2FlagSync(vu, cyc);", f"vu.m_state.vi[1] = ({expr}) ? 1 : 0;"]
    if op in (0x18, 0x1A, 0x1B):  # FMEQ / FMAND / FMOR
        if viT == 0:
            return []
        expr = {0x18: f"((vu.m_state.mac & 0xFFFFu) == static_cast<uint32_t>(static_cast<uint16_t>(vu.m_state.vi[{viS}]))) ? 1 : 0",
                0x1A: f"static_cast<int32_t>(vu.m_state.mac & static_cast<uint32_t>(static_cast<uint16_t>(vu.m_state.vi[{viS}])))",
                0x1B: f"static_cast<int32_t>(vu.m_state.mac | static_cast<uint32_t>(static_cast<uint16_t>(vu.m_state.vi[{viS}])))"}[op]
        return ["s2FlagSync(vu, cyc);", f"vu.m_state.vi[{viT}] = static_cast<int16_t>({expr});"]
    if op in (0x14, 0x16, 0x17):  # FSEQ / FSAND / FSOR
        if viT == 0:
            return []
        imm12 = (((w >> 21) & 1) << 11) | (w & 0x7FF)
        expr = {0x14: f"((vu.m_state.status & 0xFFFu) == {imm12}u) ? 1 : 0",
                0x16: f"static_cast<int32_t>((vu.m_state.status & 0xFFFu) & {imm12}u)",
                0x17: f"static_cast<int32_t>((vu.m_state.status & 0xFFFu) | {imm12}u)"}[op]
        return ["s2FlagSync(vu, cyc);", f"vu.m_state.vi[{viT}] = static_cast<int16_t>({expr});"]
    if op == 0x1C:  # FCGET
        if viT == 0:
            return []
        return ["s2FlagSync(vu, cyc);", f"vu.m_state.vi[{viT}] = static_cast<int16_t>(vu.m_state.clip & 0x0FFFu);"]
    if op in (0x20, 0x21, 0x24, 0x25, 0x28, 0x29, 0x2C, 0x2D, 0x2E, 0x2F):
        out = []
        kind, tgt = branch_info(p)
        if op in (0x24, 0x25):
            out.append(f"jt = (static_cast<uint32_t>(static_cast<uint16_t>({branch_vi(viS)})) * 8u) & {PC_MASK}u;")
        if op in (0x21, 0x25) and viT:
            out.append(f"vu.m_state.vi[{viT}] = {(p.pc + 16) // 8};")
        if op in (0x20, 0x21, 0x24, 0x25):
            out.append("tk = true;")
        else:
            a_ = f"static_cast<int16_t>({branch_vi(viS)})"
            cond = {0x28: f"{a_} == static_cast<int16_t>({branch_vi(viT)})",
                    0x29: f"{a_} != static_cast<int16_t>({branch_vi(viT)})",
                    0x2C: f"{a_} < 0", 0x2D: f"{a_} > 0", 0x2E: f"{a_} <= 0", 0x2F: f"{a_} >= 0"}[op]
            out.append(f"tk = {cond};")
        return out
    if op != 0x40:
        return None
    direct = w & 0x3F
    if direct in (0x30, 0x31, 0x34, 0x35):
        if viD == 0:
            return []
        f = {0x30: f"static_cast<int16_t>(vu.m_state.vi[{viS}] + vu.m_state.vi[{viT}])",
             0x31: f"static_cast<int16_t>(vu.m_state.vi[{viS}] - vu.m_state.vi[{viT}])",
             0x34: f"static_cast<int16_t>(vu.m_state.vi[{viS}] & vu.m_state.vi[{viT}])",
             0x35: f"static_cast<int16_t>(vu.m_state.vi[{viS}] | vu.m_state.vi[{viT}])"}[direct]
        return [f"vu.m_state.vi[{viD}] = {f};"]
    if direct == 0x32:  # IADDI
        imm5 = (w >> 6) & 0x1F
        imm5 = imm5 - 32 if imm5 & 0x10 else imm5
        if viT == 0:
            return []
        return [f"vu.m_state.vi[{viT}] = static_cast<int16_t>(vu.m_state.vi[{viS}] + ({imm5}));"]
    if direct < 0x3C:
        return None
    s = upper_special(w)
    if s == 0x30:  # MOVE
        return ["float tmp[4];", f"std::memcpy(tmp, vu.m_state.vf[{vfS}], 16);"] + vf_assign(vfT, dest, "tmp[{c}]", sup)
    if s == 0x31:  # MR32
        return ["float tmp[4];", f"std::memcpy(tmp, vu.m_state.vf[{vfS}], 16);"] + vf_assign(vfT, dest, "tmp[({c} + 1) & 3]", sup)
    if s in (0x34, 0x36):  # LQI / LQD
        out = []
        if s == 0x36 and viS:
            out.append(f"vu.m_state.vi[{viS}] = static_cast<int16_t>(vu.m_state.vi[{viS}] - 1);")
        out += [f"const uint32_t addr = (static_cast<uint32_t>(static_cast<uint16_t>(vu.m_state.vi[{viS}])) * 16u) & (a.dataSize - 1u);",
                "if (addr + 16u <= a.dataSize)", "{", "    float tmp[4];", "    std::memcpy(tmp, a.vuData + addr, 16);"] + \
            ["    " + x for x in vf_assign(vfT, dest, "tmp[{c}]", sup)] + ["}"]
        if s == 0x34 and viS:
            out.append(f"vu.m_state.vi[{viS}] = static_cast<int16_t>(vu.m_state.vi[{viS}] + 1);")
        return out
    if s in (0x35, 0x37):  # SQI / SQD
        out = []
        if s == 0x37 and viT:
            out.append(f"vu.m_state.vi[{viT}] = static_cast<int16_t>(vu.m_state.vi[{viT}] - 1);")
        out += ["{"] + ["    " + x for x in store_code(
            f"static_cast<uint32_t>(static_cast<uint16_t>(vu.m_state.vi[{viT}])) * 16u", "vu.m_state.vf[%d][{c}]" % vfS, dest)] + ["}"]
        if s == 0x35 and viT:
            out.append(f"vu.m_state.vi[{viT}] = static_cast<int16_t>(vu.m_state.vi[{viT}] + 1);")
        return out
    if s in (0x3B, 0x7B):  # WAITQ / WAITP: only the stall
        return []
    if s == 0x3C:  # MTIR
        if viT == 0:
            return []
        comp = (w >> 21) & 3
        return ["uint32_t fval;", f"std::memcpy(&fval, &vu.m_state.vf[{vfS}][{comp}], 4);",
                f"vu.m_state.vi[{viT}] = static_cast<int16_t>(fval & 0xFFFFu);"]
    if s == 0x3D:  # MFIR
        return [f"const int32_t val = static_cast<int16_t>(vu.m_state.vi[{viS}] & 0xFFFF);", "float fv;",
                "std::memcpy(&fv, &val, 4);"] + vf_assign(vfT, dest, "fv", sup)
    if s in (0x3E, 0x3F):  # ILWR / ISWR
        addr = f"static_cast<uint32_t>(static_cast<uint16_t>(vu.m_state.vi[{viS}])) * 16u"
        if s == 0x3E:
            if viT == 0:
                return []
            c = next(c for c in range(4) if dest & lane(c)) if dest else 3
            return [f"const uint32_t addr = ({addr}) & (a.dataSize - 1u);", "if (addr + 16u <= a.dataSize)", "{",
                    "    uint32_t v;", f"    std::memcpy(&v, a.vuData + addr + {c * 4}u, 4);",
                    f"    vu.m_state.vi[{viT}] = static_cast<int16_t>(v & 0xFFFFu);", "}"]
        return ["const uint32_t val = static_cast<uint32_t>(static_cast<uint16_t>(vu.m_state.vi[%d] & 0xFFFF));" % viT] + \
            store_code(addr, "val", dest)
    if s == 0x64:  # MFP
        return vf_assign(vfT, dest, "vu.m_state.p", sup)
    if s in (0x68, 0x69):  # XTOP / XITOP
        if viT == 0:
            return []
        f = "top" if s == 0x68 else "itop"
        return [f"vu.m_state.vi[{viT}] = static_cast<int32_t>(vu.m_state.{f} & 0x3FFu);"]
    if s == 0x6C:  # XGKICK (the stall loop has caught XGKICK progress up to this cycle)
        return ["vu.m_cycle = cyc;", f"vu.startXgkick(static_cast<uint32_t>(static_cast<uint16_t>(vu.m_state.vi[{viS}])));",
                "g_s3XgDone = cyc;"]
    return None


# ---------------------------------------------------------------------------------------------- program
def facts_row(p):
    def vfr(u):
        r = [0, 0, 0, 0]
        for i, (reg, l) in enumerate(u.vf_read[:2]):
            r[2 * i], r[2 * i + 1] = reg, l
        return r
    lu, uu = p.lu, p.uu
    flags = (p.i_bit | (p.e_bit << 1) | (p.d_bit << 2) | (p.t_bit << 3) | (lu.wait_q << 4) | (lu.wait_p << 5) |
             (lu.delays_next_branch_read << 6) | ((uu.reserved or lu.reserved) << 7))
    vals = [f"0x{p.lower:08x}u", f"0x{p.upper:08x}u", "{%s}" % ", ".join(map(str, vfr(uu))),
            "{%d, %d}" % uu.vf_write, "{%s}" % ", ".join(map(str, vfr(lu))), "{%d, %d}" % lu.vf_write,
            str(uu.vi_read), str(lu.vi_read), str(lu.vi_write), str(uu.acc_read), str(uu.acc_write),
            str(lu.latency), str(lu.vf_latency), str(lu.vi_latency), str(lu.pipeline), str(flags), str(p.shadow), str(p.suppressed)]
    return "        {" + ", ".join(vals) + "},"


def program_s3(idx, name, addr, data, upper_code):
    """Two passes: the first finds, per pair, the facts the flag plan needs; the second emits with the plan."""
    info = {}
    _program_s3(idx, name, addr, data, upper_code, None, info)
    plan = flag_plan(info)
    out, stats, leaders, unsup = _program_s3(idx, name, addr, data, upper_code, plan, {})
    stats["flag_dropped"] = len(plan["drop"])
    return out, stats, leaders, unsup


def flag_plan(info):
    """Plan step d1 (2026-12-16): FMAC flag entries nothing can observe are not queued.
    Entry d (a fast-path FMAC push) is dropped when the next fast FMAC push k of the same straight run
    supersedes it before anything can look: no flag reader, flag writer (FSSET...), generic or scalar
    instruction in pairs d..k+3, and the run continues to at least k+3 (later code starts at a cycle
    >= k's ready cycle, so it sees k). d's sticky bits are carried (fsk) into the last entry K of the chain
    d -> k -> ... -> K (the carrier; a dropped entry that takes the interpreter's path is queued by it but
    does not take the carried bits). Exits
    inside the window (up to 3 pairs after the chain's last entry) put d back first (s3FlagRestore) and give
    the carrier back its own sticky bits, unless a Q/P commit already applied the carrier (then d's effect is
    already there). Q/P commits need no put-back: FDIV writes only D/I, an FMAC entry only Z/S/U/O."""
    ks = sorted(info)
    succ = {}
    for d in ks:
        if not info[d]["fast"]:
            continue
        seg = info[d]["seg"]
        k = d + 1
        while k in info and info[k]["seg"] == seg and not info[k]["fast"] and not info[k]["barrier"]:
            k += 1
        if not (k in info and info[k]["seg"] == seg and info[k]["fast"]):
            continue
        ok = not info[d]["barrier"]
        for e in range(k, k + 4):
            if not (e in info and info[e]["seg"] == seg) or info[e]["barrier"]:
                ok = False
                break
        if not ok:
            continue
        succ[d] = k
    # Chains d1 -> d2 -> ... -> K: the dropped entries d1.. get consecutive slots [base, base + n), live
    # until K + 3; one chain variable (carrier's ready cycle and own sticky bits) per chain slot.
    drop, carrier, open_at, chain_first = {}, {}, {}, {}
    live = []        # (base, n, last pair, chain slot)
    nslots = nchains = 0
    has_pred = set(succ.values())
    for first in sorted(succ):
        if first in has_pred:
            continue
        members = [first]
        while members[-1] in succ and succ[members[-1]] in succ:
            members.append(succ[members[-1]])
        end = succ[members[-1]]
        live = [x for x in live if x[2] >= first]
        n = len(members)
        base = 0
        for b, m, _, _ in sorted(live):
            if base + n <= b:
                break
            base = max(base, b + m)
        used_ch = {x[3] for x in live}
        ch = next(i for i in range(len(live) + 1) if i not in used_ch)
        live.append((base, n, end + 3, ch))
        nslots = max(nslots, base + n)
        nchains = max(nchains, ch + 1)
        chain_first[first] = ch
        carrier[end] = ch
        for i, d in enumerate(members):
            drop[d] = (base + i, succ[d])
        for e in range(first + 1, end + 4):
            n_open = sum(1 for d in members if d < e)  # dropped so far (a prefix of the chain)
            open_at.setdefault(e, []).append((base, n_open, ch))
    return {"drop": drop, "carrier": carrier, "first": chain_first, "open": open_at,
            "nslots": nslots, "nchains": nchains}


def _program_s3(idx, name, addr, data, upper_code, plan, info):
    pairs = [decode_pair(addr + off, *struct.unpack_from("<II", data, off)) for off in range(0, len(data), 8)]
    by_pc = {p.pc: p for p in pairs}
    end = addr + len(data)

    def unsupported(k):
        """Reason the interpreter must run pair k, or None."""
        p = pairs[k]
        if p.uu.reserved or p.lu.reserved:
            return "reserved"
        if p.d_bit or p.t_bit:
            return "D/T bit"
        prev = pairs[k - 1] if k > 0 else None
        in_slot = prev is not None and is_branch(prev)
        if in_slot and is_branch(p):
            return "branch in delay slot"
        if in_slot and p.e_bit:
            return "E-bit in delay slot"
        if p.e_bit and k + 1 < len(pairs) and is_branch(pairs[k + 1]):
            return "branch after E-bit"
        if p.e_bit and k + 1 >= len(pairs):
            return "E-bit at end"
        if is_branch(p) and k + 1 >= len(pairs):
            return "branch at end"
        return None

    why = [unsupported(k) for k in range(len(pairs))]
    unsup = [w is not None for w in why]
    leaders = {addr}
    for k, p in enumerate(pairs):
        if unsup[k]:
            if k + 1 < len(pairs):
                leaders.add(p.pc + 8)
            continue
        if is_branch(p):
            kind, tgt = branch_info(p)
            if tgt is not None and addr <= tgt < end:
                leaders.add(tgt)
            if k + 2 < len(pairs):
                leaders.add(p.pc + 16)
        if p.e_bit and k + 2 < len(pairs):
            leaders.add(p.pc + 16)
    def in_slot(x):
        k = (x - addr) // 8
        return k > 0 and (is_branch(pairs[k - 1]) or pairs[k - 1].e_bit)
    # A delay slot is never a block start (the pending branch / end would be lost): entering there is left
    # to the interpreter.
    leaders = sorted(x for x in leaders if x in by_pc and not unsup[(x - addr) // 8] and not in_slot(x))

    out = []
    out.append(f"    static const S3Facts kS3Facts{idx}[{len(pairs)}] = {{")
    out += [facts_row(p) for p in pairs]
    out.append("    };")
    out.append(f"    static int (*const kS3Run{idx})(VU1Interpreter &, const AotArgs &) = [](VU1Interpreter &vu, const AotArgs &a) -> int")
    out.append("    {")
    out.append("        uint32_t pcv = vu.m_state.pc;")
    out.append("        switch (pcv)")
    out.append("        {")
    for l in leaders:
        out.append(f"        case 0x{l:04x}u:")
    out.append("            break;")
    out.append("        default:")
    out.append("            return 3;")
    out.append("        }")
    out.append("        if (!s3Enter(vu))")
    out.append("            return 3;")
    out.append("        bool tk = false;")
    out.append("        uint32_t jt = 0;")
    out.append("        int32_t bk = 0;")
    out.append("        uint64_t cyc = vu.m_cycle;   // the live cycle; vu.m_cycle is written before calls that read it")
    out.append("        uint64_t be = a.budgetEnd;       // lowered to leave early after an unusual fallback result")
    out.append("        uint64_t np = 0;              // pairs run (added to g_runPairs on exit)")
    out.append("        uint32_t xpc = 0, xbt = 0;     // exit: pc, pending branch target")
    out.append("        int xcode = 0, xbp = 0, xrec = -1; // exit: return code, pending branch (1 yes, 2 = tk), VI branch backup")
    out.append("        bool xeb = false;")
    # Census (measurement only; emitted when VU1_S3_CENSUS=1 at generation time, run with PS2X_VU1_CENSUS=<file>):
    # block-start counts per program.
    if CENSUS:
        out.append(f"        static int ci_ = -1;")
        out.append(f"        if (__builtin_expect(vu1s3::g_census, 0) && ci_ < 0) ci_ = vu1s3::censusIdx(\"{name}\");")
    decl_at = len(out)  # the next 3 lines are removed again when the program gets no fast copy
    out.append("        uint64_t c0 = 0;              // fast copies: entry cycle")
    out.append("        bool fx = false;              // fast copies: hand over to the exact copy after this pair")
    out.append("        (void)c0; (void)fx;")
    out.append("        (void)tk; (void)jt; (void)bk;")
    if plan and plan["nslots"]:
        n = plan["nslots"]
        out.append(f"        uint64_t fdR[{n}] = {{}};          // dropped flag entries: ready cycle (0 = none), mac, status, sticky")
        out.append(f"        uint32_t fdM[{n}] = {{}}, fdS[{n}] = {{}}, fdK[{n}] = {{}};")
        nc = plan["nchains"]
        out.append(f"        uint64_t fcR[{nc}] = {{}};          // per chain: ready cycle of the carrier once queued (0 = not yet)")
        out.append(f"        uint32_t fcO[{nc}] = {{}};          // the carrier's own sticky bits")
        out.append("        uint32_t fsk = 0;             // sticky bits of dropped entries, carried into the next push")
    out.append("    dispatch:")
    out.append("        switch (pcv)")
    out.append("        {")
    for l in leaders:
        out.append(f"        case 0x{l:04x}u: goto L_{l:04x};")
    out.append("        default:")
    out.append("            xpc = pcv;")
    out.append("            goto s3_exit;")
    out.append("        }")

    stats = {"simd": 0, "scalar": 0, "generic_upper": 0, "native_upper": 0, "nop": 0, "lower_generic": 0, "lower_div": 0, "stall_checks": 0, "pairs": 0}
    leader_set = set(leaders)
    # Per block analysis state
    state = None

    def reset():
        return {"j": 0, "vf": {}, "vi": {}, "rec": None, "slot": None, "ebit": False, "known": set()}

    def backup_store(rec):
        """Interpreter's VI branch backup after the previous pair: rec = (reg) or None."""
        if rec is None:
            return ["vu.m_viBranchBackupValid = false;"]
        return [f"vu.m_viBranchBackupValue = bk;", f"vu.m_viBranchBackupReg = {rec};", "vu.m_viBranchBackupValid = true;"]

    def exit_lines(pc, st, code, j):
        """Leave with the state as before the pair at pc (the interpreter's view): shared exit block."""
        lines = [f"xpc = 0x{pc:04x}u;"]
        if code:
            lines.append(f"xcode = {code};")
        if st["slot"] is not None:
            kind, tgt = st["slot"]
            lines.append(f"xbp = {1 if kind in ('b', 'j') else 2};")
            lines.append(f"xbt = {'jt' if tgt is None else f'0x{tgt:04x}u'};")
        if st["ebit"]:
            lines.append("xeb = true;")
        if j > 0:
            lines.append(f"xrec = {st['rec'] or 0};")
        lines.append("goto s3_exit;")
        return lines

    def end_lines(pc_expr, code, rec):
        """Leave after a pair (program end or a jump out): pc given, backup from this pair."""
        return [f"xpc = {pc_expr};", f"xcode = {code};", f"xrec = {rec or 0};", "goto s3_exit;"]

    def fd_restore(lines, kk):
        """Before every exit in pair kk: put back the dropped flag entries still observable (see flag_plan). Not before a Q/P
        commit: its flag sync cannot observe the missing entry (FDIV writes only the D/I status bits, an FMAC
        entry only Z/S/U/O and their sticky bits, so the two commute, and no flag reader runs before k)."""
        slots = plan["open"].get(kk) if plan else None
        if not slots:
            return lines
        res = []
        for x in lines:
            t = x.strip()
            if t == "goto s3_exit;":
                ind = x[:len(x) - len(x.lstrip())]
                res += [ind + f"s3FlagRestore(vu, cyc, fdR + {b}, fdM + {b}, fdS + {b}, fdK + {b}, {n}u, fcR[{ch}], fcO[{ch}]);"
                        for b, n, ch in slots]
            res.append(x)
        return res

    def emit(lines, ind=8):
        out.extend(" " * ind + x for x in lines)

    # ---- Fast clones (2026-12-17, VU1 speed plan step 2): hot blocks (config/vu1_s3_fast.txt) are emitted twice.
    # The exact copy is the code below, as before, with a label before each of its pairs (LX_pc). The fast copy
    # (LF_leader) has no per-pair budget, Q/P commit or stall checks: its cycles are fixed offsets from the
    # entry cycle c0 (internal stalls resolved here, as the exact copy's ready tables would), and the leader
    # enters it only when, at entry, the whole block ends before the budget and before the next Q/P commit and
    # every input the exact copy would check from before the block is ready by then. A pair with a dynamic
    # stall (FDIV/EFU/XGKICK) or an interpreter call that may queue Q/P makes the block ineligible. An FMAC
    # fallback that leaves an unusual value (be = cyc in the exact copy) hands over to the exact copy at the
    # next pair (fx). PS2X_VU1_S3_FAST=0: never enter; =2: also hand over at pseudo-random pairs (test).
    fast_blocks = FAST_BLOCKS.get(name, set()) if plan is not None else set()

    class NotFast(Exception):
        pass

    def run_pass(fast_k=None):
        nonlocal state
        sink = [] if fast_k is not None else out
        fast = fast_k is not None
        fast_pre = []      # entry conditions: (expr) strings
        fast_last = [0]    # offset of the block's last pair
        k = fast_k if fast else 0
        seg = 0
        cur_block = [None]

        def emit(lines, ind=8):
            sink.extend(" " * ind + x for x in lines)
        while k < len(pairs):
            p = pairs[k]
            pc = p.pc
            if fast and k != fast_k and (pc in leader_set or state is None):
                break
            if pc in leader_set:
                state = reset()
                state["off"] = -1
                seg += 1
                cur_block[0] = pc
                if fast:
                    sink.append(f"    LF_{pc:04x}:")
                else:
                    out.append(f"    L_{pc:04x}:")
                    if CENSUS:
                        emit([f"if (__builtin_expect(vu1s3::g_census, 0)) vu1s3::censusBlock(ci_, 0x{pc:04x}u);"])
                    if fast_blocks:
                        emit([f"if (__builtin_expect(vu1s3::g_blkStats, 0)) vu1s3::blkMark({BLOCK_IDS.get((name, pc), -1)});"])
                    if pc in fast_ok:
                        pre, last = fast_ok[pc][1], fast_ok[pc][2]
                        terms = [f"cyc + {last}u < be"] + pre
                        cond = " && ".join(terms)
                        # Entry diagnostics (PS2X_VU1_BLOCK_STATS=1): count each condition that fails ([vu1why]).
                        bid = BLOCK_IDS.get((name, pc), -1)
                        emit(["if (__builtin_expect(vu1s3::g_blkStats, 0))", "{"] +
                             [f"    vu1s3::blkWhy({bid}, {ti}, !({t}));" for ti, t in enumerate(terms)] + ["}"])
                        import sys as _sys
                        for ti, t in enumerate(terms):
                            print(f"vu1_s3: block id {bid} entry term {ti}: {t}", file=_sys.stderr)
                        emit(["if (__builtin_expect(vu1s3::g_s3Fast, 1) && " + cond + ")", "{",
                              "    c0 = cyc;", "    if (__builtin_expect(vu1s3::g_blkStats, 0)) vu1s3::blkFast();",
                              f"    goto LF_{pc:04x};", "}"])
            elif not fast and cur_block[0] in fast_ok and state is not None and not unsup[k]:
                out.append(f"    LX_{pc:04x}:")
            if state is None or unsup[k]:
                # Not reachable from a block start (or unsupported): the interpreter runs it.
                if state is not None:
                    emit(["{"] + ["    " + x for x in exit_lines(pc, state, 0, state["j"])] + ["}"])
                state = None
                k += 1
                continue
            st = state
            j = st["j"]
            if not fast:
                stats["pairs"] += 1
            lname = "IMM" if p.i_bit else lower_name(p.lower)
            sink.append(f"        // 0x{pc:04x}: {lname} | upper {p.upper:08x}")
            body = []
            off = st["off"] + 1   # fast copy: this pair's cycle offset from c0 (raised by internal stalls below)
            ext = []              # fast copy: inputs from before the block that the exact copy checks here
            if not fast:
                body.append("if (__builtin_expect(cyc >= be, 0))")
                body += ["{"] + ["    " + x for x in exit_lines(pc, st, 0, j)] + ["}"]
                body.append("if (__builtin_expect(cyc >= g_nextCommit, 0))")
                body.append("{")
                body.append("    vu.m_cycle = cyc;")
                body.append("    s3CommitDue(vu);")
                body.append("}")

            # ---- stall check
            checks = []
            for u in ((p.uu, p.lu) if not p.i_bit else (p.uu,)):
                for reg, lanes in u.vf_read:
                    for c in range(4):
                        if not lanes & lane(c):
                            continue
                        wr = st["vf"].get((reg, c))
                        need = (j - wr[0] < wr[1]) if wr else (j < 3)
                        if reg == 0:
                            need = False
                        if wr and reg != 0:
                            off = max(off, st["vfo"][(reg, c)])
                        if need:
                            checks.append(f"vu.m_vfReady[{reg}][{c}]")
                            if not wr:
                                ext.append(f"vu.m_vfReady[{reg}][{c}]")
                vi = u.vi_read & 0xFFFE
                for r in range(1, 16):
                    if vi & (1 << r):
                        wr = st["vi"].get(r)
                        need = (j - wr[0] < wr[1]) if wr else (j < 3)
                        if wr:
                            off = max(off, st["vio"][r])
                        if need:
                            checks.append(f"vu.m_viReady[{r}]")
                            if not wr:
                                ext.append(f"vu.m_viReady[{r}]")
            lu = p.lu
            dyn = []
            if not p.i_bit:
                if lu.pipeline == P_FDIV or lu.wait_q:
                    dyn.append("if (vu.m_fdiv.valid) rdy = std::max(rdy, vu.m_fdiv.readyCycle);")
                if lu.pipeline == P_EFU and not lu.wait_p:
                    dyn.append("rdy = std::max(rdy, vu.m_efuResourceReady);")
                if lu.wait_p:
                    dyn.append("for (const ScalarPipelineEntry &e : vu.m_efu) if (e.valid) rdy = std::max(rdy, e.readyCycle);")
            xg = not p.i_bit and lu.pipeline == P_XGKICK
            if fast:
                if dyn or xg:
                    raise NotFast()
                for e in ext:
                    fast_pre.append(f"{e} <= cyc + {off}u")
                st["off"] = off
                fast_last[0] = off
                # Q/P results due inside the block are committed at the same pair as in the exact copy (2026-12-17:
                # requiring none due before the block's end kept the fast copy from ever being entered, since a
                # DIV from the previous loop pass is almost always still pending).
                body[0:0] = [f"cyc = c0 + {off}u;", "if (__builtin_expect(cyc >= g_nextCommit, 0))", "{",
                             "    vu.m_cycle = cyc;", "    s3CommitDue(vu);", "}"]
                checks = []
            if "nostall" in EXP and name == EXP_PROG and not dyn and not xg:
                checks = []
            if (checks or dyn or xg) and not fast:
                stats["stall_checks"] += 1
                stall = []
                if xg:
                    stall.append("for (;;)")
                    stall.append("{")
                    stall.append("    s3Xg(vu, cyc);")
                    inner = "    "
                else:
                    inner = ""
                stall.append(inner + "uint64_t rdy = cyc;")
                for c in checks:
                    stall.append(inner + f"rdy = std::max(rdy, {c});")
                stall += [inner + x for x in dyn]
                if xg:
                    stall.append(inner + "if (vu.m_xgkick.active) rdy = std::max(rdy, cyc + 1u);")
                    stall.append(inner + "if (rdy <= cyc) break;")
                else:
                    stall.append("if (__builtin_expect(rdy > cyc, 0))")
                    stall.append("{")
                    inner = "    "
                stall.append(inner + "if (__builtin_expect(rdy >= be, 0))")
                stall.append(inner + "{")
                stall.append(inner + "    cyc = be;")
                stall += [inner + "    " + x for x in exit_lines(pc, st, 1, j)]
                stall.append(inner + "}")
                stall.append(inner + "cyc = rdy;")
                stall.append(inner + "if (cyc >= g_nextCommit)")
                stall.append(inner + "{")
                stall.append(inner + "    vu.m_cycle = cyc;")
                stall.append(inner + "    s3CommitDue(vu);")
                stall.append(inner + "}")
                stall.append("}")
                body += stall
            body.append("++np;")

            # ---- branch backup value for this pair (before it writes)
            rec = None
            if not p.i_bit and lu.delays_next_branch_read:
                vw = lu.vi_write & 0xFFFE
                if vw:
                    rec = (vw & -vw).bit_length() - 1
            prev_rec = st["rec"] if j > 0 else "unknown"

            def branch_vi(r):
                if r == 0:
                    return "0"
                if prev_rec == "unknown":
                    return f"vu.readBranchVi({r})"
                if prev_rec == r:
                    return "bk"
                return f"vu.m_state.vi[{r}]"

            # ---- upper
            w = p.upper
            uw_reg, uw_lanes = p.uu.vf_write
            shadow = p.shadow
            upper_lines, post_lower = [], []
            fast_upper, upper_barrier = False, False
            fd_drop = plan["drop"].get(k) if plan else None
            fd_carry = plan["carrier"].get(k) if plan else None  # chain slot if this pair's entry is the carrier
            fd_first = plan["first"].get(k) if plan else None
            if upper_is_nop(w):
                stats["nop"] += 1
            else:
                kn = st["known"]
                simd = upper_simd(w, (lambda reg, comps: reg == 0 or all((reg, c) in kn for c in comps)) if NORM_SKIP else None)
                op = w & 0x3F
                special = op >= 0x3C
                dest = DEST(w)
                fd = FD(w)
                m = comps(dest)
                scalar = upper_code(w)
                native = upper_native(w) if scalar.startswith("vu.execUpper") else None
                if simd and dest and not scalar.startswith("vu.execUpper"):
                    stats["simd"] += 1
                    fast_upper = True
                    kind, prodsum, lines = simd
                    ul = ["{"] + ["    " + x for x in lines]
                    if fd_first is not None:
                        ul.append(f"    fcR[{fd_first}] = 0; // a new chain of dropped flag entries starts here")
                    ul.append("    vu1s3::Flags f;")
                    if "noguard" in EXP and name == EXP_PROG:
                        ul.append(f"    f.mac = static_cast<uint32_t>(vu1s3::kRev4[vu1s3::signMask(r) & {m}]) << 4; f.status = (vu1s3::signMask(r) & {m}) ? 0x2u : 0u; f.sticky = 0u; (void)p; (void)left; (void)right;")
                        ul.append("    if (true)")
                    else:
                        ul.append(f"    if (__builtin_expect(vu1s3::fmac<{kind}, {'true' if prodsum else 'false'}>(r, p, left, right, {m}, f), 1))")
                    ul.append("    {")
                    if fd_drop is not None:
                        sl = fd_drop[0]
                        ul.append("        if (__builtin_expect(vu1s3::g_flagDrop, 1))")
                        ul.append("        {")
                        ul.append(f"            fdR[{sl}] = cyc + kFmacLatency; fdM[{sl}] = f.mac; fdS[{sl}] = f.status; fdK[{sl}] = f.sticky;")
                        ul.append("            fsk |= (f.status & 0xFu) | f.sticky;")
                        ul.append("        }")
                        ul.append("        else")
                        ul.append("        {")
                        ul.append(f"            fdR[{sl}] = 0;")
                        ul.append("            s2PushFlag({cyc + kFmacLatency, cyc, f.mac, f.status, f.sticky, 0u, true, true, false, false});")
                        ul.append("        }")
                    elif fd_carry is not None:
                        ul.append(f"        fcR[{fd_carry}] = cyc + kFmacLatency; fcO[{fd_carry}] = f.sticky;")
                        ul.append("        s2PushFlag({cyc + kFmacLatency, cyc, f.mac, f.status, f.sticky | fsk, 0u, true, true, false, false});")
                        ul.append("        fsk = 0;")
                    else:
                        ul.append("        s2PushFlag({cyc + kFmacLatency, cyc, f.mac, f.status, f.sticky, 0u, true, true, false, false});")
                    if special:
                        ul.append(f"        _mm_storeu_ps(vu.m_state.acc, _mm_blend_ps(_mm_loadu_ps(vu.m_state.acc), r, {m}));")
                    elif fd != 0:
                        if shadow:
                            ul.append(f"        _mm_storeu_ps(upv, _mm_blend_ps(_mm_loadu_ps(vu.m_state.vf[{fd}]), r, {m}));")
                        else:
                            ul.append(f"        _mm_storeu_ps(vu.m_state.vf[{fd}], _mm_blend_ps(_mm_loadu_ps(vu.m_state.vf[{fd}]), r, {m}));")
                    ul.append("    }")
                    ul.append("    else")
                    ul.append("    {")
                    if shadow:
                        ul.append(f"        float sv[4]; std::memcpy(sv, vu.m_state.vf[{shadow}], 16);")
                    ul.append("        vu.m_cycle = cyc;")
                    ul.append(f"        vu.execUpper(0x{w:08x}u); // the interpreter's exact code")
                    if fd_carry is not None:
                        ul.append("        {")
                        ul.append("            S2Flag &t = g_s2Flags[(g_s2Tail - 1u) % kS2FlagCap]; // the entry execUpper queued")
                        ul.append(f"            fcR[{fd_carry}] = t.ready; fcO[{fd_carry}] = t.extraSticky;")
                        ul.append("            t.extraSticky |= fsk; // carried sticky bits")
                        ul.append("        }")
                        ul.append("        fsk = 0;")
                    if fd_drop is not None:
                        ul.append(f"        fdR[{fd_drop[0]}] = (cyc + kFmacLatency) | (1ull << 63); // queued by the interpreter instead (s3FlagRestore)")
                    if NORM_SKIP and (special or fd != 0):
                        chk = "vu.m_state.acc" if special else (f"vu.m_state.vf[{shadow}]" if shadow else f"vu.m_state.vf[{fd}]")
                        ul.append(f"        if (!vu1s3::fixedLanes(_mm_loadu_ps({chk}), {m})) // a value norm() would change:")
                        if fast:
                            ul.append("        { be = cyc; fx = true; } // fast copy: hand over to the exact copy after this pair")
                        else:
                            ul.append("            be = cyc; // leave at the next pair (exact exit); later loads here skip norm()")
                    if shadow:
                        ul.append(f"        std::memcpy(upv, vu.m_state.vf[{shadow}], 16); std::memcpy(vu.m_state.vf[{shadow}], sv, 16);")
                    if not special and fd == 0:
                        ul.append("        vu.m_state.vf[0][0] = 0.0f; vu.m_state.vf[0][1] = 0.0f; vu.m_state.vf[0][2] = 0.0f; vu.m_state.vf[0][3] = 1.0f;")
                    ul.append("    }")
                    ul.append("}")
                    upper_lines = ul
                else:
                    # Interpreter code for the instruction (specialised scalar or execUpper), as aot2Pair does.
                    if native:
                        stats["native_upper"] += 1
                        scalar = native
                    elif scalar.startswith("vu.execUpper"):
                        stats["generic_upper"] += 1
                        upper_barrier = True
                    else:
                        stats["scalar"] += 1
                        upper_barrier = True
                    ul = ["{"]
                    if uw_reg:
                        ul.append(f"    float ov[4]; std::memcpy(ov, vu.m_state.vf[{uw_reg}], 16);")
                    if p.uu.acc_write and p.uu.acc_write != 0xF:
                        ul.append("    float oa[4]; std::memcpy(oa, vu.m_state.acc, 16);")
                    ul.append("    vu.m_cycle = cyc;")
                    ul.append("    " + scalar)
                    if shadow:
                        ul.append(f"    std::memcpy(upv, vu.m_state.vf[{shadow}], 16);")
                        for c in range(4):
                            if not uw_lanes & lane(c):
                                ul.append(f"    upv[{c}] = ov[{c}];")
                        ul.append(f"    std::memcpy(vu.m_state.vf[{shadow}], ov, 16);")
                    elif uw_reg and uw_lanes != 0xF:
                        for c in range(4):
                            if not uw_lanes & lane(c):
                                ul.append(f"    vu.m_state.vf[{uw_reg}][{c}] = ov[{c}];")
                    if p.uu.acc_write and p.uu.acc_write != 0xF:
                        for c in range(4):
                            if not p.uu.acc_write & lane(c):
                                ul.append(f"    vu.m_state.acc[{c}] = oa[{c}];")
                    ul.append("    vu.m_state.vf[0][0] = 0.0f; vu.m_state.vf[0][1] = 0.0f; vu.m_state.vf[0][2] = 0.0f; vu.m_state.vf[0][3] = 1.0f;")
                    ul.append("}")
                    upper_lines = ul
            if shadow:
                body.append("float upv[4];")
                post_lower.append(f"std::memcpy(vu.m_state.vf[{shadow}], upv, 16);")

            # ---- lower
            if rec is not None:
                body.append(f"const int32_t bkNew = vu.m_state.vi[{rec}];")
            body += upper_lines
            if p.i_bit:
                body.append(f"{{ const uint32_t ib = 0x{norm_const(p.lower):08x}u; std::memcpy(&vu.m_state.i, &ib, 4); }}")
            else:
                lc = lower_code(p, branch_vi)
                if fast and lc is None:
                    raise NotFast()  # DIV or another interpreter call (may queue Q/P)
                if lc is None and ((p.lower >> 25) & 0x7F) == 0x40 and (p.lower & 0x7FF) == 0x3BC:
                    # DIV (2026-12-17): straight to s3Div (same code as execLower's case; PS2X_VU1_S3_DIV=0 = execLower).
                    # Writes no VF/VI register, reads no clip flag, not an LSU op: only the cycle must be current.
                    stats["lower_div"] += 1
                    lc = ["vu.m_cycle = cyc;",
                          f"s3Div(vu, 0x{p.lower:08x}u, a, 0x{p.upper:08x}u);"]
                if lc is None:
                    stats["lower_generic"] += 1
                    lw_reg, lw_lanes = lu.vf_write
                    distinct = lw_reg and lw_reg != p.suppressed and lw_reg != uw_reg
                    g = ["{"]
                    if distinct and lw_lanes != 0xF:
                        g.append(f"    float ol[4]; std::memcpy(ol, vu.m_state.vf[{lw_reg}], 16);")
                    g.append("    vu.m_cycle = cyc;")
                    if lu.pipeline == P_LSU:
                        g.append("    s3Xg(vu, cyc);")
                    if lu.reads_clip or (0x14 <= ((p.lower >> 25) & 0x7F) <= 0x1C):
                        g.append("    s2FlagSync(vu, cyc);")
                    g.append(f"    vu.execLower(0x{p.lower:08x}u, a.vuData, a.dataSize, a.gs, a.memory, 0x{p.upper:08x}u);")
                    if distinct and lw_lanes != 0xF:
                        for c in range(4):
                            if not lw_lanes & lane(c):
                                g.append(f"    vu.m_state.vf[{lw_reg}][{c}] = ol[{c}];")
                    vw = lu.vi_write & 0xFFFE
                    for r in range(1, 16):
                        if vw & (1 << r):
                            g.append(f"    vu.m_state.vi[{r}] = static_cast<int16_t>(vu.m_state.vi[{r}]);")
                    g.append("    vu.m_state.vf[0][0] = 0.0f; vu.m_state.vf[0][1] = 0.0f; vu.m_state.vf[0][2] = 0.0f; vu.m_state.vf[0][3] = 1.0f;")
                    g.append("}")
                    body += g
                else:
                    if lc:
                        body += ["{"] + ["    " + x for x in lc] + ["}"]
            body += post_lower
            if p.i_bit:
                lower_barrier = False
            elif lc is None:
                lower_barrier = True
            else:
                # s3Div: a barrier like the execLower call it replaces (same block structure as before).
                lower_barrier = any(t in x for x in lc for t in ("s2FlagSync", "exec", "Fsset", "s2Commit", "commitReady", "s2Push", "s3Div"))
            if not fast:
                info[k] = {"seg": seg, "fast": fast_upper, "barrier": upper_barrier or lower_barrier}

            # ---- ready tables (markPairWrites) and in-block writer map
            body.append("{")
            if not p.i_bit:
                lw_reg, lw_lanes = lu.vf_write
                if lw_reg and p.suppressed != lw_reg:
                    L = lu.vf_write_latency()
                    for c in range(4):
                        if lw_lanes & lane(c):
                            body.append(f"    vu.m_vfReady[{lw_reg}][{c}] = cyc + {L}u;")
                            st["vf"][(lw_reg, c)] = (j, L)
                            st.setdefault("vfo", {})[(lw_reg, c)] = off + L
            if uw_reg:
                L = p.uu.vf_write_latency()
                for c in range(4):
                    if uw_lanes & lane(c):
                        body.append(f"    vu.m_vfReady[{uw_reg}][{c}] = cyc + {L}u;")
                        st["vf"][(uw_reg, c)] = (j, L)
                        st.setdefault("vfo", {})[(uw_reg, c)] = off + L
            if not p.i_bit:
                vw = lu.vi_write & 0xFFFE
                for r in range(1, 16):
                    if vw & (1 << r):
                        L = lu.vi_write_latency()
                        body.append(f"    vu.m_viReady[{r}] = cyc + {L}u;")
                        st["vi"][r] = (j, L)
                        st.setdefault("vio", {})[r] = off + L
            for c in range(4):
                if p.uu.acc_write & lane(c):
                    body.append(f"    vu.m_accReady[{c}] = cyc + 1u;")
            # Write horizon (2026-12-25, vu1_aot_shared.h s2NoteLanding): the latest cycle at which the interpreter's
            # queue entries for this pair would land, so a program that ends with them in flight ends when the
            # interpreter's does. Same conditions as its queueVfWrite / queueAccWrite / queueViWrite calls: upper VF
            # write; lower VF write only when it is a different register; ACC (latency 1); the lowest VI written.
            land = []
            if HORIZON and uw_reg and uw_lanes:
                land.append(p.uu.vf_write_latency())
            if HORIZON and not p.i_bit:
                lw_reg, lw_lanes = lu.vf_write
                if lw_reg and lw_lanes and p.suppressed != lw_reg and lw_reg != uw_reg:
                    land.append(lu.vf_write_latency())
                vw = lu.vi_write & 0xFFFE
                if vw:
                    land.append(lu.vi_write_latency())
            if HORIZON and p.uu.acc_write:
                land.append(1)
            if land:
                body.append(f"    s2NoteLanding(cyc + {max(land)}u);")
            body.append("}")
            # ---- plan step d2: lanes known to hold values norm() leaves unchanged
            kn = st["known"]
            for c in range(4):
                if uw_reg and uw_lanes & lane(c):
                    (kn.add if fast_upper else kn.discard)((uw_reg, c))
                if p.uu.acc_write & lane(c):
                    (kn.add if fast_upper else kn.discard)(("acc", c))
            if not p.i_bit:
                lw_reg, lw_lanes = lu.vf_write
                if lw_reg and lw_reg != p.suppressed:
                    for c in range(4):
                        if lw_lanes & lane(c):
                            kn.discard((lw_reg, c))
            if rec is not None:
                body.append("bk = bkNew;")
            body.append("++cyc;")

            # ---- control flow after this pair
            was_slot = st["slot"]
            was_ebit = st["ebit"]
            st["rec"] = rec
            st["j"] = j + 1
            st["slot"] = None
            st["ebit"] = False
            if is_branch(p):
                st["slot"] = branch_info(p)
            if p.e_bit:
                st["ebit"] = True
            nxt = pc + 8
            if was_ebit:
                # Program end: pc after this pair (or the branch target of a branch whose slot this is)
                if was_slot is not None:
                    kind, tgt = was_slot
                    tv = "jt" if tgt is None else f"0x{tgt:04x}u"
                    pe = f"tk ? {tv} : 0x{nxt:04x}u" if kind == "c" else tv
                else:
                    pe = f"0x{nxt:04x}u"
                body += ["xeb = true;"] + end_lines(pe, 2, rec)
                emit(["{"] + ["    " + x for x in fd_restore(body, k)] + ["}"])
                state = None
                k += 1
                continue
            if was_slot is not None:
                kind, tgt = was_slot
                body += backup_store(rec)

                def jump(target_expr, static_tgt):
                    if static_tgt is not None and static_tgt in leader_set:
                        return [f"goto L_{static_tgt:04x};"]
                    return [f"pcv = {target_expr};", "goto dispatch;"]
                tv = "jt" if tgt is None else f"0x{tgt:04x}u"
                if kind == "c":
                    body += ["if (tk)", "{"] + ["    " + x for x in jump(tv, tgt)] + ["}"]
                    if nxt not in leader_set:
                        body += end_lines(f"0x{nxt:04x}u", 0, rec)
                    elif fast:
                        body.append(f"goto L_{nxt:04x}; // falls into the next block (its own entry check)")
                else:
                    body += jump(tv, tgt)
                emit(["{"] + ["    " + x for x in fd_restore(body, k)] + ["}"])
                if kind != "c":
                    state = None
                else:
                    state = None  # the next pc is a block start (leader) when reachable
                k += 1
                continue
            if nxt in leader_set or k + 1 >= len(pairs) or unsup[k + 1] if k + 1 < len(pairs) else True:
                if not (nxt in leader_set):
                    body += end_lines(f"0x{nxt:04x}u", 0, rec)
                else:
                    body += backup_store(rec)
                    if fast:
                        body.append(f"goto L_{nxt:04x}; // falls into the next block (its own entry check)")
            elif fast:
                body.append("if (__builtin_expect(fx || vu1s3::s3FastForce(), 0))")
                body.append("{")
                body.append("    fx = false;")
                body.append("    if (__builtin_expect(vu1s3::g_blkStats, 0)) vu1s3::blkHand();")
                body.append(f"    goto LX_{nxt:04x}; // the exact copy from the next pair on")
                body.append("}")
            emit(["{"] + ["    " + x for x in fd_restore(body, k)] + ["}"])
            if nxt not in leader_set and not (k + 1 < len(pairs) and not unsup[k + 1]):
                state = None
            k += 1
        return sink, fast_pre, fast_last[0]

    # Fast copies first (their entry conditions go into the exact copy's leaders), then the exact pass.
    fast_ok = {}
    fast_code = []
    for l in leaders:
        if l not in fast_blocks:
            continue
        state = None
        try:
            code, pre, last = run_pass((l - addr) // 8)
        except NotFast:
            continue
        if BLOCK_MODE.get((name, l)) == "regs":
            code, _, _ = _regs_block(code)
        fast_ok[l] = (code, sorted(set(pre)), last)
    for l in fast_blocks:
        if l not in fast_ok:
            import sys as _sys
            print(f"vu1_s3: {name} block 0x{l:04x}: no fast copy (not a block start or not eligible)", file=_sys.stderr)
    if not fast_ok:
        del out[decl_at:decl_at + 3]  # c0/fx are only used by fast copies
    elif any(BLOCK_MODE.get((name, l)) == "regs" for l in fast_ok):
        out.insert(decl_at + 3, "        __m128 " + ", ".join(f"bf{r}" for r in range(32)) + ", bacc; // regs blocks: VF/ACC values")
        out.insert(decl_at + 4, "        (void)bacc;" + "".join(f" (void)bf{r};" for r in range(32)))
    state = None
    run_pass()
    for l in sorted(fast_ok):
        out.extend(fast_ok[l][0])
    stats["fast_blocks"] = len(fast_ok)
    stats["fast_pairs"] = sum(1 for l in fast_ok for x in fast_ok[l][0] if x.startswith("        // 0x"))
    out.append("    s3_exit:")
    if fast_blocks:
        out.append("        if (__builtin_expect(vu1s3::g_blkStats, 0)) vu1s3::blkMark(-1);")
    out.append("        vu.m_state.pc = xpc;")
    out.append("        if (xbp)")
    out.append("        {")
    out.append("            vu.m_state.branchPending = xbp == 1 ? true : tk;")
    out.append("            vu.m_state.branchTarget = xbt;")
    out.append("            vu.m_state.branchDelay = 0u;")
    out.append("        }")
    out.append("        if (xeb)")
    out.append("            vu.m_state.ebit = true;")
    out.append("        if (xrec == 0)")
    out.append("            vu.m_viBranchBackupValid = false;")
    out.append("        else if (xrec > 0)")
    out.append("        {")
    out.append("            vu.m_viBranchBackupValue = bk;")
    out.append("            vu.m_viBranchBackupReg = static_cast<uint8_t>(xrec);")
    out.append("            vu.m_viBranchBackupValid = true;")
    out.append("        }")
    out.append("        vu.m_cycle = cyc;")
    out.append("        g_runPairs += np;")
    out.append("        return s3Exit(vu, xcode);")
    out.append("    };")
    return out, stats, leaders, [(pairs[k].pc, why[k]) for k in range(len(pairs)) if why[k]]
