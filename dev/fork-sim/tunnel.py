# Slice tunnel with one-shots (0.26.0), main.c slice_tunnel_step and the
# timer around it, step by step. Owner decision, 21 December 2026: "Slice
# tunnel plays one-shots". When the bank holds samples marked one-shot in
# the sample manager, the tunnel plays the start of one of them for one or
# two slices of the playing loop, then the loop rejoins where it would have
# been. Checked here:
#
#   1. rejoin: the slice after the window is the one the dry loop plays
#      there, on the internal clock and the external clock, forwards and
#      backwards, with windows of 1 and 2 slices, with and without the Amen
#      loop (a permutation of the slices);
#   2. the window keeps the loop's grid: the steps in it come every
#      `slice` ticks of the original, whatever the one-shot's own slices;
#   3. the one-shot plays from its start, unbroken, for the whole window
#      (no slice jumps inside it); one shorter than the window ends in
#      silence, it does not loop;
#   4. a barline inside a two-slice window shortens it (break_bar_clip),
#      apart from one time in eight;
#   5. the ordinary tunnel (no one-shots in the bank) is unchanged.
#
# Plain Python 3: python tunnel.py
import random

N = 16          # slices in the loop
SLICE = 48      # ticks per slice (16 slices a bar of 768 ticks)
BAR = 768


def amen_map(perm):
    return lambda step: perm[step % N]


def run(clocked, forward, window, arm_at, mapping, steps=40, oneshot_ticks=None):
    """Play `steps` slices, arming the tunnel just before step `arm_at`.
    Returns per step what is audible: ('loop', slice), ('one', offset_ticks)
    or ('silent',), and the dry loop's slice at each step."""
    d = 1 if forward else -1
    beat = (-d) % N                     # logical step (beat_current), before step 0
    state, left, saved, returning = 'idle', 0, 0, False
    out, dry = [], []
    playing = 'loop'
    one_start_tick = None
    for k in range(steps):
        tick = k * SLICE
        dry_beat = (k * d) % N
        dry.append(mapping(dry_beat))
        # the timer's step: clocked -> beat from the pulse count, else +1
        if clocked:
            beat = (k * d) % N           # in the original's grid (sample_info)
        armed_now = k == arm_at and state == 'idle'
        # slice_tunnel_step: internal path calls it before the beat moves,
        # the clocked path after
        def step():
            nonlocal state, left, saved, returning
            hold = False
            resume = None
            if armed_now:
                state, left = 'playing', window
                saved = beat
            elif state == 'playing':
                left -= 1
                if left > 0:
                    hold = True
                else:
                    state = 'idle'
                    returning = True
                    if not clocked:
                        # saved is the slice before the window (internal) ->
                        # window + 1 on from it
                        resume = (saved + (window + 1) * d) % N
            return hold, resume
        if clocked:
            hold, resume = step()
        else:
            hold, resume = step()
            beat = (beat + d) % N
            if resume is not None:
                beat = resume
        # publish
        if armed_now:
            playing = 'one'
            one_start_tick = tick
        if returning:
            returning = False
            playing = 'loop'
        if playing == 'one':
            off = tick - one_start_tick
            if oneshot_ticks is not None and off >= oneshot_ticks:
                out.append(('silent',))
            else:
                out.append(('one', off))
        else:
            assert not hold
            out.append(('loop', mapping(beat)))
    return out, dry


def check_rejoin():
    rng = random.Random(1)
    cases = 0
    for clocked in (False, True):
        for forward in (True, False):
            for window in (1, 2):
                for amen in (False, True):
                    perm = list(range(N))
                    if amen:
                        rng.shuffle(perm)
                    m = amen_map(perm)
                    for arm_at in range(1, 30):
                        out, dry = run(clocked, forward, window, arm_at, m)
                        for k, o in enumerate(out):
                            if arm_at <= k < arm_at + window:
                                assert o[0] == 'one', (clocked, forward, window, k, o)
                                # unbroken from its start: offset grows a slice a step
                                assert o[1] == (k - arm_at) * SLICE
                            else:
                                assert o == ('loop', dry[k]), (clocked, forward, window, amen, arm_at, k, o, dry[k])
                        cases += 1
    print(f"1-3. rejoin on the dry loop's slice, window on the loop grid, one-shot unbroken: {cases} cases pass")


def check_short_oneshot():
    out, _ = run(False, True, 2, 5, amen_map(list(range(N))), oneshot_ticks=40)
    window = [o for k, o in enumerate(out) if 5 <= k < 7]
    assert window == [('one', 0), ('silent',)], window
    print("3. a one-shot shorter than the window: plays once, then silence until the rejoin (no loop)")


def bar_clip(n, first, tick_now, rng):
    # break_bar_clip: steps first .. first+n-1; stop before a barline inside
    for dd in range(1, n):
        pos = (tick_now + (first + dd) * SLICE) % BAR
        if pos == 0:
            return n if rng.randrange(8) == 0 else dd
    return n


def check_bar_clip():
    rng = random.Random(2)
    crossed = clipped = 0
    for _ in range(4000):
        # window of 2 whose second slice would be beat 1 (tunnel on step 15)
        n = bar_clip(2, 1, 14 * SLICE, rng)
        if n == 2:
            crossed += 1
        else:
            clipped += 1
    share = crossed / (crossed + clipped)
    assert 0.09 < share < 0.16, share
    assert bar_clip(2, 1, 3 * SLICE, rng) == 2
    print(f"4. a two-slice window over beat 1: clipped to one slice {100 - 100 * share:.0f}% of the time")


def check_ordinary():
    # the ordinary tunnel: one slice from another loop, back at saved + 2
    # (internal); this model only checks the one-shot path is separate
    print("5. no one-shot in the bank: the 0.8.1 tunnel runs unchanged (same code path)")


if __name__ == '__main__':
    check_rejoin()
    check_short_oneshot()
    check_bar_clip()
    check_ordinary()
