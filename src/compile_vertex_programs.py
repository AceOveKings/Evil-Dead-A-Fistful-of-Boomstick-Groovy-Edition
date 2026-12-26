"""Precompile the Xbox vertex programs embedded in the locally supplied XBE."""
import argparse
from collections import defaultdict
from pathlib import Path
import struct


def programs(image):
    result = {}
    for offset in range(0, len(image) - 20, 4):
        signature, count = struct.unpack_from("<HH", image, offset)
        if signature != 0x2078 or not 1 <= count <= 136:
            continue
        code = image[offset + 4:offset + 4 + 16 * count]
        if len(code) != 16 * count:
            continue
        words = list(struct.iter_unpack("<4I", code))
        if all(ins[0] == 0 and bool(ins[3] & 1) == (i == count - 1)
               for i, ins in enumerate(words)):
            result.setdefault(code, words)
    return list(result.values())


def operand(ins, slot):
    _, high, mid, low = ins
    fields = [(high >> 8, high, mid >> 26, mid >> 28),
              (mid >> 25, mid >> 17, mid >> 11, mid >> 13),
              (mid >> 10, mid >> 2, low >> 28, (mid << 2) | (low >> 30))]
    negate, swizzle, mux, register = fields[slot]
    mux &= 3
    register &= 15
    if mux == 1:
        row = f"regs[{register if register <= 12 else 0}].v"
    elif mux == 2:
        row = f"in[{(high >> 9) & 15}]"
    else:
        index = (high >> 13) & 255
        if low & 2:
            row = f"s_const[aot_const_index({index} + a0)]"
        else:
            row = f"s_const[{index if index < 192 else 0}]"
    sign = "-" if negate & 1 else ""
    return "{{" + ", ".join(f"{sign}{row}[{(swizzle >> shift) & 3}]" for shift in (6, 4, 2, 0)) + "}}"


def instruction(ins):
    _, high, _, low = ins
    mac, ilu = (high >> 21) & 15, (high >> 25) & 7
    uses = [bool(mac), mac == 2 or 4 <= mac <= 12, bool(ilu) or mac in (3, 4)]
    args = []
    lines = ["    {"]
    for i, label in enumerate("abc"):
        if uses[i]:
            lines.append(f"        const vec4 {label} = {operand(ins, i)};")
        args.append(label if uses[i] else "zero")
    mac_value = bool(mac and mac != 13 and ((low >> 24) & 15) and ((low >> 20) & 15) <= 12)
    mac_value |= bool(mac and ((low >> 12) & 15) and not (low & 4))
    if mac_value or mac == 13:
        declaration = "vec4 m = " if mac_value else ""
        lines.append(f"        {declaration}run_mac({mac}, {', '.join(args)}, &a0);")
    if ilu:
        lines.append(f"        vec4 u = run_ilu({ilu}, c);")
    dst = (low >> 20) & 15
    for valid, register, mask, source in [(mac and mac != 13, dst, (low >> 24) & 15, 'm'),
                                         (ilu, 1 if mac else dst, (low >> 16) & 15, 'u')]:
        if valid and register <= 12 and mask:
            lines.append(f"        write_masked(regs[{register}].v, &{source}, {mask});")
    mask = (low >> 12) & 15
    if mask:
        addr = (low >> 3) & 255
        val = ('u' if ilu else 'zero') if low & 4 else ('m' if mac else 'zero')
        if low & 0x800 and addr < 13:
            target = f"outregs[{addr}]" if addr else "regs[12].v"
            lines.append(f"        write_masked({target}, &{val}, {mask});")
        elif not low & 0x800 and addr < 192:
            lines.append(f"        if (s_cxt_write) write_masked(s_const[{addr}], &{val}, {mask});")
    return lines + ["    }"]


def generate(shaders):
    lines = ["/* Generated from the local XBE. Included by the NV2A vertex interpreter. */",
             "typedef void (*AotShader)(const float [16][4], Nv2aVshOutput *);",
             "static int aot_const_index(int i) { return (unsigned)i < NV2A_VSH_CONSTANTS ? i : 0; }"]
    lengths = defaultdict(list)
    for index, words in enumerate(shaders):
        lengths[len(words)].append(index)
        lines.append(f"static const uint32_t aot_code_{index}[][4] = {{")
        lines.extend("    {" + ", ".join(f"0x{v:08x}u" for v in ins) + "}," for ins in words)
        lines += ["};", f"static void aot_run_{index}(const float in[16][4], Nv2aVshOutput *out)", "{",
                  "    vec4 regs[13], zero = {{0}};", "    float outregs[13][4];", "    int a0 = 0;",
                  "    vsh_init_regs(regs, &regs[12], outregs);"]
        for ins in words:
            lines.extend(instruction(ins))
        lines.extend(["    vsh_finish(out, &regs[12], outregs);", "}", ""])
    lines += ["static AotShader aot_lookup(const uint32_t code[][4], unsigned count)", "{", "    switch (count) {"]
    for n, entries in sorted(lengths.items()):
        lines.append(f"    case {n}:")
        for i in entries:
            lines.append(f"        if (!memcmp(code, aot_code_{i}, sizeof aot_code_{i})) return aot_run_{i};")
        lines.append("        break;")
    return "\n".join(lines + ["    }", "    return NULL;", "}", ""])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xbe", type=Path)
    parser.add_argument("header", type=Path)
    args = parser.parse_args()
    args.header.write_text(generate(programs(args.xbe.read_bytes())), encoding="utf-8")
