#!/usr/bin/env python3
"""Build the offline 1.0 trial item pack from the adopted generation-1 roster."""

from __future__ import annotations

import argparse
import base64
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
from struct import Struct
import subprocess

import compile_items_poe2 as items
from extract import json_bytes, write_atomic
from implicit_game10 import TRIAL_FIXED_EFFECTS, migrate_implicit, pending_implicit_evidence
from preview_items_poe2 import (
    DEFAULT_GAME, IMPLICIT_FIELDS, OLD_GAME, fixed_roll_tags, game_manifest,
    implicit_ids, indexed, old_baseline, snapshot, tags, verified_hashes, weights,
)


OUTPUT = Path("G:/skyrim-build/SkyrimPoE/build/trial-items.json")
SHIELD_CLASSES = {"TowerShield", "Targe", "CrestShield"}
STATS = tuple(f"Stat{n}" for n in range(1, 9))
DAMAGE_TYPES = ("Cold", "Fire", "Lightning", "Physical")
EXTRA_05 = {
    "baseitemtypes": "e93ef7df64184f1248d4054e2bc09a3c1fe796cdffe880de1b11053417f242a1",
    "weapontypes": "faebedd2fa855071ceb351b90c13a6752db2be4ce30d08d60706d4f8cf2cf30b",
    "shieldtypes": "2d44cd0b85277ba75b04e0e05026a13510e3cf1ab6eeee3ec3b2fae5d9c2ff52",
}
EXTRA_10 = {
    "weapontypes": "1d348783047a24b26c1264c3c7abc19ec9af543ddf3e5714da153e3dcb9e6a5b",
    "shieldtypes": "723a07ea8983e3f8de8e1c13e3839d777b54b32d55800e85b9d860b8f6fadcc4",
}
BASE_ITEM_TYPES_10_CHECKED = "337b191557a8be6e67de7689d766a6f716d82329bf0657d50fda2b6e37c299e2"
# ArmourTypes expresses the penalty in hundredths of a percent. The 1.0
# ArmourPenalties help entry identifies the affected slots and the legal values.
ARMOUR_MOVEMENT_PENALTIES = {"Body": {-500, -400, -300, 0}, "Shield": {-300, -150, 0}}
GGPK_ZIP_SHA = "08c3b4c9af9cc9540179257b8ba93a7469816b20d4ffec5b45a7d04ee0927e2b"
OODLE_SHA = "4758c7901cbd68df1848b7afed48c1975ad59b509886c21b87c0e91d717446b5"
# Lookup hashes for these three paths in the client's bundle index, read without
# walking the index's path strings or extracting to disk.
GGPK_READER = r"""
$ErrorActionPreference = 'Stop'
$zip = [IO.Compression.ZipFile]::OpenRead($env:SKYRIM_POE_TRIAL_GGPK_ZIP)
try {
  foreach ($name in @('SystemExtensions','LibGGPK3','LibBundle3','LibBundledGGPK3')) {
    $source = $zip.GetEntry("win-x64/$name.dll").Open()
    $memory = [IO.MemoryStream]::new()
    try {
      $source.CopyTo($memory)
      $memory.Position = 0
      $null = [Runtime.Loader.AssemblyLoadContext]::Default.LoadFromStream($memory)
    } finally { $source.Dispose(); $memory.Dispose() }
  }
  $null = [Runtime.InteropServices.NativeLibrary]::Load($env:SKYRIM_POE_TRIAL_OODLE)
  $stream = [IO.File]::Open($env:SKYRIM_POE_TRIAL_GGPK, 'Open', 'Read', 'Read')
  try {
    $archive = [LibBundledGGPK3.BundledGGPK]::new($stream, $true, $false)
    try {
      $paths = @{
        baseitemtypes = [UInt64]::Parse('15393377518001306903')
        weapontypes = [UInt64]::Parse('13772274425404952538')
        shieldtypes = [UInt64]::Parse('8962568222509793542')
      }
      $files = $archive.Index.Files
      foreach ($name in $paths.Keys) {
        $bytes = $files[$paths[$name]].Read($null).ToArray()
        '{0} {1}' -f $name, [Convert]::ToBase64String($bytes)
      }
    } finally { $archive.Dispose() }
  } finally { $stream.Dispose() }
} finally { $zip.Dispose() }
"""


def digest_file(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def ggpk_inputs(game, manifest):
    return (game.parent / "dl/LibGGPK3-v2.7.5-win-x64.zip", game.parent / "native/oo2core.dll",
            Path(manifest["ggpk"]["path"]))


def read_equipment_dat(game, manifest):
    kit, oodle, archive = ggpk_inputs(game, manifest)
    if digest_file(kit) != GGPK_ZIP_SHA or digest_file(oodle) != OODLE_SHA:
        raise ValueError("Unverified local GGPK reader")
    info = archive.stat()
    if info.st_size != manifest["ggpk"]["sizeBytes"]:
        raise ValueError("Client archive differs from the verified base snapshot")
    env = {**os.environ, "SKYRIM_POE_TRIAL_GGPK_ZIP": str(kit.resolve()),
           "SKYRIM_POE_TRIAL_OODLE": str(oodle.resolve()), "SKYRIM_POE_TRIAL_GGPK": str(archive.resolve())}
    proc = subprocess.run(["pwsh", "-NoProfile", "-NonInteractive", "-Command", GGPK_READER],
                          env=env, capture_output=True, text=True, timeout=60)
    if proc.returncode:
        raise ValueError(f"Read-only equipment DAT extraction failed: {proc.stderr.strip()}")
    rows = {name: base64.b64decode(data, validate=True) for name, data in
            (line.split() for line in proc.stdout.splitlines() if line)}
    current = archive.stat()
    if (info.st_size, info.st_mtime_ns) != (current.st_size, current.st_mtime_ns):
        raise ValueError("Client archive changed during the equipment read")
    if (rows.keys() != EXTRA_10.keys() | {"baseitemtypes"}
            or any(hashlib.sha256(rows[k]).hexdigest() != v for k, v in EXTRA_10.items())
            or hashlib.sha256(rows["baseitemtypes"]).hexdigest() not in {
                manifest["datFiles"]["data/balance/baseitemtypes.datc64"], BASE_ITEM_TYPES_10_CHECKED
            }):
        raise ValueError("Client equipment tables differ from verified DAT inputs")
    return rows


def verify_base_ordinals(data, base_ids):
    # Equipment foreign references depend on row order. The live archive can
    # change other BaseItemTypes columns while retaining this extracted roster.
    row = Struct("<Q357x")
    count = int.from_bytes(data[:4], "little")
    marker = 4 + count * row.size
    if count != len(base_ids) or data[marker:marker + 8] != b"\xbb" * 8:
        raise ValueError("Unexpected DAT layout: baseitemtypes")
    for (relative,), base_id in zip(row.iter_unpack(data[4:marker]), base_ids, strict=True):
        start = marker + relative
        expected = base_id.encode("utf-16-le") + b"\0\0"
        if start < marker + 8 or data[start:start + len(expected)] != expected:
            raise ValueError(f"Unexpected DAT base ordinal: {base_id}")


def decode_equipment_rows(data, base_ids, table):
    # The two known PoE2 schemas store an indexed 16-byte foreign reference.
    # WeaponTypes then has crit, a second reference, speed, damage, range and reload.
    fmt = {"weapontypes": Struct("<Q8xi16x5i"), "shieldtypes": Struct("<Q8xi")}[table]
    count = int.from_bytes(data[:4], "little")
    end = 4 + count * fmt.size
    if data[end:] != b"\xbb" * 8:
        raise ValueError(f"Unexpected DAT layout: {table}")
    rows = {}
    for ordinal, *values in fmt.iter_unpack(data[4:end]):
        if ordinal >= len(base_ids) or base_ids[ordinal] in rows:
            raise ValueError(f"Unexpected base reference in {table}: {ordinal}")
        rows[base_ids[ordinal]] = values
    return rows


def weapon_fields(physical_min, physical_max, raw_crit, milliseconds):
    if not 0 <= physical_min <= physical_max or not 0 <= raw_crit <= 10000 or milliseconds <= 0:
        raise ValueError("Unexpected weapon value in WeaponTypes")
    return {"physMin": physical_min, "physMax": physical_max, "critChance": raw_crit / 100,
            "attackRate": round(1000 / milliseconds, 2)}


def apply_equipment_values(base, source, client_id, before_weapons, before_shields, weapons, shields):
    if base["family"] in items.WEAPON_FAMILIES:
        old = before_weapons[client_id]
        baseline = weapon_fields(old["DamageMin"], old["DamageMax"], old["CritChance"], old["Speed"])
        crit, speed, low, high, _, reload_ms = weapons[client_id]
        values = weapon_fields(low, high, crit, speed)
        weapon = items.lua_fields(source.values["weapon"])
        mixed_damage = any(base[key] != baseline[key] for key in ("physMin", "physMax"))
        if mixed_damage:
            # The mixed-fire hammers have separate weapon properties. The DAT
            # alone only reproduces both damage components together.
            if any(weapon.get(f"Fire{bound.removeprefix('phys')}") != base[bound] or baseline[bound] // 2 != base[bound]
                   for bound in ("physMin", "physMax")):
                raise ValueError(f"Unverified mixed-damage weapon: {client_id}")
            baseline = {key: baseline[key] for key in ("critChance", "attackRate")}
            values = {key: values[key] for key in baseline}
        if any(base[key] != value for key, value in baseline.items()):
            raise ValueError(f"Playable weapon differs from the 0.5 client: {client_id}")
        if base["family"] == "Crossbow":
            if reload_ms < 0:
                raise ValueError(f"Unexpected crossbow reload time in WeaponTypes: {client_id}")
            values["reloadMs"] = reload_ms
        base.update(values)
        return mixed_damage
    if base["family"] == "Shield":
        block, = shields[client_id]
        if base["blockChance"] != before_shields[client_id]["Block"] or not 0 <= block <= 100:
            raise ValueError(f"Unverified shield block value: {client_id}")
        base["blockChance"] = block
    return False


def armour_movement_penalty(family, armour, client_id):
    value = armour.get("IncreasedMovementSpeed", 0)
    if type(value) is not int or value not in ARMOUR_MOVEMENT_PENALTIES.get(family, {0}):
        raise ValueError(f"Unverified ArmourTypes movement penalty: {client_id}: {value}")
    return -value / 100


def applied_base(row, before, after, old_mods, new_mods, armours, requirements, name_ko):
    key = before["Id"]
    old_class, new_class = (r["ItemClass"]["Id"] for r in (before, after))
    if old_class != new_class and (old_class != "Shield" or new_class not in SHIELD_CLASSES or row["family"] != "Shield"):
        raise ValueError(f"Unreviewed item class migration: {key}: {old_class} -> {new_class}")

    defence = {field: armours.get(client, 0) for field, (_, client, _) in items.DEFENCES.items()}
    req = {name: requirements.get(f"Req{name.title()}", 0) for name in ("str", "dex", "int")}
    new_tags = (set(row["tags"]) - (tags(before) - tags(after))) | (tags(after) - tags(before))
    new_tags |= fixed_roll_tags(after, new_mods)
    migrated = {**row, **defence, "req": {**row["req"], **req}, "clientItemClass": new_class,
                "skyrimDefence": [kind for field, (_, _, kind) in items.DEFENCES.items() if defence[field] > 0],
                "nameEn": after["Name"], "nameKo": name_ko or None, "dropLevel": after["DropLevel"],
                "tags": sorted(items.remove_genesis(frozenset(new_tags)))}
    penalty = armour_movement_penalty(row["family"], armours, key)
    if penalty:
        migrated["armourMovementPenaltyPct"] = penalty

    old_fixed, new_fixed = implicit_ids(before), implicit_ids(after)
    different = old_fixed != new_fixed or any(
        old_mods[mod].get(field) != new_mods[mod].get(field)
        for mod in old_fixed if mod in new_fixed for field in IMPLICIT_FIELDS
    )
    return migrated, different


def matches_two_hand_damage(affix, line, stat_ids):
    for damage in DAMAGE_TYPES:
        if not affix["id"].startswith(f"affix.LocalAdded{damage}DamageTwoHand"):
            continue
        raw = [f"local_{bound}_added_{damage.lower()}_damage" for bound in ("minimum", "maximum")]
        return (stat_ids == raw and line["scope"] == "local"
                and line.get("statKey") == f"local.added{damage}Min,local.added{damage}Max"
                and line["template"] == f"Adds # to # {damage} Damage")
    return False


def affix_lines(affix, before, after):
    """Migrate an unchanged stat or a reviewed min/max pair with exact range bindings."""
    old_stats = [(before[field], before[f"{field}Value"]) for field in STATS if before[field]]
    new_stats = [(after[field], after[f"{field}Value"]) for field in STATS if after[field]]
    if old_stats == new_stats:
        return affix["lines"]
    if len(old_stats) not in (1, 2) or len(old_stats) != len(new_stats) or len(affix["lines"]) != 1:
        return None
    old_refs, old_ranges = map(list, zip(*old_stats, strict=True))
    new_refs, new_ranges = map(list, zip(*new_stats, strict=True))
    line = affix["lines"][0]
    # Pinned 1.0 descriptions use "negate 1" for these negative percentages.
    if len(old_refs) == 1:
        key = affix["id"]
        negative = {
            "affix.JewelCurseDelay": ("curse_delay_+%", "#% faster Curse Activation"),
            "affix.JewelSlowEffectOnSelf": ("base_slow_potency_+%", "#% reduced Slowing Potency of Debuffs on You"),
        }
        if key in negative and old_refs == new_refs and negative[key] == (old_refs[0]["Id"], line["template"]):
            old_ranges = [[-v for v in reversed(old_ranges[0])]]
            new_ranges = [[-v for v in reversed(new_ranges[0])]]
        # The two descriptions map to the same stat in PassiveStatParser.
        for kind in ("Stun", "Ailment"):
            if (key == f"affix.Jewel{kind}ThresholdfromEnergyShield"
                    and line.get("statKey") == f"esAs{kind}ThresholdPct"
                    and old_refs[0]["Id"] == f"{kind.lower()}_threshold_+_from_%_maximum_energy_shield"
                    and new_refs[0]["Id"] == f"add_%_maximum_energy_shield_to_{kind.lower()}_threshold"):
                old_refs = new_refs
    if old_refs != new_refs or line["ranges"] != old_ranges or min(min(bounds) for bounds in old_ranges + new_ranges) < 0:
        return None
    if len(old_refs) == 2 and not matches_two_hand_damage(affix, line, [ref.get("Id") for ref in old_refs]):
        return None
    parts = line["template"].split("#")
    if len(parts) != len(new_ranges) + 1:
        return None
    numbers = [str(low) if low == high else f"({low}-{high})" for low, high in new_ranges]
    rendered = items.stat_line(parts[0] + "".join(value + part for value, part in zip(numbers, parts[1:], strict=True)))
    if rendered["template"] != line["template"] or rendered["ranges"] != new_ranges:
        return None
    return [{**line, **rendered}]


def applied_affix(row, before, after, name_ko):
    name_en = after["Name"].strip()
    result = {**row, "nameEn": name_en, "nameKo": (name_ko or "").strip() or name_en}
    reasons = []
    if any(before[k] != after[k] for k in ("Domain", "Level", "GenerationType", "Families", "Tags", "ImplicitTags")):
        reasons.append("client affix eligibility or grouping changed")
    if before["GenerationWeight_Values"] or after["GenerationWeight_Values"]:
        reasons.append("conditional generation weights")
    lines = affix_lines(row, before, after)
    if lines is None:
        reasons.append("client stats could not be mapped to the existing effect lines")
    if reasons:
        return result, reasons

    ordered = {}
    for tag, weight in weights(after):
        ordered.setdefault(tag, weight)
    if not ordered or any(type(weight) is not int or weight not in (0, 1) for weight in ordered.values()):
        return result, ["client spawn weights exceed the runtime representation"]
    result.update(lines=lines, weightKey=list(ordered), weightVal=list(ordered.values()))
    return result, []


def expected_defence(roster, previous, armours, mods):
    """Decision 252: retain the verified level gates and include visible Runeforged bases."""
    slots = ("Body", "Helmet", "Gloves", "Boots")
    points = {(slot, key): [] for slot in slots for _, key, _ in items.DEFENCES.values()}
    for base in roster:
        if not base.loaded or items.visibility_exclusion(base) or base.family not in slots:
            continue
        for kind, key, _ in items.DEFENCES.values():
            if base.values.get("subType") != kind or key not in base.armour:
                continue
            client_id = previous.match(base)["Id"]
            value = armours[client_id][key]
            if previous.armour[client_id][key] != base.armour[key] or type(value) is not int or value <= 0:
                raise ValueError(f"Unexpected defence binding: {client_id}/{key}")
            points[base.family, key].append((base.req["level"], base.armour[key], value))
    tiers = []
    for name, mod in mods.items():
        if not name.startswith("FireResist") or not name.removeprefix("FireResist").isdigit():
            continue
        if (mod["Stat1"]["Id"] != "base_fire_damage_resistance_%"
                or mod["GenerationType"] != previous.mods[name]["GenerationType"]):
            raise ValueError(f"Review resistance tier: {name}")
        low, high = mod["Stat1Value"]
        tiers.append((mod["Level"], (low + high) / 2))
    rows = json.loads(items.EXPECTED_DEFENCE.read_bytes())["rows"]
    for row in rows:
        level = row["level"]
        for _, key, _ in items.DEFENCES.values():
            def total(index):
                return sum(max((p[index] for p in points[slot, key] if p[0] <= level), default=0)
                           for slot in slots)
            if total(1) != row["best" + key]:
                raise ValueError(f"Old defence roster differs at {level}/{key}")
            row["best" + key] = total(2)
        row["bestResistTier"] = max(value for required, value in tiers if required <= level)
    return rows


def migrate_display_or_removal(row, old_ids, new_ids, display):
    if row["family"] == "Shield" and not old_ids and len(new_ids) == 1 and new_ids[0] in display:
        if len(row["implicitLines"]) != 1 or row["implicitLines"][0]["template"] not in {line["template"] for line in display.values()}:
            raise ValueError(f"Unexpected shield line: {row['id']}")
        row["implicitLines"] = [display[new_ids[0]]]
        return True
    removed = {"base.Abyssal_Cuirass": "BodyArmourImplicitLifeRegenerationPercent1",
               "base.Assassin_Garb": "BodyArmourImplicitMovementVelocity1"}
    if row["id"] in removed and old_ids == [removed[row["id"]]] and not new_ids:
        if len(row["implicitLines"]) != 1:
            raise ValueError(f"Review removed implicit: {row['id']}")
        row["implicitLines"] = []
        return True
    return False


def compile_client_items(old_pob=items.DEFAULT_POB, old_game=OLD_GAME, game=DEFAULT_GAME):
    old_bases, before, old_manifest = snapshot(items.DEFAULT_RAW, old_pob, old_game, "0.5.5h", "0.23.1")
    new_manifest = game_manifest(game, "1.0.0")
    descriptions = hashlib.sha256((game / "stat_descriptions.csd").read_bytes()).hexdigest()
    if (descriptions != new_manifest["files"]["stat_descriptions.csd"]
            or descriptions != "4fc5f442e56a9a9686e0e33589e383e8ec52860a22798ab279d7bfa82f2350c7"):
        raise ValueError("Review the 1.0 jewel description aliases and sign handling")
    after = items.Sources(old_pob, game / "tables/data/balance")
    baseline = items.DEFAULT_OUT.read_bytes()
    pack = json.loads(baseline)
    previous, _, source_by_id = old_baseline(old_bases, before, pack)
    bases = indexed(after, "baseitemtypes")
    bases_ko = indexed(after, "korean/baseitemtypes")
    mods = indexed(after, "mods")
    mods_ko = indexed(after, "korean/mods")
    armours = items.linked_rows(after.table("armourtypes"), "BaseItemType")
    requirements = items.linked_rows(after.table("attributerequirements"), "BaseItemType")
    legacy = items.Sources(old_pob, old_game.parent / "out/tables/data/balance")
    for name in EXTRA_05:
        legacy.table(name)
    if any(legacy.hashes[f"game/{name}.datc64.json"] != expected for name, expected in EXTRA_05.items()):
        raise ValueError("Unverified 0.5 weapon and shield inputs")
    if EXTRA_05["baseitemtypes"] != old_manifest["files"]["tables/data/balance/baseitemtypes.datc64.json"]:
        raise ValueError("The 0.5 equipment tables use a different base roster")
    old_weapons = items.linked_rows(legacy.table("weapontypes"), "BaseItemType")
    old_shields = items.linked_rows(legacy.table("shieldtypes"), "BaseItemType")
    equipment = read_equipment_dat(game, new_manifest)
    base_ids = list(bases)
    verify_base_ordinals(equipment["baseitemtypes"], base_ids)
    weapons = decode_equipment_rows(equipment["weapontypes"], base_ids, "weapontypes")
    shields = decode_equipment_rows(equipment["shieldtypes"], base_ids, "shieldtypes")

    display_names = {"ShieldImplicitDisplayRaiseShield1": "Grants Skill: Raise Shield",
                     "BucklerImplicitDisplayParry1": "Grants Skill: Parry"}
    templates = {line["template"]: line for row in pack["bases"] if row["family"] == "Shield"
                 for line in row["implicitLines"] if line["template"] in display_names.values()}
    for key in display_names:
        if any(mods[key][field] for field in (*STATS, "GrantedEffectsPerLevel", "Tags")):
            raise ValueError(f"Shield implicit now has runtime effects: {key}")
    display = {key: templates[name] for key, name in display_names.items()}
    fixed = {}
    applied_fixed = {}
    deferred_fixed = {}
    baseline_weapon_damage = []
    base_counts = Counter()
    for index, row in enumerate(pack["bases"]):
        source = source_by_id[row["id"]]
        old = previous.match(source)
        key = old["Id"]
        if (any(row[field] != previous.armour.get(key, {}).get(client, 0)
                for field, (_, client, _) in items.DEFENCES.items())
                or any(row["req"][name] != previous.attributes.get(key, {}).get(f"Req{name.title()}", 0)
                       for name in ("str", "dex", "int"))):
            raise ValueError(f"Playable defence or requirements differ from the 0.5 client: {key}")
        base, pending = applied_base(row, old, bases[key], previous.mods, mods, armours.get(key, {}),
                                     requirements.get(key, {}), bases_ko[key]["Name"])
        if apply_equipment_values(base, source, key, old_weapons, old_shields, weapons, shields):
            baseline_weapon_damage.append(row["id"])
        pack["bases"][index] = base
        old_ids, new_ids = implicit_ids(old), implicit_ids(bases[key])
        if pending and not migrate_display_or_removal(base, old_ids, new_ids, display):
            patch = migrate_implicit(row, old, bases[key], previous.mods, mods, fresh_trial=True)
            if patch is None:
                fixed[row["id"]] = {"before": old_ids, "client": new_ids,
                                    "evidence": pending_implicit_evidence(row, old, bases[key], previous.mods, mods)}
            else:
                base.update(patch)
                if new_ids[0] in TRIAL_FIXED_EFFECTS:
                    evidence = pending_implicit_evidence(row, old, bases[key], previous.mods, mods)
                    before_ranges = [bounds for line in row["implicitLines"] for bounds in line["ranges"]]
                    after_ranges = [bounds for line in base["implicitLines"] for bounds in line["ranges"]]
                    applied = any(line.get("statKey") for line in base["implicitLines"])
                    evidence.update(runtimeStatus="implemented" if applied else "displayOnly",
                                    rollRanges={"baseline": before_ranges, "trial": after_ranges},
                                    implicitLineCounts={"baseline": len(row["implicitLines"]),
                                                        "trial": len(base["implicitLines"])},
                                    requiresFreshTrialRecord=True)
                    (applied_fixed if applied else deferred_fixed)[row["id"]] = evidence
        base_counts.update(field for field in row if row[field] != base[field])
        if "reloadMs" in base:
            base_counts["reloadMs"] += 1
        if "armourMovementPenaltyPct" in base:
            base_counts["armourMovementPenaltyPct"] += 1

    blocked = {}
    affix_counts = Counter()
    for index, row in enumerate(pack["affixes"]):
        key = row["id"].removeprefix("affix.")
        affix, reasons = applied_affix(row, previous.mods[key], mods[key], mods_ko[key]["Name"])
        pack["affixes"][index] = affix
        if reasons:
            blocked[row["id"]] = reasons
        affix_counts.update(field for field in row if row[field] != affix[field])

    # Runtime curves carry exact requirements and base values alongside the stable ID.
    defence = expected_defence(old_bases, previous, armours, mods)
    pack["curves"], _ = items.compile_curves(pack["bases"], source_by_id, {"rows": defence})
    pack["meta"].update(gameVersion="1.0-preview", clientGameVersion="1.0.0", playable=False,
                        extractorVersion="compile_items_game10/1")
    pack["meta"]["sourceSha256"].update({
        "client10/stat_descriptions.csd": descriptions,
        "baseline/items.json": hashlib.sha256(baseline).hexdigest(),
        "client10/dat/baseitemtypes.datc64": hashlib.sha256(equipment["baseitemtypes"]).hexdigest(),
        **{f"client05/extra/{name}.datc64.json": digest for name, digest in EXTRA_05.items()},
        **{f"client10/dat/{name}.datc64": digest for name, digest in EXTRA_10.items()},
        **{f"client05/{name}": digest for name, digest in verified_hashes(before, old_manifest).items()},
        **{f"client10/{name}": digest for name, digest in verified_hashes(after, new_manifest).items()},
    })
    pack["meta"]["trial"] = {
        "expectedDefense": defence,
        "baseChangesByField": dict(sorted(base_counts.items())),
        "affixChangesByField": dict(sorted(affix_counts.items())),
        "baselineFixedEffects": fixed,
        "appliedFixedEffects": applied_fixed,
        "deferredFixedEffects": deferred_fixed,
        "baselineMixedWeaponDamage": baseline_weapon_damage,
        "baselineAffixMechanics": blocked,
        "baselineSystems": ["adopted roster and IDs", "required character level", "unverified class tag inheritance",
                            "rare names", "currencies", "charms"],
    }
    return pack


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--old-pob", type=Path, default=items.DEFAULT_POB)
    parser.add_argument("--old-game", type=Path, default=OLD_GAME)
    parser.add_argument("--game", type=Path, default=DEFAULT_GAME)
    parser.add_argument("--check", action="store_true", help="verify the saved trial without writing")
    args = parser.parse_args()
    try:
        pack = compile_client_items(args.old_pob, args.old_game, args.game)
        data = json_bytes(pack)
        if args.check:
            if OUTPUT.read_bytes() != data:
                raise ValueError("Saved trial item pack differs from the current inputs")
        else:
            write_atomic(OUTPUT, data)
        pending = pack["meta"]["trial"]
        print("Verified" if args.check else "Wrote", OUTPUT, len(pack["bases"]), "bases and", len(pack["affixes"]),
              "affixes with", len(pending["baselineFixedEffects"]), "fixed effects and",
              len(pending["baselineAffixMechanics"]), "affix mechanics retained from the baseline")
        print(len(pending["appliedFixedEffects"]), "fixed effects active in this migration and",
              len(pending["deferredFixedEffects"]), "displayed without gameplay effects")
    except (OSError, ValueError, KeyError, TypeError, subprocess.TimeoutExpired) as exc:
        parser.exit(1, f"Client item trial failed: {exc}\n")


if __name__ == "__main__":
    main()
