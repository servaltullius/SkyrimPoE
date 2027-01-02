#!/usr/bin/env python3
"""Build the offline 1.0 trial item pack from the adopted generation-1 roster."""

from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
from struct import Struct

import compile_items_poe2 as items
from client_version import CLIENT_VERSION, TRIAL_BUILD
from extract import json_bytes, write_atomic
from stat_render import StatDescriptions, UnsupportedDescription
from stat_text import csd_templates, korean_template
from implicit_game10 import TRIAL_FIXED_EFFECTS, migrate_implicit, pending_implicit_evidence
from preview_items_poe2 import (
    DEFAULT_GAME, IMPLICIT_FIELDS, OLD_GAME, fixed_roll_tags, game_manifest,
    implicit_ids, indexed, old_baseline, snapshot, tags, verified_hashes, weights,
)


OUTPUT = TRIAL_BUILD / "trial-items.json"
# Lines that first appear in 1.0. The 0.5 selection covers the rest.
NEW_LINES = items.ROOT / "data/poe2/item-affixes-1.0.json"
SHIELD_CLASSES = {"TowerShield", "Targe", "CrestShield"}
STATS = tuple(f"Stat{n}" for n in range(1, 9))
DAMAGE_TYPES = ("Cold", "Fire", "Lightning", "Physical")
EXTRA_05 = {
    "baseitemtypes": "e93ef7df64184f1248d4054e2bc09a3c1fe796cdffe880de1b11053417f242a1",
    "weapontypes": "faebedd2fa855071ceb351b90c13a6752db2be4ce30d08d60706d4f8cf2cf30b",
    "shieldtypes": "2d44cd0b85277ba75b04e0e05026a13510e3cf1ab6eeee3ec3b2fae5d9c2ff52",
}
EXTRA_10 = {
    "weapontypes": "7db3e5027e0805cd2dd8624d5ede2e1649a8c79fd7fd0db5a7c9d1a46d7a1d4b",
    "shieldtypes": "93e389a54bea1fc2f15d0a59365753ba791d8de4f4ece7c1e95c5f0f88fbf852",
}
# ArmourTypes expresses the penalty in hundredths of a percent. The 1.0
# ArmourPenalties help entry identifies the affected slots and the legal values.
ARMOUR_MOVEMENT_PENALTIES = {"Body": {-500, -400, -300, 0}, "Shield": {-300, -150, 0}}


def equipment_files(game):
    """The tables of the pinned client that this compiler decodes itself. The installed client moves on with every patch, so they are kept beside the snapshot."""
    extra = game.with_name(f"{game.name}-equipment")
    return {"baseitemtypes": game / "dat/data/balance/baseitemtypes.datc64",
            **{name: extra / f"{name}.datc64" for name in EXTRA_10}}


def read_equipment_dat(game, manifest):
    expected = {"baseitemtypes": manifest["datFiles"]["data/balance/baseitemtypes.datc64"], **EXTRA_10}
    rows = {name: path.read_bytes() for name, path in equipment_files(game).items()}
    if any(hashlib.sha256(rows[name]).hexdigest() != digest for name, digest in expected.items()):
        raise ValueError("Client equipment tables differ from verified DAT inputs")
    return rows


def verify_base_ordinals(data, base_ids):
    # Equipment foreign references depend on row order.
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


def new_affixes(pack, mods, mods_ko, descriptions, korean, selection):
    """Affixes that 1.0 added and the adopted roster can roll. The 0.5 roster has no row for them, and some replace rows that 1.0 switched off.

    Returns the rows whose every line the runtime supports, and the other families with the lines that stand in the way."""
    known = {row["id"] for row in pack["affixes"]}
    populations = {frozenset(base["tags"]) for base in pack["bases"] if base["family"] != "Jewel"}
    rows, missing = [], {}
    for name, mod in mods.items():
        kind = {"PREFIX": "prefix", "SUFFIX": "suffix"}.get(mod["GenerationType"].get("Id"))
        if f"affix.{name}" in known or kind is None or mod["Domain"].get("Id") != "ITEM" or not mod["Name"]:
            continue
        ordered = {}
        for tag, weight in weights(mod):
            ordered.setdefault(tag, weight)
        if not any(items.first_weight(list(ordered.items()), tags) > 0 for tags in populations):
            continue
        group, = mod["Families"]["Ids"]
        lines, problems = [], []
        for field in (field for field in STATS if mod[field]):
            stat, (low, high) = mod[field]["Id"], mod[f"{field}Value"]
            try:
                shown, = descriptions.lines({stat: low})
            except (UnsupportedDescription, ValueError):
                problems.append(stat)
                continue
            if low < 0 or shown.count(str(low)) != 1:
                problems.append(shown)
                continue
            line = items.stat_line(shown.replace(str(low), str(low) if low == high else f"({low}-{high})"))
            line["scope"] = "local" if stat.startswith("local_") else "global"
            review = selection.get((line["template"], line["scope"]), {})
            if review.get("status") != "implemented":
                problems.append(line["template"])
                continue
            line["statKey"] = review["statKey"]
            if translated := korean_template(line["template"], korean):
                line["templateKo"] = translated
            lines.append(line)
        if problems or mod["GenerationWeight_Values"] or any(weight not in (0, 1) for weight in ordered.values()):
            missing.setdefault(name.rstrip("_0123456789"), sorted(set(problems)))
            continue
        name_en = mod["Name"].strip()
        rows.append({"addTags": tags_of(mod), "domain": "equipment", "group": group, "id": f"affix.{name}", "level": mod["Level"],
                     "lines": lines, "nameEn": name_en, "nameKo": (mods_ko[name]["Name"] or "").strip() or name_en, "rollable": True,
                     "type": kind, "weightKey": list(ordered), "weightVal": list(ordered.values())})
    tiers = Counter()
    for row in sorted(rows, key=lambda row: (row["level"], row["id"])):
        tiers[row["group"], row["type"]] += 1
        row["tier"] = tiers[row["group"], row["type"]]
    return sorted(rows, key=lambda row: row["id"]), dict(sorted(missing.items()))


def tags_of(mod):
    return list((mod["Tags"] or {}).get("Ids", [])) if isinstance(mod["Tags"], dict) else []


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
    new_manifest = game_manifest(game, CLIENT_VERSION)
    descriptions = hashlib.sha256((game / "stat_descriptions.csd").read_bytes()).hexdigest()
    if (descriptions != new_manifest["files"]["stat_descriptions.csd"]
            or descriptions != "aa1ce0eeb7965cb511f1be421cd2ee67f89365803a464dc71d2b6fb06385744a"):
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
                    evidence.update(runtimeStatus="implemented",
                                    rollRanges={"baseline": before_ranges, "trial": after_ranges},
                                    implicitLineCounts={"baseline": len(row["implicitLines"]),
                                                        "trial": len(base["implicitLines"])},
                                    requiresFreshTrialRecord=True)
                    applied_fixed[row["id"]] = evidence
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

    source = (game / "stat_descriptions.csd").read_bytes()
    selection = items.read_selection(json.loads(items.AFFIXES_PATH.read_bytes())) | items.read_selection(json.loads(NEW_LINES.read_bytes()))
    added, unsupported = new_affixes(pack, mods, mods_ko, StatDescriptions(source.decode("utf-16"), ""), csd_templates(source), selection)
    pack["affixes"] += added

    # Runtime curves carry exact requirements and base values alongside the stable ID.
    defence = expected_defence(old_bases, previous, armours, mods)
    pack["curves"], _ = items.compile_curves(pack["bases"], source_by_id, {"rows": defence})
    pack["meta"].update(gameVersion="1.0-preview", clientGameVersion=CLIENT_VERSION, playable=False,
                        extractorVersion="compile_items_game10/1")
    pack["meta"]["sourceSha256"].update({
        "client10/stat_descriptions.csd": descriptions,
        "data/poe2/item-affixes-1.0.json": hashlib.sha256(NEW_LINES.read_bytes()).hexdigest(),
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
        "baselineMixedWeaponDamage": baseline_weapon_damage,
        "baselineAffixMechanics": blocked,
        "addedAffixes": [row["id"] for row in added],
        "unsupportedNewAffixes": unsupported,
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
        print(len(pending["appliedFixedEffects"]), "fixed effects active in this migration")
    except (OSError, ValueError, KeyError, TypeError) as exc:
        parser.exit(1, f"Client item trial failed: {exc}\n")


if __name__ == "__main__":
    main()
