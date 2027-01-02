#!/usr/bin/env python3
"""Ectocore fork: check a firmware build against every recorded build bug.

Each bug found in an earlier build is a scenario in
docs/fork/BUILD_SCENARIOS.md (BS-01, BS-02, ...). This script runs the
automated checks for every scenario and fails if any of them fails, or if a
scenario in the catalogue has no check here (or a check has no entry there).

    python3 test/build_scenarios/run.py                    # source + host checks
    python3 test/build_scenarios/run.py --elf build/_core.elf   # + checks on the build
    python3 test/build_scenarios/run.py --quick            # source checks only

CI runs it with --elf after every firmware build (build-ectocore-beta.yml),
so a build that fails a scenario never reaches the owner. Checks:

  src   reads the source with the v0.3 BETA build's definitions applied to
        #if/#ifdef blocks (lib/cmake/ectocore_compile_definitions_v0.3.cmake);
  host  compiles and runs a host test (gcc or clang with sanitizers);
  elf   reads the linked firmware (arm-none-eabi tools, gdb-multiarch);
  pr    covered by the PR checks into main (build.yml), listed only;
  hw    the owner's hardware smoke test, listed in the release message.

--root runs the checks on another checkout (used to show that a check
catches the build it was written for).
"""
import argparse
import functools
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]

# host test suites that build fork code (test/<name>/run.py); every suite in
# test/ must be listed here or in HOST_SKIP, so a new one is not forgotten
HOST_SUITES = ["audio_source", "bank_metadata", "dsp_loops", "fatfs_seek", "groove",
               "input_detection", "meter", "midi", "oneshot", "sample_cv", "seek_diagnostics",
               "set_index", "slice_mute", "slice_tunnel", "slices", "start_tempo", "startup_playback",
               "trigger_out"]
HOST_SKIP = {  # upstream tooling, not firmware
    "module": "run by BS-32 and BS-35 to BS-39",
    "rack": "VCV Rack plugin (build-rack.yml)",
    "release": "release scripts",
    "sdk_upgrade": "pico-sdk upgrade check (build.yml)",
    "visualizer_build": "visualizer firmware builds (build.yml)",
    "auto_update": "web tool auto update",
    "build_scenarios": "this runner",
}

# Liam's card (19 Dec 2026): 16 banks x 16 samples, banks 9-16 32-slice,
# up to 31 markers a lane. Metadata arena measured/estimated at ~6.8 KB.
CARD_SAMPLES = 256
CARD_ARENA = 6800
AUDIO_BUFFERS = 9700           # audio buffers (docs/fork/BUDGETS.md)
HEAP_MARGIN = 2048             # left free after the startup hold + arena
# (the estimate reads about -3.4 KB for 0.25.0, which was silent on the
# module, and +4.8 KB for 0.25.1, which played: a 2 KB floor tells them
# apart with room for fragmentation)
HEAP_STRUCTS = [  # (struct, count) allocated at boot, as dev/fork-budget
    ("BeatRepeat", 1), ("TripletRepeat", 1), ("Comb", 1), ("Ott", 1),
    ("SaveFile", 1), ("*sm_storage", 1),
    ("ResonantFilter", 2), ("KnobChange", 5), ("WS2812", 2),
    ("Onewiremidi", 1)]
CATALOGUE_STRUCTS = ["SampleInfo", "Sample"]


# ---------------------------------------------------------------- helpers
class Fail(Exception):
    pass


class Skip(Exception):
    pass


def need(cond, msg):
    if not cond:
        raise Fail(msg)


def text(root, rel):
    p = root / rel
    need(p.exists(), f"{rel} is missing")
    return p.read_text(errors="replace")


def cmake_defines(root):
    """Definitions of the v0.3 BETA build (the default build, with MIDI)."""
    src = text(root, "lib/cmake/ectocore_compile_definitions_v0.3.cmake")
    src = re.sub(r"#.*", "", src)
    body = src.split("PRIVATE", 1)[1].split(")", 1)[0]
    d = {}
    for tok in body.split():
        name, _, val = tok.partition("=")
        if re.fullmatch(r"[A-Za-z_]\w*", name):
            d[name] = val or "1"
    d["INCLUDE_MIDI"] = "1"  # the default build; _cpu/_clk leave it out
    d.setdefault("FORK_VERSION_MINOR", "1")
    d.setdefault("FORK_VERSION_PATCH", "1")
    return d


def _eval_if(expr, defs):
    e = re.sub(r"//.*|/\*.*?\*/", "", expr)
    e = re.sub(r"defined\s*\(\s*(\w+)\s*\)|defined\s+(\w+)",
               lambda m: "1" if (m.group(1) or m.group(2)) in defs else "0", e)

    def ident(m):
        n = m.group(0)
        if n in defs:
            v = defs[n]
            return v if re.fullmatch(r"-?\d+|0x[0-9a-fA-F]+", v) else "1"
        return "0"
    e = re.sub(r"\b[A-Za-z_]\w*\b", ident, e)
    e = e.replace("&&", " and ").replace("||", " or ")
    e = re.sub(r"!(?!=)", " not ", e)
    try:
        return bool(eval(e, {"__builtins__": {}}))
    except Exception:
        return None  # unknown: keep both branches


def active(root, rel, defs=None):
    """The file with lines outside active #if branches blanked (line numbers
    kept). Unknown conditions keep both branches."""
    defs = cmake_defines(root) if defs is None else defs
    out, stack = [], []  # stack of [taking, taken_any, parent_on]
    on = True
    for line in text(root, rel).splitlines():
        s = line.strip()
        m = re.match(r"#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)", s)
        if m:
            kw, rest = m.group(1), m.group(2).strip()
            if kw in ("ifdef", "ifndef", "if"):
                if kw == "ifdef":
                    c = rest.split()[0] in defs if rest else None
                elif kw == "ifndef":
                    c = (rest.split()[0] not in defs) if rest else None
                else:
                    c = _eval_if(rest, defs)
                take = True if c is None else c
                stack.append([take, c is not False and take, on])
                on = on and take
            elif kw == "elif" and stack:
                top = stack[-1]
                c = _eval_if(rest, defs)
                take = (not top[1]) if c is not None else True
                take = take and (c is None or c)
                top[0] = take
                top[1] = top[1] or (c is True)
                on = top[2] and take
            elif kw == "else" and stack:
                top = stack[-1]
                top[0] = not top[1] or top[1] is None
                on = top[2] and top[0]
            elif kw == "endif" and stack:
                on = stack.pop()[2]
            out.append("")
            continue
        out.append(line if on else "")
    return "\n".join(out)


def strip_comments(src):
    src = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), src, flags=re.S)
    return re.sub(r"//[^\n]*", "", src)


def func_body(src, name):
    """Body of the first definition of `name` (handles __not_in_flash_func)."""
    src = strip_comments(src)
    pat = re.compile(r"^[^\n;{}()]*\b(?:__not_in_flash_func\s*\(\s*)?%s\s*\)?\s*\([^;{]*\)\s*\{"
                     % re.escape(name), re.M)
    m = pat.search(src)
    need(m, f"function {name}() not found")
    i, depth = m.end(), 1
    while depth and i < len(src):
        depth += {"{": 1, "}": -1}.get(src[i], 0)
        i += 1
    return src[m.end():i - 1]


def sources(root):
    files = [root / "main.c"] + sorted((root / "lib").glob("*.h")) + \
        sorted((root / "lib").glob("*.c"))
    return [f for f in files if f.exists()]


def tool(name):
    p = shutil.which(name)
    if not p:
        raise Skip(f"{name} not installed")
    return p


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


_CC = None


def host_cc():
    """A C compiler whose sanitizers link: clang (CI), else gcc through a
    wrapper (Ubuntu's fortified glibc trips -Werror=format-truncation in
    upstream's printf_sysex)."""
    global _CC
    if _CC:
        return _CC
    if os.environ.get("CC"):
        _CC = os.environ["CC"]
        return _CC
    d = Path(tempfile.mkdtemp(prefix="bs-cc-"))
    (d / "t.c").write_text("int main(void){return 0;}\n")
    for cc in ("clang", "gcc"):
        if shutil.which(cc) and run([cc, "-fsanitize=address,undefined", str(d / "t.c"),
                                     "-o", str(d / "t")]).returncode == 0:
            if cc == "gcc":
                w = d / "cc"
                w.write_text('#!/bin/sh\nexec gcc -Wno-error=format-truncation "$@"\n')
                w.chmod(0o755)
                _CC = str(w)
            else:
                _CC = cc
            return _CC
    raise Skip("no C compiler with working sanitizers")


_HOST = {}


def host_suite(root, name):
    key = (str(root), name)
    if key not in _HOST:
        env = dict(os.environ, CC=host_cc())
        r = run([sys.executable, f"test/{name}/run.py"], cwd=root, env=env, timeout=900)
        _HOST[key] = (r.returncode, (r.stdout + r.stderr)[-1500:])
    code, out = _HOST[key]
    if code and re.search(r"(crossfade4_441|fuzz|resonantfilter_data|sinewaves2|"
                          r"transfer_saturate2)\.h: No such file", out):
        out += "\n(generated headers missing: build the firmware first)"
    need(code == 0, f"host suite test/{name} failed:\n{out}")


# ------------------------------------------------------------ the checks
CHECKS = {}  # id -> [(kind, description, fn)]


def check(sid, kind, desc):
    def wrap(fn):
        CHECKS.setdefault(sid, []).append((kind, desc, fn))
        return fn
    return wrap


def listed(sid, kind, desc):
    CHECKS.setdefault(sid, []).append((kind, desc, None))


# BS-01 -----------------------------------------------------------------
@check("BS-01", "src", "main() makes the global ws2812 on the Ectocore")
def _(root, a):
    body = func_body(active(root, "main.c"), "main")
    need(re.search(r"\bws2812\s*=\s*WS2812_new\s*\(", body),
         "main() no longer assigns ws2812 on the v0.3 build: set_cv_start_stop() "
         "and break_set() would draw through NULL (the 0.25.2 boot crash)")


@check("BS-01", "elf", "the firmware's main() calls WS2812_new")
def _(root, a):
    if not a.elf:
        raise Skip("no --elf")
    od = tool("arm-none-eabi-objdump")
    dis = run([od, "-d", "--no-show-raw-insn", "--disassemble=main", a.elf]).stdout
    need("<main>:" in dis, "main not found in the ELF")
    need(re.search(r"\bbl\s+[0-9a-f]+ <WS2812_new>", dis),
         "main() in the build never calls WS2812_new: the global ws2812 stays NULL")


listed("BS-01", "hw", "H1: boot shows the version, ring not stuck red, sound plays")


# BS-02 -----------------------------------------------------------------
def startup_hold(root):
    """Bytes startup holds back while it reserves the metadata arena."""
    src = strip_comments(active(root, "lib/sdcard_startup.h"))
    m = re.findall(r"startup_hold\s*=\s*(\d+)", src) or \
        re.findall(r"startup_reserve\s*=\s*malloc\s*\(\s*(\d+)\s*\)", src)
    need(m, "the startup hold was not found in lib/sdcard_startup.h")
    return m


@check("BS-02", "src", "startup holds at most 8 KB back on the Ectocore")
def _(root, a):
    src = strip_comments(active(root, "lib/sdcard_startup.h"))
    m = startup_hold(root)
    need(all(int(v) <= 8192 for v in m),
         f"startup hold {m} B: 16 KB left no room for a full card's arena (0.25.0)")


@check("BS-02", "elf", f"heap left with the owner's card ({CARD_SAMPLES} samples, "
                       f"{CARD_ARENA} B arena) after the hold >= {HEAP_MARGIN} B")
def _(root, a):
    if not a.elf:
        raise Skip("no --elf")
    nm = run([tool("arm-none-eabi-nm"), a.elf]).stdout
    sym = {n: int(v, 16) for v, _, n in re.findall(r"^([0-9a-f]+) (\S) (\S+)$", nm, re.M)}
    end = sym.get("__bss_end__") or sym.get("end")
    heap = sym["__StackLimit"] - end
    gdb = shutil.which("gdb-multiarch") or shutil.which("arm-none-eabi-gdb")
    if not gdb:
        raise Skip("gdb-multiarch not installed (struct sizes)")
    names = [s for s, _ in HEAP_STRUCTS] + CATALOGUE_STRUCTS
    out = run([gdb, "-batch", "-ex", "set pagination off"] +
              sum((["-ex", f"p sizeof({s})"] for s in names), []) + [a.elf]).stdout
    vals = [int(v) for v in re.findall(r"^\$\d+ = (\d+)", out, re.M)]
    need(len(vals) == len(names), f"gdb gave {len(vals)} of {len(names)} struct sizes")
    size = dict(zip(names, vals))
    fixed = sum(size[s] * n for s, n in HEAP_STRUCTS)
    catalogue = CARD_SAMPLES * (sum(size[s] for s in CATALOGUE_STRUCTS) + 16)
    hold = max(int(v) for v in startup_hold(root))
    # the 48 save-file sequencers: one static record on the Ectocore since
    # 0.25.2, 48 heap blocks before
    sf = func_body(active(root, "lib/savefile.h"), "SaveFile_malloc")
    seq = 48 if "Sequencer_malloc" in sf else 0
    out = run([gdb, "-batch", "-ex", "p sizeof(Sequencer)", a.elf]).stdout
    fixed += seq * int(re.findall(r"= (\d+)", out)[0])
    left = heap - fixed - AUDIO_BUFFERS - catalogue - CARD_ARENA - hold
    a.notes.append(f"BS-02 heap {heap:,} B, boot objects {fixed:,} (sequencers {seq}), "
                   f"buffers {AUDIO_BUFFERS:,}, catalogue {catalogue:,}, "
                   f"arena {CARD_ARENA:,}, hold {hold:,}: {left:,} B left")
    need(left >= HEAP_MARGIN,
         f"only {left:,} B left at boot with the owner's card (need {HEAP_MARGIN:,}): "
         "a boot allocation can fail and the module stays silent (0.25.0)")


listed("BS-02", "hw", "H1/H2: power on with the full card; bank 1 and a bank 9-16 play")


# BS-03 -----------------------------------------------------------------
@check("BS-03", "src", "flash is written only by the parked save on a stop")
def _(root, a):
    for f in sources(root):
        rel = str(f.relative_to(root))
        src = strip_comments(active(root, rel))
        if rel != "lib/persistent_state.h" and rel != "lib/flashmem.h":
            need(not re.search(r"\b(write_struct_to_flash|flash_range_erase|"
                               r"flash_range_program)\s*\(", src),
                 f"{rel} writes flash directly; only lib/persistent_state.h may")
        for m in re.finditer(r"\bPersistentState_save\s*\(", src):
            if rel == "lib/persistent_state.h":
                continue
            need(rel == "lib/fork_set_swap.h",
                 f"{rel}:{src[:m.start()].count(chr(10)) + 1} saves the bank/sample "
                 "outside fork_state_save_service (flash erased while the audio core "
                 "runs: freeze on a stop, 0.15.0 / 0.25.1)")
    body = func_body(active(root, "lib/fork_set_swap.h"), "fork_state_save_service")
    save = body.find("PersistentState_save")
    hold = body.find("fork_core1_hold")
    need(save > 0 and 0 <= hold < save,
         "fork_state_save_service no longer parks the audio core before the save")
    need("playback_stopped" in body[:save], "the save no longer waits for a stop")


@check("BS-03", "src", "a MIDI stop never saves to flash")
def _(root, a):
    body = func_body(active(root, "lib/midicallback.h"), "midi_stop")
    need(re.search(r"ecto_stop_skip_state_save\s*=\s*true", body),
         "midi_stop() no longer skips the bank/sample save (0.15.0 crash on MIDI stop)")


@check("BS-03", "host", "test/set_index (the parked save in test_swap.c)")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    host_suite(root, "set_index")


listed("BS-03", "hw", "H3: 20 Performer start/stops and 5 TAP+MULT stops while playing")


# BS-04 -----------------------------------------------------------------
@check("BS-04", "src", "MIDI clock/start/stop out go through the main-loop queue")
def _(root, a):
    src = active(root, "lib/midi_comm.h")
    for fn in ("send_midi_clock", "send_midi_start", "send_midi_stop"):
        body = func_body(src, fn)
        need("midi_rt_enqueue" in body or "zv_realtime_enqueue" in body,
             f"{fn}() no longer queues for the main loop")
        need(not re.search(r"\btud_\w+\s*\(", body),
             f"{fn}() calls TinyUSB directly; it runs in interrupts (0.15.0 hang)")
    need(re.search(r"\btud_midi_packet_write\b", func_body(src, "midi_rt_flush")),
         "midi_rt_flush() no longer sends the queue")


@check("BS-04", "host", "test/midi (queue, CC 0, service loop)")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    host_suite(root, "midi")


# BS-05 -----------------------------------------------------------------
@check("BS-05", "src", "no MIDI path reboots into the loader on the Ectocore except SysEx")
def _(root, a):
    src = strip_comments(active(root, "lib/midi_comm.h"))
    i = src.find("midi_buffer[1] == 0")
    if i >= 0:
        seg = src[i:i + 600]
        r, b = seg.find("return"), seg.find("reset_usb_boot")
        need(b < 0 or 0 <= r < b, "CC 0 on channel 1 reaches reset_usb_boot (0.15.0)")


@check("BS-05", "host", "test/midi asserts CC 0 does not reset on the Ectocore")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    host_suite(root, "midi")


# BS-06 -----------------------------------------------------------------
@check("BS-06", "src", "MIDI start, stop and clock run with interrupts held off")
def _(root, a):
    src = active(root, "lib/midicallback.h")
    for fn in ("midi_start", "midi_stop", "midi_timing"):
        body = func_body(src, fn)
        need("save_and_disable_interrupts" in body and "restore_interrupts" in body,
             f"{fn}() can interleave with the clock interrupt and the timer (0.15.0)")


# BS-07 / BS-09 ---------------------------------------------------------
def din_test(root):
    d = Path(tempfile.mkdtemp(prefix="bs-din-"))
    exe = d / "din"
    r = run([host_cc(), "-std=c11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
             "-Wno-unused-function", "-fsanitize=address,undefined",
             f"-I{HERE / 'stubs'}", f"-I{root / 'lib'}", str(HERE / "test_din_midi.c"),
             "-o", str(exe)])
    need(r.returncode == 0, "test_din_midi.c does not compile:\n" + r.stderr[-1200:])
    r = run([str(exe)], timeout=60)
    return r.returncode, r.stdout + r.stderr


_DIN = {}


def din(root, tag):
    if str(root) not in _DIN:
        _DIN[str(root)] = din_test(root)
    code, out = _DIN[str(root)]
    mine = [l for l in out.splitlines() if l.startswith("FAIL: " + tag)]
    need(code == 0 or not mine, "\n".join(mine) or out[-800:])
    if code != 0 and not any(l.startswith("FAIL") for l in out.splitlines()):
        raise Fail(out[-800:])


@check("BS-07", "host", "test_din_midi.c: CCs, running status, split messages on the jack")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    din(root, "BS-07")


@check("BS-09", "host", "test_din_midi.c: noise dropped for 300 ms, then reads again")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    din(root, "BS-09")


listed("BS-07", "hw", "H5: CC 18 and CC 85 from the Performer act")
listed("BS-09", "hw", "H4: wiggle the MIDI plug while playing: no racing slices")


# BS-08 -----------------------------------------------------------------
@check("BS-08", "src", "each MIDI step sets the clock-stop wait")
def _(root, a):
    body = func_body(active(root, "lib/midicallback.h"), "midi_timing")
    need(re.search(r"clock_in_diff_2x\s*=\s*[^;]*\bstep\b", body),
         "midi_timing() no longer sets clock_in_diff_2x from the step: silent at "
         "power-on with MIDI, and a pulled cable keeps stepping (0.18.0)")
    src = strip_comments(active(root, "lib/ectocore.h"))
    need(re.search(r"clock_in_last_time\)\s*>\s*2\s*\*\s*clock_in_diff_2x", src),
         "the clock stop no longer reads clock_in_diff_2x")


listed("BS-08", "hw", "H4: power on with the Performer running (sound); pull the cable "
                      "(stops, TAP plays on)")


# BS-10 -----------------------------------------------------------------
@check("BS-10", "src", "core 0 stack is 4 KB in the v0.3 build")
def _(root, a):
    d = cmake_defines(root)
    v = d.get("PICO_STACK_SIZE")
    need(v and int(v, 0) >= 0x1000, f"PICO_STACK_SIZE {v}: the 2 KB default overflows "
         "(worst path ~3.3 KB, 0.25.2 audit)")


@check("BS-10", "elf", "the linked core 0 stack is at least 4 KB")
def _(root, a):
    if not a.elf:
        raise Skip("no --elf")
    nm = run([tool("arm-none-eabi-nm"), a.elf]).stdout
    sym = {n: int(v, 16) for v, _, n in re.findall(r"^([0-9a-f]+) (\S) (\S+)$", nm, re.M)}
    size = sym["__StackTop"] - sym["__StackBottom"]
    need(size >= 0x1000, f"core 0 stack {size} B")


# BS-11 -----------------------------------------------------------------
@check("BS-11", "elf", "the ELF is a fresh build of this tree, with its FORK_VERSION")
def _(root, a):
    if not a.elf:
        raise Skip("no --elf")
    elf = Path(a.elf)
    ver = (root / "FORK_VERSION").read_text().strip()
    data = elf.read_bytes()
    need(re.search(rb"(?<![\d.])" + re.escape(ver.encode()) + rb"(?![\d.])", data),
         f"FORK_VERSION {ver} is not in the ELF: stale build")
    t = elf.stat().st_mtime
    newer = [str(f.relative_to(root)) for f in sources(root) if f.stat().st_mtime > t + 1]
    need(not newer, "sources changed after the build: " + ", ".join(newer[:5]))


listed("BS-11", "pr", "the firmware compiles before it is pushed (0.23.0 failed in CI)")


# BS-12 -----------------------------------------------------------------
@check("BS-12", "host", "every fork host test suite passes")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    present = {p.parent.name for p in (root / "test").glob("*/run.py")}
    present |= {p.name for p in (root / "test").iterdir()
                if p.is_dir() and any(p.glob("*.c"))} - {"rack", "build_scenarios"}
    new = sorted(present - set(HOST_SUITES) - set(HOST_SKIP))
    need(not new, f"test suites not run by the scenarios: {new}: add them to "
         "HOST_SUITES (or HOST_SKIP with a reason) in test/build_scenarios/run.py")
    bad = []
    for s in HOST_SUITES:
        if (root / "test" / s / "run.py").exists():
            try:
                host_suite(root, s)
            except Fail as e:
                bad.append(str(e))
    need(not bad, "\n".join(bad))


# BS-13 -----------------------------------------------------------------
listed("BS-13", "pr", "build.yml builds every upstream target on each PR into main "
                      "(0.17.1: the fork's OTT broke the zeptocore build)")


# BS-14 -----------------------------------------------------------------
@check("BS-14", "src", "the beat repeat runs once per block, not once per stream")
def _(root, a):
    src = active(root, "lib/audio_callback.h")
    need("BeatRepeat_process" not in func_body(src, "process_source_fx"),
         "process_source_fx() runs the beat repeat: twice per slice jump (0.8.1 chop)")
    need(len(re.findall(r"BeatRepeat_process\s*\(", strip_comments(src))) >= 1,
         "the beat repeat is no longer run per block")


# BS-15 -----------------------------------------------------------------
@check("BS-15", "src", "slice jump fades stay short (<= 1 ms in, <= 2 ms out)")
def _(root, a):
    fin = re.search(r"#define\s+SLICE_FADE_IN\s+(\d+)", text(root, "lib/slice_fade.h"))
    fout = re.search(r"#define\s+SLICE_FADE_OUT\s+(\d+)", text(root, "lib/slice_fade.h"))
    need(fin and fout, "SLICE_FADE_IN/OUT not found")
    need(int(fin.group(1)) <= 44 and int(fout.group(1)) <= 88,
         f"fades {fin.group(1)}/{fout.group(1)} samples: a whole-block crossfade "
         "flattened every repeated hit (0.7.1)")


# BS-16 -----------------------------------------------------------------
@check("BS-16", "src", "a sample switch on a slice jump happens in that block")
def _(root, a):
    src = strip_comments(active(root, "lib/audio_callback.h"))
    need(re.search(r"\bslice_switch_phase\s*\(\s*\n?\s*audio_next_bank", src) or
         re.search(r"switch_phase\s*=\s*slice_switch_phase\s*\(", src),
         "the in-block switch (0.8.1) is gone: the tunnel loses its hits")


@check("BS-16", "host", "test/slice_tunnel")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    host_suite(root, "slice_tunnel")


# BS-17 -----------------------------------------------------------------
@check("BS-17", "src", "external clock pulse maps to the slice it falls in")
def _(root, a):
    src = strip_comments(active(root, "main.c"))
    bar = root / "lib/break_bar.h"  # since 0.29.0 in break_bar_step()
    moved = "break_bar_step(clk_ticks" in src and re.search(
        r"return\s*\(ticks\s*\+\s*tol\)\s*/\s*slice", bar.read_text())
    need(moved or re.search(r"\(\s*clk_ticks\s*\+\s*clk_tol\s*\)\s*/\s*clk_slice", src),
         "the 0.13.3 pulse-to-slice mapping (floor plus tolerance) is gone: loops "
         "of 2-pulse slices run a pulse early")


# BS-18 -----------------------------------------------------------------
@check("BS-18", "src", "the withdrawn 0.13.1 clock-start shift stays out")
def _(root, a):
    for f in sources(root):
        need("clock_restart_unplayed" not in strip_comments(f.read_text(errors="replace")),
             f"{f.relative_to(root)} brings back clock_restart_unplayed (0.13.1: loop "
             "a pulse late)")


# BS-19 -----------------------------------------------------------------
@check("BS-19", "src", "the OTT has no lookahead (0.6.1 squashed hits)")
def _(root, a):
    src = strip_comments(active(root, "lib/ott.h"))
    need(not re.search(r"\b(OTT_LOOK\w*|look(ahead)?(_\w+)?)\b", src, re.I),
         "the OTT has a lookahead again (0.6.1 squashed hits by 13 dB)")


listed("BS-19", "hw", "an OTT change needs dev/fork-sim/ott5.py and a listen (AGENTS.md)")


# BS-20 -----------------------------------------------------------------
@check("BS-20", "src", "repeat-type BREAK edits share the short length rule")
def _(root, a):
    src = strip_comments(active(root, "lib/break_knob.h"))
    need(len(re.findall(r"break_repeat_slices\s*\(", src)) >= 2,
         "break_knob.h no longer uses break_repeat_slices() (0.12.0: edits far too long)")


# BS-21 -----------------------------------------------------------------
@check("BS-21", "src", "the Amen meter notices a change of beat unit alone")
def _(root, a):
    body = func_body(active(root, "lib/amen_turing.h"), "AmenTuring_meter")
    need("break_bar_unit" in body.split("return", 1)[0],
         "AmenTuring_meter() ignores the beat unit: 4/4 to 8/8 kept a stale meter")


# BS-22 -----------------------------------------------------------------
@check("BS-22", "src", "the SAMPLE knob switches at once; boot version 2 s a number, twice")
def _(root, a):
    src = strip_comments(active(root, "lib/ectocore.h"))
    for m in re.finditer(r"ecto_select_pending\s*=\s*([^;]+);", src):
        need(m.group(1).strip() == "-1",
             "a knob change waits for beat 1 again (0.20.0, rejected by the owner)")
    raw = text(root, "lib/ectocore.h")
    ph = re.search(r"#define\s+FORK_VERSION_PHASE_US\s+(\d+)", raw)
    ps = re.search(r"#define\s+FORK_VERSION_PASSES\s+(\d+)", raw)
    need(ph and int(ph.group(1)) >= 2000000 and ps and int(ps.group(1)) >= 2,
         "the boot version display is faster than 2 s a number, twice (0.20.0)")


listed("BS-22", "hw", "H1: the version can be read; turning SAMPLE switches at once")


# BS-23 -----------------------------------------------------------------
@check("BS-23", "src", "trig out follows the rendered audio blocks")
def _(root, a):
    audio = strip_comments(active(root, "lib/audio_callback.h"))
    m = re.search(r"\bTrigOut_block\s*\([^;]*\bphases\[0\][^;]*\bphase_jumped\b", audio)
    need(m, "the audio callback does not look for hits in the block it renders: a "
         "jump to a slice loses the kick at its start (0.27.0)")
    need(m.start() < audio.index("phases[head] +="),
         "the hits are looked for after the block has moved on")
    step = func_body(active(root, "main.c"), "timer_step")
    need("ecto_trig_step" in step, "the timer no longer turns hits into pulses")
    need("transient_num_1" not in step,
         "the play-position detector is back in the Ectocore build (0.27.0)")


@check("BS-23", "host", "test/trigger_out: every kick played triggers once, no strays")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    # this checkout's test, on the detector of the one being checked
    r = run([sys.executable, str(ROOT / "test/trigger_out/run.py"), "--root", str(root),
             "--only", "pulses"],
            env=dict(os.environ, CC=host_cc()), timeout=300)
    need(r.returncode == 0, "\n".join((r.stdout + r.stderr).splitlines()[-6:]))


listed("BS-23", "hw", "H6: triggers stay with the kicks you hear, AMEN and BREAK up")


# BS-24 -----------------------------------------------------------------
@check("BS-24", "src", "trig out takes each hit through the effects")
def _(root, a):
    audio = strip_comments(active(root, "lib/audio_callback.h"))
    # in the order of the audio itself, each step before or after its effect
    steps = [r"\bTrigOut_begin\s*\(", r"\bTrigOut_block\s*\(",
             r"\bTrigOut_repeat\s*\([^;]*;[^;]*\bBeatRepeat_process\s*\(beatrepeat, values",
             r"\bTripletRepeat_process\s*\(", r"\bTrigOut_level\s*\([^;]*\bdo_fade_out\b",
             r"\bTrigOut_finish\s*\("]
    at = 0
    for s in steps:
        m = re.compile(s).search(audio, at)
        need(m, f"{s} is missing or out of order: hidden hits trigger (0.28.0)")
        at = m.start()
    need(len(re.findall(r"(?<!\w)BeatRepeat_process\s*\(", audio)) ==
         len(re.findall(r"\bTrigOut_repeat\s*\(", audio)),
         "a beat repeat runs without telling the trigger output (0.28.0)")


@check("BS-24", "host", "test/trigger_out: under the effects, triggers match the kicks heard")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    r = run([sys.executable, str(ROOT / "test/trigger_out/run.py"), "--root", str(root),
             "--only", "effects"],
            env=dict(os.environ, CC=host_cc()), timeout=300)
    need(r.returncode == 0, "\n".join((r.stdout + r.stderr).splitlines()[-6:]))


listed("BS-24", "hw", "H6: no triggers while a repeat has no kick in it")


# BS-25 -----------------------------------------------------------------
@check("BS-25", "src", "CC 85, 86, 87 and 102 mean what WITCHLETS sends")
def _(root, a):
    g = strip_comments(text(root, "lib/globals.h"))
    midi = strip_comments(active(root, "lib/midicallback.h"))
    num = {n: int(v) for n, v in re.findall(r"cc_fork_(\w+)\s*=\s*(\d+)", g)}
    need(num.get("bar_unit") == 86 and num.get("bar_groups") == 87 and
         num.get("bar_beats") == 85,
         "CC 86 is not the bottom number and CC 87 the grouping: WITCHLETS' 7/8 "
         "reads as 7/4, and its 4/4 keeps one downbeat in four clean (0.28.1)")
    need(re.search(r"case cc_fork_slice_mute:\s*if \(value >= 1 && value <= "
                   r"MIDI_PHRASE_BARS\)[^}]*midi_bar_downbeat[^}]*break;", midi),
         "CC 102 = 1-4, sent on every downbeat, brings muted slices back (0.28.1)")


@check("BS-25", "host", "test/meter: every signature and grouping WITCHLETS sends")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    host_suite(root, "meter")


listed("BS-25", "hw", "H7: 7/8 from WITCHLETS keeps its beat 1 with BREAK and AMEN up")


# BS-26 -----------------------------------------------------------------
@check("BS-26", "src", "every bar on a clock starts a slice, and CC 102 sets the bar right")
def _(root, a):
    need("break_bar_step(" in strip_comments(active(root, "main.c")),
         "main.c counts slices straight through a bar that is not whole slices: in "
         "7/8 with 1/4 slices every other downbeat falls inside one (0.28.1)")
    need((root / "lib/midi_bar.h").exists() and
         "midi_bar_clock(" in func_body(active(root, "lib/midicallback.h"), "midi_timing"),
         "the bar is counted from Start alone: a lost clock or a change of time "
         "signature leaves every later downbeat wrong (0.28.1)")


listed("BS-26", "hw", "H7: change the time signature while playing: the loop follows on beat 1")


# BS-27 -----------------------------------------------------------------
@check("BS-27", "src", "self-timed effects end before a slice the bar cuts short")
def _(root, a):
    knob = strip_comments(active(root, "lib/break_knob.h"))
    msg = ("in 7/8 with 1/4 slices %s runs on over the next beat 1 after the "
           "bar's short last slice (0.29.0)")
    short = re.search(r"\(effect == 4 \|\| effect == 9\) && break_bar_short\(first\)", knob)
    need(re.search(r"break_stretch_slices =\s*break_bar_clip_timed\(", knob) and
         short, msg % "a time stretch")
    need(len(re.findall(r"break_rhythm_max_slices =\s*break_bar_clip_timed\(", knob)) ==
         len(re.findall(r"break_rhythm_max_slices =", knob)) > 0 and
         short, msg % "a rhythmic edit")
    need(re.search(r"!break_bar_short\(0\)[^{]*\{[^}]*break_bar_clip_timed\(slices, 0"
                   r"[^}]*RetrigExtreme_start", knob, re.S), msg % "an extreme retrigger")


@check("BS-27", "host", "test/meter: timed effects in cut bars")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    host_suite(root, "meter")


listed("BS-27", "hw", "H7: 7/8 with a break in 1/4 slices: beat 1 has its attack with BREAK up")


# BS-28 -----------------------------------------------------------------
@check("BS-28", "src", "AMEN picks slices and plays them from their start")
def _(root, a):
    body = func_body(active(root, "lib/globals.h"), "do_update_phase_from_beat_current")
    need(re.search(r"slice = AmenTuring_slice\(", body) and
         re.search(r"->slice_start\[slice\]", body),
         "AMEN no longer jumps to the start of a slice it picks")


@check("BS-28", "host", "a planned AMEN cuts only on hits: none doubled, none clipped (before 0.33.0: only where the slices do)")
def _(root, a):
    plan = root / "lib/groove_plan.h"
    if not plan.exists():
        return  # no planner: AMEN has nothing but slices to pick (src)
    if (root / "lib/groove_compose.h").exists():
        if a.quick:
            raise Skip("--quick")
        d = Path(tempfile.mkdtemp(prefix="bs-28-"))
        r = run([host_cc(), "-std=gnu11", "-O2", f"-I{root / 'lib'}",
                 str(HERE / "amen_hits.c"), "-o", str(d / "t"), "-lm"])
        need(r.returncode == 0, "amen_hits.c does not build:\n" + r.stderr[-800:])
        r = run([str(d / "t")])
        need(r.returncode == 0, "hits doubled or clipped\n" + r.stdout[-400:])
        return
    if a.quick:
        raise Skip("--quick")
    d = Path(tempfile.mkdtemp(prefix="bs-28-"))
    r = run([host_cc(), "-std=gnu11", "-O1", f"-I{root / 'lib'}",
             *(["-DTEMPO"] if "GroovePlan_tempo" in plan.read_text() else []),
             str(HERE / "amen_whole_slices.c"), "-o", str(d / "t")])
    need(r.returncode == 0, "amen_whole_slices.c does not build:\n" + r.stderr[-800:])
    r = run([str(d / "t")])
    need(r.returncode == 0, "AMEN cuts inside a slice: doubled and clipped hits "
         "(0.31.0, 0.31.2)\n" + r.stdout[-400:])


@check("BS-28", "host", "test/slices: 1/8 slices made by the tool have no strike close before the cut")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    if (root / "dev/fork-slices/slices.py").exists():
        host_suite(root, "slices")


listed("BS-28", "hw", "H8: AMEN at 12, 2 o'clock and right at 200 BPM, half-bar slices and clean 1/8 ones, 4/4 and 7/8: no doubled, clipped or chopped hits")


# BS-29 -----------------------------------------------------------------
@check("BS-29", "src", "the stop save waits only after a failed try")
def _(root, a):
    if not (root / "lib/fork_set_swap.h").exists():
        return
    body = func_body(active(root, "lib/fork_set_swap.h"), "fork_state_save_service")
    need(re.search(r"fork_state_save_tries > 0 &&\s*\(int32_t\)\(time_us_32\(\) - fork_state_save_retry_us\) < 0", body),
         "36 minutes after power-on a stop no longer saves the bank and sample")


@check("BS-29", "host", "test/set_index at power-on, 40 minutes later and as the timer wraps")
def _(root, a):
    if a.quick:
        raise Skip("--quick")
    need("TIME_AT" in (root / "test/set_index/run.py").read_text(),
         "test/set_index runs only at the PC's own uptime")
    host_suite(root, "set_index")


listed("BS-29", "hw", "H1: after 40 minutes on, change the sample, stop, power off and on: it comes back")


# BS-30 -----------------------------------------------------------------
@check("BS-30", "host", "each effect alone on a rune is heard, in 4/4 and 7/8")
def _(root, a):
    if not (root / "lib/groove_compose.h").exists():
        return  # the old BREAK plays them one by one
    if a.quick:
        raise Skip("--quick")
    model = root / "dev/fork-sim/groove.py"
    need("--runes" in model.read_text(), "the model has no check of single effects")
    r = subprocess.run([sys.executable, str(model), "--runes"], capture_output=True, text=True,
                       env={**os.environ, "CC": host_cc()})
    need(r.returncode == 0, "an effect is hardly heard alone\n" + r.stderr[-500:])


listed("BS-30", "hw", "H9: runes with few effects on: each is heard within a few phrases")


# BS-31 -----------------------------------------------------------------
@check("BS-31", "src", "jumps by the phrase are timed for the file's read-ahead")
def _(root, a):
    if not (root / "lib/groove.h").exists():
        return  # no jumps by the phrase (the old AMEN's still lose it: see the scenario)
    src = strip_comments(active(root, "lib/groove.h"))
    need(re.search(r"groove_blocks\(320 \+ groove_ahead_q8\)", src) and
         re.search(r"ahead = latency_factor > 0 \?", src) and "groove_ahead_q8 = ahead;" in src,
         "a jump is published without the 28 ms the audio core reads ahead: it begins inside its hit")


@check("BS-31", "host", "every hit is struck whole with the file read 28 ms ahead, as on the module")
def _(root, a):
    if not (root / "lib/groove_compose.h").exists():
        return
    if a.quick:
        raise Skip("--quick")
    # this checkout's test on that one's firmware: older tests had no read-ahead
    d = Path(tempfile.mkdtemp(prefix="bs-31-"))
    r = run([host_cc(), "-std=gnu11", "-O2", "-w", f"-I{root / 'lib'}",
             str(ROOT / "test/groove/test_groove.c"), "-o", str(d / "t"), "-lm"])
    need(r.returncode == 0, "test_groove.c does not build:\n" + r.stderr[-800:])
    r = run([str(d / "t"), "0"], timeout=300)
    need(r.returncode == 0, "a hit is skipped at a jump\n" + r.stdout[-400:])


listed("BS-31", "hw", "H10: AMEN at 12 o'clock at 140 BPM: attacks are whole where slices jump (the _jmp build prints and compares them)")


# BS-32 -----------------------------------------------------------------
@check("BS-32", "src", "the read-ahead is kept between jumps, and repeats are published early")
def _(root, a):
    audio = strip_comments(active(root, "lib/audio_callback.h"))
    need("negative_latency = head ? seek_ahead_old : seek_ahead;" in audio,
         "the read-ahead follows the speed in every block: the sound skips when the tempo changes")
    need("bpm_timer_counter + retrig_ahead" in strip_comments(active(root, "main.c")) and
         "seek_ahead_ticks()" in strip_comments(active(root, "lib/retrig_extreme.h")) and
         "seek_ahead_ticks()" in strip_comments(active(root, "lib/break_rhythm.h")),
         "repeats are published on the moment: each loses up to 28 ms of its hit")


@check("BS-32", "host", "test/module: the firmware itself reads every hit whole at a jump")
def _(root, a):
    if not (root / "lib/groove.h").exists():
        return
    if a.quick:
        raise Skip("--quick")
    # this checkout's test on that one's firmware
    r = run([sys.executable, str(ROOT / "test/module/run.py"), "--root", str(root)], timeout=300)
    need(r.returncode == 0, "hits are cut at jumps\n" + (r.stdout + r.stderr)[-900:])


listed("BS-32", "hw", "H11: stutters, the slice tunnel and Start: whole hits")


# BS-35 to BS-39 --------------------------------------------------------
@functools.lru_cache(maxsize=None)
def onhit(root, what):
    """This checkout's test/module/onhit.py on that one's firmware."""
    r = run([sys.executable, str(ROOT / "test/module/onhit.py"), "--root", str(root), "--only", what], timeout=300)
    return r.returncode, "\n".join(x for x in (r.stdout + r.stderr).splitlines() if not x.startswith("ok "))[-900:]


def onhit_check(bs, what, text, why):
    @check(bs, "host", f"test/module/onhit.py: {text}")
    def _(root, a):
        if not (root / "lib/groove.h").exists():
            return
        if a.quick:
            raise Skip("--quick")
        code, out = onhit(root, what)
        need(code == 0, f"{why}\n{out}")


@check("BS-35", "src", "the colour effects go by the place that is being rendered")
def _(root, a):
    if not (root / "lib/groove_fx.h").exists():
        return
    src = strip_comments(active(root, "lib/groove_fx.h"))
    need("groove_plan((t + lead) / bar)" in src and "soon / 96 != groove.tone_step" in src,
         "a colour effect is switched on its step, 20 to 33 ms after its first hit")


onhit_check("BS-35", "colour", "BREAK's colours are on for a fill's first hit and off for the next",
            "a colour effect misses the first hit of its fill, or is on in the next one")
listed("BS-35", "hw", "H12: a rune with one colour (0, 1, 2, 3 or 6): a fill's first hit has it, the next beat 1 is clean")


@check("BS-36", "src", "a slice mute is made as early as its step's slice is rendered")
def _(root, a):
    body = func_body(active(root, "main.c"), "timer_step")
    need(re.search(r"slice_mute_tick\s*\([^;]*\bseek_lead_ticks\(\)", body),
         "a mute is made on its step: about 25 ms of the hit is heard, or missing")


onhit_check("BS-36", "mute", "CC 102 a 1/32 to a 1/16 early mutes and unmutes whole hits",
            "a mute starts or ends inside a hit")
listed("BS-36", "hw", "H13: CC 102 a 1/16 before beat 1: silence from beat 1, and back with a whole hit")

onhit_check("BS-37", "trig", "every kick heard gives a trigger with BREAK fully right, each roll alone too",
            "kicks in fast rolls give no trigger")
listed("BS-37", "hw", "H6: BREAK fully right, a rune with only 5, 13 or 14: each roll of kicks triggers")

onhit_check("BS-38", "older", "the older AMEN and BREAK keep one timing",
            "the loop moves 28 ms to and fro")
listed("BS-38", "hw", "H14: a loop with no kick or snare marks, AMEN at 10 o'clock: steady against a metronome")


@check("BS-39", "src", "away in the slice tunnel, a loop that cannot be read stays with the older BREAK")
def _(root, a):
    if not (root / "lib/groove.h").exists():
        return
    src = strip_comments(active(root, "lib/groove.h"))
    need(not re.search(r"groove_away\(\) && groove\.mapped\)\s*return true;", src),
         "the phrase player comes on for a loop it cannot read, and divides by its length, 0")


onhit_check("BS-39", "tunnel", "the slice tunnel on loops and bars the phrase player cannot read",
            "the phrase player comes on in the slice tunnel")


# BS-33 -----------------------------------------------------------------
@check("BS-33", "src", "the fork's scripts run on Python 3.11, as in CI")
def _(root, a):
    found = [sys.executable] if sys.version_info[:2] == (3, 11) else \
        [str(p) for p in (root / ".venv/bin/python", ROOT / ".venv/bin/python") if p.exists()] + \
        [p for p in [shutil.which("python3.11")] if p]
    py = next((p for p in found if run([p, "-c", "import sys; sys.exit(sys.version_info[:2] != (3, 11))"]).returncode == 0), None)
    if py is None:
        raise Skip("no Python 3.11 here")
    files = [str(p) for p in sorted([*root.glob("test/*/*.py"), *root.glob("dev/fork-*/*.py")])]
    r = run([py, "-I", "-c", "import sys\nfor p in sys.argv[1:]: compile(open(p, encoding='utf-8').read(), p, 'exec')", *files])
    need(r.returncode == 0, "a script does not compile on Python 3.11\n" + r.stderr[-500:])


# BS-34 -----------------------------------------------------------------
OTHER_TARGETS = ("zeptocore", "ezeptocore", "ezeptocore_midi", "ectocore", "zeptoboard")


def target_flags(root, target, build):
    """The compiler's arguments for main.c of another module's build: those of
    the v0.3 build in `build`, with that target's own definitions."""
    def defs(path):
        src = re.sub(r"#.*", "", path.read_text())
        body = src.split("target_compile_definitions", 1)[1].split("PRIVATE", 1)[1].split(")", 1)[0]
        return [x for x in body.split() if re.match(r"[A-Za-z_]\w*(=|$)", x)], src
    mk = (build / "CMakeFiles/_core.dir/flags.make").read_text()
    var = lambda n: shlex.split(re.search(rf"^{n} = (.*)$", mk, re.M).group(1))
    cm = root / "lib/cmake"
    own, _ = defs(cm / "ectocore_compile_definitions_v0.3.cmake")
    drop = {x.split("=")[0] for x in own} | {"INCLUDE_MIDI", "LIB_PICO_STDIO_USB"}
    keep = [x for x in var("C_DEFINES") if x[2:].split("=")[0] not in drop]
    other, src = defs(cm / f"{target}_compile_definitions.cmake")
    usb = re.search(r"pico_enable_stdio_usb\(\$\{PROJECT_NAME\} 1\)", src)
    sdk = next(x for x in var("C_INCLUDES") if x.endswith("/src/rp2_common/hardware_gpio/include"))
    sdk = sdk[:-len("/src/rp2_common/hardware_gpio/include")]
    return keep + ["-D" + x for x in other] + (["-DLIB_PICO_STDIO_USB=1"] if usb else []) + \
        var("C_INCLUDES") + ["-isystem", sdk + "/src/rp2_common/pico_stdio_usb/include"] + var("C_FLAGS")


@check("BS-34", "elf", "main.c compiles for the zeptocore, ezeptocore and production Ectocore too")
def _(root, a):
    if not a.elf:
        raise Skip("no --elf (it needs the build folder)")
    build = Path(a.elf).resolve().parent
    gcc = tool("arm-none-eabi-gcc")

    def one(target):
        r = run([gcc, *target_flags(root, target, build), "-fsyntax-only", "-w",
                 str(root / "main.c")], timeout=200)
        return target, r.returncode, [l for l in r.stderr.splitlines() if "error:" in l]
    with ThreadPoolExecutor(os.cpu_count() or 1) as pool:
        bad = [(t, e) for t, code, e in pool.map(one, OTHER_TARGETS) if code]
    need(not bad, "fork code breaks another module's build:\n" +
         "\n".join(f"{t}: {l}" for t, e in bad for l in (e[:4] or ["compiler error"])))


listed("BS-34", "pr", "build.yml passes on the working branch before it is merged into main")


# ------------------------------------------------------------- catalogue
def catalogue_ids(root):
    doc = root / "docs/fork/BUILD_SCENARIOS.md"
    if not doc.exists():
        return None
    return re.findall(r"^###\s+(BS-\d+)\b", doc.read_text(), re.M)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--elf", help="linked firmware (build/_core.elf)")
    ap.add_argument("--root", default=str(ROOT), help="checkout to check")
    ap.add_argument("--quick", action="store_true", help="source checks only")
    ap.add_argument("--only", nargs="*", help="scenario ids")
    a = ap.parse_args()
    a.notes = []
    root = Path(a.root).resolve()

    ids = catalogue_ids(ROOT)
    problems = []
    if ids is None:
        problems.append("docs/fork/BUILD_SCENARIOS.md is missing")
    else:
        for sid in ids:
            if sid not in CHECKS:
                problems.append(f"{sid} is in the catalogue but has no check here")
        for sid in CHECKS:
            if sid not in ids:
                problems.append(f"{sid} has checks but no catalogue entry")

    if not a.quick and not a.only:
        # the host suites side by side; the checks below read the results
        def warm(name):
            try:
                host_suite(root, name)
            except (Fail, Skip):
                pass  # reported by its check
        try:
            host_cc()
            with ThreadPoolExecutor(os.cpu_count() or 1) as pool:
                list(pool.map(warm, [s for s in HOST_SUITES
                                     if (root / "test" / s / "run.py").exists()]))
        except Skip:
            pass

    results = []
    for sid in sorted(CHECKS):
        if a.only and sid not in a.only:
            continue
        for kind, desc, fn in CHECKS[sid]:
            if fn is None:
                results.append((sid, kind, "LIST", desc, ""))
                continue
            try:
                fn(root, a)
                results.append((sid, kind, "PASS", desc, ""))
            except Skip as e:
                results.append((sid, kind, "SKIP", desc, str(e)))
            except Fail as e:
                results.append((sid, kind, "FAIL", desc, str(e)))
            except Exception as e:  # a broken check is a failure too
                results.append((sid, kind, "FAIL", desc, f"check error: {e!r}"))

    for sid, kind, st, desc, why in results:
        print(f"{st:4}  {sid} {kind:4} {desc}")
        if why and st != "PASS":
            for l in why.splitlines():
                print(f"        {l}")
    for n in a.notes:
        print("note  " + n)
    for p in problems:
        print("FAIL  catalogue: " + p)
    fails = sum(r[2] == "FAIL" for r in results) + len(problems)
    count = {s: sum(r[2] == s for r in results) for s in ("PASS", "FAIL", "SKIP", "LIST")}
    print(f"\n{len({r[0] for r in results})} scenarios: {count['PASS']} checks passed, "
          f"{count['FAIL']} failed, {count['SKIP']} skipped, {count['LIST']} listed "
          "(hardware smoke test / PR checks)")
    hw = sorted({h for r in results if r[1] == "hw" for h in re.findall(r"\bH\d+\b", r[3])}, key=lambda h: int(h[1:]))
    print("Hardware smoke test for the owner: " + ", ".join(hw) +
          " (docs/fork/BUILD_SCENARIOS.md)")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
