#!/usr/bin/env python3
"""Ectocore fork: memory, flash and stack budget report from a build.

Reads the linked ELF (and, if given, a build made with -fstack-usage) and
prints what docs/fork/BUDGETS.md tracks:

  * flash used, RAM sections, heap size, stacks;
  * the biggest RAM symbols (code kept in RAM with __not_in_flash_func and
    static buffers) and the biggest flash tables;
  * the heap objects the firmware allocates at boot, by struct size (needs
    gdb-multiarch: sizes come from the ELF's debug info);
  * functions in flash that the audio core can reach from its callback
    (each one can stall on an XIP cache miss and must not run while flash
    is erased);
  * the worst static stack path from each entry point (with --su).

Usage (see docs/fork/BUDGETS.md for the local build):

  python3 -I dev/fork-budget/budget.py build/_core.elf
  python3 -I dev/fork-budget/budget.py /tmp/build-su/_core.elf --su /tmp/build-su

Nothing here talks to the module. Static stack depth ignores calls through
function pointers, so treat it as a floor for those paths, and a ceiling
for paths it lists that cannot really happen together.
"""
import argparse
import collections
import glob
import re
import shutil
import subprocess

TOOL = "arm-none-eabi-"
HEAP_STRUCTS = [
    # (struct, count, what allocates it)
    ("BeatRepeat", 1, "BREAK 7 beat repeat, main.c"),
    ("TripletRepeat", 1, "BREAK 5 triplet repeat, main.c"),
    ("Comb", 1, "BREAK 6 comb, main.c"),
    ("Ott", 1, "OTT, main.c"),
    ("SaveFile", 1, "save file, lib/savefile.h"),
    ("Sequencer", 48, "3 x 16 sequencers in SaveFile_malloc"),
    ("SampleInfo", 0, "catalogue: one per sample on the card"),
    ("Sample", 0, "catalogue: one per sample on the card"),
    ("*sm_storage", 1, "seek-map state, lib/audio_seek_map.c"),
    ("ResonantFilter", 2, "filters, main.c"),
    ("KnobChange", 5, "knobs, lib/ectocore.h"),
    ("WS2812", 2, "ring LEDs"),
]


def run(args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout


def symbols(elf):
    out = []
    for line in run([TOOL + "nm", "-S", "-C", elf]).splitlines():
        p = line.split(None, 3)
        if len(p) == 4:
            out.append((int(p[0], 16), int(p[1], 16), p[2], p[3]))
    return out


_NM = {}


def addr(syms, name):
    for a, _, _, n in syms:
        if n == name:
            return a
    elf = _NM["elf"]
    if elf not in _NM:
        _NM[elf] = run([TOOL + "nm", elf])
    nm = _NM[elf]
    m = re.search(r"^([0-9a-f]+) \S (%s)$" % re.escape(name), nm, re.M)
    return int(m.group(1), 16) if m else None


def sections(elf):
    sec = {}
    for line in run([TOOL + "size", "-A", elf]).splitlines():
        p = line.split()
        if len(p) == 3 and p[0].startswith("."):
            sec[p[0]] = (int(p[1]), int(p[2]))
    return sec


def callgraph(elf):
    funcs, calls, pushes, cur = {}, collections.defaultdict(set), collections.Counter(), None
    call = re.compile(r"\b(?:bl|blx|b|b\.n|b\.w|b[a-z]{2}(?:\.n|\.w)?)\s+[0-9a-f]+ <([^>+]+)")
    for line in run([TOOL + "objdump", "-d", elf]).splitlines():
        m = re.match(r"^([0-9a-f]{8}) <(.+)>:", line)
        if m:
            cur = m.group(2)
            funcs[cur] = int(m.group(1), 16)
            continue
        if not cur:
            continue
        for c in call.finditer(line):
            calls[cur].add(c.group(1))
        m = re.search(r"\tpush\t\{([^}]*)\}", line)
        if m and cur not in pushes:
            pushes[cur] += 4 * len(m.group(1).split(","))
        m = re.search(r"\tsub\tsp, #(\d+)", line)
        if m:
            pushes[cur] += int(m.group(1))
    return funcs, calls, pushes


def norm(f):
    m = re.match(r"^__(.+)_veneer$", f)
    return m.group(1) if m else f


def reach(calls, root):
    seen, todo = {}, [(root, None)]
    while todo:
        f, parent = todo.pop()
        f = norm(f)
        if f in seen:
            continue
        seen[f] = parent
        todo.extend((c, f) for c in calls.get(f, ()))
    return seen


LIBC = re.compile(r"^(_|__|div|ddiv|fdiv|l\d\d_1|y64|last\d|udiv0|double2|float2|"
                  r"str|mem|tz|env|iswspace|mktime|pico_mktime|datetime_to_tm)")


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("elf")
    ap.add_argument("--su", help="build directory compiled with -fstack-usage")
    ap.add_argument("--top", type=int, default=15)
    a = ap.parse_args()
    _NM["elf"] = a.elf
    syms = symbols(a.elf)
    sec = sections(a.elf)

    flash_end = addr(syms, "__flash_binary_end") or 0
    bss_end = addr(syms, "__bss_end__") or addr(syms, "end")
    heap_limit = addr(syms, "__StackLimit")
    print("== Flash")
    used = flash_end - 0x10000000
    print(f"  image {used:,} B ({used / 1024:.0f} KB) of 2 MB; last 4 KB sector "
          "holds the persistent state (lib/flashmem.h)")
    print(f"  .text {sec.get('.text', (0,))[0]:,}  .rodata {sec.get('.rodata', (0,))[0]:,}")

    print("== RAM (264 KB: 256 KB main + 4 KB scratch X + 4 KB scratch Y)")
    data = sec.get(".data", (0,))[0]
    bss = sec.get(".bss", (0,))[0]
    print(f"  .data {data:,} B (RAM code from __not_in_flash_func + initialised data)")
    print(f"  .bss  {bss:,} B (static buffers)")
    if bss_end and heap_limit:
        heap = heap_limit - bss_end
        print(f"  heap  {heap:,} B ({heap / 1024:.1f} KB), 0x{bss_end:08x}..0x{heap_limit:08x}"
              " (getTotalHeap)")
    top = addr(syms, "__StackTop")
    bottom = addr(syms, "__StackBottom")
    one_top = addr(syms, "__StackOneTop")
    one_bottom = addr(syms, "__StackOneBottom")
    if top and bottom:
        print(f"  core 0 stack {top - bottom:,} B nominal (scratch Y 0x{bottom:08x}..0x{top:08x});"
              f" the {bottom - 0x20041000:,} B below it, down to core 1's stack top, is unused")
    if one_top and one_bottom:
        print(f"  core 1 stack {one_top - one_bottom:,} B (scratch X)")

    ram = sorted((s, t, n) for a_, s, t, n in syms if a_ >= 0x20000000 and s)
    code = [x for x in ram if x[1] in "Tt"]
    print(f"  RAM code total {sum(s for s, _, _ in code):,} B; biggest:")
    for s, t, n in sorted(code, reverse=True)[:a.top]:
        print(f"    {s:7,}  {n}")
    print("  biggest static data:")
    for s, t, n in sorted((x for x in ram if x[1] in "BbDd"), reverse=True)[:a.top]:
        print(f"    {s:7,}  {n}")
    fl = sorted(((s, n) for a_, s, t, n in syms if 0x10000000 <= a_ < 0x20000000 and t in "Rr"),
                reverse=True)
    print("  biggest flash tables:")
    for s, n in fl[:8]:
        print(f"    {s:7,}  {n}")

    gdb = shutil.which("gdb-multiarch") or shutil.which(TOOL + "gdb")
    if gdb:
        print("== Heap objects allocated at boot (sizeof from debug info)")
        out = subprocess.run([gdb, "-batch", "-ex", "set pagination off"] +
                             sum((["-ex", f"p sizeof({s})"] for s, _, _ in HEAP_STRUCTS), []) +
                             [a.elf], capture_output=True, text=True).stdout
        vals = re.findall(r"^\$\d+ = (\d+)", out, re.M)
        total = 0
        for (s, n, what), v in zip(HEAP_STRUCTS, vals):
            v = int(v)
            if n:
                total += v * n
                print(f"  {v * n:7,}  {n} x {s.lstrip('*')} ({v} B): {what}")
            else:
                print(f"  {v:7} B per sample  {s}: {what}")
        print(f"  {total:7,}  fixed objects above (plus audio buffers ~9.7 KB, the catalogue,"
              " the detail arena and ~8 B malloc overhead per block)")
    else:
        print("== (install gdb-multiarch for struct sizes)")

    funcs, calls, pushes = callgraph(a.elf)
    print("== Flash code the audio core can reach from i2s_callback_func")
    r = reach(calls, "i2s_callback_func")
    mine = sorted(f for f in r if f in funcs and funcs[f] < 0x20000000 and not LIBC.match(f))
    print(f"  {len(mine)} project/SDK functions (libc and soft-float helpers left out):")
    line = "   "
    for f in mine:
        if len(line) + len(f) > 96:
            print(line)
            line = "   "
        line += " " + f
    print(line)

    if a.su:
        su = {}
        for f in glob.glob(a.su + "/**/*.su", recursive=True):
            for l in open(f):
                p = l.rstrip("\n").split("\t")
                if len(p) >= 2:
                    name = p[0].split(":")[-1]
                    su[name] = max(su.get(name, 0), int(p[1]))

        def frame(f):
            return su.get(f, su.get(f.split(".")[0], pushes.get(f, 0)))

        memo = {}

        def depth(f, stack=()):
            f = norm(f)
            if f in memo:
                return memo[f]
            if f in stack:
                return 0, []
            best = (0, [])
            for c in calls.get(f, ()):
                d = depth(c, stack + (f,))
                if d[0] > best[0]:
                    best = d
            res = (frame(f) + best[0], [(f, frame(f))] + best[1])
            memo[f] = res
            return res

        print("== Worst static stack path per entry point (bytes; IRQs add on top of core 0)")
        for root in ["input_handling", "sdcard_startup", "i2s_callback_func", "timer_step",
                     "gpio_callback", "dcd_rp2040_irq"]:
            d, path = depth(root)
            print(f"  {root}: {d:,}")
            print("    " + " > ".join(f"{n}({s})" for n, s in path[:10]))
        print("  biggest frames:")
        for n, s in sorted(su.items(), key=lambda x: -x[1])[:10]:
            print(f"    {s:6,}  {n}")


if __name__ == "__main__":
    main()
