#!/usr/bin/env python3
"""VU1 ahead-of-time translator, stages 1 and 2.

usage: vu1_aot.py SLUS_209.98 config/vu1_aot_programs.txt OUTDIR   (VU1_AOT_SHARDS=n, default 24)

Reads each listed VU1 microprogram from the game executable (file offset, VU1 address, size, FNV-1a 64 hash
of the bytes), and writes C++ into OUTDIR (round 32): vu1_aot_shard_NN.cpp (the programs, compiled separately)
and vu1_aot_table.inc (the table, included by vu/ps2_vu1_core.cpp); the helpers are in vu/vu1_aot_shared.h. The output is derived from the game: setup.sh generates it on this
machine; it must never go into the patch or any repository.

Stage 1 = the interpreter's per-pair loop body (aotPair, in ps2_vu1_core.cpp) for every pair of the program,
with the instruction decode taken from the decode cache by a constant index and the upper (FMAC) instruction
specialised:
  * NOP: no operand normalisation at all.
  * add/sub/mul/madd/msub forms (bc, q, i, full vector, OPMULA/OPMSUB), to VF or ACC: only the destination
    lanes are computed, with the same float expressions and the same applyFmacDest/applyFmacDestAcc calls
    as VU1Interpreter::execUpper.
  * everything else: vu.execUpper(word), unchanged.
Stage 2 (default; PS2X_VU1_AOT=1 selects stage 1) runs the same pairs through aot2Pair: register results,
stores and flag results are not queued (see the stage-2 comment in ps2_vu1_core.cpp).
Lower instructions always go through vu.execLower. Every translated run can be checked bit for bit against
the exact interpreter with PS2X_VU1_DIFF=1.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vu1_s3  # noqa: E402

LANES = [(0x8, 0), (0x4, 1), (0x2, 2), (0x1, 3)]


def fnv1a(data):
    h = 1469598103934665603
    for b in data:
        h = ((h ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


def n(expr):
    return f"vu.normalizeOperand({expr})"


def upper_code(word):
    """C++ statements for the upper instruction `word` (inside a lambda taking VU1Interpreter &vu)."""
    op = word & 0x3F
    dest = (word >> 21) & 0xF
    ft = (word >> 16) & 0x1F
    fs = (word >> 11) & 0x1F
    fd = (word >> 6) & 0x1F
    generic = f"vu.execUpper(0x{word:08x}u);"
    special = op >= 0x3C
    code = ((word & 3) | ((word >> 4) & 0x7C)) if special else op

    vs = lambda c: n(f"vu.m_state.vf[{fs}][{c}]")
    vt = lambda c: n(f"vu.m_state.vf[{ft}][{c}]")
    acc = lambda c: n(f"vu.m_state.acc[{c}]")
    q = n("vu.m_state.q")
    i = n("vu.m_state.i")

    if special and code in (0x2F, 0x30):  # NOP
        return f"vu.m_currentUpperInstruction = 0x{word:08x}u;"

    # Per-lane expression builders, mirroring execUpper exactly (same operand order and operators).
    exprs = None
    pre = []
    bc = None
    if code <= 0x0F or 0x18 <= code <= 0x1B:
        pre.append(f"const float bc = {n(f'vu.m_state.vf[{ft}][{code & 3}]')};")  # broadcast(vt, bc)
        bc = "bc"
    if code <= 0x03:
        exprs = lambda c: f"{vs(c)} + {bc}"
    elif code <= 0x07:
        exprs = lambda c: f"{vs(c)} - {bc}"
    elif code <= 0x0B:
        exprs = lambda c: f"{acc(c)} + {vs(c)} * {bc}"
    elif code <= 0x0F:
        exprs = lambda c: f"{acc(c)} - {vs(c)} * {bc}"
    elif 0x18 <= code <= 0x1B:
        exprs = lambda c: f"{vs(c)} * {bc}"
    elif code == 0x1C:
        exprs = lambda c: f"{vs(c)} * {q}"
    elif code == 0x1E:
        exprs = lambda c: f"{vs(c)} * {i}"
    elif code == 0x28:
        exprs = lambda c: f"{vs(c)} + {vt(c)}"
    elif code == 0x29:
        exprs = lambda c: f"{acc(c)} + {vs(c)} * {vt(c)}"
    elif code == 0x2A:
        exprs = lambda c: f"{vs(c)} * {vt(c)}"
    elif code == 0x2C:
        exprs = lambda c: f"{vs(c)} - {vt(c)}"
    elif code == 0x2D:
        exprs = lambda c: f"{acc(c)} - {vs(c)} * {vt(c)}"
    elif code == 0x2E:
        left, right = [1, 2, 0], [2, 0, 1]
        if special:  # OPMULA
            exprs = lambda c: "0.0f" if c == 3 else f"{vs(left[c])} * {vt(right[c])}"
        else:  # OPMSUB
            exprs = lambda c: "0.0f" if c == 3 else f"{acc(c)} - {vs(left[c])} * {vt(right[c])}"
    if exprs is None:
        return generic

    lines = [f"vu.m_currentUpperInstruction = 0x{word:08x}u;"] + pre
    lines.append("float result[4] = {0.0f, 0.0f, 0.0f, 0.0f};")
    for bit, c in LANES:
        if dest & bit:
            lines.append(f"result[{c}] = {exprs(c)};")
    if special:
        lines.append(f"vu.applyFmacDestAcc(result, {dest}u);")
    else:
        lines.append(f"vu.applyFmacDest(vu.m_state.vf[{fd}], result, {dest}u);")
    return " ".join(lines)


def program_code(idx, name, addr, data):
    out = []
    out.append(f"    static const uint8_t kAotBytes{idx}[{len(data)}] = {{")
    for k in range(0, len(data), 16):
        out.append("        " + ", ".join(f"0x{b:02x}" for b in data[k:k + 16]) + ",")
    out.append("    };")
    end = addr + len(data)
    out.append(f"    // {name}: VU1 0x{addr:04x}-0x{end:04x}, {len(data) // 8} pairs")
    out.append(f"    static constexpr auto kAotBody{idx} = [](VU1Interpreter &vu, const AotArgs &a, auto s2) -> int")
    out.append("    {")
    out.append("        constexpr bool S2 = decltype(s2)::value;")
    out.append("        for (;;)")
    out.append("        {")
    out.append("            if (!(vu.m_cycle < a.budgetEnd && !vu.m_stopRequested))")
    out.append("                return 0;")
    out.append("            const uint32_t pc = vu.m_state.pc;")
    out.append(f"            if (pc < 0x{addr:04x}u || pc >= 0x{end:04x}u || (pc & 7u) != 0u)")
    out.append("                return 0;")
    out.append("            if constexpr (S2)")
    out.append("                s2Commit(vu);")
    out.append("            else")
    out.append("                vu.commitReadyPipelines();")
    out.append("            if (pc + 8u > a.codeSize)")
    out.append("                return 1;")
    out.append("            ++vu1fast::g_runPairs;")
    out.append("            int r = 0;")
    out.append("            switch (pc)")
    out.append("            {")
    stats = {"nop": 0, "special": 0, "generic": 0}
    for off in range(0, len(data), 8):
        lower, upper = struct.unpack_from("<II", data, off)
        pc = addr + off
        code = upper_code(upper)
        if code.startswith("vu.execUpper"):
            stats["generic"] += 1
        elif "applyFmac" in code:
            stats["special"] += 1
        else:
            stats["nop"] += 1
        out.append(f"            case 0x{pc:04x}u: // lower {lower:08x} upper {upper:08x}")
        out.append(f"                r = aotPairX(s2, vu, a, vu.m_decodedCodeCache[{pc // 8}u], [](VU1Interpreter &vu) {{ {code} }});")
        out.append("                break;")
    out.append("            default:")
    out.append("                return 0;")
    out.append("            }")
    out.append("            if (r != 0)")
    out.append("                return r;")
    out.append("        }")
    out.append("    };")
    s3lines, s3stats, s3leaders, s3unsup = vu1_s3.program_s3(idx, name, addr, data, upper_code)
    stats["s3"] = s3stats
    stats["s3_unsup"] = s3unsup
    stats["s3_blocks"] = len(s3leaders)
    out += s3lines
    out.append(f"    static int (*const kAotRun{idx})(VU1Interpreter &, const AotArgs &) = [](VU1Interpreter &vu, const AotArgs &a) -> int")
    out.append("    {")
    out.append("        if (kAotStage == 3)")
    out.append("        {")
    out.append("            static int s3ok = -1;")
    out.append("            if (s3ok < 0)")
    out.append("            {")
    out.append(f"                const int bad = s3CheckFacts(vu, 0x{addr:04x}u, kS3Facts{idx}, {len(data) // 8}u);")
    out.append("                s3ok = bad < 0 ? 1 : 0;")
    out.append("                if (!s3ok)")
    out.append(f"                    std::fprintf(stderr, \"[vu1aot] {name}: stage-3 decode facts differ from the interpreter at pair %d; using stage 2\\n\", bad);")
    out.append("            }")
    out.append("            if (s3ok)")
    out.append(f"                return kS3Run{idx}(vu, a);")
    out.append("        }")
    out.append("        if (!kAotStage2)")
    out.append(f"            return kAotBody{idx}(vu, a, std::false_type{{}});")
    out.append("        s2Enter(vu);")
    out.append(f"        const int r = kAotBody{idx}(vu, a, std::true_type{{}});")
    out.append("        s2Exit(vu);")
    out.append("        return r;")
    out.append("    };")
    return out, stats


def main():
    elf_path, cfg_path, out_dir = sys.argv[1:4]
    elf = open(elf_path, "rb").read()
    progs = []
    off_names = set()
    for line in open(cfg_path):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        # name, then one or more pieces (file offset, VU1 address, size, hash): uploads that sit next to
        # each other in VU1 code memory and are translated (and matched at run time) as one program.
        f = line.split()
        name, rest = f[0], f[1:]
        # "-name": generated but left out of the table (runs in the interpreter); round 32: programs whose
        # stage-3 code the offline differential test found inexact. Keeps the shards unchanged.
        disabled = name.startswith("-")
        name = name.lstrip("-")
        if not rest or len(rest) % 4:
            sys.exit(f"vu1_aot: {name}: expected groups of 4 fields (offset address size hash)")
        addr = None
        data = b""
        for g in range(0, len(rest), 4):
            off, a, size, h = int(rest[g], 16), int(rest[g + 1], 16), int(rest[g + 2]), int(rest[g + 3], 16)
            piece = elf[off:off + size]
            if len(piece) != size or fnv1a(piece) != h:
                sys.exit(f"vu1_aot: {name}: bytes at file offset 0x{off:x} do not match the expected hash (wrong executable?)")
            if addr is None:
                addr = a
            elif a != addr + len(data):
                sys.exit(f"vu1_aot: {name}: piece at 0x{a:04x} does not follow the previous one")
            data += piece
        if len(data) % 8 or addr % 8 or addr + len(data) > 0x4000:
            sys.exit(f"vu1_aot: {name}: bad address/size")
        progs.append((name, addr, data))
        if disabled:
            off_names.add(name)

    # Round 32: one file per shard (compiled separately) plus a table, instead of one file #included inside
    # VU1Interpreter::run(). Each program becomes vu1aot::Vu1AotAccess::prog<idx> (a friend of the interpreter);
    # its bytes are vu1aot::kAotBytes<idx>. Programs are spread over the shards by size.
    hdr = ["// Generated by scripts/vu1_aot.py from SLUS_209.98 at setup time. Derived from the game:",
           "// never commit, upload or put into the patch."]
    nshards = max(1, min(len(progs), int(os.environ.get("VU1_AOT_SHARDS", "24"))))
    shards = [[] for _ in range(nshards)]
    load = [0] * nshards
    table, decls = [], []
    for idx, (name, addr, data) in sorted(enumerate(progs), key=lambda t: -len(t[1][2])):
        lines, st = program_code(idx, name, addr, data)
        assert lines[0].startswith(f"    static const uint8_t kAotBytes{idx}[")
        end = next(i for i, l in enumerate(lines) if l == "    };")
        code = ["extern const uint8_t" + lines[0][len("    static const uint8_t"):]] + [l[4:] for l in lines[1:end]] + ["};"]
        code += [f"template <> int Vu1AotAccess::prog<{idx}>(VU1Interpreter &vu, const AotArgs &a)", "{"]
        code += lines[end + 1:]
        code += [f"    return kAotRun{idx}(vu, a);", "}", ""]
        sh = load.index(min(load))
        load[sh] += len(data)
        shards[sh].append((idx, code))
        print(f"vu1_aot: {name}: {len(data) // 8} pairs (upper: {st['special']} specialised, {st['nop']} NOP, {st['generic']} generic), shard {sh}")
        print(f"vu1_aot: {name}: stage 3: {st['s3_blocks']} blocks, {st['s3']}")
        if st["s3_unsup"]:
            print(f"vu1_aot: {name}: stage 3 leaves to the interpreter: " + ", ".join(f"0x{pc:04x} {why}" for pc, why in st["s3_unsup"]))
    for idx, (name, addr, data) in enumerate(progs):
        if name in off_names:
            print(f"vu1_aot: {name}: left out of the table (marked -)")
            continue
        decls.append(f"extern const uint8_t kAotBytes{idx}[{len(data)}];")
        decls.append(f"template <> int Vu1AotAccess::prog<{idx}>(VU1Interpreter &vu, const Vu1AotAccess::AotArgs &a);")
        table.append(f"    {{0x{addr:04x}u, {len(data)}u, kAotBytes{idx}, \"{name}\", &Vu1AotAccess::prog<{idx}>}},")
    files = {"vu1_aot_table.inc": "\n".join(hdr + ["// Included by ps2_vu1_core.cpp inside namespace vu1aot.", ""] + decls +
                                             ["inline const Vu1AotAccess::AotProgram kAotPrograms[] = {"] + table +
                                             ["};", f"inline constexpr size_t kAotProgramCount = {len(table)};"]) + "\n"}
    for sh, items in enumerate(shards):
        body = hdr + [f"// Shard {sh}: {len(items)} program(s).", '#include "../vu1_aot_shared.h"', "", "namespace vu1aot", "{"]
        for idx, code in sorted(items):
            body += code
        body += ["} // namespace vu1aot"]
        files[f"vu1_aot_shard_{sh:02d}.cpp"] = "\n".join(body) + "\n"
    os.makedirs(out_dir, exist_ok=True)
    for old in os.listdir(out_dir):
        if old.startswith("vu1_aot_") and old not in files:
            os.remove(os.path.join(out_dir, old))
            print(f"vu1_aot: removed {old}")
    for fn, text in files.items():
        path = os.path.join(out_dir, fn)
        try:
            if open(path).read() == text:
                continue
        except OSError:
            pass
        open(path, "w").write(text)
        print(f"vu1_aot: wrote {path}")
    print(f"vu1_aot: {len(progs)} programs in {nshards} shards, {sum(map(len, files.values())) // 1024} KB")


if __name__ == "__main__":
    main()
