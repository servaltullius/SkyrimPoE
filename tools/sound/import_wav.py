"""Bring finished WAVs from outside build_sounds.py to a set level: 44.1 kHz, 16-bit, mono.

Usage: python import_wav.py <sfx-skill scripts folder> <output folder> <LUFS> <one-shot.wav>...

build_sounds.py holds its files at -11 LUFS and cues.json turns some of them down. A peaky sound that is turned down
anyway keeps its peaks when the file itself is written at the lower level and its attenuationDb is left out.
"""
from pathlib import Path
import sys

sys.dont_write_bytecode = True
from deliver import RATE, inspect, measured_level
from sfxlib import dynamics, wav

# The ceiling and the most limiting build_sounds.py allows.
CEILING, LIMIT = -1.8, 6


def match(x, target):
    """Gain to the target level with the true peak held under CEILING. The limiter costs a little level, so repeat."""
    gain = target - measured_level(x, False)
    for _ in range(8):
        y, reduction = dynamics.limit(x * 10 ** (gain / 20), CEILING)
        short = target - measured_level(y, False)
        if abs(short) < .02:
            break
        gain += short
    if reduction > LIMIT:
        raise ValueError(f"Too peaky for {target} LUFS: {reduction:.1f} dB of limiting")
    return y, gain, reduction


def main():
    output, target = Path(sys.argv[2]), float(sys.argv[3])
    for path in map(Path, sys.argv[4:]):
        x, meta = wav.read(path)
        if (meta["channels"], meta["rate"]) != (1, RATE) or meta["loops"]:
            raise ValueError(f"Not a mono {RATE} Hz one-shot: {path}")
        y, gain, reduction = match(x.reshape(-1).astype(float), target)
        written = output / path.name
        written.write_bytes(wav.encode(y, rate=RATE, bits=16, seed=0, loop=None))
        peak = inspect(written, False, target)
        print(f"{path.name}: {gain:+.1f} dB, limited {reduction:.1f} dB, true peak {peak:.2f} dBTP")


if __name__ == "__main__":
    main()
