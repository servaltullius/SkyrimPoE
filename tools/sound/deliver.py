"""Turn an sfx-skill render of build_sounds.py into the game's WAVs: 44.1 kHz, 16-bit, mono, checked one by one.

Usage: python deliver.py <sfx-skill scripts folder> <project.json> <render folder> <output folder>
"""
import json
from pathlib import Path
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[1])
import numpy as np
from sfxlib import loudness, wav

RATE = 44100
# Sounds that lead up to another one close at a fixed sample: (length, samples of fade). The explosion follows 0.5 s after
# the dart lodges, and the bolt falls 1.30 s into storm_charge.
CLOSES = {"dart_charge": (22050, 176), "storm_charge": (59535, 160)}


def downsample(x, loop):
    """48 to 44.1 kHz (147/160) in the frequency domain. A loop is one period, a one-shot gets silent guards."""
    n = len(x)
    if loop:
        assert n % 160 == 0
    else:
        x = np.pad(x, (960, 960 + (-n) % 160))
    m = len(x) * 147 // 160
    f = np.fft.rfftfreq(len(x), 1 / 48000)[:m // 2 + 1]
    fade = .5 + .5 * np.cos(np.pi * np.clip((f - 19800) / 2200, 0, 1))
    y = np.fft.irfft(np.fft.rfft(x)[:len(fade)] * fade, m) * (147 / 160)
    return y if loop else y[882:882 + round(n * 147 / 160)]


def measured_level(y, loop):
    """Loudness of the finished PCM on the kit's 48 kHz meter."""
    n = len(y)
    x = y if loop else np.pad(y, (882, 882 + (-n) % 147))
    spectrum = np.fft.rfft(x)
    if len(x) % 2 == 0:
        spectrum[-1] *= .5
    z = np.fft.irfft(spectrum, len(x) * 160 // 147) * (160 / 147)
    return loudness.loop_integrated(z) if loop else loudness.brief(z[960:960 + round(n * 160 / 147)])


def inspect(path, loop, target):
    y, meta = wav.read(path)
    assert [meta[k] for k in ("tag", "rate", "bits", "channels")] == [1, RATE, 16, 1]
    assert meta["loops"] == ([(0, len(y))] if loop else [])
    y = y.reshape(-1).astype(float)
    peak = (loudness.loop_true_peak_db if loop else loudness.true_peak_db)(y)
    assert peak <= -1, (path, peak)
    level = measured_level(y, loop)
    assert abs(level - target) < .15, (path, level, target)
    if loop:
        assert abs(y[0] - y[-1]) <= abs(np.diff(y)).max(), path
    return peak


def main():
    project, render, output = map(Path, sys.argv[2:5])
    settings = json.loads(project.read_text("utf-8"))
    sounds = json.loads((render / "resolved.json").read_text("utf-8"))["sounds"]
    assert {s["id"]: s["variants"] for s in settings["sounds"]} == {s["id"]: len(s["variants"]) for s in sounds}
    peaks = {}
    for s in sounds:
        loop = s["use"] == "loop"
        for v in s["variants"]:
            x, meta = wav.read(render / v["file"])
            assert (meta["channels"], meta["rate"], meta["bits"]) == (1, 48000, 24)
            y = downsample(x.reshape(-1).astype(float), loop)
            if s["id"] in CLOSES:
                n, fade = CLOSES[s["id"]]
                assert n - 150 <= len(y) < n + 3950 and np.max(abs(y[n:]), initial=0) < .02
                y = np.pad(y[:n], (0, max(0, n - len(y))))
                y[-fade:] *= .5 + .5 * np.cos(np.linspace(0, np.pi, fade))
            path = output / f"{s['id']}_{v['n']}.wav"
            path.write_bytes(wav.encode(y, rate=RATE, bits=16, seed=v["seed"], loop=(0, len(y)) if loop else None))
            peaks[path.name] = inspect(path, loop, settings["level"]["target_lufs"] + s["trim_db"])
    others = sorted({p.name for p in output.glob("*.wav")} - peaks.keys())
    print(f"{len(peaks)} sounds, highest true peak {max(peaks.values()):.2f} dBTP. Left alone: {', '.join(others) or 'none'}")


if __name__ == "__main__":
    main()
