# Boot under a running external clock: which slice plays first. 0.13.1 (fix=True) was withdrawn in 0.13.2: it re-anchors the loop and puts it a pulse late.
# Ports the clock path of main.c and lib/clockhandling.h. The first edge
# after a gap is a transport start (clock_in_beat_total = 0, restart);
# later edges count up. timer_step returns early until the sample is ready
# (metadata loaded, file open), so the start edge's slice 0 can be lost.
# Plain Python 3: python clockstart.py
N, ST = 16, 96          # 16 slices, one 2-PPQN pulse per slice (1/8 notes)

def first_slice(ready_after_pulses, fix):
    total = 0
    unplayed = False
    played = []
    for p in range(ready_after_pulses + 4):
        ready = p >= ready_after_pulses
        if p == 0:               # clock_handling_start
            total = 0
            unplayed = True
        else:                    # clock_handling_up
            total += 1
        if not ready:            # timer_step returns early
            continue
        if fix and unplayed:
            total = 0
        unplayed = False
        played.append(round(total * 96 / ST) % N)
    return played

print("pulses before the sample is ready | 0.13.0 first slices | 0.13.1")
for k in range(4):
    print(f"  {k}                               | {first_slice(k, False)} | {first_slice(k, True)}")
