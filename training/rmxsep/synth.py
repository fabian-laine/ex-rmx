# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Procedural electronic music generator producing aligned stems.

Every sound is synthesised here from code, so the output carries no
third-party rights. It covers what real datasets lack for our use case:
four-on-the-floor drums, synth basslines, pads, stabs and arps at
115-175 BPM. Vocals are not synthesised (they come from speech/singing
corpora).

    stems = render(np.random.default_rng(0), seconds=7.8)
    stems["drums"].shape == (2, 343980)
"""

from __future__ import annotations

import numpy as np
from scipy import signal

SR = 44100

SCALES = {
    "minor": [0, 2, 3, 5, 7, 8, 10],
    "dorian": [0, 2, 3, 5, 7, 9, 10],
    "phrygian": [0, 1, 3, 5, 7, 8, 10],
    "major": [0, 2, 4, 5, 7, 9, 11],
    "harmonic_minor": [0, 2, 3, 5, 7, 8, 11],
}


def midi_to_hz(m):
    return 440.0 * 2.0 ** ((np.asarray(m, dtype=np.float64) - 69.0) / 12.0)


# ---------------------------------------------------------------------------
# Building blocks
# ---------------------------------------------------------------------------


def _env(n, attack, decay, sustain=0.0, release=None, sr=SR):
    """ADSR-ish envelope of n samples (times in seconds)."""
    t = np.arange(n) / sr
    a = np.clip(t / max(attack, 1e-4), 0, 1)
    d = sustain + (1 - sustain) * np.exp(-np.maximum(t - attack, 0) / max(decay, 1e-4))
    e = a * d
    if release:
        r = int(release * sr)
        if 0 < r < n:
            e[-r:] *= np.linspace(1, 0, r)
    return e


def _osc(freq, n, kind, rng, sr=SR, phase=None):
    """freq: scalar or array of n Hz. Naive oscillators are fine at these levels."""
    f = np.broadcast_to(np.asarray(freq, dtype=np.float64), (n,))
    ph = np.cumsum(f / sr) + (rng.random() if phase is None else phase)
    ph %= 1.0
    if kind == "sine":
        return np.sin(2 * np.pi * ph)
    if kind == "saw":
        return 2.0 * ph - 1.0
    if kind == "square":
        return np.where(ph < 0.5, 1.0, -1.0)
    if kind == "pulse":
        return np.where(ph < 0.25, 1.0, -1.0)
    if kind == "triangle":
        return 4.0 * np.abs(ph - 0.5) - 1.0
    raise ValueError(kind)


def _sos(kind, cutoff, sr=SR, order=2):
    if isinstance(cutoff, (list, tuple)):
        cutoff = [min(max(c, 20.0), sr * 0.45) for c in cutoff]
    else:
        cutoff = min(max(cutoff, 20.0), sr * 0.45)
    return signal.butter(order, cutoff, btype=kind, fs=sr, output="sos")


def _filt(x, kind, cutoff, order=2):
    return signal.sosfilt(_sos(kind, cutoff, order=order), x, axis=-1)


def _sweep_lowpass(x, start, end, steps=8):
    """Approximate a time-varying low-pass by cross-fading a few static ones."""
    n = x.shape[-1]
    cut = np.geomspace(start, end, steps)
    out = np.zeros_like(x)
    edges = np.linspace(0, n, steps + 1).astype(int)
    for i in range(steps):
        y = _filt(x, "lowpass", cut[i])
        a, b = edges[i], edges[i + 1]
        out[..., a:b] = y[..., a:b]
    return out


def _place(buf, sound, start, gain=1.0):
    """Adds `sound` (C, m) into buf (C, n) at start (may be negative)."""
    n = buf.shape[-1]
    m = sound.shape[-1]
    s0 = max(0, -start)
    b0 = max(0, start)
    length = min(m - s0, n - b0)
    if length > 0:
        buf[:, b0 : b0 + length] += gain * sound[:, s0 : s0 + length]


def _pan(mono, pan):
    """Equal-power pan, pan in [-1, 1]. Returns (2, n)."""
    angle = (pan + 1) * np.pi / 4
    return np.stack([mono * np.cos(angle), mono * np.sin(angle)]) * np.sqrt(2)


def _reverb(x, rng, wet, seconds):
    """Cheap stereo reverb: convolution with decaying noise."""
    if wet <= 0:
        return x
    n = int(seconds * SR)
    t = np.arange(n) / SR
    decay = np.exp(-t * 6.9 / seconds)
    ir = rng.standard_normal((2, n)) * decay
    ir = _filt(ir, "lowpass", rng.uniform(3000, 9000))
    ir /= np.sqrt(np.sum(ir**2, axis=-1, keepdims=True)) + 1e-9
    wetsig = signal.fftconvolve(x, ir, axes=-1)[..., : x.shape[-1]]
    return (1 - wet) * x + wet * wetsig


def _delay(x, rng, delay_samples, feedback, mix):
    out = x.copy()
    tap = x.copy()
    for _ in range(6):
        tap = np.roll(tap, delay_samples, axis=-1) * feedback
        tap[..., :delay_samples] = 0
        tap = tap[::-1]  # ping-pong
        out += mix * tap
    return out


def _drive(x, amount):
    return np.tanh(x * amount) / np.tanh(amount) if amount > 1.0 else x


# ---------------------------------------------------------------------------
# Drum voices
# ---------------------------------------------------------------------------


def kick(rng):
    n = int(rng.uniform(0.25, 0.6) * SR)
    t = np.arange(n) / SR
    f_end = rng.uniform(40, 60)
    f_start = f_end + rng.uniform(80, 250)
    freq = f_end + (f_start - f_end) * np.exp(-t * rng.uniform(25, 60))
    body = _osc(freq, n, "sine", rng, phase=0.0) * np.exp(-t * rng.uniform(5, 14))
    click = _filt(rng.standard_normal(n), "highpass", 2000) * np.exp(-t * 400) * rng.uniform(0.05, 0.4)
    x = _drive(body + click, rng.uniform(1.0, 3.0))
    return np.stack([x, x])


def clap(rng):
    n = int(rng.uniform(0.2, 0.45) * SR)
    t = np.arange(n) / SR
    noise = _filt(rng.standard_normal(n), "bandpass", [rng.uniform(700, 1200), rng.uniform(2500, 5000)])
    env = np.zeros(n)
    for k, off in enumerate((0.0, 0.011, 0.022)):
        env += np.exp(-np.maximum(t - off, 0) * 300) * (t >= off) * (0.7 + 0.1 * k)
    env += 0.5 * np.exp(-t * rng.uniform(12, 25))
    x = noise * env
    return _pan(x, rng.uniform(-0.1, 0.1))


def snare(rng):
    n = int(rng.uniform(0.15, 0.35) * SR)
    t = np.arange(n) / SR
    tone = _osc(rng.uniform(170, 260) * (1 + 0.5 * np.exp(-t * 60)), n, "sine", rng) * np.exp(-t * 30)
    noise = _filt(rng.standard_normal(n), "highpass", rng.uniform(1500, 3500)) * np.exp(-t * rng.uniform(15, 35))
    x = 0.6 * tone + 0.7 * noise
    return np.stack([x, x])


def hat(rng, open_=False):
    n = int((rng.uniform(0.15, 0.45) if open_ else rng.uniform(0.03, 0.09)) * SR)
    t = np.arange(n) / SR
    metallic = sum(_osc(f, n, "square", rng) for f in rng.uniform(300, 900, 6)) / 6
    noise = rng.standard_normal(n)
    x = _filt(0.5 * metallic + noise, "highpass", rng.uniform(6000, 9500))
    x *= np.exp(-t * (rng.uniform(8, 18) if open_ else rng.uniform(60, 150)))
    return _pan(x, rng.uniform(-0.4, 0.4))


def perc(rng):
    n = int(rng.uniform(0.05, 0.3) * SR)
    t = np.arange(n) / SR
    f0 = rng.uniform(150, 1200)
    x = _osc(f0 * (1 + rng.uniform(0, 1) * np.exp(-t * 40)), n, rng.choice(["sine", "triangle"]), rng)
    x *= np.exp(-t * rng.uniform(15, 60))
    return _pan(x, rng.uniform(-0.6, 0.6))


def render_drums(rng, n, bpm, offset):
    out = np.zeros((2, n))
    step = 60.0 / bpm / 4  # 16th note
    swing = rng.uniform(0, 0.12) if rng.random() < 0.4 else 0.0
    voices = {
        "kick": kick(rng),
        "clap": clap(rng) if rng.random() < 0.6 else snare(rng),
        "hat": hat(rng),
        "ohat": hat(rng, open_=True),
        "perc1": perc(rng),
        "perc2": perc(rng),
    }
    four_floor = rng.random() < 0.8
    # 16-step patterns (probability per step), re-drawn per bar for variation.
    num_steps = int(np.ceil((n / SR + offset) / step)) + 1
    density = rng.uniform(0.3, 1.0)
    for s in range(num_steps):
        pos = s % 16
        t = s * step - offset + (swing * step if s % 2 == 1 else 0.0)
        start = int(round(t * SR))
        vel = rng.uniform(0.75, 1.0)
        if (four_floor and pos % 4 == 0) or (not four_floor and pos in (0, 10) or (not four_floor and rng.random() < 0.08)):
            _place(out, voices["kick"], start, 0.9 * vel)
        if pos in (4, 12) and rng.random() < 0.85:
            _place(out, voices["clap"], start, 0.45 * vel)
        if pos % 4 == 2 and rng.random() < 0.8:
            _place(out, voices["ohat"], start, 0.25 * vel)
        elif rng.random() < 0.5 * density:
            _place(out, voices["hat"], start, (0.25 if pos % 2 == 0 else 0.15) * vel)
        if rng.random() < 0.08 * density:
            _place(out, voices["perc1" if rng.random() < 0.5 else "perc2"], start, 0.3 * vel)
    out = _reverb(out, rng, rng.uniform(0, 0.15), rng.uniform(0.3, 1.0))
    return out


# ---------------------------------------------------------------------------
# Bass
# ---------------------------------------------------------------------------


def render_bass(rng, n, bpm, offset, root, scale):
    out = np.zeros(n)
    step = 60.0 / bpm / 4
    style = rng.choice(["offbeat", "rolling", "eighths", "sustain", "acid"])
    kind = rng.choice(["saw", "square", "sine", "pulse"])
    sub = rng.random() < 0.5
    octave = int(rng.choice([24, 36]))  # C1 / C2 region
    num_steps = int(np.ceil((n / SR + offset) / step)) + 1
    cutoff = rng.uniform(150, 1800)
    note_len_steps = {"offbeat": 1.5, "rolling": 0.9, "eighths": 1.8, "sustain": 3.8, "acid": 0.9}[style]
    degrees = [0, 0, 0, 4, 2, 6, 3] if rng.random() < 0.5 else [0, 0, 0, 0, 0, 7]
    for s in range(num_steps):
        pos = s % 16
        play = {
            "offbeat": pos % 4 == 2,
            "rolling": pos % 4 != 0,
            "eighths": pos % 2 == 0,
            "sustain": pos % 4 == 0,
            "acid": rng.random() < 0.6,
        }[style]
        if not play:
            continue
        deg = int(rng.choice(degrees)) if style == "acid" or rng.random() < 0.25 else 0
        semis = scale[deg % len(scale)] + 12 * (deg // len(scale))
        if style == "acid" and rng.random() < 0.2:
            semis += 12
        f = float(midi_to_hz(octave + root + semis))
        m = int(note_len_steps * step * SR)
        x = _osc(f, m, kind, rng)
        if sub:
            x = 0.7 * x + 0.6 * _osc(f / 2 if f > 60 else f, m, "sine", rng)
        env_cut = cutoff * (2.5 if style == "acid" and rng.random() < 0.4 else 1.0)
        x = _filt(x, "lowpass", env_cut, order=2 if kind != "sine" else 1)
        x *= _env(m, rng.uniform(0.002, 0.01), rng.uniform(0.08, 0.6), sustain=rng.uniform(0.2, 0.9), release=0.01)
        start = int(round((s * step - offset) * SR))
        _place(out[None], x[None], start, rng.uniform(0.8, 1.0))
    out = _drive(out * 0.6, rng.uniform(1.0, 4.0))
    return np.stack([out, out])


# ---------------------------------------------------------------------------
# Other: pads, stabs, arps, leads, FX
# ---------------------------------------------------------------------------


def _chord(scale, degree, size):
    notes = []
    for k in range(size):
        d = degree + 2 * k
        notes.append(scale[d % len(scale)] + 12 * (d // len(scale)))
    return notes


def render_pad(rng, n, bpm, offset, root, scale, progression):
    bar = 60.0 / bpm * 4
    out = np.zeros((2, n))
    voices = int(rng.integers(3, 7))
    detune = rng.uniform(0.003, 0.012)
    kind = rng.choice(["saw", "square", "triangle"])
    cut = rng.uniform(600, 4000)
    bars_per_chord = int(rng.choice([1, 2]))
    num_chords = int(np.ceil((n / SR + offset) / (bar * bars_per_chord))) + 1
    for c in range(num_chords):
        notes = _chord(scale, progression[c % len(progression)], int(rng.choice([3, 4])))
        m = int(bar * bars_per_chord * SR)
        x = np.zeros((2, m))
        for note in notes:
            f = float(midi_to_hz(48 + root + note + 12 * int(rng.random() < 0.3)))
            for v in range(voices):
                d = 1 + detune * (v - (voices - 1) / 2) / max(1, voices - 1) * 2
                x += _pan(_osc(f * d, m, kind, rng), rng.uniform(-0.8, 0.8)) / voices
        x = _filt(x, "lowpass", cut) * _env(m, rng.uniform(0.05, 0.8), 10.0, sustain=1.0, release=rng.uniform(0.05, 0.4))
        _place(out, x, int(round((c * bar * bars_per_chord - offset) * SR)), 0.35)
    return out


def render_stabs(rng, n, bpm, offset, root, scale, progression):
    step = 60.0 / bpm / 4
    bar = step * 16
    out = np.zeros((2, n))
    kind = rng.choice(["saw", "square", "pulse"])
    cut = rng.uniform(800, 5000)
    options = [[2, 6, 10, 14], [3, 6, 11], [2, 10], [0, 3, 6, 9, 12]]
    positions = options[int(rng.integers(len(options)))]
    num_steps = int(np.ceil((n / SR + offset) / step)) + 1
    for s in range(num_steps):
        if s % 16 not in positions:
            continue
        chord = _chord(scale, progression[int(s * step // bar) % len(progression)], 3)
        m = int(rng.uniform(0.08, 0.3) * SR)
        x = sum(_osc(float(midi_to_hz(60 + root + nn)), m, kind, rng) for nn in chord) / 3
        x = _filt(x, "lowpass", cut) * _env(m, 0.002, rng.uniform(0.04, 0.2))
        _place(out, _pan(x, rng.uniform(-0.3, 0.3)), int(round((s * step - offset) * SR)), 0.4)
    if rng.random() < 0.6:
        out = _delay(out, rng, int(3 * step * SR), rng.uniform(0.2, 0.5), rng.uniform(0.2, 0.5))
    return out


def render_arp(rng, n, bpm, offset, root, scale, progression):
    step = 60.0 / bpm / 4
    bar = step * 16
    out = np.zeros((2, n))
    kind = rng.choice(["saw", "square", "triangle", "sine", "pulse"])
    cut = rng.uniform(1500, 8000)
    rate = int(rng.choice([1, 2]))  # every 16th or 8th
    pattern = rng.permutation(4)
    num_steps = int(np.ceil((n / SR + offset) / step)) + 1
    for s in range(0, num_steps, rate):
        chord = _chord(scale, progression[int(s * step // bar) % len(progression)], 4)
        note = chord[pattern[(s // rate) % 4]] + 12 * int(rng.choice([0, 1], p=[0.7, 0.3]))
        m = int(step * rate * SR * rng.uniform(0.5, 1.0))
        x = _osc(float(midi_to_hz(64 + root + note)), m, kind, rng)
        x = _filt(x, "lowpass", cut) * _env(m, 0.003, rng.uniform(0.05, 0.25), sustain=0.2, release=0.01)
        _place(out, _pan(x, rng.uniform(-0.5, 0.5)), int(round((s * step - offset) * SR)), 0.25)
    if rng.random() < 0.7:
        out = _delay(out, rng, int(rng.choice([2, 3, 4]) * step * SR), rng.uniform(0.2, 0.5), rng.uniform(0.2, 0.4))
    return out


def render_fx(rng, n):
    t = np.arange(n) / SR
    noise = rng.standard_normal((2, n))
    if rng.random() < 0.5:  # riser
        x = _sweep_lowpass(noise, 300, 12000) * np.linspace(0, 1, n) ** 2
    else:  # downlifter / impact tail
        x = _sweep_lowpass(noise, 8000, 200) * np.exp(-t * rng.uniform(0.5, 3))
    return 0.15 * x


def render_other(rng, n, bpm, offset, root, scale):
    progression = [int(d) for d in rng.choice(7, size=int(rng.choice([1, 2, 4])))]
    progression[0] = 0
    out = np.zeros((2, n))
    layers = [render_pad, render_stabs, render_arp]
    chosen = [f for f in layers if rng.random() < 0.55] or [layers[int(rng.integers(3))]]
    for layer in chosen:
        out += layer(rng, n, bpm, offset, root, scale, progression)
    if rng.random() < 0.15:
        out += render_fx(rng, n)
    return _reverb(out, rng, rng.uniform(0.05, 0.35), rng.uniform(0.8, 3.0))


# ---------------------------------------------------------------------------


def render(rng: np.random.Generator, seconds: float = 7.8) -> dict[str, np.ndarray]:
    """Returns {"drums","bass","other"} -> float32 (2, n), sharing tempo and key."""
    n = int(round(seconds * SR))
    bpm = rng.uniform(165, 176) if rng.random() < 0.1 else rng.uniform(115, 150)
    offset = rng.uniform(0, 60.0 / bpm * 4)  # start anywhere in the bar
    root = int(rng.integers(12))
    scale = SCALES[rng.choice(list(SCALES), p=[0.45, 0.2, 0.1, 0.15, 0.1])]
    stems = {
        "drums": render_drums(rng, n, bpm, offset),
        "bass": render_bass(rng, n, bpm, offset, root, scale),
        "other": render_other(rng, n, bpm, offset, root, scale),
    }
    for k, v in stems.items():
        peak = np.max(np.abs(v)) + 1e-9
        stems[k] = (v / peak * rng.uniform(0.3, 0.9)).astype(np.float32)
    return stems
