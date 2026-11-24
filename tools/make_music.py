#!/usr/bin/env python3
"""Compone y sintetiza la música del launcher («Campaign Trail Fiasco», original del port):
electrónica chiptune a 150 BPM en La menor, con bajo de sierra, arpegios cuadrados, batería de caja de ritmos
y un estribillo pegadizo. Sale un WAV que se pasa a OGG con ffmpeg. Hace un bucle limpio.
Uso: make_music.py salida.wav"""
import sys
import numpy as np

SR = 44100
BPM = 150
BEAT = 60.0 / BPM
STEP = BEAT / 4  # semicorchea
rng = np.random.default_rng(7)


def note_hz(n):  # n: número MIDI
    return 440.0 * 2 ** ((n - 69) / 12)


def env(n, a=0.002, d=0.08, s=0.6, r=0.03, dur=None):
    t = np.arange(n) / SR
    e = np.ones(n)
    ai = int(a * SR)
    if ai: e[:ai] = np.linspace(0, 1, ai)
    di = int(d * SR)
    e[ai:ai + di] = np.linspace(1, s, len(e[ai:ai + di]))
    e[ai + di:] = s
    ri = int(r * SR)
    if ri and ri < n: e[-ri:] *= np.linspace(1, 0, ri)
    return e


def osc(kind, f, n, duty=0.5, detune=0.0):
    t = np.arange(n) / SR
    ph = (t * f) % 1.0
    if kind == "square":
        return np.where(ph < duty, 1.0, -1.0)
    if kind == "saw":
        a = 2 * ph - 1
        if detune:
            ph2 = (t * f * (1 + detune)) % 1.0
            a = 0.5 * a + 0.5 * (2 * ph2 - 1)
        return a
    if kind == "tri":
        return 2 * np.abs(2 * ph - 1) - 1
    return np.sin(2 * np.pi * ph)


def lowpass(x, cutoff):
    # filtro de un polo, sencillo
    a = np.exp(-2 * np.pi * cutoff / SR)
    y = np.empty_like(x)
    acc = 0.0
    for i in range(len(x)):
        acc = (1 - a) * x[i] + a * acc
        y[i] = acc
    return y


def lowpass_fast(x, cutoff):
    # versión vectorizada aproximada (dos pasadas de media móvil)
    k = max(1, int(SR / cutoff / 2))
    kern = np.ones(k) / k
    y = np.convolve(x, kern, mode="same")
    return np.convolve(y, kern, mode="same")


def kick(n):
    t = np.arange(n) / SR
    f = 150 * np.exp(-t * 35) + 45
    ph = np.cumsum(f) / SR
    return np.sin(2 * np.pi * ph) * np.exp(-t * 9) * 1.1 + 0.3 * np.sin(2 * np.pi * ph * 2) * np.exp(-t * 40)


def snare(n):
    t = np.arange(n) / SR
    noise = rng.uniform(-1, 1, n)
    noise = noise - lowpass_fast(noise, 1500) * 0.7
    return (noise * np.exp(-t * 18) * 0.8 + np.sin(2 * np.pi * 190 * t) * np.exp(-t * 25) * 0.5)


def hat(n, open_=False):
    t = np.arange(n) / SR
    noise = rng.uniform(-1, 1, n)
    noise = noise - lowpass_fast(noise, 6000)
    return noise * np.exp(-t * (12 if open_ else 60)) * 0.35


def clap(n):
    t = np.arange(n) / SR
    noise = rng.uniform(-1, 1, n)
    noise = noise - lowpass_fast(noise, 900)
    e = np.exp(-t * 30)
    for k in (0.008, 0.016):
        i = int(k * SR)
        e[i:] += np.exp(-(t[i:] - k) * 30) * 0.7
    return noise * e * 0.5


class Track:
    def __init__(self, bars):
        self.n = int(bars * 4 * BEAT * SR)
        self.buf = np.zeros(self.n)

    def add(self, x, start_s, gain=1.0):
        i = int(start_s * SR)
        if i >= self.n: return
        x = x[: self.n - i]
        self.buf[i:i + len(x)] += x * gain


# progresión (4 compases por vuelta): Am - F - C - G ; parte B: Dm - Am - E - E
PROG_A = [(57, "m"), (53, ""), (48, ""), (55, "")]
PROG_B = [(50, "m"), (57, "m"), (52, ""), (52, "7")]


def chord_notes(root, q):
    third = 3 if q == "m" else 4
    return [root, root + third, root + 7] + ([root + 10] if q == "7" else [])


# melodía del estribillo (en semicorcheas: (paso, nota MIDI, duración en pasos)), 4 compases = 64 pasos
HOOK = [
    (0, 76, 2), (2, 76, 2), (4, 74, 2), (6, 72, 2), (8, 74, 4), (12, 69, 4),
    (16, 72, 2), (18, 72, 2), (20, 71, 2), (22, 69, 2), (24, 72, 3), (27, 74, 5),
    (32, 76, 2), (34, 79, 2), (36, 76, 2), (38, 74, 2), (40, 72, 4), (44, 74, 2), (46, 76, 2),
    (48, 74, 4), (52, 71, 4), (56, 67, 4), (60, 71, 4),
]
HOOK_B = [
    (0, 74, 4), (4, 77, 4), (8, 76, 2), (10, 74, 2), (12, 72, 4),
    (16, 72, 4), (20, 76, 4), (24, 81, 6), (30, 79, 2),
    (32, 80, 4), (36, 76, 4), (40, 71, 4), (44, 74, 4),
    (48, 76, 8), (56, 80, 4), (60, 83, 4),
]


def render():
    # estructura: intro(4) A(8) A'(8) B(8) A(8) puente(4) -> 40 compases (~64 s) y vuelve al inicio
    sections = [("intro", 4), ("A", 8), ("A2", 8), ("B", 8), ("A", 8), ("break", 4)]
    bars = sum(b for _, b in sections)
    drums, bass, arp, lead, pad = Track(bars), Track(bars), Track(bars), Track(bars), Track(bars)
    bar_s = 4 * BEAT
    bar = 0
    for name, nb in sections:
        for k in range(nb):
            t0 = (bar + k) * bar_s
            prog = PROG_B if name == "B" else PROG_A
            root, q = prog[k % 4]
            # batería
            full = name in ("A", "A2", "B")
            for s in range(16):
                ts = t0 + s * STEP
                if name == "break":
                    if s in (0, 6, 10) and k < 3: drums.add(kick(int(0.3 * SR)), ts, 0.9)
                    if k == 3 and s >= 8: drums.add(snare(int(0.15 * SR)), ts, 0.25 + 0.05 * (s - 8))
                    if s % 4 == 2: drums.add(hat(int(0.1 * SR)), ts, 0.6)
                    continue
                if s in (0, 6, 10) or (full and s == 14 and k % 2 == 1): drums.add(kick(int(0.35 * SR)), ts)
                if s in (4, 12) and name != "intro": drums.add(snare(int(0.2 * SR)), ts, 0.85)
                if s in (4, 12) and name == "intro" and k >= 2: drums.add(clap(int(0.2 * SR)), ts, 0.8)
                if s % 2 == 0: drums.add(hat(int(0.06 * SR), open_=(s % 8 == 6 and full)), ts, 0.42 if s % 4 == 2 else 0.26)
                if full and s % 2 == 1: drums.add(hat(int(0.03 * SR)), ts, 0.12)
                if name == "B" and s in (4, 12): drums.add(clap(int(0.2 * SR)), ts, 0.5)
            # relleno de caja al final de cada sección
            if k == nb - 1 and name in ("A", "A2", "B"):
                for s in (13, 14, 15):
                    drums.add(snare(int(0.12 * SR)), t0 + s * STEP, 0.55)
            # bajo: sierra con octavas en corcheas sincopadas
            bpat = [0, 2, 3, 6, 8, 10, 11, 14] if name != "intro" else [0, 3, 6, 8, 11, 14]
            for i, s in enumerate(bpat):
                n = root - 24 + (12 if (i % 2 == 1 and name != "intro") else 0)
                dur = int(STEP * 1.6 * SR)
                x = osc("saw", note_hz(n), dur, detune=0.006) * env(dur, d=0.1, s=0.5, r=0.02)
                bass.add(lowpass_fast(x, 900 if name == "break" else 1600), t0 + s * STEP, 0.55)
            # arpegio cuadrado (semicorcheas) en A, A2 y B
            if name in ("A", "A2", "B") or (name == "intro" and k >= 2):
                notes = chord_notes(root + 12, q)
                seq = notes + [notes[1] + 12 if len(notes) > 1 else notes[0] + 12]
                for s in range(16):
                    n = seq[s % len(seq)] + (12 if (s // 4) % 2 and name == "A2" else 0)
                    dur = int(STEP * 0.9 * SR)
                    x = osc("square", note_hz(n), dur, duty=0.25) * env(dur, d=0.05, s=0.3, r=0.01)
                    arp.add(x, t0 + s * STEP, 0.13 if name != "intro" else 0.08)
            # colchón de acordes (sierras desafinadas, filtradas)
            if name in ("A2", "B", "break"):
                dur = int(bar_s * SR)
                x = sum(osc("saw", note_hz(n), dur, detune=0.01) for n in chord_notes(root, q))
                x = lowpass_fast(x, 1200) * env(dur, a=0.15, d=0.5, s=0.7, r=0.2)
                pad.add(x, t0, 0.07)
        # melodía principal por bloques de 4 compases
        if name in ("A", "A2", "B"):
            mel = HOOK_B if name == "B" else HOOK
            for blk in range(nb // 4):
                tb = (bar + blk * 4) * bar_s
                for (s, n, ln) in mel:
                    dur = int(ln * STEP * SR)
                    t = np.arange(dur) / SR
                    vib = 1 + 0.004 * np.sin(2 * np.pi * 6 * t) * (t > 0.12)
                    ph = np.cumsum(note_hz(n) * vib) / SR % 1.0
                    sq = np.where(ph < 0.5, 1.0, -1.0) * 0.6 + (2 * ph - 1) * 0.4
                    x = sq * env(dur, d=0.06, s=0.75, r=0.03)
                    lead.add(x, tb + s * STEP, 0.16 if name != "A2" else 0.18)
                    # eco (corchea con puntillo)
                    lead.add(x, tb + s * STEP + 3 * STEP, 0.05)
        bar += nb
    mix = drums.buf * 0.55 + bass.buf + arp.buf + lead.buf + pad.buf
    # compresión suave y límite
    mix = np.tanh(mix * 1.4) * 0.85
    # fundido muy corto en los extremos para que el bucle no haga clic
    f = int(0.005 * SR)
    mix[:f] *= np.linspace(0, 1, f)
    mix[-f:] *= np.linspace(1, 0, f)
    return mix


if __name__ == "__main__":
    import wave
    m = render()
    st = np.stack([m, m], 1)
    pcm = (st * 32767).astype(np.int16)
    with wave.open(sys.argv[1], "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes(pcm.tobytes())
    print(f"{len(m) / SR:.1f} s")
