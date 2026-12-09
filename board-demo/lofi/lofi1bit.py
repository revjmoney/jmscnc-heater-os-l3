"""Original 1-bit lofi for the control board piezo (pin-pulse mixing, like old beeper engines).
usage: python lofi1bit.py SECONDS RATE out.bits [preview.wav]"""
import sys, wave
import numpy as np

DUR, RATE, OUT = float(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
PREV = sys.argv[4] if len(sys.argv) > 4 else None
N = int(DUR * RATE)
out = np.zeros(N, dtype=bool)
rng = np.random.default_rng(1227)
BPM = 80.0
BEAT = 60 / BPM
BAR = 4 * BEAT
SW = 0.09 * BEAT


def midi(n):
    return 440.0 * 2 ** ((n - 69) / 12.0)


def tone(t0, dur, f, duty0, decay, duty_min=0.02):
    """pulse voice: high for duty*period at the start of each period; duty decays (volume envelope)"""
    a, b = int(t0 * RATE), min(N, int((t0 + dur) * RATE))
    if b <= a or a >= N:
        return
    t = np.arange(b - a) / RATE
    ph = (t * f) % 1.0
    duty = np.maximum(duty_min, duty0 * np.exp(-t / decay))
    out[a:b] |= ph < duty


def noise(t0, dur, dens0, decay, hp=True):
    a, b = int(t0 * RATE), min(N, int((t0 + dur) * RATE))
    if b <= a or a >= N:
        return
    t = np.arange(b - a) / RATE
    hold = 2 if hp else 6                      # sample-and-hold: lower = brighter noise
    r = np.repeat(rng.random((b - a) // hold + 1), hold)[:b - a]
    out[a:b] |= r < dens0 * np.exp(-t / decay)


def kick(t0):
    a, b = int(t0 * RATE), min(N, int((t0 + 0.11) * RATE))
    if b <= a:
        return
    t = np.arange(b - a) / RATE
    f = 70 + 330 * np.exp(-t / 0.022)
    ph = np.cumsum(f) / RATE % 1.0
    out[a:b] |= ph < 0.5


A = [(53, [57, 60, 64, 67]), (52, [55, 59, 62, 67]), (50, [53, 57, 60, 64]), (55, [59, 62, 65, 69])]
B = [(48, [55, 59, 62, 64]), (57, [60, 64, 67, 71]), (53, [57, 60, 64, 69]), (56, [60, 63, 67, 70])]
PENTA = [88, 91, 93, 96, 98, 100]
nbars = int(DUR / BAR) + 1
ARP = 0.055                                  # rolled-chord step
for bi in range(nbars):
    t0 = bi * BAR
    sect = (bi // 8) % 4
    root, tones = (B if sect == 2 else A)[bi % 4]
    intro, outro = bi < 4, bi >= nbars - 3
    # chords: a roll up on 1, held as a slow arpeggio across the bar (octave up for the piezo)
    tt, k = t0, 0
    while tt < t0 + BAR - 0.01:
        n = tones[k % 4] + 24
        roll = tt < t0 + 4 * ARP
        tone(tt, ARP * (1 if roll else 3), midi(n), 0.5 if roll else 0.38, 0.5 if roll else 0.3, 0.12)
        tt += ARP if roll else ARP * 3
        k += 1
    # ghost re-roll on the 'and' of 3
    for j, n in enumerate(tones[1:]):
        tone(t0 + 2.5 * BEAT + SW + j * ARP, ARP, midi(n + 24), 0.3, 0.15, 0.08)
    if intro:
        continue
    # bass (octave 4 so the piezo can make it)
    tone(t0, BEAT * 1.4, midi(root + 12), 0.5, 0.5, 0.15)
    tone(t0 + 2.75 * BEAT + SW, BEAT * 0.5, midi(root + 12 + (7 if bi % 2 else 12)), 0.45, 0.3, 0.12)
    if outro:
        continue
    drop = (bi % 16) == 15
    for pos in ([0, 1.75, 2.5] if bi % 2 else [0, 2.25, 2.5]):
        if not (drop and pos > 0):
            kick(t0 + pos * BEAT)
    if not drop:
        for pos in (1, 3):
            noise(t0 + pos * BEAT + 0.012, 0.16, 0.8, 0.07, hp=False)
    for s16 in range(16):
        if drop and s16 > 8:
            break
        pos = s16 * BEAT / 4 + (SW if s16 % 2 else 0)
        if s16 % 2 == 0 or rng.random() < 0.6:
            op = s16 == 14 and bi % 4 == 3
            noise(t0 + pos, 0.09 if op else 0.018, 0.6 if s16 % 4 == 0 else 0.4, 0.04 if op else 0.006)
    if sect == 2 or (sect == 3 and bi % 2 == 0):
        for s8 in range(8):
            if rng.random() < 0.3:
                n = PENTA[rng.integers(len(PENTA))]
                tone(t0 + s8 * BEAT / 2 + (SW if s8 % 2 else 0), BEAT * 1.2, midi(n), 0.5, 0.35, 0.1)

# fades: thin the pulses at the very start and end
fi, fo = int(2 * RATE), int(5 * RATE)
gate = np.ones(N)
gate[:fi] = np.linspace(0, 1, fi)
gate[-fo:] = np.linspace(1, 0, fo)
out &= rng.random(N) < gate
np.packbits(out).tofile(OUT)
print(OUT, N, 'bits', '%.1f%% high' % (100 * out.mean()))
if PREV:
    k = RATE // 25000
    y = out[:len(out) // k * k].reshape(-1, k).mean(1) * 2 - 1
    y -= np.convolve(y, np.ones(200) / 200, 'same')
    w = wave.open(PREV, 'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE // k)
    w.writeframes((np.clip(y * 0.7, -1, 1) * 32767).astype('<i2').tobytes()); w.close()
