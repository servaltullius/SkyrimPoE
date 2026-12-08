"""Generate independent P5 expectations from PoB Lua, game tables, and project rules."""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from fractions import Fraction
import hashlib
import json
from math import floor
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

if __package__ in ("", None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from extract import InputFiles, assignments, returned, write_atomic
from luadata import field, numeric_key, parse, table_array, table_fields


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_POB = Path("G:/poe/PathOfBuilding-PoE2-0.23.1")
DEFAULT_GAME_TABLES = Path("G:/poe/ggpk/out/tables/data/balance")
DEFAULT_RULES = ROOT / "data/poe2/item-rules.json"
DEFAULT_OUT = ROOT / "data/poe2/answers/p5.json"
POB_VERSION = "0.23.1"
FAMILIES = {
    "Body": ("body", "Body Armour"),
    "Helmet": ("helmet", "Helmet"),
    "Gloves": ("gloves", "Gloves"),
    "Boots": ("boots", "Boots"),
    "Shield": ("shield", "Shield"),
    "OneHandMelee": ("mace", "One Hand Mace"),
    "TwoHandMelee": ("mace", "Two Hand Mace"),
    "Bow": ("bow", "Bow"),
    "Crossbow": ("crossbow", "Crossbow"),
    "Staff": ("staff", "Staff"),
    "Ring": ("ring", "Ring"),
    "Amulet": ("amulet", "Amulet"),
    "Belt": ("belt", "Belt"),
    "Jewel": ("jewel", "Jewel"),
}
DEFENCE_FAMILIES = ("Body", "Helmet", "Gloves", "Boots", "Shield")
WEAPON_FAMILIES = ("OneHandMelee", "TwoHandMelee", "Bow", "Crossbow")
DEFENCE_TYPES = {
    "Armour": ("armour", "Armour", "heavy"),
    "Evasion": ("evasion", "Evasion", "light"),
    "Energy Shield": ("energyShield", "EnergyShield", "clothing"),
}
WEAPON_FIELDS = {
    "physMin": "PhysicalMin",
    "physMax": "PhysicalMax",
    "critChance": "CritChanceBase",
    "attackRate": "AttackRateBase",
}
NON_PHYSICAL_FIELDS = {
    element + endpoint for element in ("Fire", "Cold", "Lightning", "Chaos") for endpoint in ("Min", "Max")
}
CURVE_SAMPLE_LEVELS = (1, 20, 38, 65, 80, 100)
JEWELS = {"Ruby", "Emerald", "Sapphire"}
NUMBER = r"\d+(?:\.\d+)?"
ROLL_VALUE = re.compile(rf"\((-?{NUMBER})-(-?{NUMBER})\)|(?<![\w.])({NUMBER})(?![\w.])")
TIERS = {
    "transmute": "CurrencyUpgradeToMagic",
    "augment": "CurrencyAddModToMagic",
    "regal": "CurrencyUpgradeMagicToRare",
    "chaos": "CurrencyRerollRare",
    "exalt": "CurrencyAddModToRare",
}


def source_tags(base: dict) -> set[str]:
    tags = field(base, "tags")
    return {key for key, enabled in table_fields(tags) if enabled} if tags else set()


def roll_tags(tags) -> set[str]:
    return {tag for tag in tags if not tag.startswith("genesis_tree_")}


def modifiers(files: InputFiles, module: str, domain: str) -> dict[str, dict]:
    result = {}
    for key, value in table_fields(returned(files, f"Data/{module}.lua")):
        kind = field(value, "type")
        if kind not in ("Prefix", "Suffix"):
            continue
        item_id = f"affix.{key}"
        result[item_id] = {
            "id": item_id,
            "nameEn": (field(value, "affix") or "").strip(),
            "domain": domain,
            "type": kind.lower(),
            "group": field(value, "group"),
            "level": field(value, "level"),
            "weightKey": table_array(field(value, "weightKey")),
            "weightVal": table_array(field(value, "weightVal")),
            "addTags": table_array(field(value, "tags")) if field(value, "tags") is not None else [],
            "lines": [parse_line(line) for line in table_array(value)],
            # This fixture exercises the roller with the selected source rows enabled.
            "rollable": True,
        }
    return result


def parse_line(text: str) -> dict:
    ranges = []

    def capture(match: re.Match) -> str:
        left, right, fixed = match.groups()
        values = (fixed, fixed) if fixed is not None else (left, right)
        ranges.append([float(value) if "." in value else int(value) for value in values])
        return "#"

    return {"text": text, "template": ROLL_VALUE.sub(capture, text), "ranges": ranges}


def first_weight(row: dict, tags: set[str]) -> int:
    for slot, tag in enumerate(row["weightKey"]):
        if tag in tags:
            return row["weightVal"][slot]
    return 0


def base_requirements(base: dict) -> dict:
    req = field(base, "req")
    defaults = {"level": 1, "str": 0, "dex": 0, "int": 0}
    return {key: field(req, key, default) for key, default in defaults.items()} if req else defaults


def weapon_fields(base: dict) -> dict:
    weapon = field(base, "weapon")
    return {name: numeric_key(field(weapon, key, 0)) if weapon else 0
            for name, key in WEAPON_FIELDS.items()}


def is_ordinary_base(name: str, base: dict) -> bool:
    excluded = {"not_for_sale", "demigods", "runeforged"}
    return not (field(base, "hidden", False) or source_tags(base) & excluded or name.startswith("Runeforged "))


def in_identification_pool(family: str, name: str, base: dict) -> bool:
    if not is_ordinary_base(name, base):
        return False
    if family == "Jewel":
        return name in JEWELS
    if family in WEAPON_FAMILIES:
        if weapon_fields(base)["physMax"] <= 0:
            return False
        if family == "Crossbow" and "Cannot load or fire Ammunition" in field(base, "implicit", ""):
            return False
    if family in ("Amulet", "Ring"):
        implicit = field(base, "implicit", "")
        return not (field(base, "variantList") is not None or (name == "Ring" and not implicit)
                    or re.search(r"(?:Prefix|Suffix) Modifiers? allowed|Socketed Items|Skill Slot|Maximum Quality",
                                 implicit))
    return True


def game_base_for(family: str, name: str, source: dict, game_bases: dict) -> dict:
    item_class = FAMILIES[family][1]
    if family == "Shield" and "buckler" in source_tags(source):
        item_class = "Buckler"
    rows = [row for row in game_bases[name]
            if row["ItemClass"] is not None and row["ItemClass"]["Id"] == item_class]
    if len(rows) > 1:
        required_level = base_requirements(source)["level"]
        rows = [row for row in rows if row["DropLevel"] == required_level]
    if len(rows) != 1:
        raise ValueError(f"Cannot uniquely identify game base for {name!r}: {[row['Id'] for row in rows]}")
    return rows[0]


def base_id_for(name: str, game: dict, repeated: Counter) -> str:
    key = re.sub("[^a-zA-Z0-9_]", "_", name)
    if repeated[name] > 1:
        key += "_" + game["Id"].rsplit("/", 1)[-1]
    return "base." + key


def curve_cases(bases: dict, game_bases: dict, repeated: Counter, korean: dict) -> tuple[list, dict]:
    defence_candidates = defaultdict(list)
    weapon_candidates = defaultdict(list)
    candidate_bases = {}
    defence_keys = [name for name, _, _ in DEFENCE_TYPES.values()]
    for family in (*DEFENCE_FAMILIES, *WEAPON_FAMILIES):
        for name, base in bases[family]:
            if not in_identification_pool(family, name, base):
                continue
            if family in DEFENCE_FAMILIES:
                armor = field(base, "armour")
                values = {key: numeric_key(field(armor, source, 0))
                          for key, source, _ in DEFENCE_TYPES.values() if armor and field(armor, source, 0) != 0}
                if len(values) != 1:
                    continue
            else:
                weapon = field(base, "weapon")
                if any(key in NON_PHYSICAL_FIELDS for key, _ in table_fields(weapon)):
                    continue
                values = weapon_fields(base)
                if values["physMin"] < 0 or values["physMax"] <= 0 or values["physMax"] < values["physMin"]:
                    continue
            game = game_base_for(family, name, base, game_bases)
            row_id = base_id_for(name, game, repeated)
            req = base_requirements(base)
            if family in DEFENCE_FAMILIES:
                key, amount = next(iter(values.items()))
                defence_candidates[family, key].append((amount, req["level"], row_id))
            else:
                weapon_candidates[family].append({"baseId": row_id, **values, "req": req})
            candidate_bases[row_id] = build_base(row_id, family, name, base, game, korean)

    curves = []
    winners = {}
    for level in CURVE_SAMPLE_LEVELS:
        defence = {}
        weapons = {}
        for family in DEFENCE_FAMILIES:
            defence[family] = {}
            for key in defence_keys:
                best = min((point for point in defence_candidates[family, key] if point[1] <= level),
                           key=lambda point: (-point[0], -point[1], point[2]), default=None)
                defence[family][key] = {"baseId": best[2], "value": best[0]} if best else None
                if best:
                    winners[best[2]] = candidate_bases[best[2]]
        for family in WEAPON_FAMILIES:
            best = min((row for row in weapon_candidates[family] if row["req"]["level"] <= level),
                       key=lambda row: (-(row["physMin"] + row["physMax"]), -row["req"]["level"], row["baseId"]),
                       default=None)
            if best:
                winners[best["baseId"]] = candidate_bases[best["baseId"]]
            weapons[family] = best
        curves.append({"level": level, "defence": defence, "weapons": weapons})
    return curves, winners


def defence_sums(bases: dict) -> list[dict]:
    """Recalculate the decision 252 four-slot values with Runeforged off the pool."""
    candidates = defaultdict(list)
    for family in ("Body", "Helmet", "Gloves", "Boots"):
        for name, base in bases[family]:
            subtype = field(base, "subType")
            armor = field(base, "armour")
            if not is_ordinary_base(name, base) or subtype not in DEFENCE_TYPES or armor is None:
                continue
            _, key, _ = DEFENCE_TYPES[subtype]
            size = numeric_key(field(armor, key, 0))
            candidates[family, key].append((base_requirements(base)["level"], size))
    return [
        {"level": level, **{
            f"best{key}": sum(
                max((size for requirement, size in candidates[family, key] if requirement <= level), default=0)
                for family in ("Body", "Helmet", "Gloves", "Boots"))
            for _, key, _ in DEFENCE_TYPES.values()
        }}
        for level in range(1, 101)
    ]


def build_base(row_id: str, family: str, name: str, value: dict, game: dict, korean: dict) -> dict:
    armor = field(value, "armour")
    implicit = field(value, "implicit", "").splitlines()
    charm = re.compile(r"Has (\d+|\(\d+-\d+\)) Charm Slot")
    charm_slots = None
    for line in implicit:
        if family == "Belt" and charm.fullmatch(line):
            charm_slots = parse_line(line)["ranges"][0]
    result = {"id": row_id, "family": family, "nameEn": name, "nameKo": korean.get(game["Id"]),
              "dropLevel": game["DropLevel"], "tags": sorted(roll_tags(source_tags(value))),
              "req": base_requirements(value), "implicitLines": [parse_line(line) for line in implicit],
              "charmSlots": charm_slots,
              "blockChance": numeric_key(field(armor, "BlockChance", 0)) if armor else 0,
              **weapon_fields(value)}
    result["skyrimDefence"] = []
    for name, source, skyrim in DEFENCE_TYPES.values():
        result[name] = numeric_key(field(armor, source, 0)) if armor else 0
        if result[name]:
            result["skyrimDefence"].append(skyrim)
    return result


def candidate_case(name, base, rows, level, attached=(), minimum=None, **extra):
    tags = set(base["tags"])
    groups = set()
    for affix_id in attached:
        tags.update(rows[affix_id]["addTags"])
        groups.add(rows[affix_id]["group"])
    expected = {"prefix": [], "suffix": []}
    for affix_id, row in sorted(rows.items()):
        if (row["rollable"] and row["group"] not in groups
                and (minimum or 0) <= row["level"] <= level and first_weight(row, tags) > 0):
            expected[row["type"]].append(affix_id)
    return {"name": name, "baseId": base["id"], "affixIds": sorted(rows),
            "itemLevel": level, "attached": list(attached), "minModLevel": minimum,
            "expected": expected, **extra}


def probabilities(cases: list[dict], rows: dict, tier_base: float) -> list[dict]:
    result = []
    for case_name, kind in (("body-at-life-tier", "prefix"), ("ring", "suffix"), ("ruby", "prefix"),
                            ("ring-mana-tier-gap", "prefix")):
        case = next(case for case in cases if case["name"] == case_name)
        groups = defaultdict(list)
        for key in case["expected"][kind]:
            groups[rows[key]["group"]].append(rows[key])
        tier_probabilities = {}
        for group_rows in groups.values():
            allowed = sorted(group_rows, key=lambda row: (row["level"], row["id"]))
            weights = {row["id"]: tier_base ** rank for rank, row in enumerate(reversed(allowed))}
            total = sum(weights.values())
            tier_probabilities.update({key: weight / total for key, weight in weights.items()})
        result.append({"name": case_name + "-" + kind, "candidateCase": case_name, "type": kind,
                       "groupProbabilities": {group: 1 / len(groups) for group in groups},
                       "tierProbabilities": tier_probabilities})
    return result


def count_distributions(rules: dict) -> list[dict]:
    result = []
    for item_class, rarity, rule in (
        ("equipment", "magic", "magicModCountWeights"),
        ("jewel", "magic", "magicModCountWeights"),
        ("equipment", "rare", "rareModCountWeights"),
        ("jewel", "rare", "jewelRareModCountWeights"),
    ):
        weights = rules[rule]
        total = sum(weights.values())
        result.append({"itemClass": item_class, "rarity": rarity,
                       "probabilities": {count: weight / total for count, weight in weights.items()}})
    return result


def currency_cases(bases: dict, rows: dict, limits: dict, rules: dict) -> list[dict]:
    result = []
    gear = bases["belt"]
    jewel = bases["ruby"]
    staff = bases["staff"]
    life, mana, reduction = "IncreasedLife1", "IncreasedMana1", "IncreasedPhysicalDamageReductionRating1"
    cold, fire, lightning = "ColdResist1", "FireResist1", "LightningResist1"
    roll_pool = (life, mana, cold, fire, lightning, "Strength1")

    def affixes(names):
        return [{"affixId": f"affix.{name}", "type": rows[f"affix.{name}"]["type"],
                 "values": [low for line in rows[f"affix.{name}"]["lines"] for low, _ in line["ranges"]]}
                for name in names]

    def record(base, rarity, attached=(), *, level=80, unique_id=""):
        charm_slots = 2 if base["family"] == "Belt" else 0
        implicit_values = [charm_slots if line["template"] == "Has # Charm Slot" else low
                           for line in base["implicitLines"] for low, _ in line["ranges"]]
        return {"baseId": base["id"], "itemClass": "jewel" if base["family"] == "Jewel" else "equipment",
                "rarity": rarity, "itemLevel": level, "uniqueId": unique_id,
                "implicitValues": implicit_values, "affixes": affixes(attached), "charmSlots": charm_slots}

    def add(name, action, rarity, attached=(), pool=roll_pool, *, base=gear, code="Applied",
            after=None, count=None, level=80, tier=1, equipped=False, quest_item=False, uniques=(),
            chance=None, preserved=(), final_affixes=None, unique_id=""):
        item = record(base, rarity, attached, level=level, unique_id=unique_id)
        expected = {"result": code}
        if code == "Applied":
            expected.update(rarity=after or rarity, affixCount=count,
                            unchanged=["baseId", "itemClass", "itemLevel", "uniqueId",
                                       "implicitValues", "charmSlots"],
                            preservedAffixIds=[f"affix.{name}" for name in preserved])
            if uniques:
                expected["uniqueId"] = uniques[0]["uniqueId"]
                expected["unchanged"].remove("uniqueId")
            if final_affixes is not None:
                expected["affixIds"] = sorted(f"affix.{name}" for name in final_affixes)
        if code == "Destroyed":
            expected["dryRunResult"] = "Applied"
        case = {"name": name, "action": action, "baseId": base["id"], "record": item,
                "affixIds": sorted(f"affix.{name}" for name in pool),
                "minModLevel": limits.get((action, tier)), "equipped": equipped,
                "uniqueCandidates": list(uniques), "expected": expected}
        if chance is not None:
            case["ruleOverrides"] = {"chanceUniqueChance": chance}
        if quest_item:
            case["questItem"] = True
        result.append(case)

    add("transmute-normal", "transmute", "normal", after="magic", count=1)
    add("transmute-magic", "transmute", "magic", code="WrongRarity")
    add("transmute-unique", "transmute", "unique", unique_id="unique.Fixture", code="WrongRarity")
    add("transmute-no-candidates", "transmute", "normal", pool=(), code="NoCandidates")
    add("augment-magic", "augment", "magic", (life,), count=2, preserved=(life,))
    add("augment-normal", "augment", "normal", code="WrongRarity")
    add("augment-unique", "augment", "unique", unique_id="unique.Fixture", code="WrongRarity")
    add("augment-full", "augment", "magic", (life, fire), code="Full")
    add("augment-no-open-suffix", "augment", "magic", (life,), (life, mana), code="NoCandidates")
    add("regal-magic", "regal", "magic", (life, fire), after="rare", count=3, preserved=(life, fire))
    add("regal-normal", "regal", "normal", code="WrongRarity")
    add("regal-unique", "regal", "unique", unique_id="unique.Fixture", code="WrongRarity")
    add("regal-no-candidates", "regal", "magic", (life,), (life,), code="NoCandidates")

    alchemy_pool = (life, mana, cold, fire)
    add("alchemy-normal", "alchemy", "normal", pool=alchemy_pool,
        after="rare", count=rules["alchemyModCount"], final_affixes=alchemy_pool)
    add("alchemy-discards-old", "alchemy", "magic", (lightning,), alchemy_pool,
        after="rare", count=rules["alchemyModCount"], final_affixes=alchemy_pool)
    add("alchemy-rare", "alchemy", "rare", code="WrongRarity")
    add("alchemy-unique", "alchemy", "unique", unique_id="unique.Fixture", code="WrongRarity")
    add("alchemy-three-candidates", "alchemy", "normal", pool=(life, cold, fire), code="NoCandidates")

    add("chaos-may-replace-with-same-group", "chaos", "rare", (life,), (life,), count=1, final_affixes=(life,))
    old_fire = "FireDamagePrefixOnTwoHandWeapon1"
    new_cold = "ColdDamagePrefixOnTwoHandWeapon5_"
    staff_suffix = next(row["id"][6:] for row in rows.values()
                        if row["domain"] == "equipment" and row["type"] == "suffix"
                        and row["level"] == 1 and not row["addTags"] and first_weight(row, set(staff["tags"])))
    add("chaos-recomputes-tags-before-removal", "chaos", "rare", (old_fire, staff_suffix),
        (old_fire, staff_suffix, new_cold), base=staff, tier=2, count=2,
        preserved=(staff_suffix,), final_affixes=(staff_suffix, new_cold))
    add("chaos-magic", "chaos", "magic", code="WrongRarity")
    add("chaos-unique", "chaos", "unique", (life,), unique_id="unique.Fixture", code="WrongRarity")
    add("chaos-empty", "chaos", "rare", code="NoAffixes")
    add("chaos-no-valid-removal", "chaos", "rare", (life,), (life,), tier=2, code="NoCandidates")

    add("exalt-rare", "exalt", "rare", (life, fire), count=3, preserved=(life, fire))
    add("exalt-magic", "exalt", "magic", code="WrongRarity")
    add("exalt-unique", "exalt", "unique", unique_id="unique.Fixture", code="WrongRarity")
    add("exalt-equipment-full", "exalt", "rare", (life, mana, reduction, cold, fire, lightning),
        code="Full", pool=(life, mana, reduction, cold, fire, lightning))
    jewel_rows = [row for row in rows.values() if row["domain"] == "jewel"
                  and first_weight(row, set(jewel["tags"]))]
    jewel_full = tuple(row["id"][6:] for kind in ("prefix", "suffix")
                       for row in [row for row in jewel_rows if row["type"] == kind][:2])
    add("alchemy-jewel", "alchemy", "normal", pool=jewel_full, base=jewel,
        after="rare", count=rules["alchemyModCount"], final_affixes=jewel_full)
    add("exalt-jewel-full", "exalt", "rare", jewel_full, pool=jewel_full, base=jewel, code="Full")
    add("exalt-no-candidates", "exalt", "rare", (life,), (life,), code="NoCandidates")

    add("annul-last-magic-affix", "annul", "magic", (life,), count=0)
    add("annul-last-rare-affix", "annul", "rare", (fire,), count=0)
    add("annul-normal", "annul", "normal", code="WrongRarity")
    add("annul-unique", "annul", "unique", (life,), unique_id="unique.Fixture", code="WrongRarity")
    add("annul-empty", "annul", "magic", code="NoAffixes")
    add("divine-magic", "divine", "magic", (life,), count=1, final_affixes=(life,))
    add("divine-keeps-unknown-affix", "divine", "rare", (life, lightning),
        (life,), count=2, preserved=(lightning,), final_affixes=(life, lightning))
    add("divine-unique", "divine", "unique", (fire,), unique_id="unique.Fixture",
        count=1, final_affixes=(fire,))
    add("divine-normal", "divine", "normal", code="WrongRarity")
    add("divine-no-known-range", "divine", "rare", (fire,), (), code="NoRanges")

    unique = record(gear, "unique", (life,), unique_id="unique.Fixture")
    add("chance-success", "chance", "normal", uniques=(unique,), chance=1, after="unique",
        count=1, final_affixes=(life,))
    add("chance-destroyed", "chance", "normal", uniques=(unique,), chance=0, code="Destroyed")
    add("chance-magic", "chance", "magic", uniques=(unique,), code="WrongRarity")
    add("chance-unique", "chance", "unique", unique_id="unique.Fixture", uniques=(unique,), code="WrongRarity")
    add("chance-equipped", "chance", "normal", uniques=(unique,), equipped=True, code="Equipped")
    add("chance-quest-item", "chance", "normal", uniques=(unique,), quest_item=True, code="QuestItem")
    add("chance-no-unique", "chance", "normal", code="NoCandidates")
    add("chance-jewel", "chance", "normal", base=jewel, code="WrongItemClass")

    jewel_one = (jewel_full[0],)
    for action, rarity in (("transmute", "normal"), ("augment", "magic"),
                           ("regal", "magic"), ("chaos", "rare"), ("exalt", "rare")):
        for tier in (2, 3):
            attached = () if rarity == "normal" else jewel_one
            add(f"{action}-tier-{tier}-jewel", action, rarity, attached=attached, pool=jewel_full,
                base=jewel, tier=tier, code="NoCandidates")
    for action, row in (("transmute", "IncreasedLife7"), ("augment", "FireResist7"),
                        ("regal", "IncreasedLife8"), ("exalt", "IncreasedLife7")):
        rarity = {"transmute": "normal", "augment": "magic", "regal": "magic", "exalt": "rare"}[action]
        attached = () if rarity == "normal" else (mana,)
        after = {"transmute": "magic", "regal": "rare"}.get(action, rarity)
        add(f"{action}-tier-2-equipment", action, rarity, attached=attached, pool=(row,),
            after=after, count=len(attached) + 1, tier=2, final_affixes=(*attached, row))
    return result


def reduced_attribute_requirement(base: int, percentage: int) -> int:
    return floor(max(0, Fraction(base * (100 - percentage), 100)))


def local_stat_cases(bases: dict, rows: dict, rules: dict) -> list[dict]:
    # PoB 0.23.1 Classes/Item.lua:1914–2003,2255–2257 and Modules/Common.lua:648–653.
    def rounded(value, digits=0):
        scale = 10 ** digits
        return floor(value * scale + 0.5) / scale

    cases = []

    def add(name, base, rolls, expected, *, implicit=(), global_stats=None, requirement_reduction=0):
        affixes = []
        required_level = base["req"]["level"]
        groups = set()
        for row_name, values in rolls:
            row = rows["affix." + row_name]
            ranges = [pair for line in row["lines"] for pair in line["ranges"]]
            if (row["group"] in groups or not first_weight(row, set(base["tags"]))
                    or len(ranges) != len(values)
                    or not all(lo <= value <= hi for (lo, hi), value in zip(ranges, values))):
                raise ValueError(f"Invalid local stat fixture roll {name}: {row_name}")
            groups.add(row["group"])
            required_level = max(required_level, floor(row["level"] * rules["affixRequiredLevelRatio"]))
            affixes.append({"affixId": row["id"], "type": row["type"], "values": values})
        ranges = [pair for line in base["implicitLines"] for pair in line["ranges"]]
        if len(ranges) != len(implicit) or not all(lo <= value <= hi for (lo, hi), value in zip(ranges, implicit)):
            raise ValueError(f"Invalid local stat fixture implicit: {name}")
        requirements = {
            key: reduced_attribute_requirement(base["req"][key], requirement_reduction)
            for key in ("str", "dex", "int")
        }
        requirements["level"] = required_level
        cases.append({
            "name": name,
            "record": {"baseId": base["id"], "itemClass": "equipment", "rarity": "rare",
                       "itemLevel": 80, "uniqueId": "", "charmSlots": 0,
                       "implicitValues": implicit, "affixes": affixes},
            "expected": {
                "local": {**{key: base[key] for key in ("armour", "evasion", "energyShield", "blockChance",
                                                      *WEAPON_FIELDS)},
                          "fire": [0, 0], "cold": [0, 0], "lightning": [0, 0],
                          "critDamageBonusPct": 0, **expected},
                "requirements": requirements,
                "global": global_stats or {},
            },
        })

    body = bases["body"]
    add("armour-flat-before-summed-increases", body,
        [("LocalIncreasedPhysicalDamageReductionRating1", [20]),
         ("LocalIncreasedPhysicalDamageReductionRatingPercent1", [20]),
         ("LocalIncreasedArmourAndLife1", [10, 9])],
        {"armour": rounded((body["armour"] + 20) * 1.30)}, global_stats={"flatLife": 9})
    gloves = bases["gloves"]
    add("evasion-and-energy-shield", gloves, [("LocalIncreasedEvasionAndEnergyShield1", [26])],
        {"evasion": rounded(gloves["evasion"] * 1.26), "energyShield": rounded(gloves["energyShield"] * 1.26)})
    buckler = bases["buckler"]
    add("block-rounds-down-and-evasion-rounds-to-nearest", buckler,
        [("LocalBlockChance1", [19]), ("LocalIncreasedEvasionRatingPercent1", [25]),
         ("LocalIncreasedEvasionRating1", [12])],
        {"blockChance": floor(buckler["blockChance"] * 1.19), "evasion": rounded((buckler["evasion"] + 12) * 1.25)})
    triple = bases["grand_regalia"]
    add("all-three-defences", triple,
        [("LocalIncreasedArmourAndEvasionAndEnergyShield1", [23]), ("LocalIncreasedEnergyShield1", [10])],
        {"armour": rounded(triple["armour"] * 1.23), "evasion": rounded(triple["evasion"] * 1.23),
         "energyShield": rounded((triple["energyShield"] + 10) * 1.23)})
    mail = bases["chain_mail"]
    add("armour-and-evasion", mail, [("LocalIncreasedArmourAndEvasion1", [17])],
        {"armour": rounded(mail["armour"] * 1.17), "evasion": rounded(mail["evasion"] * 1.17)})
    vestments = bases["pilgrim_vestments"]
    add("armour-and-energy-shield", vestments, [("LocalIncreasedArmourAndEnergyShield1", [23])],
        {"armour": rounded(vestments["armour"] * 1.23), "energyShield": rounded(vestments["energyShield"] * 1.23)})
    robe = bases["tattered_robe"]
    add("energy-shield-only", robe, [("LocalIncreasedEnergyShieldPercent1", [18])],
        {"energyShield": rounded(robe["energyShield"] * 1.18)})
    mace = bases["warpick"]
    add("mace-local-damage-speed-crit-and-requirements", mace,
        [("LocalIncreasedPhysicalDamagePercent1", [45]), ("LocalAddedPhysicalDamage1", [2, 4]),
         ("LocalAddedFireDamage1", [1, 5]), ("LocalCriticalStrikeChance1", [1.25]),
         ("LocalIncreasedAttackSpeed1", [7]), ("ReducedLocalAttributeRequirements5", [35])],
        {"physMin": rounded((mace["physMin"] + 2) * 1.45), "physMax": rounded((mace["physMax"] + 4) * 1.45),
         "fire": [1, 5], "critChance": rounded(mace["critChance"] + 1.25, 2),
         "attackRate": rounded(mace["attackRate"] * 1.07, 2), "critDamageBonusPct": 7},
        implicit=[7], requirement_reduction=35)
    add("bow-elemental-ranges-and-local-crit-bonus", bases["bow"],
        [("LocalAddedColdDamage1", [2, 4]), ("LocalAddedLightningDamage1", [1, 6]),
         ("LocalCriticalMultiplier1", [11])],
        {"cold": [2, 4], "lightning": [1, 6], "critDamageBonusPct": 11})
    return cases


def untracked_stat_cases(curves: list[dict]) -> list[dict]:
    cases = []
    for curve in (curves[0], curves[-1]):
        level = curve["level"]
        for stat, defence in (("armour", "heavy"), ("evasion", "light"), ("energyShield", "clothing")):
            cases.append({"exileLevel": level, "family": "Body", "defence": defence,
                          "expected": curve["defence"]["Body"][stat]})
        for family in ("OneHandMelee", "Crossbow"):
            cases.append({"exileLevel": level, "family": family, "defence": None,
                          "expected": curve["weapons"][family]})
    return cases


def generate_answers(pob: Path, game_tables: Path, rules_path: Path) -> dict:
    files = InputFiles(pob)
    version = ET.fromstring(files.read(Path("manifest.xml"))).find("Version")
    if version is None or version.get("number") != POB_VERSION:
        raise ValueError(f"PoB {POB_VERSION} is required")
    files.read(Path("Classes/Item.lua"))
    files.read(Path("Modules/Common.lua"))

    def read_json(path: Path, label: str):
        contents = path.read_bytes()
        files.sha256[label] = hashlib.sha256(contents).hexdigest()
        return json.loads(contents)

    def game_table(name: str):
        filename = name + ".datc64.json"
        return read_json(game_tables / filename, "game/" + filename)

    rules = read_json(rules_path, "project/item-rules.json")
    game_bases = defaultdict(list)
    for row in game_table("baseitemtypes"):
        game_bases[row["Name"]].append(row)
    korean_names = {row["Id"]: row["Name"] for row in game_table("korean/baseitemtypes")}
    limits = {
        (action, row["Tier"]): row["MinimumModLevel"]
        for row in game_table("tieredcurrency") for action, ending in TIERS.items()
        if row["BaseItemType"]["Id"].endswith(f"/{ending}{row['Tier']}")
    }
    if len(limits) != 10:
        raise ValueError("The game table must contain ten tiered currencies")
    rarities = {row["Id"]: row for row in game_table("rarity")}
    for name, expected in (("Magic", (1, 2, 1, 1)), ("Rare", (4, 6, 3, 3))):
        if tuple(rarities[name][key] for key in ("MinMods", "MaxMods", "MaxPrefix", "MaxSuffix")) != expected:
            raise ValueError(f"Unexpected game rarity data: {name}")

    rows_by_file = {}
    bases_by_family = {}
    for family, (filename, item_type) in FAMILIES.items():
        path = Path(f"Data/Bases/{filename}.lua")
        if filename not in rows_by_file:
            rows_by_file[filename] = assignments(parse(files.lua(path), path.as_posix()), path, "itemBases")
        bases_by_family[family] = [(row["key"], row["value"]) for row in rows_by_file[filename]
                                   if field(row["value"], "type") == item_type
                                   and (family != "Staff" or field(row["value"], "subType") != "Warstaff")]
    gear_mods = modifiers(files, "ModItem", "equipment")
    jewel_mods = modifiers(files, "ModJewel", "jewel")
    rows = {**gear_mods, **jewel_mods}
    pool_tags = defaultdict(set)
    for family, bases in bases_by_family.items():
        domain = "jewel" if family == "Jewel" else "equipment"
        for name, base in bases:
            if in_identification_pool(family, name, base):
                pool_tags[domain].add(frozenset(roll_tags(source_tags(base))))
    by_group = defaultdict(list)
    for row in rows.values():
        by_group[row["group"], row["type"]].append(row)
    for members in by_group.values():
        eligible = [row for row in members if any(first_weight(row, tags) > 0 for tags in pool_tags[row["domain"]])]
        for population in (members, eligible):
            for tier, row in enumerate(sorted(population, key=lambda row: (row["level"], row["id"])), 1):
                row["tier"] = tier

    repeated = Counter(name for family, entries in bases_by_family.items() for name, _ in entries
                       if family != "Jewel" or name in JEWELS)
    samples = {
        "body": ("Body", "Rusted Cuirass"),
        "gloves": ("Gloves", "Gauze Wraps"),
        "buckler": ("Shield", "Leather Buckler"),
        "mace": ("OneHandMelee", "Wooden Club"),
        "bow": ("Bow", "Crude Bow"),
        "ring": ("Ring", "Ruby Ring"),
        "belt": ("Belt", "Rawhide Belt"),
        "ruby": ("Jewel", "Ruby"),
        "staff": ("Staff", "Spriggan Staff"),
    }
    bases = {}
    for label, (family, name) in samples.items():
        value = dict(bases_by_family[family])[name]
        game = game_base_for(family, name, value, game_bases)
        base_id = base_id_for(name, game, repeated)
        bases[label] = build_base(base_id, family, name, value, game, korean_names)

    def related(base, extra_tags=(), extra_rows=()):
        tables = jewel_mods if base["family"] == "Jewel" else gear_mods
        tags = set(base["tags"]).union(extra_tags)
        return {key: row for key, row in tables.items() if key in extra_rows or any(
            tag in tags and weight > 0 for tag, weight in zip(row["weightKey"], row["weightVal"]))}

    candidate_cases = [candidate_case(label, base, related(base), 65) for label, base in bases.items()]
    body = bases["body"]
    level = rows["affix.IncreasedLife6"]["level"]
    candidate_cases.extend((
        candidate_case("body-below-life-tier", body, related(body), level - 1),
        candidate_case("body-at-life-tier", body, related(body), level),
    ))
    for minimum in sorted(set(limits.values())):
        for level in (minimum - 1, minimum, 100):
            candidate_cases.append(candidate_case(f"body-min-{minimum}-level-{level}", body,
                                                  related(body), level, minimum=minimum))
    ruby = bases["ruby"]
    candidate_cases.append(candidate_case("ruby-tiered-orb", ruby, related(ruby), 100, minimum=35))
    staff = bases["staff"]
    staff_fire = "affix.FireDamagePrefixOnTwoHandWeapon1"
    staff_cold = "affix.ColdDamagePrefixOnTwoHandWeapon1"
    dynamic_rows = {key: rows[key] for key in (staff_fire, staff_cold)}
    candidate_cases.extend((
        candidate_case("staff-without-dynamic-tags", staff, dynamic_rows, 2),
        candidate_case("staff-blocked-by-first-key", staff, dynamic_rows, 2, attached=(staff_fire,)),
    ))
    ring = bases["ring"]
    minion_prefix = "affix.MinionLifeRing1"
    minion_suffix = "affix.MinionLife1"
    candidate_cases.append(candidate_case("ring-genesis-removed", ring, related(ring, extra_rows=(minion_prefix,)), 65,
                                          synthetic=True, reason="Inject a removed genesis row into the fixture."))
    mana_rows = {key: row for key, row in gear_mods.items() if row["group"] == "IncreasedMana"
                 and row["type"] == "prefix" and row["level"] <= 16}
    candidate_cases.append(candidate_case("ring-mana-tier-gap", ring, mana_rows, 16))
    fire_resistances = {key: row for key, row in gear_mods.items() if row["group"] == "FireResistance"}
    fire_level = rows["affix.FireResist2"]["level"]
    candidate_cases.extend((
        candidate_case("ring-below-fire-resistance-tier", ring, fire_resistances, fire_level - 1),
        candidate_case("ring-at-fire-resistance-tier", ring, fire_resistances, fire_level),
    ))
    mixed = {**ring, "id": "base.SyntheticMinionLife", "tags": [*ring["tags"], "sceptre", "genesis_tree_minion"]}
    bases["mixed"] = mixed
    cross_group = {key: rows[key] for key in (minion_prefix, minion_suffix)}
    synthetic = {"synthetic": True, "reason": "Mix removed genesis and sceptre tags to open both original MinionLife rows."}
    for attached in ((), (minion_prefix,), (minion_suffix,)):
        suffix = rows[attached[0]]["type"] if attached else "unoccupied"
        candidate_cases.append(candidate_case(f"cross-type-group-{suffix}", mixed, cross_group, 80,
                                              attached=attached, **synthetic))

    transfers = currency_cases(bases, rows, limits, rules)
    affix_ids = {key for case in [*candidate_cases, *transfers] for key in case["affixIds"]}
    affix_ids.update(affix["affixId"] for case in transfers for affix in case["record"]["affixes"]
                     if affix["affixId"] in rows)
    curves, curve_bases = curve_cases(bases_by_family, game_bases, repeated, korean_names)
    for label, (family, name) in {
        "grand_regalia": ("Body", "Grand Regalia"),
        "chain_mail": ("Body", "Chain Mail"),
        "pilgrim_vestments": ("Body", "Pilgrim Vestments"),
        "tattered_robe": ("Body", "Tattered Robe"),
        "warpick": ("OneHandMelee", "Warpick"),
    }.items():
        value = dict(bases_by_family[family])[name]
        game = game_base_for(family, name, value, game_bases)
        bases[label] = build_base(base_id_for(name, game, repeated), family, name, value, game, korean_names)
    local_cases = local_stat_cases(bases, rows, rules)
    affix_ids.update(row["affixId"] for case in local_cases for row in case["record"]["affixes"])
    mod_names_ko = {f"affix.{row['Id']}": (row["Name"] or "").strip() for row in game_table("korean/mods")}
    fixture_affixes = {}
    for key in affix_ids:
        row = rows[key]
        if not row["nameEn"]:
            raise ValueError(f"Empty PoB name for {key}")
        fixture_affixes[key] = {**row, "nameKo": mod_names_ko[key] or row["nameEn"]}
    return {
        "meta": {"schema": "skyrimpoe.answersP5", "schemaVersion": 2, "game": "poe2",
                 "gameVersion": "0.5", "pobVersion": POB_VERSION, "sourceSha256": files.sha256},
        "rules": rules,
        "bases": {**curve_bases, **{base["id"]: base for base in bases.values()}},
        "affixes": fixture_affixes,
        "candidateCases": candidate_cases,
        "probabilityCases": probabilities(candidate_cases, rows, rules["tierWeightBase"]),
        "countDistributions": count_distributions(rules),
        "curveCases": curves,
        "untrackedStatCases": untracked_stat_cases(curves),
        "localStatCases": local_cases,
        "attributeRequirementCases": [
            {"base": 100, "reducedPct": percent, "expected": reduced_attribute_requirement(100, percent)}
            for percent in (7, 57)
        ],
        "defenceSums": defence_sums(bases_by_family),
        "currencyCases": transfers,
    }


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pob", type=Path, default=DEFAULT_POB)
    parser.add_argument("--game-tables", type=Path, default=DEFAULT_GAME_TABLES)
    parser.add_argument("--rules", type=Path, default=DEFAULT_RULES)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    try:
        answers = generate_answers(args.pob, args.game_tables, args.rules)
        payload = (json.dumps(answers, ensure_ascii=False, allow_nan=False,
                              sort_keys=True, indent=2) + "\n").encode("utf-8")
        if args.check:
            if args.out.read_bytes() != payload:
                raise ValueError(f"{args.out.name} differs from the regenerated bytes")
        else:
            write_atomic(args.out, payload)
    except (OSError, ValueError, KeyError, TypeError, StopIteration, ET.ParseError) as error:
        parser.exit(1, f"P5 answer generation failed: {error}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
