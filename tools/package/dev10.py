"""Build a private, version-isolated 1.0 development package. Never deploy."""
import argparse
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import wave

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import package_oar
import skill_motions
import stamp
import check_client_ids as ids
import client_trial
import formid_ledger as ledger
import gen_gem_tables

BUILD = client_trial.BUILD
BASE = BUILD.parent / "package"
ESP = "SkyrimPoE.esp"
WRAPPER = stamp.UI_DIR + "/tree-data.js"
FIELDS = {"Name": b"FULL", "Model.File": b"MODL"}


def require_ok(problems):
    if problems:
        raise ValueError("\n".join(problems))


def rewrite_esp(raw, report):
    """Preserve all fields except exact expected FULL/MODL values in three MISC records."""
    edits = {}
    for key, changes in report["recordChanges"].items():
        form = report["forms"][key]
        edits[form["editorId"]] = (int(form["formId"], 16), changes)
    if len(edits) != 3 or sum(len(changes) for _, changes in edits.values()) != 5:
        raise ValueError("Review changed ESP edit set")

    def walk(pos, end):
        result = bytearray()
        while pos < end:
            if end - pos < 24:
                raise ValueError("Truncated record")
            header = bytearray(raw[pos:pos + 24])
            tag, size, flags, form_id = struct.unpack_from("<4sIII", header)
            start = pos + 24
            stop = pos + size if tag == b"GRUP" else start + size
            if not start <= stop <= end:
                raise ValueError("Invalid record size")
            body = raw[start:stop]
            if tag == b"GRUP":
                body = walk(start, stop)
                struct.pack_into("<I", header, 4, 24 + len(body))
            elif tag == b"MISC":
                if flags & 0x40000:
                    raise ValueError("Compressed MISC")
                fields = list(ledger.subrecords(body))
                editor = next(v.rstrip(b"\0").decode() for k, v in fields if k == b"EDID")
                if editor in edits:
                    local, changes = edits.pop(editor)
                    if form_id & 0xFFFFFF != local:
                        raise ValueError(f"Wrong FormID: {editor}")
                    for name, change in changes.items():
                        field = FIELDS[name]
                        before = change["before"].encode() + b"\0"
                        after = change["after"].encode() + b"\0"
                        if [v for k, v in fields if k == field] != [before]:
                            raise ValueError(f"Unverified source field: {editor}/{name}")
                        old = struct.pack("<4sH", field, len(before)) + before
                        new = struct.pack("<4sH", field, len(after)) + after
                        if body.count(old) != 1:
                            raise ValueError("Ambiguous ESP field")
                        body = body.replace(old, new)
                    check = dict(ledger.subrecords(body))
                    if (check[b"FULL"] != "보조 젬: 원소 관통".encode() + b"\0"
                            or check[b"MODL"] != b"Clutter\\Gemstones\\Sapphire.nif\0"):
                        raise ValueError("Bad output name or model")
                    struct.pack_into("<I", header, 4, len(body))
            result += header + body
            pos = stop
        return bytes(result)

    result = walk(0, len(raw))
    if edits:
        raise ValueError("Missing ESP editor")
    return result


# The shipped gem whose model each development gem copies, and where it was decided.
DEV_TEMPLATES = {ids.RAIN: ("gem.StormcallerArrow", "개발판 498"), ids.HAIL: ("gem.StormcallerArrow", "개발판 499"),
                 ids.SIPHON: ("gem.ChargeRegulation", "개발판 504"), ids.SNAP: ("gem.IceNova", "개발판 508"),
                 ids.BANNER: ("gem.IronWard", "개발판 549"), ids.MARK: ("gem.StormcallerArrow", "개발판 549"),
                 ids.OFFERING: ("gem.ChargeRegulation", "개발판 549"), ids.FRAGMENTS: ("gem.StormcallerArrow", "개발판 549")}
BATCH_DECISION = "개발판 젬 17종"
DEV_TEMPLATES.update({
    "gem.FreezingMark": ("gem.StormcallerArrow", BATCH_DECISION),
    "gem.Snipe": ("gem.StormcallerArrow", BATCH_DECISION),
    "gem.Engage": ("gem.IronWard", BATCH_DECISION),
    "gem.Eviscerate": ("gem.IronWard", BATCH_DECISION),
    "gem.Sandblast": ("gem.IronWard", BATCH_DECISION),
    "gem.FrostBomb": ("gem.ChargeRegulation", BATCH_DECISION),
    "gem.ElementalWeakness": ("gem.ChargeRegulation", BATCH_DECISION),
    "gem.WindDancer": ("gem.StormcallerArrow", BATCH_DECISION),
    "gem.GhostDance": ("gem.StormcallerArrow", BATCH_DECISION),
    "gem.InfernalCry": ("gem.IronWard", BATCH_DECISION),
    "gem.WhispersOfTheDamned": ("gem.ChargeRegulation", BATCH_DECISION),
    "sup.MagnifiedArea2": ("sup.MagnifiedArea1", BATCH_DECISION),
    "sup.ProlongedDuration2": ("sup.HeavySwing", BATCH_DECISION),
    "sup.CooldownRecovery2": ("sup.Fork", BATCH_DECISION),
    "sup.RapidAttacks2": ("sup.Fork", BATCH_DECISION),
    "sup.ElementalArmament2": ("sup.HeavySwing", BATCH_DECISION),
    "sup.CloseCombat2": ("sup.Fork", BATCH_DECISION),
})
BUILD_GEMS_DECISION = "개발판 빌드 젬 64종"
# Derive the physical template only from the fixed client identity table. A hybrid gem
# uses a primary-colour model, as in the first development batch. The pack retains colour 4.
GEM_MODELS = {1: "gem.IronWard", 2: "gem.StormcallerArrow", 3: "gem.ChargeRegulation", 4: "gem.StormcallerArrow"}
SUPPORT_MODELS = {1: "sup.HeavySwing", 2: "sup.Fork", 3: "sup.MagnifiedArea1"}
for _id, (_form, _, _, _shape, _, _color) in ids.DEVELOPMENT_GEMS.items():
    if 0x964 <= int(_form["formId"], 16) <= 0x9A3:
        _models = SUPPORT_MODELS if _shape == "S11" else GEM_MODELS
        DEV_TEMPLATES[_id] = (_models[_color], BUILD_GEMS_DECISION)
DEV_FORMS = tuple((key, row[0], row[2]) for key, row in ids.DEVELOPMENT_GEMS.items())
MOTION_GATE = {"formId": "0x00094A", "editorId": "SPOE_RainMotion"}
TOTEM_POWER = {"formId": "0x000951", "editorId": "SPOE_TotemPlacement"}
TOTEM_ACTOR = {"formId": "0x000952", "editorId": "SPOE_TotemTurret"}
TOTEM_NAME = "토템 설치"
TURRET_NAME = "토템 포대"
# Bodies for the skills that summon. Each row: form, name, Skyrim.esm race, skin, class, voice and outfit, height, bounds.
COMPANIONS = (
    ({"formId": "0x0009A4", "editorId": "SPOE_StormMage"}, "해골 폭풍 마법사",
     0x0B7998, 0x0B799A, 0x023C0E, 0x0BFB2B, 0x103B08, 1.0, (-22, -14, 0, 22, 14, 128)),
    ({"formId": "0x0009A5", "editorId": "SPOE_PounceWolf"}, "급습 늑대",
     0x01320A, 0x04E886, 0x0131E6, 0x01F6A7, None, 1.1, (-16, -66, 0, 16, 66, 77)),
)
# The other two bodies of a Fireball: with an infusion, and the bolts its burst throws. Copies of SPOE_Proj_Fireball.
# Each row: form, model, and the DATA fields that differ (offset, format, value). The small bolts bring no light or sound:
# twelve fly at once out of a burst that has both.
PROJECTILES = (
    ({"formId": "0x0009A6", "editorId": "SPOE_Proj_FireballInfused"}, "fireball_infused.nif", ()),
    ({"formId": "0x0009A7", "editorId": "SPOE_Proj_Firebolt"}, "firebolt_proj.nif", ((16, "<I", 0), (40, "<I", 0))),
)
PROJECTILE_TEMPLATE = (0x010008A8, b"SPOE_Proj_Fireball")
BASE_RECORD_COUNT = 336

SOUND_SOURCE = stamp.ROOT / "data/sound"
SOUND_FOLDER = "fx/SkyrimPoE"
FIRST_SOUND = 0xA00  # leaves the numbers below to gems
# Skyrim.esm sound categories, one per volume slider: AudioCategoryMAG for spells, AudioCategorySFX for weapons
SLIDERS = {"magic": 0x01A0BD, "effects": 0x0172A1}
# Skyrim.esm output models by how far they carry: SOMMono00900_verb, 01800_verb, 02000_verb, 03000_verb, 06000_verb
OUTPUT_MODELS = {900: 0x0E322C, 1800: 0x10E425, 2000: 0x0E324B, 3000: 0x0F1B12, 6000: 0x0F1B1A}


def sound_records(source=SOUND_SOURCE):
    """Read the sound table: one row per cue with its form, editor ID and checked WAV files."""
    rows = []
    for index, cue in enumerate(json.loads((source / "cues.json").read_bytes())["cues"]):
        name, loop = cue["id"], cue.get("loop", False)
        files = sorted(source.glob(f"{cue.get('files', name)}_[0-9].wav"))
        if not files or (loop and len(files) != 1):
            raise ValueError(f"Wrong number of sound files: {name}")
        for path in files:
            with wave.open(str(path)) as sound:
                if (sound.getnchannels(), sound.getsampwidth(), sound.getframerate()) != (1, 2, 44100) or not sound.getnframes():
                    raise ValueError(f"Not a 16-bit mono 44.1 kHz sound: {path.name}")
        rows.append({**cue, "loop": loop, "files": files,
                     "form": {"formId": f"0x{FIRST_SOUND + index:06X}",
                              "editorId": "SPOE_Sfx_" + "".join(part.title() for part in name.split("_"))}})
    used = {path.name for row in rows for path in row["files"]}
    if extra := {path.name for path in source.glob("*.wav")} - used:
        raise ValueError(f"Sounds without a cue: {sorted(extra)}")
    return rows


def sound_body(editor, files, loop, category, model, pitch_pct, attenuation_db):
    """Encode one standard SNDR record the way Skyrim.esm does."""
    fields = [(b"EDID", editor.encode() + b"\0"), (b"CNAM", struct.pack("<I", 0x1EEF540A)), (b"GNAM", struct.pack("<I", category))]
    fields += [(b"ANAM", name.replace("/", "\\").encode() + b"\0") for name in files]
    fields += [(b"ONAM", struct.pack("<I", model)), (b"LNAM", bytes((0, 8 if loop else 0, 0, 0))),
               (b"BNAM", struct.pack("<bbBBH", 0, pitch_pct, 128, 0, round(attenuation_db * 100)))]
    return b"".join(struct.pack("<4sH", key, len(value)) + value for key, value in fields)


def add_sounds(raw, rows):
    """Append the sound group to the private copy. The first master is Skyrim.esm."""
    count, next_id = struct.unpack_from("<II", raw, 34)
    if next_id > FIRST_SOUND or b"SNDR" in raw:
        raise ValueError("Review development sound allocation")
    records = bytearray()
    for row in rows:
        body = sound_body(row["form"]["editorId"], [f"{SOUND_FOLDER}/{path.name}" for path in row["files"]], row["loop"],
                          SLIDERS[row.get("slider", "magic")], OUTPUT_MODELS[row["range"]], row.get("pitchPct", 0), row.get("attenuationDb", 0))
        records += struct.pack("<4sIIIIHH", b"SNDR", len(body), 0, 0x01000000 | int(row["form"]["formId"], 16), 0, 44, 0) + body
    output = bytearray(raw) + struct.pack("<4sI4sIII", b"GRUP", 24 + len(records), b"SNDR", 0, 0, 0) + records
    struct.pack_into("<II", output, 34, count + 1 + len(rows), FIRST_SOUND + len(rows))
    return bytes(output)


def install_sounds(package, rows):
    target = package / "sound" / SOUND_FOLDER
    target.mkdir(parents=True)
    for row in rows:
        for path in row["files"]:
            shutil.copyfile(path, target / path.name)


def add_development_forms(raw):
    """Append every development record in FormID order."""
    records = [(form, gem_label(key, name), DEV_TEMPLATES[key][0]) for key, form, name in DEV_FORMS]
    records.extend([(MOTION_GATE, None, None), (TOTEM_POWER, TOTEM_NAME, None), (TOTEM_ACTOR, None, None)])
    bodies = {row[0]["formId"]: row for row in COMPANIONS}
    records.extend((row[0], None, None) for row in COMPANIONS)
    shots = {row[0]["formId"]: row for row in PROJECTILES}
    records.extend((row[0], None, None) for row in PROJECTILES)
    count = BASE_RECORD_COUNT
    for form, name, template in sorted(records, key=lambda row: row[0]["formId"]):
        if form == TOTEM_ACTOR:
            raw = append_turret(raw, count)
            count += 2  # NPC_ and its new group
        elif form["formId"] in bodies:
            raw = append_companion(raw, bodies[form["formId"]], count)
            count += 1
        elif form["formId"] in shots:
            raw = append_projectile(raw, shots[form["formId"]], count)
            count += 1
        else:
            raw = append_form(raw, form, name, count, template)
            count += 1
    return raw


def gem_label(key, name):
    return ("보조 젬: " if key.startswith("sup.") else "스킬 젬: ") + name


def append_turret(raw, expected_count):
    """A new non-templated NPC. Only the race, skin, class and bounds refer to the vanilla spider."""
    count, next_id = struct.unpack_from("<II", raw, 34)
    local = int(TOTEM_ACTOR["formId"], 16)
    header_end = 24 + struct.unpack_from("<I", raw, 4)[0]
    masters = [value for key, value in ledger.subrecords(raw[24:header_end]) if key == b"MAST"]
    if (next_id != local or count != expected_count or local > 0xFFF or masters != [b"Skyrim.esm\0"]
            or b"NPC_" in raw):
        raise ValueError("Review development turret allocation or masters")
    # Skyrim.esm 10EC87 (EncDwarvenSpider03) also has enemy factions, a death item,
    # a template, a perk and combat spells. Never inherit or copy those records.
    # No protected/essential/respawn/template flags. The damage hook owns actual life.
    acbs = struct.pack("<Ihh6Hhh", 0x10040, 0, 0, 1, 0, 0, 0, 35, 0, 30000, 0)
    # Unaggressive, foolhardy, helps nobody. No packages, combat style, loot or script.
    ai = bytes([0, 4, 50]) + bytes(17)
    skills = bytes([15] * 18) + bytes(18) + struct.pack("<4HfB3x", 30150, 5, 50, 0, 0.0, 1)
    fields = [
        (b"EDID", TOTEM_ACTOR["editorId"].encode() + b"\0"),
        (b"OBND", struct.pack("<6h", -44, -44, 0, 44, 44, 59)),
        (b"ACBS", acbs),
        (b"SNAM", struct.pack("<Ib3x", 0xDB1, 0)),  # PlayerFaction
        (b"RNAM", struct.pack("<I", 0x131F3)),  # DwarvenSpiderRace
        (b"WNAM", struct.pack("<I", 0x81C79)),
        (b"AIDT", ai),
        (b"CNAM", struct.pack("<I", 0x90359)),  # EncClassDwarvenSpider
        (b"FULL", TURRET_NAME.encode() + b"\0"),
        (b"DATA", b""),
        (b"DNAM", skills),
        (b"NAM5", struct.pack("<H", 255)),
        (b"NAM6", struct.pack("<f", 1.0)),
        (b"NAM7", struct.pack("<f", 50.0)),
        (b"NAM8", struct.pack("<I", 1)),
    ]
    body = b"".join(struct.pack("<4sH", key, len(value)) + value for key, value in fields)
    npc = struct.pack("<4sIIIIHH", b"NPC_", len(body), 0, 0x01000000 | local, 0, 44, 0) + body
    group = struct.pack("<4sI4sIII", b"GRUP", 24 + len(npc), b"NPC_", 0, 0, 0) + npc
    output = bytearray(raw)
    struct.pack_into("<II", output, 34, count + 2, local + 1)
    return bytes(output) + group


def append_projectile(raw, row, expected_count):
    """A copy of the Fireball projectile with another model, in the same group."""
    form, model, changes = row
    count, next_id = struct.unpack_from("<II", raw, 34)
    local = int(form["formId"], 16)
    groups = []
    offset = 24 + struct.unpack_from("<I", raw, 4)[0]
    while offset < len(raw):
        tag, size, label = struct.unpack_from("<4sI4s", raw, offset)
        if tag != b"GRUP" or size < 24 or offset + size > len(raw):
            raise ValueError("Malformed group")
        if label == b"PROJ":
            groups.append((offset, size))
        offset += size
    if next_id != local or count != expected_count or local > 0xFFF or len(groups) != 1:
        raise ValueError("Review development projectile allocation")
    start, size = groups[0]
    offset, end, sources = start + 24, start + size, []
    while offset < end:
        tag, length, flags, fid = struct.unpack_from("<4sIII", raw, offset)
        if tag == b"PROJ" and fid == PROJECTILE_TEMPLATE[0]:
            sources.append((flags, list(ledger.subrecords(raw[offset + 24:offset + 24 + length]))))
        offset += 24 + length
    if len(sources) != 1 or sources[0][0] or dict(sources[0][1])[b"EDID"] != PROJECTILE_TEMPLATE[1] + b"\0":
        raise ValueError("Unexpected projectile template")
    body = bytearray()
    for key, value in sources[0][1]:
        if key == b"EDID":
            value = form["editorId"].encode() + b"\0"
        elif key == b"MODL":
            value = f"SkyrimPoE\\vfx\\{model}".encode() + b"\0"
        elif key == b"DATA":
            value = bytearray(value)
            for at, kind, number in changes:
                struct.pack_into(kind, value, at, number)
        body += struct.pack("<4sH", key, len(value)) + value
    record = struct.pack("<4sIIIIHH", b"PROJ", len(body), 0, 0x01000000 | local, 0, 44, 0) + body
    output = bytearray(raw)
    struct.pack_into("<II", output, 34, count + 1, local + 1)
    struct.pack_into("<I", output, start + 4, size + len(record))
    output[end:end] = record
    return bytes(output)


def append_companion(raw, row, expected_count):
    """The body of a summoned skeleton or wolf, in the group the turret opened. The retinue owns its life and damage."""
    form, name, race, skin, job, voice, outfit, height, bounds = row
    count, next_id = struct.unpack_from("<II", raw, 34)
    local = int(form["formId"], 16)
    groups = []
    offset = 24 + struct.unpack_from("<I", raw, 4)[0]
    while offset < len(raw):
        tag, size, label = struct.unpack_from("<4sI4s", raw, offset)
        if tag != b"GRUP" or size < 24 or offset + size > len(raw):
            raise ValueError("Malformed group")
        if label == b"NPC_":
            groups.append((offset, size))
        offset += size
    if next_id != local or count != expected_count or local > 0xFFF or len(groups) != 1:
        raise ValueError("Review development companion allocation")
    # The ghost flag keeps enemies from choosing or striking it. No template, loot, perk, spell or package to inherit.
    acbs = struct.pack("<Ihh6Hhh", 0x20010040, 0, 0, 1, 0, 0, 100, 35, 0, 30000, 0)
    skills = bytes([15] * 18) + bytes(18) + struct.pack("<4HfB3x", 30150, 50, 50, 0, 0.0, 1)
    fields = [
        (b"EDID", form["editorId"].encode() + b"\0"),
        (b"OBND", struct.pack("<6h", *bounds)),
        (b"ACBS", acbs),
        (b"SNAM", struct.pack("<Ib3x", 0xDB1, 0)),  # PlayerFaction
        (b"VTCK", struct.pack("<I", voice)),
        (b"RNAM", struct.pack("<I", race)),
        (b"WNAM", struct.pack("<I", skin)),
        (b"AIDT", bytes([0, 4, 50]) + bytes(17)),  # the turret's: unaggressive, foolhardy, helps nobody
        (b"CNAM", struct.pack("<I", job)),
        (b"FULL", name.encode() + b"\0"),
        (b"DATA", b""),
        (b"DNAM", skills),
        (b"NAM5", struct.pack("<H", 255)),
        (b"NAM6", struct.pack("<f", height)),
        (b"NAM7", struct.pack("<f", 50.0)),
        (b"NAM8", struct.pack("<I", 1)),
        *([(b"DOFT", struct.pack("<I", outfit))] if outfit else []),
    ]
    body = b"".join(struct.pack("<4sH", key, len(value)) + value for key, value in fields)
    npc = struct.pack("<4sIIIIHH", b"NPC_", len(body), 0, 0x01000000 | local, 0, 44, 0) + body
    start, size = groups[0]
    output = bytearray(raw)
    struct.pack_into("<II", output, 34, count + 1, local + 1)
    struct.pack_into("<I", output, start + 4, size + len(npc))
    output[start + size:start + size] = npc
    return bytes(output)


def template_entry(key):
    entry, = [e for e in ledger.read_json(ledger.DEFAULT_LEDGER)["entries"] if e["contentId"] == key]
    return entry


def development_entry(template, form, **fields):
    """Ledger row of a form this build adds. The template may be a generation 0 gem, so its age and old key stay behind."""
    return dict(template, introducedGeneration=1, legacyKey=None, **form, **fields)


def append_form(raw, form, name, expected_count, template_key):
    """Append one development record to the private copy. Preserve all old records."""
    gate = form == MOTION_GATE
    power = form == TOTEM_POWER
    signature = b"GLOB" if gate else b"SPEL" if power else b"MISC"
    if power:
        template, editor = 0x0100080B, b"SPOE_ProxyPower_1"
    elif gate:
        template, editor = 0x010008E2, b"SPOE_ContentGeneration"
    else:
        source = template_entry(template_key)
        template, editor = 0x01000000 | int(source["formId"], 16), source["editorId"].encode()
    if raw[:4] != b"TES4" or raw[24:30] != b"HEDR\x0c\x00":
        raise ValueError("Unexpected TES4 header")
    count, next_id = struct.unpack_from("<II", raw, 34)
    local = int(form["formId"], 16)
    if next_id != local or count != expected_count or local > 0xFFF:
        raise ValueError("Review development FormID allocation")
    output = bytearray(raw)
    offset = 24 + struct.unpack_from("<I", raw, 4)[0]
    groups = []
    while offset < len(raw):
        tag, size, label = struct.unpack_from("<4sI4s", raw, offset)
        if tag != b"GRUP" or size < 24 or offset + size > len(raw):
            raise ValueError("Malformed group")
        if label == signature:
            groups.append((offset, size))
        offset += size
    if len(groups) != 1:
        raise ValueError("Expected exactly one matching group")
    start, size = groups[0]
    offset = start + 24
    end = start + size
    added = []
    while offset < end:
        tag, length, flags, fid = struct.unpack_from("<4sIII", raw, offset)
        stop = offset + 24 + length
        if tag != signature or stop > end or fid & 0xFFFFFF == local:
            raise ValueError("Invalid development record group")
        if fid == template:
            if flags:
                raise ValueError("Unexpected template flags")
            fields = list(ledger.subrecords(raw[offset+24:stop]))
            if dict(fields)[b"EDID"] != editor + bytes(1):
                raise ValueError("Unexpected template")
            if gate and fields[1:] != [(b"FNAM", b"s"), (b"FLTV", struct.pack("<f", 1.0))]:
                raise ValueError("Unexpected global format")
            if power and fields[1:] != [
                    (b"OBND", bytes(12)), (b"FULL", "PoE 파워 칸 1".encode() + b"\0"),
                    (b"ETYP", struct.pack("<I", 0x025BEE)), (b"DESC", b"\0"),
                    (b"SPIT", struct.pack("<9I", 0, 1, 3, 0, 1, 0, 0, 0, 0)),
                    (b"EFID", struct.pack("<I", 0x01000801)), (b"EFIT", bytes(12))]:
                raise ValueError("Unexpected LesserPower template or effect")
            body = bytearray()
            for key, value in fields:
                if key == b"EDID":
                    value = form["editorId"].encode() + bytes(1)
                elif gate and key == b"FLTV":
                    value = bytes(4)
                elif key == b"FULL":
                    value = name.encode() + bytes(1)
                body += struct.pack("<4sH", key, len(value)) + value
            header = bytearray(raw[offset:offset+24])
            struct.pack_into("<I", header, 4, len(body))
            struct.pack_into("<I", header, 12, 0x01000000 | local)
            added.append(header + body)
        offset = stop
    if len(added) != 1:
        raise ValueError("Missing or repeated template")
    struct.pack_into("<II", output, 34, count + 1, local + 1)
    struct.pack_into("<I", output, start + 4, size + len(added[0]))
    output[end:end] = added[0]
    return bytes(output)


def compile_esp(work, package, report, sounds):
    records = ledger.read_json(ledger.DEFAULT_RECORDS)
    bundle = ledger.read_json(ledger.DEFAULT_GEM_BUNDLE)
    if len(bundle) != 54 or len(report["forms"]) != 54 + len(DEV_FORMS) or any(report["forms"].get(k) != form for k, form, _ in DEV_FORMS):
        raise ValueError("Unexpected gem roster")
    by_editor = {r["editorid"]: r for r in records}
    for row in bundle:
        key = row["contentId"]
        if changes := report["recordChanges"].get(key):
            row["nameKo"] = "원소 관통"
            for op in by_editor[report["forms"][key]["editorId"]]["ops"]:
                if change := changes.get(op["field_path"]):
                    op["value"] = change["after"]
    dev_ledger = ledger.read_json(ledger.DEFAULT_LEDGER)
    for key, form, name in DEV_FORMS:
        source_key, decided = DEV_TEMPLATES[key]
        template = template_entry(source_key)
        dev_ledger["entries"].append(development_entry(template, form, contentId=key, decidedIn=decided))
        records.append({"record_type": "MiscItem", "editorid": form["editorId"],
                        "ops": [dict(op, value=gem_label(key, name)) if op["field_path"] == "Name" else op
                                for op in by_editor[template["editorId"]]["ops"]]})
        bundle.append({"contentId": key, "nameKo": name, "form": dict(form, plan="new"),
                       "ready": True, "shape": ids.DEVELOPMENT_GEMS[key][3]})
    marker = next(e for e in dev_ledger["entries"] if e["editorId"] == "SPOE_ContentGeneration")
    dev_ledger["entries"].append(development_entry(marker, MOTION_GATE, decidedIn="개발판 500"))
    records.append({"record_type": "GlobalShort", "editorid": MOTION_GATE["editorId"],
                    "ops": [{"field_path": "Data", "value": "0"}]})
    template = template_entry(DEV_TEMPLATES[ids.RAIN][0])
    for form, signature, category in ((TOTEM_POWER, "SPEL", "proxy"), (TOTEM_ACTOR, "NPC_", "effect")):
        dev_ledger["entries"].append(development_entry(template, form, type=signature, category=category,
                                                      contentId=None, decidedIn="개발판 택티션 토템"))
    records.append({"record_type": "Spell", "editorid": TOTEM_POWER["editorId"],
                    "ops": [dict(op, value=TOTEM_NAME) if op["field_path"] == "Name" else op
                            for op in by_editor["SPOE_ProxyPower_1"]["ops"]]})
    records.append({"record_type": "Npc", "editorid": TOTEM_ACTOR["editorId"],
                    "ops": [{"field_path": "Name", "value": TURRET_NAME}]})
    for form, name, *_ in COMPANIONS:
        dev_ledger["entries"].append(development_entry(template, form, type="NPC_", category="effect",
                                                      contentId=None, decidedIn="개발판 581"))
        records.append({"record_type": "Npc", "editorid": form["editorId"], "ops": [{"field_path": "Name", "value": name}]})
    for form, model, _ in PROJECTILES:
        dev_ledger["entries"].append(development_entry(template, form, type="PROJ", category="effect", contentId=None, decidedIn="개발판 589"))
        records.append({"record_type": "Projectile", "editorid": form["editorId"], "ops": [{"field_path": "Model.File", "value": f"SkyrimPoE\\vfx\\{model}"}]})
    for row in sounds:
        dev_ledger["entries"].append(development_entry(template, row["form"], type="SNDR", category="effect", contentId=None, decidedIn="개발판 517"))
        records.append({"record_type": "SoundDescriptor", "editorid": row["form"]["editorId"], "ops": []})
    ledger_path = work / "development-ledger.json"
    ledger_path.write_text(json.dumps(dev_ledger, ensure_ascii=False), encoding="utf-8")
    record_path, bundle_path = work / "records.json", work / "gem-bundle.json"
    for path, data in ((record_path, records), (bundle_path, bundle)):
        path.write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
    output = add_sounds(add_development_forms(rewrite_esp((BASE / ESP).read_bytes(), report)), sounds)
    (package / ESP).write_bytes(output)
    def inventory(path):
        esp = ledger.read_esp(path)
        return (esp.flags, esp.masters, [(r.form_id, r.signature, r.editor_id, r.flags) for r in esp.records])

    flags, masters, rows = inventory(package / ESP)
    extra = {(0x01000000 | int(form["formId"], 16), "MISC", form["editorId"], 0) for _, form, _ in DEV_FORMS}
    extra.add((0x0100094A, "GLOB", MOTION_GATE["editorId"], 0))
    extra.add((0x01000951, "SPEL", TOTEM_POWER["editorId"], 0))
    extra.add((0x01000952, "NPC_", TOTEM_ACTOR["editorId"], 0))
    extra |= {(0x01000000 | int(row[0]["formId"], 16), "NPC_", row[0]["editorId"], 0) for row in COMPANIONS}
    extra |= {(0x01000000 | int(row[0]["formId"], 16), "PROJ", row[0]["editorId"], 0) for row in PROJECTILES}
    extra |= {(0x01000000 | int(row["form"]["formId"], 16), "SNDR", row["form"]["editorId"], 0) for row in sounds}
    if any(rows.count(e) != 1 for e in extra) or (flags, masters, [r for r in rows if r not in extra]) != inventory(BASE / ESP):
        raise ValueError("ESP identity or masters changed")
    require_ok(ledger.check(ledger_path, package / ESP, record_path, gem_bundle_path=bundle_path))
    rendered = gen_gem_tables.render(ledger_path, bundle_path)
    original = gen_gem_tables.OUTPUT.read_bytes()
    expected = original
    for kind, count in ((b"GemForm", 73), (b"ContentGemKey", 54)):
        expected = expected.replace(b"%s, %d>" % (kind, count), b"%s, %d>" % (kind, count + len(DEV_FORMS)))
    for label in (b"kPhysicalForms", b"kContentKeys"):
        pos = expected.index(b"    }};", expected.index(label))
        lines = [row for row in rendered.splitlines(keepends=True)
                 if any(form["formId"].encode() in row for _, form, _ in DEV_FORMS)
                 and (b"GemFormStatus" in row) == (label == b"kPhysicalForms")]
        if len(lines) != len(DEV_FORMS):
            raise ValueError("Missing development gem form")
        expected = expected[:pos] + b"".join(lines) + expected[pos:]
    if rendered != expected:
        raise ValueError("Gem form table changed")
    if stamp.esp_generation(package / ESP) != 1:
        raise ValueError("Bad generation marker")
    return ids.sha(output)


def verify_binaries(package, tests):
    dll = tests.with_name("SkyrimPoE.dll").read_bytes()
    if (package / stamp.DLL_PATH).read_bytes() != dll or b"1.0-dev" not in dll:
        raise ValueError("Rebuild the gen1 package and development DLL together")
    for ui in (stamp.ROOT / "ui").iterdir():
        if ui.is_file() and ui.suffix in (".js", ".html", ".css"):
            if (package / stamp.UI_DIR / ui.name).read_bytes() != ui.read_bytes():
                raise ValueError(f"Stale panel: {ui.name}")


RELEASE_CLIPS = {
    "bow_release.hkx": "5ceca034de820464ce5d29567124fe4dd41bedcd33b41970a2000e9405148ade",
    "dlc01/crossbow_release.hkx": "7483112195e8186884c20d28cc0408dbe462a6e611c5e590631400adcb9aadd1",
    "dlc01/crossbow_releasedwarven.hkx": "6e6361395932b3de6f4ff1e13a2fc00b8864e0df034074cd80fe812e23a5e1b3",
    "dlc01/sneakcrossbow_release.hkx": "71c954f595eda3f177b0ea2f25ea98601758b8847372fcfc85a9992839ab4995",
    "dlc01/sneakcrossbow_releasedwarven.hkx": "e154ee7bfe8323de6f100a7736f1f72112595d866e80c2b5d27e4ca83de65d45",
    "sneakbow_release.hkx": "9bebc5b483cd764dc797b0192ebbcf4fd042c64fb550dde36b50c6f24a6636c9"
}


def verify_cyclone_poses(package, clips=stamp.ROOT / "prototypes/03-cyclone-clip/out"):
    """package_oar only warns when the generated poses are missing, so that a fresh clone still builds."""
    oar = package / "meshes/actors/character/animations/OpenAnimationReplacer/SkyrimPoE"
    for folder, (config, poses) in package_oar.SUBMODS.items():
        expected = {"config.json": stamp.ROOT / "assets/oar" / config}
        expected |= {name: clips / package_oar.source_clip(pose, name) for pose, names in poses.items() for name in names}
        for name, source in expected.items():
            target = oar / folder / name
            if not source.is_file() or not target.is_file() or target.read_bytes() != source.read_bytes():
                raise ValueError(f"Missing or stale Cyclone pose: {folder}/{name}. Run gen_cyclone_loop.py and rebuild gen1")


# Models that only the development skills and items show.
DEV_MODELS = ("arrow_rain.nif", "hailstorm.nif", "arrow_volley.nif", "hail_volley.nif", "banner_plant.nif", "banner_pole.nif",
              "banner_ground.nif", "banner_plant_defiance.nif", "banner_pole_defiance.nif", "banner_ground_defiance.nif",
              "banner_plant_dread.nif", "banner_pole_dread.nif", "banner_ground_dread.nif", "mark_sigil.nif", "mark_burst.nif", "offering_raise.nif", "offering_spike.nif", "offering_break.nif",
              "offering_aura.nif", "tailwind.nif", "fragment_shot.nif", "fragment_shatter.nif",
              "ravenous_swarm.nif", "skeletal_storm_mage.nif", "pounce_wolf.nif", "pounce_spirit.nif", "wolf_rise.nif", "pain_offering_spike.nif",
              "forge_hammer.nif", "earthen_pillar.nif",
              "eviscerate.nif", "engage_riposte.nif", "sand_disc.nif", "sand_burst.nif", "shock_awe.nif", "rend_dash.nif",
              "herald_blood.nif", "smoke_screen.nif", "smoke_cloak.nif", "eclipse_on.nif", "eclipse_sun.nif",
              "whirling_daggers.nif", "dagger_dash.nif", "leap_launch.nif", "leap_land.nif", "intimidate.nif",
              "barrage_ready.nif", "gas_cloud.nif", "gas_burst.nif", "snipe_ready.nif", "snipe_burst.nif", "ice_mark.nif",
              "ice_mark_burst.nif", "frost_bomb.nif", "frost_pulse.nif", "frost_bomb_burst.nif", "weakness_circle.nif",
              "despair_circle.nif", "weakness_hit.nif", "despair_hit.nif", "wind_dance.nif", "ghost_dance.nif",
              "comet_fall.nif", "comet_burst.nif", "comet_surge.nif", "comet_charge.nif", "comet_hand.nif", "storm_orb.nif", "storm_ground.nif", "vine.nif", "vine_bind.nif", "vine_bind_b.nif", "vine_bind_c.nif",
              "rend_blades.nif", "buried_blade.nif", "rend_crack.nif", "mana_tempest.nif", "tornado.nif", "contagion.nif",
              "earth_burst.nif", "shock_ring.nif", "fire_cry.nif", "ember_rock.nif", "fire_streak.nif", "snipe_draw.nif",
              "breaker_hit.nif", "armour_shatter.nif", "comet_fall_fire.nif", "frost_streak.nif", "tornado_fire.nif", "tornado_cold.nif", "rainfall.nif",
              "conflux_fire.nif", "conflux_cold.nif", "conflux_lightning.nif", "ice_wall_a.nif", "ice_wall_b.nif",
              "ice_wall_c.nif",
              "evis_open.nif", "evis_mark.nif", "evis_glint.nif", "evis_finish.nif", "evis_pool.nif", "evis_gore.nif", "evis_bloom.nif", "evis_dash.nif", "evis_dust.nif", "evis_step.nif", "evis_zone.nif", "evis_burst.nif",
              "evis_ghost_one_0.nif", "evis_ghost_one_1.nif", "evis_ghost_one_2.nif", "evis_ghost_one_3.nif", "evis_ghost_dual_0.nif", "evis_ghost_dual_1.nif", "evis_ghost_dual_2.nif", "evis_ghost_dual_3.nif", "evis_ghost_two_0.nif", "evis_ghost_two_1.nif", "evis_ghost_two_2.nif", "evis_ghost_two_3.nif",
              "knife_shadow.nif", "knife_hit.nif", "knife_hit_shadow.nif", "knife_throw.nif", "knife_throw_shadow.nif", "shadow_burst.nif", "shade_rise.nif", "shade_dash.nif", "blade_cut.nif", "dagger_cut.nif", "decay_coat.nif",
              "glory_ready.nif", "shadow_slash.nif", "echo_slash.nif", "remnant_mana.nif",
              "remnant_night.nif", "scrap_plates.nif", "rage_aura.nif", "avatar_flame.nif", "avatar_rise.nif", "ember_coat.nif", "drenched.nif",
              "vine_over.nif", "wind_stage.nif", "ghost_stage.nif", "living_bomb.nif", "mirage_archer.nif", "mirage_shot.nif", "oil_pool.nif", "oil_coat.nif",
              "whisper_link.nif", "stance_ring.nif", "stance_ring_blood.nif", "vortex_blade.nif", "aura_blood.nif", "frost_nock.nif", "spend_frenzy.nif", "spend_endurance.nif", "spend_power.nif", "spend_fire.nif",
              "spend_cold.nif", "spend_lightning.nif", "sign_parry.nif", "sign_cull.nif", "sign_sense.nif", "sign_grasp.nif", "sign_prey.nif",
              "arc_surge_a.nif", "arc_surge_b.nif", "arrow_streak_lightning.nif", "arrow_streak_cold.nif", "arrow_streak_poison.nif", "bolt_streak.nif", "bolt_launch.nif",
              "ice_puff.nif", "ice_rubble.nif", "wall_break.nif", "oil_splash.nif", "fireball_infused.nif", "firebolt_proj.nif")


def install_rain_assets(package):
    oar = package / "meshes/actors/character/animations/OpenAnimationReplacer/SkyrimPoE"
    if not (oar / "config.json").is_file():
        raise ValueError("Missing SkyrimPoE animation root")
    for index, name in enumerate(("Rain of Arrows", "Hailstorm Rounds"), 1):
        folder = oar / name
        folder.mkdir()
        shutil.copyfile(stamp.ROOT / f"assets/oar/rain-{index}.json", folder / "config.json")
        for clip, digest in RELEASE_CLIPS.items():
            if clip.startswith("dlc01/") != (index == 2):
                continue
            data = (BUILD / "rain-motion/clips" / clip).read_bytes()
            if ids.sha(data) != digest:
                raise ValueError(f"Unverified release clip: {clip}")
            target = folder / clip
            target.parent.mkdir(exist_ok=True)
            target.write_bytes(data)
    for name in DEV_MODELS:
        shutil.copyfile(stamp.ROOT / "data/vfx" / name, package / "meshes/SkyrimPoE/vfx" / name)


def materialize(work, tests, raw):
    trial = json.loads(raw)
    report = ids.audit(raw)
    if report != json.loads(ids.REPORT.read_bytes()):
        raise ValueError("Stale ID report")
    package = work / "package"
    # Copy ordinary files only. Never stamp through a link into the base package.
    for name, path in stamp.list_files(BASE).items():
        if name not in (*stamp.PACK_PATHS, WRAPPER, ESP):
            if path.is_symlink():
                raise ValueError(f"Unexpected link: {name}")
            dest = package / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, dest)
    verify_binaries(package, tests)
    verify_cyclone_poses(package)
    install_rain_assets(package)
    skill_motions.install(package / "meshes/actors/character/animations/OpenAnimationReplacer/SkyrimPoE")
    sounds = sound_records()
    install_sounds(package, sounds)
    esp_sha = compile_esp(work, package, report["gemForms"], sounds)
    for kind, path in zip(stamp.PACK_KINDS, stamp.PACK_PATHS, strict=True):
        data = trial[kind]
        meta = data["meta"]
        if meta["playable"] is not False or meta["gameVersion"] != client_trial.VERSION or "buildId" in meta:
            raise ValueError("Not a verified trial")
        if kind == "tree":
            if meta["schema"] != "skyrimpoe.treePreview" or data["poeVersion"] != client_trial.VERSION:
                raise ValueError("Wrong tree")
            meta["schema"] = "skyrimpoe.tree"
            data["poeVersion"] = stamp.DEV_VERSION
        meta.update(gameVersion=stamp.DEV_VERSION, playable=True, developmentOnly=True,
                    devSource=report["trialSha256"], devEspSha256=esp_sha)
        target = package / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(stamp.pack_bytes(path, data))
    require_ok(stamp.stamp(package, ESP, dev=True))
    require_ok(stamp.wrap_tree(package, dev=True))
    require_ok(stamp.write_manifest(package, dev=True))
    require_ok(stamp.verify(package, dev=True))
    if not stamp.verify(package, release=True):
        raise ValueError("Release gate accepted development content")
    subprocess.run([tests, "--check-dev-package", package], check=True)
    return package


def compare(reference, output):
    require_ok(stamp.verify(output, dev=True))
    if (reference / stamp.MANIFEST).read_bytes() != (output / stamp.MANIFEST).read_bytes():
        raise ValueError("Package differs from regenerated sources")


def build(tests, check):
    original = (BASE / stamp.MANIFEST).read_bytes()
    require_ok(stamp.verify(BASE))
    require_ok(stamp.check_sources(BASE))
    if stamp.read_manifest(BASE / stamp.MANIFEST)[0]["gameVersion"] != "0.5":
        raise ValueError("Build the gen1 package first")
    raw = client_trial.OUTPUT.read_bytes()
    client_trial.build(tests, True)
    if client_trial.OUTPUT.read_bytes() != raw:
        raise ValueError("Trial changed")
    with TemporaryDirectory(dir=BUILD) as temp:
        package = materialize(Path(temp), tests, raw)
        require_ok(stamp.verify(BASE))
        if original != (BASE / stamp.MANIFEST).read_bytes() or client_trial.OUTPUT.read_bytes() != raw:
            raise ValueError("Source package or trial changed while building")
        build_id = stamp.read_manifest(package / stamp.MANIFEST)[0]["buildId"]
        output = BUILD / ("package-1.0-dev-" + build_id)
        if output.resolve() != BUILD.resolve() / output.name:
            raise ValueError("Redirected output")
        if output.exists() or check:
            compare(package, output)
        else:
            package.rename(output)
        print("Verified", output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tests", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    build(args.tests.resolve(), args.check)
