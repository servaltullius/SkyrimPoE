#!/usr/bin/env python3
"""Compare selected PoE2 gems. --client10 prints a client-first 1.0 review as JSON."""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from decimal import Decimal, ROUND_CEILING
import hashlib
import json
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

if __package__ in ("", None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))

import compile_gems_poe2 as gems
from diffinputs import read_game_manifest
from extract import InputFiles, RAW_ROOT, gem_entries, json_bytes, returned, skills, write_atomic
from luadata import table_array, table_fields
from extract_tree_game10 import ALL_FILES, CLIENT_TAG, CLIENT_VERSION, DEFAULT_EXTRA, DEFAULT_GAME, PROGRESSION, verify_extra
from preview_tree_poe2 import DEFAULT_POB, POB_VERSION

PREVIEW = RAW_ROOT / f"1.0-preview-pob-{POB_VERSION}"
OUTPUT = RAW_ROOT / f"gems-1.0-preview-pob-{POB_VERSION}" / "review.json"
ARCHMAGE = "archmage_max_mana_permyriad_to_add_to_non_channelled_spell_mana_cost"
CYCLONE_ITEM = "Metadata/Items/Gem/SkillGemCyclone"
POB_026 = Path("G:/poe/PathOfBuilding-PoE2-0.26.0/src")


def read(path):
    return json.loads(path.read_bytes())


def by_key(rows, field, required):
    # PoB contains unrelated duplicate entries. Never choose arbitrarily for adopted IDs.
    result = {}
    for row in rows:
        key = row[field]
        if key in result and key in required:
            raise ValueError(f"Ambiguous adopted source: {key}")
        result[key] = row
    return result


def compile_snapshot(rows, raw, pob, version, game_version):
    meta = read(raw / "meta.json")
    files = InputFiles(pob)
    manifest = ET.fromstring(files.read(Path("manifest.xml")))
    if ((meta["game"], meta["gameVersion"], meta["pobVersion"]) != ("poe2", game_version, version)
            or manifest.find("Version").attrib["number"] != version):
        raise ValueError(f"Expected {game_version} / PoB {version}")
    hashes = {e.attrib["name"].replace("\\", "/"): e.attrib["sha1"]
              for e in manifest.findall("File") if "sha1" in e.attrib}
    entries = gem_entries(returned(files, gems.GEMS_FILE))
    effects = skills(files)
    for name, data in (("gems", entries), ("skills", effects)):
        if json.loads(json_bytes(data)) != read(raw / f"{name}.json"):
            raise ValueError(f"{name}.json differs from PoB {version}")
    for name, digest in files.sha256.items():
        if meta["sourceSha256"].get(name) != digest:
            raise ValueError(f"Unverified PoB input: {name}")
    ordinary = [r for r in rows if not r.get("borrowedFrom")]
    sources = by_key(entries, "key", {r["sourceKey"] for r in ordinary})
    used = {r["grantedEffectId"] for r in ordinary}
    for row in ordinary:
        key = row["sourceKey"]
        if key not in sources:
            raise ValueError(f"Missing adopted gem: {key}")
        used.update(ref for field, ref in table_fields(sources[key]["value"])
                    if field.startswith("additionalGrantedEffectId"))
    skill_entries = by_key(effects["entries"], "key", used)
    descriptions = gems.StatDescriptions(files)
    lua = files.lua(Path(gems.GEMS_FILE))
    catalog, fingerprints = {}, {}
    for row in ordinary:
        key = row["contentId"]
        gem = gems.compile_poe2_gem(row, sources[row["sourceKey"]], skill_entries, lua)
        gem.update(gems.bundle_fields(row))
        gems.validate_gem_levels_and_interpolation(gem)
        fingerprints[key] = [gem["name"], gems.fingerprint(gem, descriptions)]
        catalog[key] = gem
    for name in files.sha256:
        if name != "manifest.xml" and hashlib.sha1((pob / name).read_bytes()).hexdigest() != hashes.get(name):
            raise ValueError(f"PoB manifest mismatch: {name}")
    return catalog, fingerprints, files.sha256, sources, skill_entries


def runtime_fields(gem):
    return {**gem, "effects": [{k: v for k, v in e.items() if k != "description"} for e in gem["effects"]]}


def changed_paths(old, new, prefix=""):
    if type(old) is type(new) and isinstance(old, dict):
        for key in sorted(old.keys() | new.keys()):
            path = f"{prefix}.{key}" if prefix else key
            if key not in old or key not in new:
                yield path
            else:
                yield from changed_paths(old[key], new[key], path)
    elif isinstance(old, list) and isinstance(new, list) and len(old) == len(new):
        for index, (left, right) in enumerate(zip(old, new)):
            yield from changed_paths(left, right, f"{prefix}[{index}]")
    elif type(old) is not type(new) or old != new:
        yield prefix


def classify(paths, fingerprint_changed):
    if any(not p.endswith(".description") and not (p.startswith("references[") and p.endswith(".where"))
           for p in paths):
        return "data"
    if any(p.endswith(".description") for p in paths):
        return "description"
    if fingerprint_changed:
        return "fingerprint"
    return "sourceLine" if paths else "unchanged"


def cyclone_status(game, sources, effects):
    paths = {f"tables/data/balance/{name}.datc64.json" for name in ("baseitemtypes", "activeskills")}
    manifest = read_game_manifest(game, paths, required=True)
    if manifest["tag"] != CLIENT_TAG or manifest["missingFiles"] or manifest.get("schemaErrors"):
        raise ValueError(f"Expected a complete {CLIENT_VERSION} client snapshot")
    tables = {}
    for path in sorted(paths):
        data = (game / path).read_bytes()
        if hashlib.sha256(data).hexdigest() != manifest["files"][path]:
            raise ValueError(f"Unverified game input: {path}")
        tables[Path(path).name.split(".")[0]] = json.loads(data)
    game_id = CYCLONE_ITEM
    effect, = [row["GrantedEffect"] for row in tables["activeskills"] if row["Id"] == "cyclone"]
    if effect != "CyclonePlayer" or sum(row["Id"] == game_id for row in tables["baseitemtypes"]) != 1:
        raise ValueError("Review the native Cyclone identity")
    return {"clientGem": game_id, "clientEffect": effect, "pobEffect": effect in effects,
            "pobGem": any(dict(table_fields(r["value"])).get("gameId") == game_id for r in sources.values()),
            "sourceSha256": {p: manifest["files"][p] for p in sorted(paths)}}


def archmage_cost(catalog, case):
    # Compare the existing Spark cases before any other skill-cost modifiers.
    active = catalog[case["activeId"]]["effects"][0]
    base = Decimal(str(active["levels"][str(case["activeLevel"])]["cost"]["Mana"]))
    multiplier = Decimal(1)
    for support in case["supportIds"]:
        multiplier *= Decimal(str(catalog[support]["effects"][0]["levels"]["1"]["costMultiplier"]))
    stats = catalog["gem.Archmage"]["effects"][0]["statSets"][0]
    mapping = stats["statMap"][ARCHMAGE]["array"][0]["args"][0]
    rate = stats["levels"][str(case["archmageLevel"])]["values"][stats["stats"].index(ARCHMAGE)]
    extra = (Decimal(case["maxMana"]) * Decimal(str(rate)) / 10000).to_integral_value(rounding=ROUND_CEILING)
    if mapping == "ManaCostNoMult":
        cost = base * multiplier + extra
    elif mapping == "ManaCostBase":
        cost = (base + extra) * multiplier
    else:
        raise ValueError(f"Unknown Archmage cost mapping: {mapping}")
    return {"mapping": mapping, "rawCost": float(cost), "cost": int(cost)}


def table_path(name):
    return f"tables/data/balance/{name}.datc64.json"


def checked_rows(root, path, digest):
    contents = (root / path).read_bytes()
    if hashlib.sha256(contents).hexdigest() != digest:
        raise ValueError(f"Unverified game input: {path}")
    return json.loads(contents)


def ref_ids(row, field):
    value = row[field]
    return [] if value == [] else value["Ids"]


# The appended tables that describe a gem itself. Its level curve is read where a gem is added.
GEM_PROGRESSION = ("costtypes", "grantedeffectqualitystats")


def read_indexed_tables(game, extra):
    base_names = ("baseitemtypes", "activeskills")
    base_paths = {table_path(name) for name in base_names}
    manifest = read_game_manifest(game, base_paths, required=True)
    verify_extra(extra, manifest)
    hashes = {}
    tables = {}
    for name in base_names + ("skillgems", "gemeffects", "grantedeffects", "grantedeffectsperlevel",
                              "grantedeffectstatsets", "grantedeffectstatsetsperlevel", *GEM_PROGRESSION):
        if name in base_names:
            root, path = game, table_path(name)
            digest = manifest["files"][path]
        else:
            root = extra
            path = ("progression/" if name in PROGRESSION else "") + table_path(name)
            digest = ALL_FILES[path]
        hashes[path] = digest
        tables[name] = checked_rows(root, path, digest)
    return tables, hashes


def index_levels(rows, ref_field, level_field, selected):
    result = defaultdict(dict)
    for row in rows:
        ref = (row[ref_field] or {}).get("Id")
        if ref not in selected:
            continue
        level = row[level_field]
        if level in result[ref]:
            raise ValueError(f"Duplicate client level: {ref}/{level}")
        result[ref][level] = row
    if missing := selected - result.keys():
        raise ValueError(f"Missing client levels: {sorted(missing)}")
    return result


def client_costs(effect, levels):
    types = ref_ids(effect, "CostTypes")
    costs = {}
    for level, row in sorted(levels.items()):
        if len(types) != len(set(types)) or len(types) != len(row["CostAmounts"]):
            raise ValueError(f"Invalid client cost columns: {effect['Id']}/{level}")
        costs[level] = {
            "cost": dict(zip(types, row["CostAmounts"], strict=True)),
            "costMultiplierPercent": row["CostMultiplier"],
            "reservation": row["Reservation"],
            "reservationMultiplierPercent": row["ReservationMultiplier"],
        }
    return costs


def costs_against_pack(costs, packed):
    packed_levels = {int(level): row for level, row in packed["levels"].items()}
    changes = {}
    for level in sorted(costs.keys() & packed_levels.keys()):
        row, client = packed_levels[level], costs[level]
        # Reservation review here compares the table value. Runtime reservation
        # validation (type, conversions and stacking) needs its own evidence.
        before = {
            "cost": row.get("cost", {}),
            "costMultiplierPercent": 100 + row.get("manaMultiplier", 0),
            "reservation": row.get("spiritReservationFlat", 0),
            "reservationMultiplierPercent": 100,
        }
        if before != client:
            changes[level] = {k: {"playable": value, "client": client[k]} for k, value in before.items()
                              if value != client[k]}
    return {
        "changes": {level: delta for level, delta in changes.items() if not zero_only_cost_delta(delta)},
        "zeroOnlyCostShapeChanges": [level for level, delta in changes.items() if zero_only_cost_delta(delta)],
        "clientOnlyLevels": sorted(costs.keys() - packed_levels.keys()),
        "packOnlyLevels": sorted(packed_levels.keys() - costs.keys()),
    }


def zero_only_cost_delta(delta):
    if delta.keys() != {"cost"}:
        return False
    before, after = delta["cost"]["playable"], delta["cost"]["client"]
    return all(before.get(key, 0) == after.get(key, 0) for key in before.keys() | after.keys())


def client_active_row(row):
    return {
        "id": row["Id"],
        "effectBackReference": row["GrantedEffect"],
        "skillTypes": ref_ids(row, "ActiveSkillTypes"),
        "weaponRequirement": (row["WeaponRequirements"] or {}).get("Id"),
    }


def set_delta(before, after):
    return {"added": sorted(set(after) - set(before)), "removed": sorted(set(before) - set(after))}


def client_catalog(pack, tables):
    item_ids = {key: CYCLONE_ITEM if key == "gem.Cyclone" else gem["source"]["gameId"]
                for key, gem in pack.items()}
    if len(set(item_ids.values())) != len(item_ids):
        raise ValueError("Duplicate adopted client item identity")
    wanted = set(item_ids.values())
    base = by_key(tables["baseitemtypes"], "Id", wanted)
    gem_rows = by_key([{"itemId": row["BaseItemType"]["Id"], **row} for row in tables["skillgems"]
                       if (row["BaseItemType"] or {}).get("Id") in wanted], "itemId", wanted)
    variants = {key: ref_ids(gem_rows[item_id], "GemEffects") for key, item_id in item_ids.items()}
    variant_ids = {v for ids in variants.values() for v in ids}
    gem_effects = by_key(tables["gemeffects"], "Id", variant_ids)
    primary = {}
    for key, ids in variants.items():
        if len(ids) != 1:
            raise ValueError(f"Review client gem variant list: {key}/{ids}")
        primary[key] = gem_effects[ids[0]]["GrantedEffect"]["Id"]
    all_effect_ids = set(primary.values()) | {
        e for v in variant_ids for e in ref_ids(gem_effects[v], "AdditionalGrantedEffects")}
    effects = by_key(tables["grantedeffects"], "Id", all_effect_ids)
    active_ids = {effects[e]["ActiveSkill"]["Id"] for e in all_effect_ids if effects[e]["ActiveSkill"]}
    active_ids.add("cyclone_channelled")
    active_index = by_key(tables["activeskills"], "Id", active_ids)
    costs_index = index_levels(tables["grantedeffectsperlevel"], "GrantedEffect", "Level", all_effect_ids)
    catalog = {}
    for key, gem in sorted(pack.items()):
        item_id, variant_id, primary_id = item_ids[key], variants[key][0], primary[key]
        variant = gem_effects[variant_id]
        reviewed_effects = {}
        for effect_id in [primary_id, *ref_ids(variant, "AdditionalGrantedEffects")]:
            effect = effects[effect_id]
            active = client_active_row(active_index[effect["ActiveSkill"]["Id"]]) if effect["ActiveSkill"] else None
            costs = client_costs(effect, costs_index[effect_id])
            prior_id = gem["source"]["grantedEffectId"] if effect_id == primary_id else effect_id
            old = next((e for e in gem["effects"] if e["grantedEffectId"] == prior_id), None)
            allowed = ref_ids(effect, "AllowedActiveSkillTypes")
            excluded = ref_ids(effect, "ExcludedActiveSkillTypes")
            added = ref_ids(effect, "AddedActiveSkillTypes")
            cost_comparison = costs_against_pack(costs, old) if old else None
            reviewed_effects[effect_id] = {
                "activeSkill": active,
                "isSupport": effect["IsSupport"],
                "statSetIds": ([effect["StatSet"]["Id"]] if effect["StatSet"] else [])
                              + ref_ids(effect, "AdditionalStatSets"),
                "allowedSkillTypes": allowed, "excludedSkillTypes": excluded, "addedSkillTypes": added,
                "supportsGemsOnly": effect["SupportsGemsOnly"],
                "costLevels": costs,
                "costChangesFromPlayable": cost_comparison["changes"] if cost_comparison else None,
                "zeroOnlyCostShapeChangesFromPlayable": (
                    cost_comparison["zeroOnlyCostShapeChanges"] if cost_comparison else None),
                "costLevelCoverageFromPlayable": {field: cost_comparison[field]
                                                  for field in ("clientOnlyLevels", "packOnlyLevels")}
                if cost_comparison else None,
                "activeSkillTypeChangesFromPlayable": (
                    set_delta(old["skillTypes"], active["skillTypes"]) if old and active else None),
                "supportSkillTypeChangesFromPlayable": {
                    "allowed": set_delta(old["requireSkillTypes"], allowed),
                    "excluded": set_delta(old["excludeSkillTypes"], excluded),
                    "added": set_delta(old["addSkillTypes"], added),
                } if old and (effect["IsSupport"] or old["support"]) else None,
            }
        catalog[key] = {
            "playableIdentity": {k: gem["source"][k] for k in ("gameId", "variantId", "grantedEffectId")},
            "clientIdentity": {"gameId": item_id, "variantId": variant_id, "grantedEffectId": primary_id},
            "name": base[item_id]["Name"], "itemClass": base[item_id]["ItemClass"]["Id"],
            "craftingLevel": gem_rows[item_id]["CraftingLevel"], "minimumLevel": gem_rows[item_id]["MinLevelReq"],
            "attributeRequirementPercent": {a: gem_rows[item_id][f"{a}RequirementPercent"]
                                            for a in ("Strength", "Dexterity", "Intelligence")},
            "gemTags": ref_ids(variant, "GemTags"),
            "gemTagChangesFromPlayable": set_delta(gem["tags"], ref_ids(variant, "GemTags")),
            "effects": reviewed_effects,
        }
    return catalog, active_index


def client_cases(catalog, tables, active):
    cyclone_effect = "CyclonePlayer"
    cyclone = catalog["gem.Cyclone"]["effects"][cyclone_effect]
    cyclone_rows = [cyclone["activeSkill"], client_active_row(active["cyclone_channelled"])]
    if (cyclone_rows[0]["id"] != "cyclone"
            or any(r["effectBackReference"] != cyclone_effect for r in cyclone_rows)):
        raise ValueError("Review the two client Cyclone rows")
    cost_types = {cost for level in cyclone["costLevels"].values() for cost in level["cost"]}
    costs = by_key(tables["costtypes"], "Id", cost_types)
    stat_sets = list(cyclone["statSetIds"]) + ["ArchmagePlayer", "BallLightningIgnitedGround"]
    ash = catalog["gem.HeraldOfAsh"]["effects"]["HeraldOfAshPlayer"]
    if ash["statSetIds"] != ["HeraldOfAshPlayer", "HeraldOfAshOnKillPlayer"]:
        raise ValueError("Review Herald of Ash activation and explosion separately")
    stat_sets += ash["statSetIds"]
    stats = by_key(tables["grantedeffectstatsets"], "Id", set(stat_sets))
    explosion = "HeraldOfAshOnKillPlayer"
    ash_levels = index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", {explosion})
    ash_damage = {}
    for level, row in ash_levels[explosion].items():
        if "HeraldOfAshPlayer" not in ref_ids(row, "GrantedEffects"):
            raise ValueError("Unexpected owner for Herald of Ash explosion")
        fields = dict(zip(ref_ids(row, "AdditionalStats"), row["AdditionalStatsValues"], strict=True))
        ash_damage[level] = fields["herald_of_ash_%_overkill_damage_as_fire_attack_damage"]
    cyclone_stats = index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel",
                                 set(cyclone["statSetIds"]))
    cyclone_evidence = {}
    for key in cyclone["statSetIds"]:
        row = stats[key]
        constant_stats = zip(ref_ids(row, "ConstantStats"), row["ConstantStatsValues"], strict=True)
        cyclone_evidence[key] = {
            "label": row["Label"],
            "implicitStats": ref_ids(row, "ImplicitStats"),
            "constantStats": [{"id": stat, "value": value} for stat, value in constant_stats],
            "rawBaseMultiplier": {level: cyclone_stats[key][level]["BaseMultiplier"] for level in (1, 20)},
        }
    archmage = index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", {"ArchmagePlayer"})
    values = {level: dict(zip(ref_ids(row, "AdditionalStats"), row["AdditionalStatsValues"], strict=True))[ARCHMAGE]
              for level, row in sorted(archmage["ArchmagePlayer"].items())}
    return {
        "cyclone": {
            "activeSkillRows": cyclone_rows,
            "costTypes": {cost: costs[cost] for cost in sorted(cost_types)},
            "statSets": cyclone_evidence,
            "description": active["cyclone"]["Description"],
            "unverified": ["stance behavior", "channel tick timing and rounding", "Skyrim input and weapon mapping"],
        },
        "archmage": {
            "additionalManaPerMyriadByLevel": values,
            "description": active["archmage"]["Description"],
            "unverified": ["support multiplier order", "game rounding", "combined Spark cost"],
        },
        "heraldOfAsh": {
            "activationImplicitStats": ref_ids(stats["HeraldOfAshPlayer"], "ImplicitStats"),
            "explosionImplicitStats": ref_ids(stats[explosion], "ImplicitStats"),
            "overkillAsFireAttackPercentByLevel": ash_damage,
            "unverified": ["attack delivery and secondary hit effects", "support application", "ignite scaling"],
        },
        "ballLightningIgnitedGround": {
            "statSet": stats["BallLightningIgnitedGround"]["Id"],
            "implicitStats": ref_ids(stats["BallLightningIgnitedGround"], "ImplicitStats"),
            "unverified": ["hit and on-hit behavior"],
        },
    }


def compare_pob_026(catalog, pob):
    files = InputFiles(pob)
    manifest_data = (files.pob.parent / "manifest.xml").read_bytes()
    manifest = ET.fromstring(manifest_data)
    version = manifest.find("Version")
    if version is None or version.get("number") != "0.26.0":
        raise ValueError("Expected a PoB 0.26.0 source checkout")
    manifest_sha1 = {r.attrib["name"]: r.attrib["sha1"] for r in manifest.findall("File")
                     if r.attrib.get("part") == "program" and "sha1" in r.attrib}
    item_ids = {r["clientIdentity"]["gameId"] for r in catalog.values()}
    entries = defaultdict(list)
    for row in gem_entries(returned(files, gems.GEMS_FILE)):
        fields = dict(table_fields(row["value"]))
        if fields.get("gameId") in item_ids:
            entries[fields["gameId"]].append((row["key"], fields))
    effect_ids = {effect for row in catalog.values() for effect in row["effects"]}
    effects = by_key(skills(files)["entries"], "key", effect_ids)
    for path, sha256 in files.sha256.items():
        data = (files.pob / path).read_bytes()
        if hashlib.sha1(data).hexdigest() != manifest_sha1.get(path) or hashlib.sha256(data).hexdigest() != sha256:
            raise ValueError(f"PoB 0.26.0 manifest mismatch: {path}")
    comparison = {}
    for key, row in catalog.items():
        identity = row["clientIdentity"]
        matches = entries[identity["gameId"]]
        comparison[key] = {
            "identityCandidates": [{"sourceKey": source, **{k: fields.get(k) for k in identity}}
                                   for source, fields in matches],
            "identityMatches": len(matches) == 1 and all(matches[0][1].get(k) == v for k, v in identity.items()),
            "effectCosts": {},
        }
        for effect_id, client in row["effects"].items():
            if effect_id not in effects:
                comparison[key]["effectCosts"][effect_id] = None
                continue
            levels = dict(table_fields(dict(table_fields(effects[effect_id]["value"]))["levels"]))
            deltas = {}
            for level, value in levels.items():
                if level not in client["costLevels"]:
                    continue
                fields = dict(table_fields(value))
                actual = client["costLevels"][level]
                pob_cost = dict(table_fields(fields["cost"])) if "cost" in fields else {}
                pob_multiplier = 100 + fields.get("manaMultiplier", 0)
                if (pob_cost, pob_multiplier) != (actual["cost"], actual["costMultiplierPercent"]):
                    deltas[level] = {"pobCost": pob_cost, "clientCost": actual["cost"],
                                     "pobMultiplierPercent": pob_multiplier,
                                     "clientMultiplierPercent": actual["costMultiplierPercent"]}
            comparison[key]["effectCosts"][effect_id] = {
                "changes": deltas,
                "pobOnlyLevels": sorted(levels.keys() - client["costLevels"].keys()),
                "clientOnlyLevels": sorted(client["costLevels"].keys() - levels.keys()),
            }
    archmage = dict(table_fields(effects["ArchmagePlayer"]["value"]))
    archmage_set = dict(table_fields(dict(table_fields(archmage["statSets"]))[1]))
    mana = dict(table_fields(archmage_set["statMap"]))[ARCHMAGE]
    ball = dict(table_fields(effects["BallLightningPlayer"]["value"]))
    ground_set = dict(table_fields(dict(table_fields(ball["statSets"]))[3]))
    if ground_set["label"] != "Ignited Ground":
        raise ValueError("Review the PoB Ball Lightning ground stat set")
    return {"label": "PoB 0.26.0 local source comparison", "gems": comparison,
            "sourceSha256": {"../manifest.xml": hashlib.sha256(manifest_data).hexdigest(), **files.sha256},
            "archmageCostMapping": table_array(mana)[0]["args"][0],
            "ballLightningGroundFakeHit": dict(table_fields(ground_set["baseFlags"])).get("fakeHit", False)}


def required_stat_evidence(catalog, pack, tables, rules):
    """Locate old required keys inside the referenced client effect, never by translated label."""
    selected = {key for gem in catalog.values() for effect in gem["effects"].values()
                for key in effect["statSetIds"]}
    sets = by_key(tables["grantedeffectstatsets"], "Id", selected)
    levels = index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", selected)
    keys, details = {}, {}
    for name in sorted(selected):
        row = sets[name]
        found = defaultdict(set)
        for key in ref_ids(row, "ImplicitStats"):
            found[key].add("implicit")
        constants = list(zip(ref_ids(row, "ConstantStats"), row["ConstantStatsValues"], strict=True))
        if len(dict(constants)) != len(constants):
            raise ValueError(f"Duplicate constant stat in {name}")
        for key, _ in constants:
            found[key].add("constant")
        for entry in levels[name].values():
            for field, values in (("FloatStats", "BaseResolvedValues"), ("AdditionalStats", "AdditionalStatsValues")):
                for key, _ in zip(ref_ids(entry, field), entry[values], strict=True):
                    found[key].add(field)
        keys[name] = found
        details[name] = {"constants": dict(constants),
                         "keys": {k: sorted(fields) for k, fields in sorted(found.items())}}

    records = []
    for rule in rules["effects"]:
        if rule["status"] != "required":
            continue
        item, prior, index, key = (rule[k] for k in ("contentId", "grantedEffectId", "statSet", "key"))
        gem = catalog[item]
        old, = [e for e in pack[item]["effects"] if e["grantedEffectId"] == prior]
        source, = [s for s in old["statSets"] if s["index"] == index]
        categories = [field for field in ("stats", "baseFlags") if key in source.get(field, ())]
        if any(k == key for k, _ in source.get("constantStats", ())):
            categories.append("constantStats")
        if not categories:
            raise ValueError(f"Required key missing from 0.5 source: {item}/{prior}/{index}/{key}")
        effect_id = (gem["clientIdentity"]["grantedEffectId"]
                     if prior == gem["playableIdentity"]["grantedEffectId"] else prior)
        effect = gem["effects"].get(effect_id)
        matches = {name: sorted(keys[name][key]) for name in effect["statSetIds"] if key in keys[name]} if effect else {}
        status = ("effectAbsent" if not effect else "directKey" if matches else
                  "derivedFlag" if "baseFlags" in categories else "noDirectKey")
        records.append({"contentId": item, "priorEffect": prior, "priorStatSet": index, "key": key,
                        "priorFields": categories, "clientEffect": effect_id, "clientStatSets": matches,
                        "status": status})
    return {"scope": "Key presence in any level of the same effect, not value or execution equivalence",
            "summary": dict(sorted(Counter(r["status"] for r in records).items())),
            "records": records, "clientStatSets": {name: details[name] for name in sorted(details)}}


def build_client_review(game=DEFAULT_GAME, extra=DEFAULT_EXTRA, pob=None):
    pack_bytes = gems.PACK_PATH.read_bytes()
    bundle_bytes = gems.BUNDLE_PATH.read_bytes()
    pack = json.loads(pack_bytes)["gems"]
    bundle = json.loads(bundle_bytes)
    if len(bundle) != len(pack) or {row["contentId"] for row in bundle} != pack.keys():
        raise ValueError("Gem bundle IDs differ from playable pack")
    tables, hashes = read_indexed_tables(game, extra)
    catalog, active = client_catalog(pack, tables)
    rules_bytes = gems.EFFECTS_PATH.read_bytes()
    return {
        "schema": "skyrimpoe.clientGemReview",
        "clientTag": CLIENT_TAG,
        "playable": False,
        "summary": {
            "gems": len(catalog),
            "changedIdentity": [key for key, r in catalog.items() if r["clientIdentity"] != r["playableIdentity"]],
            "changedGemTags": [key for key, r in catalog.items() if any(r["gemTagChangesFromPlayable"].values())],
            "changedCostRows": [key for key, r in catalog.items()
                                if any(e["costChangesFromPlayable"] for e in r["effects"].values())],
            "zeroOnlyCostShapeChanges": [key for key, r in catalog.items()
                                         if any(e["zeroOnlyCostShapeChangesFromPlayable"]
                                                for e in r["effects"].values())],
            "costLevelCoverageChanges": {
                field: [key for key, row in catalog.items()
                        if any(e["costLevelCoverageFromPlayable"] and e["costLevelCoverageFromPlayable"][field]
                               for e in row["effects"].values())]
                for field in ("clientOnlyLevels", "packOnlyLevels")
            },
        },
        "gems": catalog, "cases": client_cases(catalog, tables, active),
        "requiredStatEvidence": required_stat_evidence(catalog, pack, tables, json.loads(rules_bytes)),
        "sourceSha256": hashes,
        "playableReferenceSha256": {
            path.relative_to(gems.ROOT).as_posix(): hashlib.sha256(contents).hexdigest()
            for path, contents in ((gems.PACK_PATH, pack_bytes), (gems.BUNDLE_PATH, bundle_bytes), (gems.EFFECTS_PATH, rules_bytes))
        },
        "promotionRequires": ["runtime support eligibility with client skill types",
                              "effect ownership for distinct item IDs sharing one client effect",
                              "client cost and reservation behavior against gameplay"],
        "pobComparison": compare_pob_026(catalog, pob) if pob else None,
    }


def build_review(old_pob=gems.DEFAULT_POB, new_pob=DEFAULT_POB, game=DEFAULT_GAME):
    rows = read(gems.BUNDLE_PATH)
    pack = read(gems.PACK_PATH)["gems"]
    if len(rows) != len(pack) or {r["contentId"] for r in rows} != pack.keys():
        raise ValueError("Gem bundle IDs differ from playable pack")
    before, previous, old_hashes, _, _ = compile_snapshot(rows, gems.DEFAULT_RAW, old_pob, "0.23.1", "0.5")
    after, current, new_hashes, sources, effects = compile_snapshot(rows, PREVIEW, new_pob, POB_VERSION, "1.0-preview")
    baseline = read(gems.BASELINE_PATH)["entries"]
    records = {}
    for key in sorted(pack):
        if key not in before:
            if key != "gem.Cyclone" or pack[key].get("borrowedFrom") != "poe1-3.30":
                raise ValueError(f"Unreviewed borrowed gem: {key}")
            records[key] = {"change": "borrowed", **cyclone_status(game, sources, effects)}
            continue
        if runtime_fields(before[key]) != pack[key] or previous[key] != baseline[key.split(".")[0]][key]:
            raise ValueError(f"Playable pack or fingerprint differs from 0.5: {key}")
        paths = list(changed_paths(before[key], after[key]))
        changed = previous[key] != current[key]
        records[key] = {"change": classify(paths, changed), "fields": paths, "fingerprintChanged": changed,
                        "missingReferences": [r["ref"] for r in after[key]["missingInSource"]]}
    costs = []
    for answer in read(gems.ROOT / "data/poe2/answers/p4b.json")["archmage"]:
        case = answer["input"]
        if case.get("activeId") != "gem.Spark" or "supportIds" not in case or not case.get("archmageActive"):
            continue
        old, new = (archmage_cost(catalog, case) for catalog in (before, after))
        if (old["cost"], old["rawCost"]) != (answer["expected"]["finalManaCost"], answer["expected"]["finalBaseCostRaw"]):
            raise ValueError(f"Archmage baseline mismatch: {answer['id']}")
        costs.append({"id": answer["id"], "before": old, "after": new})
    ball = after["gem.BallLightning"]["effects"][0]
    ground, = [s for s in ball["statSets"] if s["label"] == "Ignited Ground"]
    rule, = [r for r in read(gems.EFFECTS_PATH)["statSets"] if r["contentId"] == "gem.BallLightning"
             and r["grantedEffectId"] == ball["grantedEffectId"] and r["statSet"] == ground["index"]]
    return {"schema": "skyrimpoe.gemReview", "pobVersion": POB_VERSION, "playable": False,
            "summary": dict(sorted(Counter(r["change"] for r in records.values()).items())),
            "review": records, "archmageSpark": costs,
            "ballLightningGround": {"index": ground["index"], "fakeHit": ground["baseFlags"].get("fakeHit", False),
                                    "status": rule["status"], "stage": rule.get("stage")},
            "sourceSha256": {"before": dict(sorted(old_hashes.items())), "after": dict(sorted(new_hashes.items()))}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--old-pob", type=Path, default=gems.DEFAULT_POB)
    parser.add_argument("--pob", type=Path, default=DEFAULT_POB)
    parser.add_argument("--game", type=Path, default=DEFAULT_GAME)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--client10", action="store_true", help="Print the 1.0 client report to stdout")
    parser.add_argument("--extra", type=Path, default=DEFAULT_EXTRA, help="Pinned 1.0 extra tables")
    parser.add_argument("--compare-pob026", type=Path, nargs="?", const=POB_026,
                        help="Add a comparison with a local PoB 0.26.0 src directory")
    args = parser.parse_args()
    if (args.check and args.client10) or (args.compare_pob026 and not args.client10):
        parser.error("--client10 emits to stdout; --check verifies the legacy report and --compare-pob026 needs --client10")
    try:
        if args.client10:
            sys.stdout.buffer.write(json_bytes(build_client_review(args.game, args.extra, args.compare_pob026)))
            return
        report = build_review(args.old_pob, args.pob, args.game)
        contents = json_bytes(report, indent=2)
        if not OUTPUT.resolve().is_relative_to(RAW_ROOT.resolve()):
            raise ValueError("Gem review must remain in the local raw directory")
        if args.check:
            if contents != OUTPUT.read_bytes():
                raise ValueError("Gem review differs from saved comparison")
        else:
            write_atomic(OUTPUT, contents)
        print("Verified" if args.check else "Wrote", OUTPUT.relative_to(gems.ROOT), report["summary"])
    except (OSError, ValueError, KeyError, ET.ParseError) as exc:
        raise SystemExit(f"Gem review failed: {exc}") from exc


if __name__ == "__main__":
    main()
