"""CC 89/90 change to another bank on beat 1: the old path (fade, load, fade
in, until 0.26.0) against the gap-free bank change (0.27.0,
lib/fork_set_swap.h FSJ_KIND_BANK).

Timeline model in milliseconds from beat 1, one bar of 16 steps (a step is a
slice of a 16-slice loop), 10 ms audio blocks. Figures from the owner's
module (docs/fork/SETS.md, Measurements): a bank load takes 96-117 ms; one
.info read (open, up to 5 reads of 512 B, close) takes a few file
operations, which the audio core runs in a block's spare time (up to 64 a
block while under half the block's time), so about one block once the
control core has allocated the buffer (its next main-loop pass, ~1 ms).

Checks:
- old path: silence over the downbeat, the new sample off the grid until
  the next step, hits lost;
- new path: no silence, the downbeat on the step's block like any step;
- a CC needs to come about 20 ms before the bar line, else it waits a bar.

Run: python bankchange.py
"""

BLOCK = 10.0           # ms, 441 frames at 44.1 kHz
FADE_BLOCK = 10.0      # crossfade3 over one block (old path, out and in)
SLICE_FADE = 1.5       # lib/slice_fade.h, at most
MAIN_LOOP = 1.0        # main loop pass (1 ms sleep)


def step_ms(bpm):
    return 60000.0 / bpm / 4  # a 16th


def old_path(bpm, load_ms):
    """Beat 1 at t=0. Returns (silence_ms, first_on_grid_ms, steps_lost)."""
    st = step_ms(bpm)
    fade_end = FADE_BLOCK                   # the old sample fades out over a block
    resume = fade_end + load_ms             # silent while the bank loads
    # the new sample comes back at the phase saved at the fade (beat 1 plus
    # a block), fading in over a block: off the grid until the next step
    next_step = st
    while next_step < resume:
        next_step += st
    steps_lost = int(resume // st) + 1      # beat 1's hit and any step inside the gap
    silence = resume - fade_end
    return silence, next_step, steps_lost, resume


def new_path(bpm):
    """Beat 1 at t=0, the swap armed by the timer and made by the main loop
    in the same block (the main loop waits for beat 1 in the step before)."""
    swap = MAIN_LOOP * 0.01                 # microseconds after the step
    switch_block_start = 0.0                # the block after the step plays the jump
    return 0.0, switch_block_start + SLICE_FADE, swap


def lead_needed():
    """How long before the bar line the CC must arrive for beat 1."""
    alloc = MAIN_LOOP                       # main loop: start + allocate
    read = BLOCK                            # the reader's ops, one block's spare time
    ready = MAIN_LOOP                       # main loop sees NX_READY
    return alloc + read + ready + BLOCK     # plus a block of margin for a busy block


def main():
    ok = True
    print("CC bank change on beat 1 (old path: fade out, load, fade in)")
    print(f"{'BPM':>5} {'load':>5} {'silent':>7} {'back on grid':>13} {'steps lost':>11}")
    for bpm in (140, 170, 180):
        for load in (96, 117, 150):
            silence, grid, lost, resume = old_path(bpm, load)
            print(f"{bpm:5} {load:5} {silence:7.0f} {grid:13.0f} {lost:11}")
            ok &= silence >= 90 and lost >= 1
    print("\nGap-free bank change (0.27.0)")
    for bpm in (140, 170, 180):
        silence, fade, swap = new_path(bpm)
        print(f"{bpm:5} silent {silence:.0f} ms, old sample fades over {fade:.1f} ms, "
              f"downbeat on time; steps lost 0")
        ok &= silence == 0
    lead = lead_needed()
    print(f"\nA CC must arrive about {lead:.0f} ms before the bar line; later ones wait a bar "
          f"({4 * 4 * step_ms(170) / 1000:.2f} s at 170 BPM in 4/4).")
    ok &= lead < step_ms(180)  # sent anywhere in the last step of the bar is enough
    print("bankchange: " + ("passed" if ok else "FAILED"))
    if not ok:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
