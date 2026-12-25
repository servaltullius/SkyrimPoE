"""Summarise the PoE2 effect and sound definitions behind one skill, as numbers to design against.

The extracted client files stay outside this repository. This tool reads them and prints when each
layer starts, how long it lives, how many particles it has, its colour, size and speed curves, and
the names and lengths of its sounds. It never copies a texture, mesh, animation or sound.

    python tools/poe2/art_reference.py gem.IceNova
    python tools/poe2/art_reference.py --file metadata/effects/spells/cold_icenova/icenova.ao
    python tools/poe2/art_reference.py --all --out G:/skyrim-build/poe2-asset-lab/skill-notes

data/poe2/art-reference.json lists which client files belong to which gem.
"""
from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_LAB = Path("G:/skyrim-build/poe2-asset-lab")
DEFAULT_RAW = DEFAULT_LAB / "reference-20261222" / "raw"
DEFAULT_AUDIO = DEFAULT_LAB / "skill-audio-20261222"
SEEDS = ROOT / "data" / "poe2" / "art-reference.json"

ANIMATION_BLOCK = re.compile(r"(\w+)\s*\{\s*animations\s*=\s*'(\[.*?\])'", re.S)
CLIENT_FILE = re.compile(r'"((?:Metadata|Art)/[^"]+\.(?:ao|epk|pet|trl))"', re.I)
FOLLOWED = (".ao", ".epk", ".pet", ".trl")
FSB_RATES = {1: 8000, 2: 11000, 3: 11025, 4: 16000, 5: 22050, 6: 24000, 7: 32000, 8: 44100, 9: 48000}


def decode(data: bytes) -> str:
    """Client text is UTF-16 with a mark, UTF-16 without one, or UTF-8."""
    if data[:2] == b"\xff\xfe":
        return data[2:].decode("utf-16-le")
    if data[1:2] == b"\0":
        return data.decode("utf-16-le")
    return data.decode("utf-8-sig")


class Client:
    def __init__(self, raw: Path):
        self.raw = raw
        self.missing: list[str] = []

    def text(self, path: str) -> str | None:
        file = self.raw / path.lower()
        if not file.is_file():
            self.missing.append(path)
            return None
        return decode(file.read_bytes())

    def json(self, path: str) -> dict | None:
        text = self.text(path)
        return json.loads(text[text.index("{"):]) if text and "{" in text else None


def curve(parameter: dict) -> list[tuple[float, float]] | None:
    points = parameter.get("points")
    return [(p["time"], p["value"]) for p in points] if points else None


def brief(points: list[tuple[float, float]]) -> str:
    values = [value for _, value in points]
    if max(values) - min(values) < 1e-6:
        return f"{values[0]:.3g}"
    return " ".join(f"{time:.2g}:{value:.3g}" for time, value in points)


def material(client: Client, path: str) -> dict[str, str]:
    """The named curves and constants of a particle material that describe its look."""
    source = client.json(path)
    if source is None:
        return {}
    found: dict[str, str] = {}
    for texture in source.get("textures", []):
        found.setdefault("texture", Path(texture["filename"]).stem)
    for graph in source.get("graphinstances", []):
        graph_name = Path(graph["parent"]).stem
        for parameter in graph.get("custom_parameters", []):
            values = parameter.get("parameters") or [{}]
            value, name = values[0], parameter["name"].strip(" -")
            if name.lower() == "colour" and "R" in value:
                for channel in "RGBA":
                    if points := curve(value.get(channel, {})):
                        found[f"colour.{channel}"] = brief(points)
            elif points := curve(value):
                spread = value.get("variance") or 0
                found[f"{graph_name}.{name}"] = brief(points) + (f" ±{spread:.3g}" if spread else "")
            elif "value" in value and not isinstance(value["value"], (bool, str)):
                numbers = value["value"] if isinstance(value["value"], list) else [value["value"]]
                found[f"{graph_name}.{name}"] = ",".join(f"{number:.3g}" for number in numbers)
            elif "path" in value:
                found.setdefault("texture", Path(value["path"]).stem)
    return found


def old_curve(tokens: list[str], channel: int = 0) -> list[tuple[float, float]] | None:
    """`width count {time value.. "Linear"}`, `count {time value Linear}`, or bare evenly spaced values."""
    if any(token.startswith('"') for token in tokens):
        width, count, first = int(tokens[0]), int(tokens[1]), 2
    elif any(token.isalpha() for token in tokens):
        width, count, first = 1, int(tokens[0]), 1
    else:
        values = [float(token) for token in tokens]
        return [(index / max(len(values) - 1, 1), value) for index, value in enumerate(values)] or None
    step = width + 2
    return [(float(tokens[first + step * i]), float(tokens[first + step * i + 1 + channel])) for i in range(count)] or None


def old_particles(text: str) -> list[dict]:
    """The older particle format: one brace block of plain fields per emitter, whatever the version line says."""
    layers = []
    for body in re.findall(r"^\{(.*?)^\}", text, re.S | re.M):
        rows = [line.split() for line in body.splitlines() if line.strip()]
        fields = {row[0].removesuffix("_V2"): row[1:] for row in rows}
        material_name = re.search(r'"([^"]+\.mat)"', body)
        look = {}
        hexes = fields.get("colour", [])
        if hexes and all(re.fullmatch(r"[0-9a-f]{1,8}", token, re.I) for token in hexes):
            shades = [bytes.fromhex(token.zfill(8)) for token in hexes]  # alpha, red, green, blue
            channels = [[(index / max(len(shades) - 1, 1), shade[byte] / 255) for index, shade in enumerate(shades)]
                        for byte in (1, 2, 3, 0)]
        elif fields.get("colour"):
            channels = [old_curve(fields["colour"], index) for index in range(4)]
        elif "colour" in fields:
            start = next(index for index, row in enumerate(rows) if row[0].removesuffix("_V2") == "colour")
            channels = [old_curve(row) for row in rows[start + 1:start + 5]]
        else:
            channels = [old_curve(fields.get(name, [])) for name in ("r", "g", "b", "opacity")]
        for letter, values in zip("RGBA", channels):
            if values:
                look[f"colour.{letter}"] = brief(values)
        for name in ("scale", "velocity_along", "velocity_up", "up_acceleration_graph", "particles_per_second"):
            if values := old_curve(fields.get(name, [])):
                look[name] = brief(values)
        life, vary, emit_for = (float((fields.get(name) or ["0"])[0]) for name in
                                ("particle_duration", "particle_duration_variance", "emitter_duration"))
        endless = (fields.get("is_infinite") or ["0"])[0] == "1"
        rate = old_curve(fields.get("particles_per_second", []))
        layers.append({
            "layer": Path(material_name[1]).stem if material_name else rows[0][0],
            "delay": [0.0, 0.0],
            "life": [round(max(life - vary, 0), 3), round(life + vary, 3)],
            "count": max(1, round(rate[0][1] * emit_for)) if rate and not endless else None,
            "continuous": endless,
            "emitFor": emit_for,
            "look": look,
        })
    return layers


def particles(client: Client, path: str) -> list[dict]:
    """Layers of a particle file. A file may hold older plain blocks, newer JSON emitters, or both."""
    text = client.text(path) or ""
    json_start = re.search(r'\{\s*"', text)
    older, newer = (text[:json_start.start()], text[json_start.start():]) if json_start else (text, "{}")
    layers = old_particles(older)
    for emitter in json.loads(newer).get("gpu_emitters", []):
        interval = emitter.get("interval", {})
        layer = {
            "layer": Path(emitter.get("update_material") or "unnamed").stem,
            "delay": [round(interval.get(key, 0.0), 3) for key in ("min_start", "max_start")],
            "life": [round(emitter[key], 3) for key in ("particle_duration_min", "particle_duration_max")],
            "count": emitter.get("particles_count"),
            "continuous": emitter.get("is_continuous", False),
            "emitFor": round(emitter.get("emitter_duration_max", 0.0), 3),
        }
        if mesh := emitter.get("particle_mesh"):
            layer["mesh"] = Path(mesh).stem
        look = material(client, emitter["update_material"]) if emitter.get("update_material") else {}
        for render in emitter.get("render_passes", []):
            if render.get("render_material"):
                for key, value in material(client, render["render_material"]).items():
                    look.setdefault(key, value)
        layer["look"] = look
        layers.append(layer)
    return layers


def trails(client: Client, path: str) -> list[dict]:
    text = client.text(path)
    layers = []
    for body in re.findall(r"\{(.*?)\}", text or "", re.S):
        fields = dict(line.strip().split(None, 1) for line in body.splitlines() if len(line.split()) > 1)
        layers.append({
            "layer": Path(fields.get("material", '"trail"').strip('"')).stem,
            "life": float(fields.get("segment_duration", 0)),
            "look": {key: fields[key] for key in ("scale", "opacity", "r", "g", "b") if key in fields},
        })
    return layers


def animated_object(client: Client, path: str) -> dict:
    text = client.text(path)
    if text is None:
        return {}
    events = []
    for block, body in ANIMATION_BLOCK.findall(text):
        for animation in json.loads(body):
            for event in animation.get("events", []):
                detail = {key: value for key, value in event.items()
                          if key not in ("type", "time", "id", "bone_name", "bone_group")}
                events.append({"animation": animation["name"], "time": round(event.get("time", 0.0), 3),
                               "kind": block, **detail})
    events.sort(key=lambda event: (event["animation"], event["time"]))
    named = {event.get("filename", "").lower() for event in events}
    attached = [name for name in dict.fromkeys(CLIENT_FILE.findall(text)) if name.lower() not in named]
    return {"events": events, "attached": attached}


def timeline(client: Client, path: str) -> dict:
    """Named moments of a character animation timeline, such as the contact frame."""
    source = client.json(path) or {}
    moments: dict[str, dict] = {}
    for animation in source.get("animations", []):
        inherited = (animation.get("view") or {}).get("inherit_animation_events", [])
        known = {event_id: name for parent in inherited for event_id, name in moments.get(parent, {}).get("ids", {}).items()}
        ids, times = {}, {}
        for event in animation.get("events", []):
            name = event.get("name") or known.get(event.get("id")) or event.get("type")
            ids[event.get("id")] = name
            if name and "time" in event:
                times.setdefault(name, []).append(round(event["time"], 3))
        moments[animation["name"]] = {"ids": {**known, **ids}, "times": times}
    return {name: entry["times"] for name, entry in moments.items() if entry["times"]}


def bank_samples(data: bytes) -> list[dict]:
    """Names and lengths from the FSB5 header inside an FMOD bank. The audio itself is not decoded."""
    samples, start = [], data.find(b"FSB5")
    while start >= 0:
        version, count, header_size, name_size, data_size, _mode = struct.unpack_from("<6I", data, start + 4)
        cursor = start + (60 if version else 64)
        names = cursor + header_size
        rows = []
        for _ in range(count):
            packed, = struct.unpack_from("<Q", data, cursor)
            cursor += 8
            rate = FSB_RATES.get(packed >> 1 & 15, 0)
            channels = {0: 1, 1: 2, 2: 6, 3: 8}[packed >> 5 & 3]
            frames, more = packed >> 34, packed & 1
            while more:
                chunk, = struct.unpack_from("<I", data, cursor)
                cursor += 4
                size, kind, more = chunk >> 1 & 0xFFFFFF, chunk >> 25, chunk & 1
                if kind == 2:
                    rate, = struct.unpack_from("<I", data, cursor)
                cursor += size
            rows.append((rate, channels, frames))
        for index, (rate, channels, frames) in enumerate(rows):
            name = str(index)
            if name_size:
                offset, = struct.unpack_from("<I", data, names + 4 * index)
                begin = names + offset
                name = data[begin:data.index(b"\0", begin)].decode("utf-8", "replace")
            samples.append({"name": name, "seconds": round(frames / rate, 3) if rate else None, "channels": channels})
        start = data.find(b"FSB5", names + name_size + data_size)
    return samples


def describe(client: Client, path: str, seen: set[str] | None = None) -> list[dict]:
    """One file and everything it starts or attaches, each file once."""
    seen = set() if seen is None else seen
    if path.lower() in seen or not path.lower().endswith(FOLLOWED):
        return []
    seen.add(path.lower())
    suffix, entry, children = Path(path).suffix.lower(), {"file": path}, []
    if suffix == ".pet":
        entry["layers"] = particles(client, path)
    elif suffix == ".trl":
        entry["layers"] = trails(client, path)
    elif suffix == ".ao":
        entry.update(animated_object(client, path))
        children = [event["filename"] for event in entry.get("events", []) if event.get("filename")] + entry.get("attached", [])
    else:
        children = list(dict.fromkeys(CLIENT_FILE.findall(client.text(path) or "")))
        entry["attached"] = children
    result = [entry]
    for child in children:
        result += describe(client, child, seen)
    return result


def report(client: Client, seed: dict, audio: Path) -> dict:
    seen: set[str] = set()
    result = {"parts": {part: [entry for path in paths for entry in describe(client, path, seen)]
                        for part, paths in seed.get("parts", {}).items()},
              "timelines": {path: timeline(client, path) for path in seed.get("timelines", [])},
              "sounds": {}}
    for bank in seed.get("banks", []):
        file = audio / f"{bank}.bank"
        if file.is_file():
            result["sounds"][bank] = bank_samples(file.read_bytes())
        else:
            client.missing.append(file.name)
    return result


def spread(values: list[float]) -> str:
    return f"{values[0]:g}" if values[0] == values[1] else f"{values[0]:g}~{values[1]:g}"


def headline(look: dict[str, str]) -> dict[str, str]:
    """The few look values that decide how a layer reads: size, speed, tint, brightness and texture."""
    kept = {}
    for key, value in look.items():
        tail = key.rsplit(".", 1)[-1].lower()
        if key == "texture" or tail in ("scale", "hue", "intensity", "velocity", "velocity_along", "velocity_up", "a", "opacity"):
            kept[key.rsplit(".", 1)[-1]] = value
    tint = [look.get(f"colour.{letter}", "1") for letter in "RGB"]
    if any(value != "1" for value in tint):
        kept["RGB"] = " | ".join(tint)
    return kept


def render(name: str, result: dict, curves: bool = False) -> str:
    lines = [f"# {name}"]
    for part, entries in result["parts"].items():
        lines.append(f"\n## {part}")
        for entry in entries:
            lines.append(f"\n{entry['file']}")
            for event in entry.get("events", []):
                detail = " ".join(f"{key}={value}" for key, value in event.items()
                                  if key not in ("animation", "time", "kind"))
                lines.append(f"  {event['time']:>6.3f}s [{event['animation']}] {event['kind']} {detail}")
            for layer in entry.get("layers", []):
                if "count" in layer:
                    head = (f"  {layer['layer']}: start {spread(layer['delay'])}s, life {spread(layer['life'])}s, "
                            f"count {layer['count']}{' continuous' if layer['continuous'] else ''}")
                else:
                    head = f"  {layer['layer']}: trail, segment life {layer['life']:g}s"
                if layer.get("mesh"):
                    head += f", mesh {layer['mesh']}"
                if curves:
                    lines.append(head)
                    lines += [f"      {key} = {value}" for key, value in layer["look"].items()]
                else:
                    lines.append("; ".join([head] + [f"{key} {value}" for key, value in headline(layer["look"]).items()]))
    for path, animations in result["timelines"].items():
        lines.append(f"\n## timeline {path}")
        lines += [f"  {animation}: {json.dumps(times, ensure_ascii=False)}" for animation, times in animations.items()]
    for bank, samples in result["sounds"].items():
        lines.append(f"\n## sounds {bank}")
        takes: dict[tuple[str, int], list[float]] = {}
        for sample in samples:
            takes.setdefault((re.sub(r"[_ -]*\d+$", "", sample["name"]), sample["channels"]), []).append(sample["seconds"] or 0.0)
        lines += [f"  {sound}: {len(lengths)} takes, {spread([min(lengths), max(lengths)])}s, {channels}ch"
                  for (sound, channels), lengths in sorted(takes.items())]
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("keys", nargs="*", help="keys of data/poe2/art-reference.json, such as gem.IceNova")
    parser.add_argument("--all", action="store_true", help="every key")
    parser.add_argument("--curves", action="store_true", help="print every curve instead of one line per layer")
    parser.add_argument("--file", action="append", default=[], help="a client .ao, .epk, .pet or .trl path")
    parser.add_argument("--raw", type=Path, default=DEFAULT_RAW)
    parser.add_argument("--audio", type=Path, default=DEFAULT_AUDIO)
    parser.add_argument("--out", type=Path, help="write one text file per key here instead of printing")
    args = parser.parse_args(argv)
    sys.stdout.reconfigure(encoding="utf-8")

    if not args.raw.is_dir():
        parser.error(f"extracted client files not found: {args.raw}")
    if args.out and args.out.resolve().is_relative_to(ROOT):
        parser.error("--out must be outside this repository; the notes quote client files")
    seeds = json.loads(SEEDS.read_text(encoding="utf-8"))["skills"]
    if unknown := [key for key in args.keys if key not in seeds]:
        parser.error(f"unknown key: {', '.join(unknown)}")
    wanted = {key: seeds[key] for key in (seeds if args.all else args.keys)}
    wanted.update({path: {"parts": {"file": [path]}} for path in args.file})
    if not wanted:
        parser.error("name a key, --file or --all")

    failed = False
    for key, seed in wanted.items():
        client = Client(args.raw)
        text = render(key, report(client, seed, args.audio), args.curves)
        if args.out:
            args.out.mkdir(parents=True, exist_ok=True)
            (args.out / f"{re.sub(r'[^A-Za-z0-9.]+', '_', key)}.txt").write_text(text, encoding="utf-8")
        else:
            print(text)
        for path in dict.fromkeys(client.missing):
            print(f"{key}: missing {path}", file=sys.stderr)
            failed = True
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
