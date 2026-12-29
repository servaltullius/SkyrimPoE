#!/usr/bin/env python3
"""Compile and check the 1.0 passive tree without changing the playable pack."""

from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

if __package__ in ("", None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))

import compile_tree_poe2 as compiler
from choice_answers import verify_answers
from client_version import CLIENT_GAME, CLIENT_TAG, CLIENT_VERSION
from diffinputs import read_game_manifest, route_input
from extract import RAW_ROOT, extract, json_bytes, write_atomic
from stat_text import game_display_text
from extract_tree_game10 import DEFAULT_EXTRA
from tree_game10 import FIXED_CHAOS, GameTables, ids
from tree_text10 import choice_text, descriptions, gameplay_text, keystone_text, parent_text
from tree_update10 import update_tree
from stat_render import StatDescriptions


POB_VERSION = "0.25.0"
TREE_VERSION = "1_0"
DEFAULT_POB = Path("G:/poe/PathOfBuilding-PoE2-0.25.0")
DEFAULT_GAME = CLIENT_GAME
OUTPUT = RAW_ROOT / f"tree-1.0-preview-pob-{POB_VERSION}"


def load_inputs(pob: Path, game: Path):
    raw = extract(pob, TREE_VERSION, "1.0-preview", None, "tree")
    meta = raw["meta"]
    if meta["pobVersion"] != POB_VERSION:
        raise ValueError(f"Expected preview PoB {POB_VERSION}, found {meta['pobVersion']}")
    tree_file = f"TreeData/{TREE_VERSION}/tree.lua"
    if hashlib.sha1((pob / tree_file).read_bytes()).hexdigest() != meta["pobManifestSha1"].get(tree_file):
        raise ValueError(f"{tree_file} does not match the PoB manifest")

    manifest = read_game_manifest(game, set(), required=True)
    if manifest.get("tag") != CLIENT_TAG:
        raise ValueError(f"Expected a {CLIENT_VERSION} client snapshot, found {manifest.get('tag')}")
    if manifest.get("schemaErrors") or manifest["missingFiles"]:
        raise ValueError("Incomplete client snapshot or DAT schema errors")
    korean = compiler.read_korean_tables(game, meta)
    hashes = meta["sourceSha256"]
    for key in ("ggpk/stat_descriptions.csd", "ggpk/en/keywordpopups.datc64.json",
                "ggpk/ko/keywordpopups.datc64.json"):
        if key not in hashes:
            raise ValueError(f"Missing 1.0 tree input: {key}")
    for key, digest in hashes.items():
        if key.startswith("ggpk/") and manifest["files"].get(str(route_input(key)[1])) != digest:
            raise ValueError(f"Tree input not verified by the client snapshot: {key}")
    return compiler.lua_value(raw["tree"]), meta, korean


def prepare_replacements(classes, nodes, korean):
    """Reconstruct shared displays only for a mutually declared replacement in the same class."""
    inherited = {}
    for klass in classes.values():
        character = korean.characters[korean.classes[klass["integerId"]]]
        if (character["Name"] != klass["name"] or
                [character["BaseStrength"], character["BaseDexterity"], character["BaseIntelligence"]] !=
                [klass["base_str"], klass["base_dex"], klass["base_int"]]):
            raise ValueError(f"Character differs from client: {klass['name']}")
        by_id = {asc["id"]: asc for asc in klass["ascendancies"].values()}
        for key, asc in by_id.items():
            row = korean.asc[asc["internalId"]]
            if row["Name"] != asc["name"] or row["Character"]["Id"] != character["Id"]:
                raise ValueError(f"Ascendancy differs from client: {key}")
            if "replace" not in asc:
                continue
            base = by_id.get(asc["replace"])
            if (not base or base.get("replaceBy") != key or
                    (row.get("BaseAscendancy") or {}).get("Id") != base["internalId"]):
                raise ValueError(f"Inconsistent base ascendancy for {key}")
            shared = []
            for node_id, node in nodes.items():
                if node.get("ascendancyName") != base["id"]:
                    continue
                options = node.setdefault("options", {})
                if key in options:
                    if options[key].get("ascendancyName") != key:
                        raise ValueError(f"Unexpected {key} variant at {node_id}")
                    continue
                if node.get("isAttribute") or node.get("isMultipleChoiceVariant"):
                    raise ValueError(f"Cannot infer a shared choice at {node_id}")
                # Use the same inherited display representation as in the 0.5 export.
                node["isSwitchable"] = True
                options[key] = {"ascendancyName": key}
                shared.append(node_id)
            inherited[key] = sorted(shared)
    return inherited


def join_wrapped_lines(key, node, korean):
    # The English export wraps these two modifiers before a capital or a
    # number. Other embedded newlines can separate independent effects.
    for index, text in node["stats"].items():
        if not isinstance(text, str):
            raise ValueError(f"Invalid passive stat at {key}")
        joined = re.sub(r"(?<=% more)\r?\n(?=Empowerment effect\b)|(?<=up to)\r?\n(?=\d+% increased\b)",
                        " ", text)
        if joined != text and korean.stats(key, [joined]) != [joined]:
            node["stats"][index] = joined


def read_choices(node_id, node, korean):
    """The parent is the graph vertex. Each selection replaces its display and effects."""
    if not node.get("options") or node.get("isAttribute") or node.get("isSwitchable"):
        raise ValueError(f"Invalid multiple choice variant at {node_id}")
    result = []
    for option in node["options"].values():
        effect_id = option.get("effectId")
        if type(effect_id) is not int or effect_id <= 0 or "id" in option:
            raise ValueError(f"Invalid effectId at {node_id}")
        row = korean.passive.get(effect_id)
        name = game_display_text(option.get("name", node["name"]))
        if (not row or game_display_text(row["Name"]) != name or
                row["Ascendancy"] != korean.passive[node_id]["Ascendancy"]):
            raise ValueError(f"Passive effect {effect_id} does not match the client at {node_id}")
        stats = compiler.display_stats(option if "stats" in option else node, effect_id, korean)
        entry = {"effectId": effect_id, "name": name, "nameKo": korean.node_name(effect_id, name), **stats}
        for line in stats["stats"]:
            if match := compiler.PASSIVE_POINTS.fullmatch(line):
                entry["grantPts"] = int(match[1])
            if match := compiler.PASSIVE_START.fullmatch(line):
                entry["grantStartClass"] = compiler.content_id("cls", match[1])
        if entry.get("grantPts", 0) != row["SkillPointsGranted"]:
            raise ValueError(f"Passive point grant differs at effect {effect_id}")
        result.append(entry)
    return result


def choice_requirements(nodes, choices, passive):
    """Separate GGPK effect prerequisites from the graph-node prerequisites in PoB."""
    by_id = {row["Id"]: key for key, row in passive.items()}
    owners = {}
    for parent, options in choices.items():
        for option in options:
            effect = option["effectId"]
            if effect in owners or effect in nodes:
                raise ValueError(f"Ambiguous effectId {effect} at node {parent}")
            owners[effect] = parent
    gates = {}
    for key, node in nodes.items():
        required = (passive[key]["UnlockedBy"] or {}).get("Ids", [])
        game_ids = {by_id[ref] for ref in required}
        graph_ids = set(node.get("unlockConstraint", {}).get("nodes", {}).values())
        if game_ids - owners.keys() != graph_ids:
            raise ValueError(f"Client and PoB unlock prerequisites differ at {key}")
        for effect in sorted(game_ids & owners.keys()):
            parent = owners[effect]
            if node.get("ascendancyName") != nodes[parent].get("ascendancyName"):
                raise ValueError(f"Cross-ascendancy choice prerequisite at {key}")
            gates.setdefault(key, []).append({"nodeId": parent, "effectId": effect})
    return gates


def mark_choice_hints(nodes, passive):
    hints = []
    for key, node in nodes.items():
        if "dummy_master_at_arms_warband_required" not in ids(passive[key]["Stats"]):
            continue
        if node["adj"] != [635] or not nodes[635].get("choiceEffects") or node.get("requiresChoice"):
            raise ValueError(f"Invalid warband hint at {key}")
        node.update(choiceHintFor=635, deferred=True)
        hints.append(key)
    if len(hints) != 4:
        raise ValueError("Expected four warband hints")
    return sorted(hints)


def pinned_bonus_text(tables, passive, nodes, client_text):
    """PoB 0.25.0 omits the client's cap. Keep the source line intact and expose the difference."""
    tag = "critical_strike_multiplier_+_per_enemy_pinned_in_past_8_seconds"
    csd = tables.read("stat_descriptions.csd", extra=False).decode("utf-16")
    pattern = rf'(?m)^\s*1 {re.escape(tag)}\s+2\s+1\|# "([^"]+)"'
    template, = re.findall(pattern, csd)
    detail = {}
    for key, node in nodes.items():
        tags = ids(passive[key]["Stats"])
        if tag not in tags:
            continue
        value = passive[key][f"Stat{tags.index(tag) + 1}Value"]
        client = game_display_text(template.replace("{0}", str(value)))
        base = f"{value}% increased Critical Damage Bonus for each Enemy you've Pinned in the past 8 seconds"
        if client != base + ", up to 50%" or node["stats"] not in ([base], [client]):
            raise ValueError(f"Review Pin bonus and cap at {key}")
        node["statsKo"] = [game_display_text(line) for line in client_text.lines({tag: value}, "Korean")]
        if len(node["statsKo"]) != 1 or "50%" not in node["statsKo"][0]:
            raise ValueError(f"Review the Korean Pin bonus at {key}")
        detail[str(key)] = {"stat": tag, "client": client, "translation": "client"}
    return detail


def use_client_korean(nodes, korean):
    """Displays written from the client have their Korean lines in the same description.
    Return the entries with extra PoB lines, such as granted skills, which the choice text fills in."""
    entries = {}
    for key, node in nodes.items():
        entries[key] = node
        entries.update({option["effectId"]: option for option in node.get("choiceEffects", [])})
        for option in node.get("attrOptions", []):
            entries.setdefault(option["id"], option)
    incomplete = {}
    for key, lines in korean.items():
        entry = entries[key]
        if len(lines) == len(entry["stats"]):
            entry["statsKo"] = list(lines)
        else:
            incomplete[key] = entry
    return incomplete


def compile_preview(pob: Path, game: Path, extra: Path = DEFAULT_EXTRA) -> dict:
    tree, meta, korean = load_inputs(pob, game)
    tables = GameTables(game, extra, meta)
    client_text = StatDescriptions(tables.read("stat_descriptions.csd", extra=False).decode("utf-16"),
                                   tables.csd("passive_skill_stat_descriptions"))
    update = update_tree(tree, korean.passive, tables, client_text)
    hubs = update["report"]["choiceHubs"]
    nodes = {key: node for key, node in tree["nodes"].items() if key != "root" and not node.get("isOnlyImage")}
    choices = {}
    omitted_stats = 0
    for key, node in nodes.items():
        row = korean.passive.get(key)
        if (node["skill"] != key or not row or
                game_display_text(row["Name"]) != game_display_text(node["name"])):
            raise ValueError(f"Passive {key} does not match the client")
        if "stats" not in node:
            # PassiveTree.lua defaults the node table, not its individual options.
            node["stats"] = {}
            omitted_stats += 1
        if not isinstance(node["stats"], dict):
            raise ValueError(f"Invalid stats table at {key}")
        join_wrapped_lines(key, node, korean)
        if row["IsAnointmentOnly"]:
            node["isAnointmentOnly"] = True
        if node.get("isSwitchable") or node.get("isAttribute"):
            for option in node["options"].values():
                display = korean.passive.get(option.get("id", key))
                name = game_display_text(option.get("name", node["name"]))
                if not display or game_display_text(display["Name"]) != name:
                    raise ValueError(f"Client and PoB option names differ at {key}")
        if (key in hubs or bool(row["VariantType"])) != bool(node.get("isMultipleChoiceVariant") or node.get("isAttribute")):
            raise ValueError(f"Client and PoB variant types differ at {key}")
        if node.get("isMultipleChoiceVariant"):
            choices[key] = read_choices(key, node, korean)
        elif "options" in node and not (node.get("isSwitchable") or node.get("isAttribute")):
            raise ValueError(f"Unrecognized option type at {key}")

    gates = choice_requirements(nodes, choices, korean.passive)
    shared = prepare_replacements(tree["classes"], nodes, korean)
    source = compiler.compile_graph(tree, korean, meta, CLIENT_VERSION)
    pack = source["tree"]
    pack["meta"].update(schema="skyrimpoe.treePreview", extractorVersion="preview_tree_poe2/1")
    class_ids = {klass["contentId"] for klass in pack["classes"]}
    ascendancies = {asc["source"]["key"]: asc for klass in pack["classes"] for asc in klass["ascendancies"]}
    for node in pack["nodes"]:
        key = node["id"]
        row = korean.passive[key]
        required = nodes[key].get("unlockConstraint", {}).get("ascendancy")
        visible = (row["VisibleForAscendancy"] or {}).get("Id")
        if visible != (ascendancies[required]["source"]["internalId"] if required else None):
            raise ValueError(f"Client and PoB ascendancy conditions differ at {key}")
        if required:
            node["unlockAscendancy"] = ascendancies[required]["id"]
        if key in choices:
            node["choiceEffects"] = choices[key]
            for option in choices[key]:
                if "grantStartClass" in option and option["grantStartClass"] not in class_ids:
                    raise ValueError(f"Unknown class start at effect {option['effectId']}")
        if key in gates:
            node["requiresChoice"] = gates[key]
        if row["WeaponPointsGranted"]:
            node["weaponPointsGranted"] = row["WeaponPointsGranted"]
        if row["WeaponPointsGranted"] or (node.get("freeAlloc") and node["name"].startswith("Weapon Mastery:")):
            node["requiresWeaponSetReview"] = True
        if row["QuestFlag"]:
            node["questFlag"] = row["QuestFlag"]["Id"]
        if key in choices or key in gates or node.get("requiresWeaponSetReview") or node.get("questFlag"):
            node["deferred"] = True
    packed = {node["id"]: node for node in pack["nodes"]}
    incomplete = use_client_korean(packed, update["korean"])
    verify_answers(tables)
    groups = tables.check_variants(packed, korean.passive, hubs)
    pack["choiceSkillData"] = tables.connect_skills(packed, korean.passive, groups)
    templates = descriptions(tables.csd("passive_skill_stat_descriptions"))
    source["preview"] = {
        "clientUpdate": update["report"],
        "omittedStats": omitted_stats, "inheritedReplacements": shared,
        "choiceHints": mark_choice_hints(packed, korean.passive),
        "chargeWindows": charge_windows(korean.passive),
        "pinnedBonus": pinned_bonus_text(tables, korean.passive, packed, client_text),
        "variantGroups": groups,
        "choiceKorean": choice_text(tables, korean, templates, groups, packed),
        "keystoneKorean": keystone_text(tables, korean, templates, packed, compiler.KIND_KEYSTONE),
        "parentKorean": parent_text(tables, korean, templates, packed),
        "itemReview": tables.item_review(korean),
    }
    for key, entry in incomplete.items():
        if len(entry["statsKo"]) != len(entry["stats"]) or not all(re.search("[가-힣]", line) for line in entry["statsKo"]):
            raise ValueError(f"Missing Korean text of the client display at {key}")
    pack["meta"]["sourceSha256"] = dict(sorted(meta["sourceSha256"].items()))
    return source


def keystone_changes(nodes, reference):
    def key_rows(records):
        return {n["id"]: {"name": n["name"], "stats": n["stats"]}
                for n in records if n["k"] == compiler.KIND_KEYSTONE}

    old, new = key_rows(reference["nodes"]), key_rows(nodes)
    return {
        "added": [{"id": i, **new[i]} for i in sorted(new.keys() - old.keys())],
        "removed": [{"id": i, **old[i]} for i in sorted(old.keys() - new.keys())],
        "changed": [{"id": i, "old": old[i], "new": new[i]}
                    for i in sorted(old.keys() & new.keys()) if old[i] != new[i]],
    }


def check_keystone_mappings(node_id, lines):
    """Require both sides of the new 1.0 effects, including each drawback."""
    expected = {
        16498: ("indomitableWill",),
        46742: ("elementalEquilibrium",) * 3,
        55048: ("painAttunementOnHit", "painAttunementCritPenalty"),
        59451: ("witheredAffectsChaosHits", "cannotDealDamageOverTime"),
    }
    if node_id in expected and (len(lines) != len(expected[node_id]) or any(
            line["status"] != "full" or line["stats"] != {name: 1.0}
            for line, name in zip(lines, expected[node_id], strict=True))):
        raise ValueError(f"Missing 1.0 keystone effect or drawback at {node_id}")


def check_choice_mappings(parent_id, option, lines):
    """Count graph grants separately from numeric effects recognized by the parser."""
    effect_id = option["effectId"]
    if option.get("deferred") and any(line["status"] != "unsupported" or line["stats"] for line in lines):
        raise ValueError(f"Deferred choice produced mapped stats at {parent_id}/{effect_id}")
    if parent_id == 52395:
        colour = {664: "purple", 26283: "blue", 56331: "red"}.get(effect_id)
        if (not colour or option.get("deferred") is not False or
                option["statValues"] != {f"can_only_spawn_{colour}_flame_of_chayula_remnants": 1,
                                         "remnant_effect_+%": 50, "remnant_pickup_range_+%": 50}
                or [line["stats"] for line in lines] != [
                    {"remnantEffectIncPct": 50.0}, {"remnantRangeIncPct": 50.0}, {colour + "FlamesOnly": 1.0}]
                or any(line["status"] != "full" for line in lines)):
            raise ValueError(f"Incorrect Lucid Dreaming at {effect_id}")
        return 0
    if parent_id == 15622:
        plans = {
            53147: "AscendancyLeylinesPlayer",
            51605: "AscendancyMetaRemnantsOfKalguurPlayer",
            9043: "AscendancyConductiveRunesPlayer",
            53928: "AscendancyFragmentsOfThePastPlayer",
        }
        if (effect_id not in plans or option["grantSkill"]["id"] != plans[effect_id]
                or option.get("deferred") is not (effect_id in (9043, 53928))
                or option["statValues"] != {"ward_+_per_armour_and_evasion_rating_on_body_armour": 1,
                                            "ward_+_per_maximum_energy_shield_on_body_armour": 2,
                                            "infilitrator_stolen_kalguuran_skill_no_reservation": 1,
                                            "infilitrator_stolen_kalguuran_skill_ward_cost_efficiency_+%": 100}
                or any(line["stats"] for line in lines)):
            raise ValueError(f"Incorrect Cadigan's Forge grant at {effect_id}")
        return 0
    if (parent_id, effect_id) == (30726, 19496):
        if (option.get("deferred") is not False or option["grantSkill"]["id"] != "WeaponmasterTriggeredBladePillarPlayer"
                or option["statValues"] != {"weaponmaster_trigger_buried_blade_once_every_X_meters_squared_of_slam_area": 250,
                                            "weaponmaster_skills_can_only_trigger_up_to_X_buried_blades": 5}):
            raise ValueError("Incorrect Blade Pillar trigger")
        return 0
    if parent_id == 42416:
        field, suffix = {59542: ("farShot", "increases"), 41875: ("pointBlank", "decreases")}.get(effect_id, (None, None))
        key = f"deadeye_projectile_damage_+%_final_max_as_distance_travelled_{suffix}"
        if (not field or option.get("deferred") is not False or option["statValues"] != {key: 20}
                or len(lines) != 1 or lines[0]["status"] != "full" or lines[0]["stats"] != {field: 1.0}):
            raise ValueError(f"Incorrect projectile travel choice at {effect_id}")
        return 0
    if parent_id == 52121:
        single = "when_there_is_exactly_one_rare_or_unique_enemy_in_your_presence"
        conditions = {48839: (single, "while_surrounded"), 996: ("while_surrounded", single)}
        first, second = conditions.get(effect_id, ("", ""))
        suffixes = {single: "while a single rare or unique enemy is in your presence",
                    "while_surrounded": "while surrounded"}
        if (not first or option.get("deferred") is not False or not option.get("gloryRequirementNote")
                or option["statValues"] != {f"knight_damage_+%_final_{first}": 15,
                                            f"knight_damage_taken_+%_final_{second}": -15,
                                            "skill_glory_gain_per_2_seconds": 3}
                or [line["stats"] for line in lines] != [{"periodicGlory": 3.0},
                                                          {suffixes[first] + ".crusadeDamage": 1.0},
                                                          {suffixes[second] + ".crusadeProtection": 1.0}]
                or any(line["status"] != "full" for line in lines)):
            raise ValueError(f"Incorrect crusade pairing for {effect_id}: {lines}")
        return 0
    if parent_id == 57008:
        values, fields = {
            60964: ({"lose_permilliage_of_life_per_rage_over_4_seconds_instead": 5,
                     "master_at_arms_restraint_rage_effect_+%_final": -30}, ("delayHitLifeLoss", "lessRageEffect")),
            14514: ({"life_leech_can_overcap_life": 1,
                     "weaponmaster_life_leech_+%_final_while_at_or_above_maximum_life": -80},
                    ("overflowLifeLeech", "lessLeechAtFullLife")),
            # Both display strings use Deflected Recently despite the older internal keys.
            25284: ({"always_deflect_if_you_havent_been_hit_recently": 1,
                     "gain_a_frenzy_charge_when_you_deflect_if_you_havent_gained_a_frenzy_charge_recently": 1},
                    ("deflectAfterGap", "frenzyAfterDeflectGap")),
        }.get(effect_id, (None, ()))
        if (not fields or option.get("deferred") is not False or option["statValues"] != values
                or [line["stats"] for line in lines] != [{field: 1.0} for field in fields]
                or any(line["status"] != "full" for line in lines)):
            raise ValueError(f"Incorrect defensive style pairing for {effect_id}")
        return 0
    if parent_id == 3781:
        if effect_id == 42427:
            if (option.get("deferred") is not False or len(lines) != 1 or lines[0]["status"] != "full"
                    or lines[0]["stats"] != {"unravelling": 1.0}
                    or option["statValues"] != {"unravelling_cycling_buff_every_x_ms": 2000}):
                raise ValueError("Incorrect cycling chaos choice at 42427")
            return 0
        if effect_id not in FIXED_CHAOS:
            raise ValueError(f"Unknown chaos choice at {effect_id}")
        stat, field = FIXED_CHAOS[effect_id]
        if (option.get("deferred") is not False or option["statValues"] != {stat: 1}
                or len(lines) != 1 or lines[0]["status"] != "full" or lines[0]["stats"] != {field: 1.0}):
            raise ValueError(f"Incorrect chaos choice mapping for {effect_id}")
        return 0
    if parent_id == 60287:
        attr = {32952: "strength", 63259: "dexterity", 37397: "intelligence"}[effect_id]
        if (option["statValues"] != {f"{attr}_skill_gem_level_+": 2} or len(lines) != 1
                or lines[0]["status"] != "full" or lines[0]["stats"] != {f"requiredAttributeSkillLevels.{attr}": 2}):
            raise ValueError(f"Incorrect gem level mapping for {effect_id}")
    if parent_id != 16433:
        return 0
    if (len(lines) != 2 or any(line["stats"] for line in lines) or not option.get("grantStartClass")
            or option.get("grantPts") != 4):
        raise ValueError(f"Invalid Path Seeker grant at {effect_id}")
    return len(lines)


def charge_windows(passive):
    """Read the window, charge type and amount from DAT keys, not the display lines."""
    fields = {
        "armour_+%": ["incArmourPct"],
        "critical_hit_damage_bonus_+%": ["globalCritBonusIncPct"],
        "damage_+%": ["incGlobalDamagePct"],
        "fire_damage_+%": ["incFireDamagePct"],
        "skill_speed_+%": ["incAttackSpeedPct", "incCastSpeedPct"],
        "non_skill_base_all_damage_%_to_gain_as_fire": [
            f"gainPct.{kind}.fire" for kind in ("physical", "fire", "cold", "lightning", "chaos")],
    }
    windows = {}
    for key, row in sorted(passive.items()):
        for index, tag in enumerate(ids(row["Stats"]), 1):
            if not tag.endswith("_charge_in_past_8_seconds"):
                continue
            stat, charge = tag.removesuffix("_charge_in_past_8_seconds").split("_if_consumed_")
            article = {"endurance": "an", "power": "a", "frenzy": "a"}[charge]
            condition = f"if you've consumed {article} {charge} charge in the past 8 seconds"
            amount = row[f"Stat{index}Value"]
            windows.setdefault(str(key), []).append({f"{condition}.{field}": amount for field in fields[stat]})
    if len(windows) != 21 or sum(map(len, windows.values())) != 22:
        raise ValueError("Incomplete charge conditions")
    return windows


def check_charge_windows(expected, records):
    # Preserve the grouping of compound modifiers even if the lines are reordered.
    def signature(lines):
        return Counter(tuple(sorted(stats.items())) for stats in lines)

    for key in sorted(expected.keys() | records.keys()):
        actual = []
        for line in records.get(key, {}).get("node", []):
            if ("charge in the past 8 seconds" in line["line"].lower() or
                    any("charge in the past 8 seconds." in field for field in line["stats"])):
                if line["status"] != "full":
                    raise ValueError(f"Unsupported charge condition at {key}")
                actual.append(line["stats"])
        if (actual or key in expected) and signature(actual) != signature(expected.get(key, [])):
            raise ValueError(f"Charge condition differs from client at {key}")


def preview_report(source, parsed, reference):
    """Check every C++ display. Parser matches alone do not imply gameplay support."""
    tree = source["tree"]
    nodes = tree["nodes"]
    if parsed["contentGeneration"] != 1 or set(parsed["nodes"]) != {str(v["id"]) for v in nodes}:
        raise ValueError("Parser generation or node IDs differ from the preview")
    check_charge_windows(source["preview"].get("chargeWindows", {}), parsed["nodes"])
    counts, effect_counts = Counter(), Counter()
    graph_grants = 0
    keystone_status = {}
    translation = {}
    choices, gates, weapon_sets, quest_flags = [], [], [], []

    def count_display(kind, entry):
        totals = translation.setdefault(kind, Counter())
        totals["names"] += 1
        totals["namesKo"] += int(entry["nameKo"] != entry["name"])
        for original, localized in zip(entry["stats"], entry["statsKo"], strict=True):
            totals["lines"] += 1
            totals["linesKo"] += int(original != localized)

    for node in nodes:
        node_id = node["id"]
        record = parsed["nodes"][str(node_id)]
        if set(record.get("variants", {})) != set(node.get("variants", {})) or (
                set(record.get("attributeOptions", {})) != {str(o["id"]) for o in node.get("attrOptions", [])}):
            raise ValueError(f"Parser choices differ at {node_id}")
        if set(record.get("choiceEffects", {})) != {str(o["effectId"]) for o in node.get("choiceEffects", [])}:
            raise ValueError(f"Parser choice effects differ at {node_id}")
        for kind, key, entry in compiler.node_displays(node):
            field = {"attributeOption": "attributeOptions", "variant": "variants"}.get(kind, kind)
            lines = compiler.validate_parse_display(record, field, key, entry)
            if node.get("deferred") and any(line["status"] != "unsupported" for line in lines):
                raise ValueError(f"Deferred node produced mapped stats at {node_id}")
            if kind == "node" and node["k"] == compiler.KIND_KEYSTONE:
                check_keystone_mappings(node_id, lines)
                keystone_status[node_id] = dict(Counter(line["status"] for line in lines))
            counts.update(line["status"] for line in lines)
            count_display(kind, entry)
        if "choiceEffects" in node:
            choices.append({"nodeId": node_id, "nameKo": node["nameKo"], "options": node["choiceEffects"]})
            for option in node["choiceEffects"]:
                lines = compiler.validate_parse_display(record, "choiceEffects", str(option["effectId"]), option)
                graph_grants += check_choice_mappings(node_id, option, lines)
                effect_counts.update(line["status"] for line in lines)
                count_display("choiceEffect", option)
        if "requiresChoice" in node:
            gates.append({"nodeId": node_id, "nameKo": node["nameKo"], "requiresChoice": node["requiresChoice"]})
        if node.get("requiresWeaponSetReview"):
            weapon_sets.append({"nodeId": node_id, "weaponPointsGranted": node.get("weaponPointsGranted", 0)})
        if node.get("questFlag"):
            quest_flags.append({"nodeId": node_id, "questFlag": node["questFlag"]})

    old_classes = {cls["contentId"]: cls["id"] for cls in reference["classes"]}
    return {
        "meta": tree["meta"], "graph": source["graph"], **source["preview"],
        "classes": [{"contentId": cls["contentId"], "nameKo": cls["nameKo"], "id": cls["id"],
                     "previousId": old_classes.get(cls["contentId"]), "startNodeId": cls["startNodeId"]}
                    for cls in tree["classes"]],
        "korean": translation, "keywordPopupTranslations": source["keywordPopupTranslations"],
        "parser": {"nodeCount": len(nodes), "displayLineStatus": counts,
                   "choiceLineStatus": effect_counts, "choiceGraphGrantLines": graph_grants,
                   "keystoneLineStatus": keystone_status,
                   "scope": "Choice effects are counted separately. Graph grants are included in choiceLineStatus "
                            "but handled outside the stat parser. No runtime support implied."},
        "review": {"choiceEffects": choices, "choicePrerequisites": gates, "weaponSetNodes": weapon_sets,
                   "questFlags": quest_flags, "keystones": keystone_changes(nodes, reference)},
    }


def attach_display_support(tree, parsed, mixed):
    """Use the C++ report for tooltips without changing the graph or the runtime's deferred flag."""
    nodes = {node["id"]: node for node in tree["nodes"]}
    reports = {row["id"]: row for row in mixed["nodes"]}
    if (mixed["contentGeneration"] != 1 or len(reports) != len(mixed["nodes"]) or reports.keys() - nodes.keys()
            or parsed["contentGeneration"] != 1 or set(parsed["nodes"]) != {str(i) for i in nodes}):
        raise ValueError("Preview display support does not match the tree")
    unlock_sources = {i for node in nodes.values() for i in node.get("unlock", [])}
    for key, node in nodes.items():
        row = reports.get(key, {})
        lone_drawbacks = set(row.get("drawbacksWithoutBenefit", []))
        causes = {*row.get("unsupportedDrawbacks", []), *row.get("unsupportedManaRegenReplacement", []), *lone_drawbacks}
        matched = set()
        for kind, index, entry in compiler.node_displays(node):
            entry.pop("statSupport", None)
            entry.pop("displayDeferred", None)
            field = {"attributeOption": "attributeOptions", "variant": "variants"}.get(kind, kind)
            lines = compiler.validate_parse_display(parsed["nodes"][str(key)], field, index, entry)
            blockers = causes.intersection(entry["stats"])
            matched.update(blockers)
            # The parent describes the choice. Effects and direct grants are checked by their own
            # loaders, including execution paths outside PassiveStatParser (grants, sockets, starts).
            if (node.get("choiceEffects") or node.get("choiceHintFor") or node.get("grantSkill")
                    or (kind == "node" and node["k"] == compiler.KIND_ATTRIBUTE)):
                continue
            withheld = row.get("treatment") == "deferred" and bool(blockers)
            support = []
            for line in lines:
                status = line["status"]
                if withheld or node.get("deferred"):
                    status = "unsupported"
                elif status == "unsupported" and compiler.implemented_structure(node, line["line"], unlock_sources):
                    status = "full"
                elif status == "full" and line["stats"].keys() == {"allSkillQuality"}:
                    status = "partial"
                annotation = {"status": status}
                if status == "partial":
                    annotation["reason"] = "회오리바람은 이동 감속이 없어 품질로 달라지지 않습니다. 다른 스킬 젬에는 적용됩니다."
                elif status != "full":
                    if key == 33369:
                        annotation["reason"] = "물약·치유와 흡수의 회복 제한을 함께 검토할 때까지 이 노드를 적용하지 않습니다."
                    elif withheld and line["line"] in lone_drawbacks:
                        annotation["reason"] = "장점을 아직 지원하지 않아 대가도 적용하지 않습니다."
                    elif withheld and blockers - lone_drawbacks:
                        annotation["reason"] = "필요한 소모나 제한이 미지원이라 효과 전체를 보류합니다."
                    elif node.get("requiresChoice"):
                        annotation["reason"] = "군벌의 투척·회수 효과를 아직 지원하지 않습니다."
                    elif node.get("requiresWeaponSetReview"):
                        annotation["reason"] = "무기 세트 전용 포인트와 숙련은 아직 지원하지 않습니다."
                    elif node.get("questFlag"):
                        annotation["reason"] = "해금에 필요한 퀘스트 조건을 아직 판정하지 않습니다."
                    elif node["k"] == compiler.KIND_KEYSTONE:
                        annotation["reason"] = "키스톤의 모든 조건과 대가를 함께 지원해야 합니다."
                    # 0.5-specific reasons can be inaccurate for 1.0. Leave a bare "미적용"
                    # label where the parser reports the outcome but no cause is known.
                support.append(annotation)
            gameplay_text(entry, support)
            if any(item["status"] != "full" for item in support):
                entry["statSupport"] = support
                if all(item["status"] == "unsupported" for item in support) and not node.get("jewelSocket"):
                    entry["displayDeferred"] = True
        if causes != matched:
            raise ValueError(f"Stale mixed-node support at {key}")


def ordinary_support(tree):
    """Apply the same traversal and display rules to the pinned pack and the preview."""
    nodes = {node["id"]: node for node in tree["nodes"]}
    ordinary = compiler.reachable_main(nodes, tree["classes"])
    levels_by_id, selected_nodes, stones = {}, Counter(), Counter()
    for node_id in ordinary:
        node = nodes[node_id]
        statuses, deferred, selected, selected_deferred = [], [], [], []
        for kind, _, entry in compiler.node_displays(node):
            if kind == "node" and node["k"] == compiler.KIND_ATTRIBUTE:
                continue
            stats = entry["stats"]
            labels = entry.get("statSupport")
            levels = ["full"] * len(stats) if labels is None else [row["status"] for row in labels]
            if (kind == "variant" and stats == node["stats"]
                    and entry.get("statSupport") == node.get("statSupport")):
                continue
            withheld = bool(entry.get("displayDeferred") or entry.get("deferred"))
            deferred.append(withheld)
            for line, status in zip(stats, levels, strict=True):
                statuses.append(status)
                if compiler.stat_categories(line):
                    selected.append(status)
                    selected_deferred.append(withheld)
        level = compiler.node_level(statuses, deferred)
        levels_by_id[node_id] = level
        if selected:
            selected_nodes[compiler.node_level(selected, selected_deferred)] += 1
        if node["k"] == compiler.KIND_KEYSTONE:
            stones[level] += 1

    return levels_by_id, selected_nodes, stones


def support_delta(reference, tree, previous, current):
    old, new = ({n["id"]: n for n in t["nodes"]} for t in (reference, tree))
    shared = previous.keys() & current.keys()
    changed = []
    for key in sorted(shared):
        if previous[key] != "full" or current[key] == "full":
            continue
        node = new[key]
        variants = [cls for cls, variant in sorted(node.get("variants", {}).items())
                    if variant.get("displayDeferred") or variant.get("deferred") or
                    any(s["status"] != "full" for s in variant.get("statSupport", []))]
        changed.append({"id": key, "status": current[key], "baseTextChanged": old[key]["stats"] != node["stats"],
                        "affectedVariants": variants})
    return {"common": len(shared), "added": len(current) - len(shared), "removed": len(previous) - len(shared),
            "lostFull": changed}


def summarize_support(tree, reference=None):
    """Report the annotated ordinary tree separately from explicit ascendancy choices (decision 213)."""
    levels, selected_nodes, stones = ordinary_support(tree)
    choices, grant_ids, active_ids, direct_ids = Counter(), set(), set(), set()
    sources = 0
    for node in tree["nodes"]:
        if node.get("grantSkill"):
            direct_ids.add(node["grantSkill"]["id"])
        for option in node.get("choiceEffects", []):
            reason = option.get("deferredReason", "").strip()
            if bool(reason) != option["deferred"]:
                raise ValueError(f"Inconsistent choice reason at {node['id']}/{option['effectId']}")
            choices["deferred" if option["deferred"] else "supported"] += 1
            if grant := option.get("grantSkill"):
                sources += 1
                grant_ids.add(grant["id"])
                if not option["deferred"]:
                    active_ids.add(grant["id"])

    def counts(values):
        return {key: values[key] for key in compiler.NODE_LEVELS}

    return {
        "scope": "Ordinary reachable nodes after drawback checks. Decision 213 counts selected stat kinds only. "
                 "Choice support includes granted starts and skills, excludes path-only options. "
                 "These counts do not certify in-game execution.",
        "ordinaryPath": counts(Counter(levels.values())),
        **({"fromPlayable": support_delta(reference, tree, ordinary_support(reference)[0], levels)}
           if reference is not None else {}),
        "decision213OrdinaryPath": counts(selected_nodes),
        "keystones": counts(stones),
        "choices": {key: choices[key] for key in ("supported", "deferred")},
        "choiceGrants": {"sources": sources, "distinct": len(grant_ids), "executable": len(active_ids)},
        "directGrants": sorted(direct_ids),
    }


def build_preview(pob: Path, game: Path, tests: Path, extra: Path = DEFAULT_EXTRA) -> dict[str, bytes]:
    source = compile_preview(pob, game, extra)
    contents = json_bytes(source)
    with TemporaryDirectory(prefix="p3-preview-") as directory:
        folder = Path(directory)
        tree, parsed, mixed = (folder / name for name in ("source.json", "parsed.json", "mixed.json"))
        tree.write_bytes(contents)
        subprocess.run([tests.resolve(), "--write-passive-parse-report", tree, parsed, mixed], check=True)
        parsed_bytes, mixed_bytes = parsed.read_bytes(), mixed.read_bytes()
        records = json.loads(parsed_bytes)
        reference = json.loads(compiler.PACK_PATH.read_bytes())
        report = preview_report(source, records, reference)
        attach_display_support(source["tree"], records, json.loads(mixed_bytes))
        report["support"] = summarize_support(source["tree"], reference)
        contents = json_bytes(source)
        tree.write_bytes(contents)
        subprocess.run([tests.resolve(), "--check-choice-tree", tree], check=True)
    return {"source.json": contents, "parsed.json": parsed_bytes, "mixed.json": mixed_bytes,
            "review.json": json_bytes(report, indent=2)}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pob", type=Path, default=DEFAULT_POB)
    parser.add_argument("--game", type=Path, default=DEFAULT_GAME)
    parser.add_argument("--extra", type=Path, default=DEFAULT_EXTRA,
                        help="Pinned auxiliary tables from extract_tree_game10.py")
    parser.add_argument("--tests", type=Path, required=True, help="Path to skyrimpoe_tests")
    parser.add_argument("--check", action="store_true", help="Verify saved preview files without updating them")
    args = parser.parse_args()
    try:
        outputs = build_preview(args.pob, args.game, args.tests, args.extra)
        for name, contents in outputs.items():
            path = OUTPUT / name
            if not path.resolve().is_relative_to(RAW_ROOT.resolve()):
                raise ValueError(f"Preview output outside the local raw directory: {path}")
            if args.check:
                if path.read_bytes() != contents:
                    raise ValueError(f"Preview differs: {path}")
            else:
                write_atomic(path, contents)
            print(f"{'Verified' if args.check else 'Wrote'} {path.relative_to(compiler.ROOT)} ({len(contents)} bytes)")
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Tree preview failed: {error}\n")


if __name__ == "__main__":
    main()
