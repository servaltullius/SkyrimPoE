"""Draw the burned gas and pack it into the sheets that the fireball models play.

    python draw.py <work folder> [<work folder of another seed> ...]

Reads <work folder>/grids (written by simulate.py). Writes data/vfx/fireball_blast<1, 2, ...>_<fire, bit or smoke><0, 1, ...>.dds and frames.json,
which tells build_vfx_nifs.py when each picture is due. Needs numpy and opencv-python. It uses no GPU.
It works on POE_BLAST_WORKERS pictures at a time, 4 unless told otherwise. Each takes up to 1.7 GB of memory.

No sheet is larger than SHEET pixels, because players shrink larger textures to that size (Texture Downscaler does by default), which leaves
a picture of 512 pixels with 128 and the fire a blur.

The gas is marched from the front to the back. Smoke is stored as grey, so that the model can tint it, and fire as the colour to
show. The fire sheet laid over the smoke sheet gives the whole picture back.
"""
import json
import math
import os
import shutil
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import cv2
import numpy as np

import bc7

HERE = Path(__file__).resolve().parent
DATA = HERE.parents[2] / "data" / "vfx"
SPAN, MIDDLE = 6.9, 0.6                 # Width of a picture and the height of its middle. One unit is 100 game units.
SHEET = 1024
FIRE, SMOKE = (32, 512), (64, 256)      # Number of pictures and the size of one.
# For the lumps that fly off: a round piece out of a picture twice this size, its middle this far above the middle of that picture. The whole fire
# made small looks like a flower, and the same flower several times over.
BIT, BIT_UP = (16, 256), 0.13
FIRE_END, FIRE_EASE = 0.62, 1.35        # Seconds the fire sheet covers, and how much denser its pictures are at the start.
SMOKE_FROM, SMOKE_EASE = 0.05, 1.7
RATE = 60.0

SMOOTH = 0.55                           # Cells of blur that take the grain of the grid out.
MELT, MELT_END = 2.6, 0.13              # Cells of blur that turn the first lumps into one burst of light, and when it is over.
HEART = 0.15                            # Height of the point the gas is thrown out from.
# The grid is three times coarser than the picture, so gas straight from it looks like a heap of soft balls. Turbulence finer than the grid
# tears it. TEAR pulls the gas out along the way it flies and fades over TORN seconds, RUFFLE curls it every way from then on, and ROUGH makes
# fire hotter and cooler.
TEAR, TORN, RUFFLE, ROUGH = 0.125, 0.17, 0.05, 0.55
STREAK, DRIFT = 36.0, 11.0              # Noise cells across the sky seen from HEART and along one unit of distance: streaks that point outwards.
CURL = 13.0                             # Noise cells in one unit for RUFFLE.
ROOM = 9                                # Cells added around the gas for what is pulled out.
# The noise is read along axes that are all askew to the view. Along the axes of the picture one border between its cells stood in the middle of every
# slice, edge on to the viewer, and drew a straight line down through the fire.
ASKEW = np.linalg.qr(np.array([(3.0, 1.0, 1.6), (-1.3, 3.0, 0.8), (-1.1, -1.5, 3.0)]))[0].astype(np.float32)
# The gas stops flying after a fifth of a second, and fire that only changes colour from then on looks like a painting of fire. So from ROLL_FROM
# seconds on swirls, ROLLS noise cells in one unit, push it about by up to ROLL units within ROLL_SEC seconds and it lifts by LIFT in the middle.
# The swirls themselves and the creases in the fire rise and turn into others, by TURN noise cells in all.
ROLL, ROLLS, ROLL_FROM, ROLL_SEC, LIFT, TURN = 0.19, 18.0, 0.07, 0.34, 0.48, 22.0
# Fire burns out in one place after another, from the outline to the middle, between BURN_FROM and BURN_SEC seconds later. UNEVEN is how much
# earlier or later a place is than its neighbours and RIM how much earlier the outline is. What burns out turns into SOOT times as much smoke.
BURN_FROM, BURN_SEC, UNEVEN, RIM, SOOT = 0.07, 0.56, 0.44, 0.52, 0.33
SMOKE_CUT, SMOKE_THICK, FIRE_THICK = 0.015, 26.0, 11.0
# After frame LAST the gas hardly moves and only spreads along the axes of the grid, which turns the cloud into a box. So later pictures are
# drawn from that frame, and slow swirls carry its smoke on, up to BILLOW units after BREAK more seconds, with BILLOWS noise cells in one unit.
# It dissolves first where it is thin and where noise, PATCH cells in one unit, says so. The higher FIRM, the less of it is left in the end.
# THIN is how much thinner the gas gets, and after FADE seconds the picture of it has lost two thirds of its opacity, since the thick middle would
# stay a black curtain otherwise. The pictures do all the fading, because games with linear lighting raise the opacity of a material to a
# power, and smoke that fades by its material is gone in half the time there. Fire goes out over OUT seconds.
LAST, BREAK, BILLOW, BILLOWS, PATCH, FIRM, THIN, FADE, OUT = 25, 0.9, 0.26, 10.0, 9.0, 0.8, 1.5, 0.28, 0.07
# From WEAR seconds on smoke also goes from OUTLINE to BORDER of the way to the border of the picture, unevenly by up to RAGGED. None may be left at
# 0.94 of the way: that is the wall of the simulated box, and smoke that leans on it ends in a straight line.
OUTLINE, BORDER, RAGGED, WEAR = 0.34, 0.74, 0.18, 0.15
FIRE_OUTLINE, FIRE_BORDER = 0.52, 0.76  # The same for fire, at any time.
SUN, SKY, ALBEDO = 0.95, 0.75, 0.6
# Opacity as stored is the one wanted to the power of 1 / this: games with linear lighting raise it to about this power (measured
# with steps of opacity in the game). Without this, fire meant to hide 60 % of what is behind it hid 30 %, and grey smoke shone through it.
POWER = 2.4
SHADE, NOOK = 0.5, 0.17                 # How much the gas above and around a point darkens it.
EMBER_FROM, EMBER = 1.25, 0.35          # Smoke hotter than this still glows a little.
SPILL, SPILL_FAR = 0.99, 0.055          # Firelight on the smoke next to it.
CONTRAST, GREY = 2.4, 0.62              # Contrast of the smoke and the grey it turns on.
HEAT_GAIN, YOUNG, YOUNG_SEC = 1.7, 1.1, 0.07  # How hot fire looks, and how much hotter still at the very start.
# The middle is this much hotter than the outline, until CORE_SEC. Without it bright patches lie about anywhere, as on marble.
CORE, COOL, CORE_SEC = 1.10, 0.48, 0.36
THICKER, THICKER_SEC = 1.5, 0.10        # How much denser fire is at the very start.
RELIEF, FOLD = 0.50, 0.10                # How much cooler fire is where it bulges towards the viewer, and how wide a bulge is.
# Colour of fire by how hot it looks, as stored. Shown at strength 1.15 in a game with linear lighting these come out as dark brown red, orange,
# yellow and nearly white. Measured there with a colour chart: red is full from about 110 on, and with less than 0.4 as much green as red
# every colour is the same bright red. From 0.53 on it is orange, from 0.68 on yellow.
STOPS = [0.0, 0.12, 0.28, 0.45, 0.65, 0.85, 1.0]
COLOURS = np.array([(9, 4, 1), (26, 13, 4), (52, 28, 8), (96, 53, 14), (142, 85, 22), (186, 136, 54), (222, 205, 155)], np.float32) / 255


def blur(volume: np.ndarray, deep: float, flat: float) -> np.ndarray:
    """Blur a volume (depth, height, width) by this many cells along the depth and across."""
    out = np.stack([cv2.GaussianBlur(s, (0, 0), max(flat, 0.1)) for s in volume])
    d, h, w = out.shape
    if d == 1:
        return out
    return cv2.GaussianBlur(out.reshape(d, h * w), (1, 0), sigmaX=0.01, sigmaY=max(deep, 0.1)).reshape(d, h, w)


def turbulence(seed: int = 3, size: int = 128) -> np.ndarray:
    """A cube of noise around 0 in which finer swirls are weaker, the same on every run. It repeats in every direction."""
    spectrum = np.fft.rfftn(np.random.default_rng(seed).standard_normal((size, size, size)))
    k = np.sqrt(np.fft.fftfreq(size)[:, None, None] ** 2 + np.fft.fftfreq(size)[None, :, None] ** 2 + np.fft.rfftfreq(size)[None, None, :] ** 2) * size
    noise = np.fft.irfftn(spectrum * np.where(k < 5, 0, np.maximum(k, 1) ** -2.1), (size, size, size))
    return np.clip(noise / noise.std(), -2.5, 2.5).astype(np.float32)


NOISE = None


def view(path: Path, size: int):
    """Resample the grids to the pixels of the picture: (depth, height, width), the near side and the top first."""
    frame = int(path.stem)
    z = np.load(path.with_name(f"{min(frame, int(LAST)):04d}.npz"))
    step = (z["hi"] - z["lo"]) / (np.array(z["density"].shape) - 1)
    melt = MELT * max(0.0, 1 - (frame - 1) / RATE / MELT_END)
    pad = int(np.ceil(3 * (SMOOTH + melt))) + ROOM
    lo, hi = z["lo"] - pad * step, z["hi"] + pad * step
    half, pixel = SPAN / 2, SPAN / size
    xs = np.linspace(-half, half, size, dtype=np.float32)
    zs = np.linspace(MIDDLE + half, MIDDLE - half, size, dtype=np.float32)
    columns, rows = np.flatnonzero((xs >= lo[0]) & (xs <= hi[0])), np.flatnonzero((zs >= lo[2]) & (zs <= hi[2]))
    xs, zs = xs[columns], zs[rows]
    deep = max(1, round((hi[1] - lo[1]) / pixel / 2))  # A step in depth is two pixels long.
    out = []
    for name in ("density", "flame", "temperature"):
        cells = np.pad(z[name].astype(np.float32).transpose(1, 2, 0), pad)
        wide = SMOOTH + (melt if name == "flame" else 0.0)
        cells = blur(cells, wide, wide)
        mx = np.tile((xs - lo[0]) / (hi[0] - lo[0]) * (cells.shape[2] - 1), (len(zs), 1)).astype(np.float32)
        mz = np.tile(((zs - lo[2]) / (hi[2] - lo[2]) * (cells.shape[1] - 1))[:, None], (1, len(xs))).astype(np.float32)
        slices = np.empty((deep, len(zs), len(xs)), np.float32)
        for j, at in enumerate(np.linspace(0, cells.shape[0] - 1, deep)):
            i, part = int(at), at - int(at)
            between = cells[i] * (1 - part) + cells[min(i + 1, cells.shape[0] - 1)] * part
            slices[j] = cv2.remap(between.astype(np.float32), mx, mz, cv2.INTER_CUBIC, borderMode=cv2.BORDER_CONSTANT, borderValue=0)
        out.append(np.maximum(slices, 0))
    # The swirls sit still in the gas: they are blown up together with the burst.
    global NOISE
    NOISE = turbulence() if NOISE is None else NOISE
    age, late = (frame - 1) / RATE, max(0.0, (frame - LAST) / RATE)
    out[1] *= math.exp(-late / OUT)
    out[2] *= math.exp(-late / (4 * OUT))
    solid = max(float(np.percentile(out[0][out[0] > SMOKE_CUT], 90)), 1e-3) if (out[0] > SMOKE_CUT).any() else 1.0
    grown, torn = 0.35 + 1.35 * (1 - np.exp(-age / 0.06)), np.exp(-age / TORN)
    rolling, burned = min(1.0, max(0.0, age - ROLL_FROM) / ROLL_SEC), min(1.0, max(0.0, age - BURN_FROM) / BURN_SEC)
    turned, risen, reach = TURN * (1 - math.exp(-age / 0.3)), 0.8 * LIFT * rolling, float(z["hi"][0] - z["lo"][0]) / 2
    wide, high, side = len(xs), len(zs), len(NOISE)
    x, y = np.meshgrid(xs, zs - HEART)
    column, row = np.meshgrid(np.arange(wide, dtype=np.float32), np.arange(high, dtype=np.float32))
    x2, y2 = x[::2, ::2], y[::2, ::2]
    for j, at in enumerate(np.linspace(lo[1], hi[1], deep)):
        outward = STREAK / (np.sqrt(x2 * x2 + y2 * y2 + at * at) + 0.4) + DRIFT / grown

        def swirl(shift: int, scale: np.ndarray | float, risen: float = 0.0, turned: float = 0.0) -> np.ndarray:
            a, b, c = ((np.floor((p * x2 + q * (y2 - risen) + r * np.float32(at)) * scale).astype(np.int32) + shift * (i + 1)) % side
                       for i, (p, q, r) in enumerate(ASKEW))
            c = (c + int(turned)) % side
            return cv2.resize(cv2.GaussianBlur(NOISE[c, b, a], (0, 0), 0.7), (wide, high), interpolation=cv2.INTER_LINEAR)

        def drift(shift: int, scale: float, deeper: float = 1.0, risen: float = 0.0, turned: float = 0.0) -> np.ndarray:
            # The same noise read between its cells, for swirls many pixels wide.
            a, b, c = (v * scale + shift * (i + 1) for i, v in enumerate((x2, y2 - risen, at * deeper)))
            c += turned
            part, c = c - np.floor(c), int(np.floor(c))
            flat = NOISE[c % side] * (1 - part) + NOISE[(c + 1) % side] * part
            flat = cv2.remap(flat.astype(np.float32), (a % side).astype(np.float32), (b % side).astype(np.float32), cv2.INTER_LINEAR, borderMode=cv2.BORDER_WRAP)
            return cv2.resize(flat, (wide, high), interpolation=cv2.INTER_LINEAR)

        pull, curl = TEAR * torn * (swirl(0, outward) + 0.4 * swirl(41, 2.2 * outward)), RUFFLE * grown / pixel
        mx = column + x * pull / pixel + curl * swirl(17, CURL / grown)
        mz = row - y * pull / pixel + curl * swirl(29, CURL / grown)
        if rolling > 0:
            pushed = rolling * ROLL / pixel
            mx += pushed * drift(23, ROLLS, 1.0, risen, turned)
            mz += pushed * drift(67, ROLLS, 1.0, risen, turned) + rolling * LIFT / pixel * np.exp(-(x * x + at * at) / 1.7)
        broken = min(1.0, late / BREAK)
        if broken > 0:
            carried = math.sqrt(broken) * BILLOW / pixel
            mx += carried * (drift(83, BILLOWS) + 0.45 * drift(19, 2.3 * BILLOWS))
            mz += carried * (drift(97, BILLOWS) + 0.45 * drift(37, 2.3 * BILLOWS))
        for volume in out:
            volume[j] = cv2.remap(volume[j], mx.astype(np.float32), mz.astype(np.float32), cv2.INTER_LINEAR, borderMode=cv2.BORDER_CONSTANT, borderValue=0)
        if broken > 0:  # The holes go through the cloud from front to back; otherwise the gas behind would fill them.
            patch = drift(71, PATCH, 0.2) + 0.5 * drift(59, 2.1 * PATCH, 0.3) + 0.25 * drift(47, 4.6 * PATCH, 0.5)
            out[0][j] *= np.clip((np.sqrt(np.minimum(out[0][j] / solid, 1)) + 0.28 * patch + 1.0 - (1.0 + FIRM) * broken ** 0.75) / 0.6, 0, 1)
        # Sharp creases where the noise crosses 0, as in a flame front.
        out[1][j] *= np.clip(1 + ROUGH * (np.abs(torn * swirl(53, 1.5 * outward) + (1 - torn) * swirl(61, 1.6 * CURL / grown, risen, turned)) - 0.8), 0.15, 2.0)
        if burned > 0:
            place = UNEVEN * (drift(31, 11.0, 1.0, risen) + 0.5 * drift(43, 27.0, 1.0, risen, turned)) - RIM * (x * x + y * y + at * at) / reach ** 2
            kept = np.clip((1.0 - 1.5 * burned + min(1.0, 3.0 * burned) * place) / 0.4, 0, 1)
            out[0][j] += SOOT * out[1][j] * (1 - kept)
            out[1][j] *= kept
    return *out, float(hi[1] - lo[1]) / deep, pixel, rows[0], columns[0]


def march(path: Path, size: int) -> dict[str, np.ndarray | float]:
    """What each pixel sees, front to back: how much fire and smoke, how hot the fire is, the light on the smoke and how deep it all is."""
    density, flame, heat, deep, pixel, top, left = view(path, size)
    age, late = max(0.0, (int(path.stem) - 1) / RATE - WEAR), max(0.0, (int(path.stem) - LAST) / RATE)
    across = (np.arange(left, left + density.shape[2]) + 0.5) / size * 2 - 1
    down = (np.arange(top, top + density.shape[1]) + 0.5) / size * 2 - 1
    ragged = cv2.resize(NOISE[11, :56, :56].astype(np.float32), (size, size), interpolation=cv2.INTER_CUBIC)[top:top + density.shape[1], left:left + density.shape[2]]
    away = np.hypot(across[None, :], 1.12 * down[:, None]) + RAGGED * np.clip(ragged, -1, 1)
    rim = np.clip((away - OUTLINE) / (BORDER - OUTLINE), 0, 1).astype(np.float32)
    thickest = float(np.percentile(density[density > SMOKE_CUT], 98)) if (density > SMOKE_CUT).any() else 0.0
    fire_rim = np.clip((away - FIRE_OUTLINE) / (FIRE_BORDER - FIRE_OUTLINE), 0, 1).astype(np.float32) ** 1.5
    cut = SMOKE_CUT + np.maximum(rim ** 1.5 * min(1.0, age / 0.25), fire_rim) * thickest
    density = np.maximum(density - cut, 0) * SMOKE_THICK * math.exp(-THIN * min(1.0, late / BREAK))
    level = np.clip(np.clip(flame, 0, 1) - fire_rim, 0, 1)
    embers = np.clip((heat - EMBER_FROM) / 1.4, 0, 1) * EMBER * np.minimum(density / SMOKE_THICK * 6, 1)
    thick = FIRE_THICK * (1 + THICKER * math.exp(-(int(path.stem) - 1) / RATE / THICKER_SEC))
    block = density + level * thick
    sun = np.exp(-np.cumsum(block, axis=1) * pixel * SHADE)
    sky = np.exp(-blur(block, 0.10 / deep, 0.10 / pixel) * NOOK)
    seen = np.exp(-np.concatenate([np.zeros_like(block[:1]), np.cumsum(block, axis=0)]) * deep)
    part = seen[:-1] - seen[1:]
    of_smoke = part * density / np.maximum(block, 1e-6)
    of_fire = part - of_smoke
    near_fire = blur(level * level, SPILL_FAR / deep, SPILL_FAR / pixel) * SPILL
    far = (np.arange(len(part), dtype=np.float32) * deep)[:, None, None]
    drawn = {
        "hidden": 1 - seen[-1],
        "fire": of_fire.sum(0),
        "heat": (of_fire * level).sum(0),
        "smoke": (of_smoke * (SUN * sun + SKY * sky) * ALBEDO).sum(0),
        "glow": (of_smoke * (near_fire + embers)).sum(0),
        "depth": (part * far).sum(0),
    }
    h, w = drawn["fire"].shape
    full = {"left": math.exp(-(late / FADE) ** 1.3), "age": (int(path.stem) - 1) / RATE, "gain": HEAT_GAIN * (1 + YOUNG * float(np.exp(-(int(path.stem) - 1) / RATE / YOUNG_SEC)))}
    for name, values in drawn.items():
        full[name] = np.zeros((size, size), np.float32)
        full[name][top:top + h, left:left + w] = values
    return full


def split(seen: dict[str, np.ndarray | float]) -> dict[str, tuple[np.ndarray, np.ndarray]]:
    """One picture as a fire layer and the smoke behind it, each as colour (linear) and opacity."""
    hidden, size = np.clip(seen["hidden"], 0, 1), len(seen["hidden"])
    share = seen["fire"] + 1e-4
    # Gas that bulges out has burned longer and is cooler; the folds between are where it still burns.
    depth, near = seen["depth"] / np.maximum(hidden, 1e-3), FOLD * size / SPAN
    weight = cv2.GaussianBlur(hidden, (0, 0), near) + 1e-4
    bulge = cv2.GaussianBlur(depth * hidden, (0, 0), near) / weight - depth
    heat = seen["gain"] * seen["heat"] / share * np.exp(-RELIEF * np.clip(bulge / FOLD, -0.6, 1.0))
    # Hottest in the middle of the burst and cooler towards its outline.
    at = (np.arange(size) + 0.5) / size * SPAN
    far = np.hypot(at[None, :] - SPAN / 2, (SPAN / 2 + MIDDLE - HEART) - at[:, None]) / max(math.sqrt(float(hidden.sum()) / math.pi) * SPAN / size, 1e-3)
    young = math.exp(-(seen["age"] / CORE_SEC) ** 2)
    heat *= 1 + young * (COOL + CORE * np.exp(-(far / 0.6) ** 2) - 1)
    lit = np.clip(seen["glow"], 0, 1)
    over = np.clip(seen["fire"] + lit * 0.9, 0, 0.995)
    hot = (heat * seen["fire"] + np.minimum(lit, 0.5) * lit * 0.9) / np.maximum(seen["fire"] + lit * 0.9, 1e-4)
    colour = np.stack([np.interp(hot, STOPS, COLOURS[:, c]) for c in range(3)], -1).astype(np.float32) ** 2.2
    behind = np.clip(1 - (1 - hidden) / np.maximum(1 - over, 5e-3), 0, 1)
    grey = seen["smoke"] / np.maximum(1 - over, 0.05) / np.maximum(behind, 1e-3)
    behind *= seen["left"]
    grey = GREY + (grey - GREY) * CONTRAST
    grey = np.clip(np.where(grey < 0.3, 0.3 * np.exp((grey - 0.3) / 0.45), grey), 0, 1)  # Shade that is never black: a black patch reads as a hole.
    fire, smoke = (colour, over ** (1 / POWER)), (np.repeat(grey[..., None], 3, -1), behind ** (1 / POWER))
    return {"fire": fire, "bit": fire, "smoke": smoke}


def picture(job: tuple[str, str, int]) -> np.ndarray:
    """One cell of a sheet: sRGB colour and opacity."""
    path, kind, size = job
    cv2.setNumThreads(1)
    return cell(march(Path(path), size * 2 if kind == "bit" else size), kind, size)


def cell(seen: dict[str, np.ndarray], kind: str, size: int) -> np.ndarray:
    colour, opacity = split(seen)[kind]
    colour = np.clip(colour, 0, 1)
    if kind == "bit":
        left, top = size // 2, int(size * (0.5 - 2 * BIT_UP))
        colour, opacity = (layer[top:top + size, left:left + size] for layer in (colour, opacity))
        down, across = np.mgrid[:size, :size] / (size / 2) - 1
        opacity = opacity * np.clip((0.92 - np.hypot(across, down) + 0.16 * cv2.resize(NOISE[29, :40, :40], (size, size), interpolation=cv2.INTER_CUBIC)) / 0.35, 0, 1)
    # Clear pixels take the colour around them. Without this, filtering draws a dark rim.
    weight = opacity[..., None] + 1e-5
    around = cv2.GaussianBlur((colour * weight).astype(np.float32), (0, 0), 6) / np.maximum(cv2.GaussianBlur(weight.astype(np.float32), (0, 0), 6), 1e-6)[..., None]
    own = np.clip(opacity * 12, 0, 1)[..., None]
    # The border stays clear so that the next picture does not shine through, and smoke that drifts out of the picture thins out
    # towards a round outline instead of ending in a straight line.
    at = np.abs((np.arange(size) + 0.5) / size - 0.5) * 2
    power, wide = (2.0, 0.12) if kind == "smoke" else (3.0, 0.10)
    out = (at[:, None] ** power + at[None, :] ** power) ** (1 / power)
    edge = np.clip((0.97 - out) / wide, 0, 1)
    return np.concatenate([(colour * own + around * (1 - own)) ** (1 / 2.2), (opacity * edge * edge * (3 - 2 * edge))[..., None]], -1).astype(np.float32)


def smaller(sheet: np.ndarray, cell: int) -> list[np.ndarray]:
    """The mip levels. They stop while a picture is still 16 pixels wide, so that pictures never mix."""
    levels = [sheet]
    while cell // 2 >= 16:
        cell //= 2
        last = levels[-1]
        h, w = last.shape[:2]
        opacity = last[..., 3:] + 1e-3
        mean = np.concatenate([last[..., :3] * opacity, opacity], -1).reshape(h // 2, 2, w // 2, 2, 4).mean((1, 3))
        levels.append(np.concatenate([mean[..., :3] / mean[..., 3:], np.maximum(mean[..., 3:] - 1e-3, 0)], -1))
    return [np.clip(level * 255 + 0.5, 0, 255).astype(np.uint8) for level in levels]


SIMULATIONS = 2  # build_vfx_nifs.py reads this many from frames.json


def choose(have: np.ndarray, times: np.ndarray) -> list[int]:
    """The burned frames closest to these times. Where two times share a frame, the next free frame fills the gap."""
    chosen = sorted({int(have[np.abs((have - 1) / RATE - t).argmin()]) for t in times})
    spare = [int(f) for f in have if chosen[0] <= f <= chosen[-1] and f not in chosen]
    return sorted(chosen + spare[:len(times) - len(chosen)])


def draw(grids: Path, out: Path, name: str, pool: ProcessPoolExecutor) -> dict[str, list[float]]:
    """Draws one simulation and returns when each picture is due."""
    have = np.array(sorted(int(p.stem) for p in grids.glob("*.npz")))
    last = (have[-1] - 1) / RATE
    wanted = {
        "fire": (*FIRE, np.linspace(0, 1, FIRE[0]) ** FIRE_EASE * FIRE_END),
        "bit": (*BIT, np.linspace(0, 1, BIT[0]) ** FIRE_EASE * FIRE_END),
        "smoke": (*SMOKE, SMOKE_FROM + np.linspace(0, 1, SMOKE[0]) ** SMOKE_EASE * (last - SMOKE_FROM)),
    }
    seconds = {}
    for kind, (count, cell, times) in wanted.items():
        frames, side = choose(have, times), SHEET // cell
        drawn = pool.map(picture, [(str(grids / f"{f:04d}.npz"), kind, cell) for f in frames])
        for page in range(count // side ** 2):
            sheet = np.zeros((SHEET, SHEET, 4), np.float32)
            for i in range(side ** 2):
                y, x = i // side * cell, i % side * cell
                sheet[y:y + cell, x:x + cell] = next(drawn)
            bc7.write_dds(out / f"{name}_{kind}{page}.dds", smaller(sheet, cell))
        seconds[kind] = [round((f - 1) / RATE, 4) for f in frames]
        print(f"{name}_{kind}", count // side ** 2, "sheets")
    return seconds


def main() -> None:
    folders = [Path(folder) / "grids" for folder in sys.argv[1:]]
    if len(folders) != SIMULATIONS or not all(any(folder.glob("*.npz")) for folder in folders):
        raise SystemExit(f"Give the folders of all {SIMULATIONS} simulations. The models and frames.json use them together")
    # The pictures and frames.json belong together, so nothing is replaced until every picture is drawn.
    with tempfile.TemporaryDirectory(prefix="poe-blast-") as made:
        with ProcessPoolExecutor(int(os.environ.get("POE_BLAST_WORKERS", "4"))) as pool:
            due = [draw(folder, Path(made), f"fireball_blast{i}", pool) for i, folder in enumerate(folders, 1)]
        for picture_file in sorted(Path(made).iterdir()):
            shutil.copyfile(picture_file, DATA / picture_file.name)
    (HERE / "frames.json").write_text(json.dumps(due) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
