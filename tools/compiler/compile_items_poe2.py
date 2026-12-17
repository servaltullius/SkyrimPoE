#!/usr/bin/env python3
"""Compile PoE2 0.5 item bases, curves, affixes, currencies and charms into a generation-1 pack."""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/poe2"))
from extract import InputFiles, assignments, returned, write_atomic  # noqa: E402
from luadata import field, numeric_key, parse, table_array, table_fields  # noqa: E402
from stat_text import csd_templates, game_display_text, korean_template  # noqa: E402


DEFAULT_RAW = ROOT / "data/poe2/raw/0.5"
DEFAULT_POB = Path("G:/poe/PathOfBuilding-PoE2-0.23.1")
DEFAULT_GAME_TABLES = Path("G:/poe/ggpk/out/tables/data/balance")
DEFAULT_STAT_DESCRIPTIONS = Path("G:/poe/ggpk/out/stat_descriptions.csd")
DEFAULT_OUT = ROOT / "data/packs/gen1/items.json"
AFFIXES_PATH = ROOT / "data/poe2/item-affixes.json"
RULES_PATH = ROOT / "data/poe2/item-rules.json"
EXPECTED_DEFENCE = ROOT / "data/poe2/expected-defense-0.5.json"
FAMILIES = {
    "One Hand Mace": "OneHandMelee", "Two Hand Mace": "TwoHandMelee", "Bow": "Bow",
    "Crossbow": "Crossbow", "Staff": "Staff", "Shield": "Shield", "Helmet": "Helmet",
    "Body Armour": "Body", "Gloves": "Gloves", "Boots": "Boots", "Amulet": "Amulet",
    "Ring": "Ring", "Belt": "Belt", "Jewel": "Jewel",
}
JEWELS = frozenset({"Ruby", "Emerald", "Sapphire"})
DEFENCE_FAMILIES = ("Body", "Helmet", "Gloves", "Boots", "Shield")
WEAPON_FAMILIES = ("OneHandMelee", "TwoHandMelee", "Bow", "Crossbow")
DEFENCES = {
    "armour": ("Armour", "Armour", "heavy"),
    "evasion": ("Evasion", "Evasion", "light"),
    "energyShield": ("Energy Shield", "EnergyShield", "clothing"),
}
WEAPON_VALUES = {
    "physMin": "PhysicalMin", "physMax": "PhysicalMax", "critChance": "CritChanceBase",
    "attackRate": "AttackRateBase",
}
BASE_EXCLUSION_TAGS = ("not_for_sale", "demigods")
NON_EQUIPMENT = frozenset({"Jewel", "Life Flask", "Mana Flask", "Charm", "Fishing Rod", "Limb"})
MOD_TYPES = {"Prefix": "prefix", "Suffix": "suffix"}
STAT_DESCRIPTION_FILE = "Data/StatDescriptions/stat_descriptions.lua"
NUMBER = r"[0-9]+(?:\.[0-9]+)?"
STAT_VALUE = re.compile(rf"\((-?{NUMBER})-(-?{NUMBER})\)|(?<![\w.])({NUMBER})(?![\w.])")
CHARM_SLOTS = re.compile(r"Has (\(1-3\)|1) Charm Slot")
RARITY_LIMITS = {"Magic": (1, 2, 1, 1), "Rare": (4, 6, 3, 3)}
NONPHYSICAL_WEAPON_FIELDS = frozenset(
    f"{element}{boundary}" for element in ("Fire", "Cold", "Lightning", "Chaos") for boundary in ("Min", "Max")
)
SELECTION_STATUSES = {"pending", "implemented", "not_applicable", "skipped"}
# A line is local to its item (applied to that item's base values first) when it is one of these
# sentences on a Local* affix group, or on an implicit of a weapon or armour base. The same sentence
# is global on jewellery and in the other half of hybrid groups (e.g. life on LocalIncreasedArmourAndLife).
LOCAL_CAPABLE_TEMPLATES = frozenset({
    "#% increased Armour", "#% increased Armour and Energy Shield", "#% increased Armour and Evasion",
    "#% increased Armour, Evasion and Energy Shield", "#% increased Attack Speed", "#% increased Block chance",
    "#% increased Energy Shield", "#% increased Evasion Rating", "#% increased Evasion and Energy Shield",
    "#% increased Light Radius", "#% increased Physical Damage", "#% increased Stun Duration",
    "#% reduced Attribute Requirements", "+# to Accuracy Rating", "+# to Armour", "+# to Evasion Rating",
    "+# to maximum Energy Shield", "+#% to Critical Damage Bonus", "+#% to Critical Hit Chance",
    "Adds # to # Cold Damage", "Adds # to # Fire Damage", "Adds # to # Lightning Damage",
    "Adds # to # Physical Damage", "Causes #% increased Stun Buildup",
})
ALWAYS_LOCAL_TEMPLATES = frozenset({
    "Leeches #% of Physical Damage as Life", "Leeches #% of Physical Damage as Mana", "Grants # Life per Enemy Hit",
})
LOCAL_IMPLICIT_FAMILIES = frozenset({
    "OneHandMelee", "TwoHandMelee", "Bow", "Crossbow", "Staff", "Shield", "Helmet", "Body", "Gloves", "Boots",
})


def affix_line_scope(group: str, template: str) -> str:
    if template in ALWAYS_LOCAL_TEMPLATES or (template in LOCAL_CAPABLE_TEMPLATES and group.startswith("Local")):
        return "local"
    return "global"


def implicit_line_scope(family: str, template: str) -> str:
    if template in ALWAYS_LOCAL_TEMPLATES or (template in LOCAL_CAPABLE_TEMPLATES and family in LOCAL_IMPLICIT_FAMILIES):
        return "local"
    return "global"

# Map project IDs to exact game base keys and core verbs.
TIERED_CURRENCIES = (
    ("Transmutation", "CurrencyUpgradeToMagic", "transmute"),
    ("Augmentation", "CurrencyAddModToMagic", "augment"),
    ("Regal", "CurrencyUpgradeMagicToRare", "regal"),
    ("Chaos", "CurrencyRerollRare", "chaos"),
    ("Exalted", "CurrencyAddModToRare", "exalt"),
)
CURRENCIES = (
    ("Wisdom", "CurrencyIdentification", "identify"),
    ("Alchemy", "CurrencyUpgradeToRare", "alchemy"),
    ("Annulment", "CurrencyRemoveMod", "annul"),
    ("Divine", "CurrencyModValues", "divine"),
    ("Chance", "CurrencyUpgradeRandomly", "chance"),
    ("LesserJeweller", "CurrencyAddSkillGemSocket3", "jeweller"),
    ("GreaterJeweller", "CurrencyAddSkillGemSocket4", "jeweller"),
    ("PerfectJeweller", "CurrencyAddSkillGemSocket5", "jeweller"),
    ("Regret", "CurrencyPassiveRefund", "regret"),
)
CHARM_TRIGGERS = {
    "Used when you become Frozen": "freeze",
    "Used when you start Bleeding": "bleed",
    "Used when you become Poisoned": "poison",
    "Used when you become Ignited": "ignite",
    "Used when you become Shocked": "shock",
    "Used when you become Stunned": "stun",
    "Used when you are affected by a Slow": "slow",
    "Used when you take Fire damage from a Hit": "fireHit",
    "Used when you take Cold damage from a Hit": "coldHit",
    "Used when you take Lightning damage from a Hit": "lightningHit",
    "Used when you take Chaos damage from a Hit": "chaosHit",
    "Used when you kill a Rare or Unique enemy": "rareOrUniqueKill",
}
CHARM_EFFECTS = {
    "Immune to Freeze": "immuneFreeze",
    "You are Immune to Bleeding": "immuneBleed",
    "Immune to Poison": "immunePoison",
    "Immune to Ignite": "immuneIgnite",
    "Immune to Shock": "immuneShock",
    "Cannot be Stunned": "cannotBeStunned",
    "Your speed is unaffected by Slows": "ignoreSlows",
    "+#% to Fire Resistance": "fireResist",
    "+#% to Cold Resistance": "coldResist",
    "+#% to Lightning Resistance": "lightningResist",
    "+#% to Chaos Resistance": "chaosResist",
    "#% increased Rarity of Items found": "itemRarity",
}


def json_bytes(value: object) -> bytes:
    return (json.dumps(value, ensure_ascii=False, allow_nan=False, indent=2, sort_keys=True) + "\n").encode("utf-8")


def lua_fields(value: dict | None) -> dict:
    return dict(table_fields(value)) if value is not None else {}


def content_id(kind: str, name: str) -> str:
    key = re.sub(r"[^A-Za-z0-9_]", "_", name) if kind == "base" else name
    identifier = f"{kind}.{key}"
    if not key or len(identifier) > 64 or not re.fullmatch(r"[A-Za-z0-9._]+", identifier):
        raise ValueError(f"Invalid content ID {identifier!r}")
    return identifier


def numeric(text: str) -> int | float:
    return float(text) if "." in text else int(text)


def stat_line(text: str) -> dict:
    ranges = []

    def placeholder(match: re.Match) -> str:
        low, high, fixed = match.groups()
        bounds = [numeric(fixed)] * 2 if fixed is not None else [numeric(low), numeric(high)]
        if bounds[0] > bounds[1]:
            raise ValueError(f"Reversed value range in {text!r}")
        ranges.append(bounds)
        return "#"

    return {"template": STAT_VALUE.sub(placeholder, text), "ranges": ranges, "text": text}


@dataclass(frozen=True)
class Base:
    file: str
    name: str
    loaded: bool
    values: dict

    @property
    def kind(self) -> str:
        return self.values["type"]

    @property
    def family(self) -> str | None:
        if self.kind == "Staff" and self.values.get("subType") == "Warstaff":
            return None
        if self.kind == "Jewel" and self.name not in JEWELS:
            return None
        return FAMILIES.get(self.kind)

    @property
    def tags(self) -> frozenset[str]:
        return frozenset(key for key, value in lua_fields(self.values.get("tags")).items() if value)

    @property
    def implicit(self) -> str:
        return self.values.get("implicit", "")

    @property
    def req(self) -> dict:
        fields = lua_fields(self.values.get("req"))
        return {key: fields.get(key, default) for key, default in (("level", 1), ("str", 0), ("dex", 0), ("int", 0))}

    @property
    def armour(self) -> dict:
        return lua_fields(self.values.get("armour"))


def visibility_exclusion(base: Base) -> str | None:
    if base.values.get("hidden") is True:
        return "hidden"
    return next((tag for tag in BASE_EXCLUSION_TAGS if tag in base.tags), None)


def pool_exclusion(base: Base) -> str | None:
    if not base.loaded:
        return "unloaded"
    reason = visibility_exclusion(base)
    if reason:
        return reason
    if base.family is None:
        return "unsupported_family"
    if "runeforged" in base.tags or base.name.startswith("Runeforged "):
        return "runeforged"
    if base.family == "Crossbow" and "Cannot load or fire Ammunition" in base.implicit:
        return "cannot_load_or_fire_ammunition"
    if base.family in WEAPON_FAMILIES:
        weapon = weapon_values(base)
        if not 0 <= weapon["physMin"] <= weapon["physMax"] or weapon["physMax"] == 0:
            return "no_physical_damage"
    if base.family not in ("Amulet", "Ring"):
        return None
    if "variantList" in base.values:
        return "granted_skill_variants"
    if re.search(r"\b(?:Prefix|Suffix) Modifiers? allowed\b", base.implicit):
        return "changes_affix_limits"
    if "Socketed Items" in base.implicit:
        return "depends_on_socketed_items"
    if "Skill Slot" in base.implicit:
        return "adds_skill_slots"
    if "Maximum Quality" in base.implicit:
        return "maximum_quality_ring"
    if base.name == "Ring" and not base.implicit:
        return "empty_ring_declaration"
    return None


def remove_genesis(tags: frozenset[str]) -> frozenset[str]:
    return frozenset(tag for tag in tags if not tag.startswith("genesis_tree_"))


def game_path(table: str) -> str:
    return table + ".datc64.json"


class Sources:
    def __init__(self, pob: Path, game: Path):
        self.pob = InputFiles(pob)
        self.game = game
        self.hashes: dict[str, str] = {}

    def read(self, path: Path, name: str) -> bytes:
        data = path.read_bytes()
        self.hashes[name] = hashlib.sha256(data).hexdigest()
        return data

    def json(self, path: Path, name: str):
        return json.loads(self.read(path, name))

    def table(self, name: str) -> list[dict]:
        path = game_path(name)
        return self.json(self.game / path, f"game/{path}")


def linked_rows(rows: list[dict], key: str) -> dict[str, dict]:
    return {row[key]["Id"]: row for row in rows if row.get(key)}


def indexed_lua_values(table: dict | None) -> list:
    if table is None:
        return []
    return list(table_array(table)) + [value for key, value in table_fields(table) if isinstance(key, int)]


class GameBases:
    def __init__(self, sources: Sources):
        self.sources = sources
        self.by_name: dict[tuple[str, str], list[dict]] = defaultdict(list)
        self.by_id = {}
        for row in sources.table("baseitemtypes"):
            self.by_id[row["Id"]] = row
            if row["ItemClass"]:
                self.by_name[row["Name"], row["ItemClass"]["Id"]].append(row)
        self.korean = {row["Id"]: row["Name"] for row in sources.table("korean/baseitemtypes")}
        self.mods = {row["Id"]: row for row in sources.table("mods")}
        self.armour = linked_rows(sources.table("armourtypes"), "BaseItemType")
        self.attributes = linked_rows(sources.table("attributerequirements"), "BaseItemType")
        self.descriptions: dict[str, list[str]] | None = None

    def implicit_options(self, row: dict) -> list[list[tuple[str, list]]]:
        if self.descriptions is None:
            self.descriptions = defaultdict(list)
            for entry in indexed_lua_values(returned(self.sources.pob, STAT_DESCRIPTION_FILE)):
                stats = indexed_lua_values(field(entry, "stats"))
                languages = indexed_lua_values(entry)
                if len(stats) != 1 or not languages:
                    continue
                english = languages[0]
                self.descriptions[stats[0]].extend(
                    text for option in indexed_lua_values(english)
                    if (text := field(option, "text")) and re.search(r"\{0:\+?d\}", text)
                )
        options = []
        for mod_id in (row["Implicit_Mods"] or {}).get("Ids", []):
            mod = self.mods[mod_id]
            for index in range(1, 9):
                stat = mod[f"Stat{index}"]
                if not stat:
                    continue
                ranges = [mod[f"Stat{index}Value"]]
                options.append([
                    (text.replace("{0:+d}", "+#").replace("{0:d}", "#"), ranges)
                    for text in self.descriptions[stat["Id"]]
                ])
        return options

    def match(self, base: Base) -> dict:
        item_class = "Buckler" if base.kind == "Shield" and "buckler" in base.tags else base.kind
        if base.kind == "Charm":
            item_class = "UtilityFlask"
        candidates = list(self.by_name[base.name, item_class])
        if len(candidates) > 1:
            requirements = base.req
            defence = base.armour

            def match_values(row: dict, index: dict, expected: list[tuple[str, int]]) -> bool:
                values = index.get(row["Id"], {})
                return all(values.get(key, 0) == value for key, value in expected)

            def matches_implicit(row: dict) -> bool:
                lines = [stat_line(line) for line in base.implicit.splitlines() if not line.startswith("Grants Skill:")]
                actual = [(line["template"], line["ranges"]) for line in lines]
                expected = self.implicit_options(row)
                return len(actual) == len(expected) and all(a in e for a, e in zip(actual, expected, strict=True))

            for matches in (
                lambda row: row["DropLevel"] == requirements["level"],
                lambda row: match_values(row, self.attributes, [(f"Req{key.title()}", requirements[key])
                                                                for key in ("str", "dex", "int")]),
                lambda row: match_values(row, self.armour, [(key, numeric_key(defence.get(key, 0)))
                                                            for key in ("Armour", "Evasion", "EnergyShield")]),
                matches_implicit,
            ):
                matching = [row for row in candidates if matches(row)]
                if matching:
                    candidates = matching
                if len(candidates) == 1:
                    break
        if len(candidates) != 1:
            ids = ", ".join(row["Id"] for row in candidates)
            raise ValueError(f"No unambiguous game base for {base.file}: {base.name!r} ({ids or 'no matching name/class'})")
        return candidates[0]


def weapon_values(base: Base) -> dict:
    weapon = lua_fields(base.values.get("weapon"))
    return {key: numeric_key(weapon.get(pob_key, 0)) for key, pob_key in WEAPON_VALUES.items()}


def compile_bases(source_bases: list[Base], game: GameBases) -> tuple[list[dict], list[dict], dict[str, Base]]:
    included, excluded = [], []
    for base in source_bases:
        if reason := pool_exclusion(base):
            excluded.append({"name": base.name, "file": base.file, "type": base.kind, "reason": reason})
        else:
            included.append(base)

    repeated = Counter(base.name for base in included)
    rows, source_by_id = [], {}
    for base in included:
        game_row = game.match(base)
        base_key = base.name
        if repeated[base.name] > 1:
            base_key += "_" + game_row["Id"].rsplit("/", 1)[-1]
        identifier = content_id("base", base_key)
        if identifier in source_by_id:
            raise ValueError(f"Duplicate base content ID {identifier} ({base.file})")
        source_by_id[identifier] = base
        armour = base.armour
        defence = {key: numeric_key(armour.get(pob_key, 0)) for key, (_, pob_key, _) in DEFENCES.items()}
        skyrim_defence = [kind for key, (_, _, kind) in DEFENCES.items() if defence[key] > 0]
        lines = [stat_line(line) for line in base.implicit.splitlines() if line]
        for line in lines:
            line["scope"] = implicit_line_scope(base.family, line["template"])
        if sum(len(line["ranges"]) for line in lines) > 16:
            raise ValueError(f"Too many implicit values on {base.name}")
        row = {
            "id": identifier, "family": base.family, "skyrimDefence": skyrim_defence,
            **defence, "blockChance": numeric_key(armour.get("BlockChance", 0)), **weapon_values(base),
            "req": base.req, "implicitLines": lines, "tags": sorted(remove_genesis(base.tags)),
            "dropLevel": game_row["DropLevel"], "nameKo": game.korean.get(game_row["Id"]) or None,
            "nameEn": game_row["Name"],
        }
        if base.family == "Belt":
            slots = [line["ranges"][0] for line in lines if CHARM_SLOTS.fullmatch(line["text"])]
            if len(slots) != 1:
                raise ValueError(f"Expected one charm slot implicit on {base.name}")
            row["charmSlots"] = slots[0]
        rows.append(row)
    return sorted(rows, key=lambda row: row["id"]), excluded, source_by_id


def best_curve_rows(ordered_bases: list[dict]):
    for level in range(1, 101):
        yield next((base for base in ordered_bases if base["req"]["level"] <= level), None)


def build_curves(bases: list[dict], source_by_id: dict[str, Base]) -> dict:
    grouped = defaultdict(list)
    for base in bases:
        grouped[base["family"]].append(base)

    defence = {}
    for family in DEFENCE_FAMILIES:
        defence[family] = {}
        for key, (_, _, kind) in DEFENCES.items():
            candidates = [base for base in grouped[family] if base["skyrimDefence"] == [kind]]
            candidates.sort(key=lambda base: (-base[key], -base["req"]["level"], base["id"]))
            defence[family][key] = [
                {"baseId": base["id"], "value": base[key]} if base is not None else None
                for base in best_curve_rows(candidates)
            ]

    weapons = {}
    for family in WEAPON_FAMILIES:
        candidates = [
            base for base in grouped[family]
            if base["physMax"] > 0 and not NONPHYSICAL_WEAPON_FIELDS.intersection(
                lua_fields(source_by_id[base["id"]].values.get("weapon"))
            )
        ]
        candidates.sort(key=lambda base: (-(base["physMin"] + base["physMax"]), -base["req"]["level"], base["id"]))
        weapons[family] = [
            {"baseId": base["id"], **{key: base[key] for key in WEAPON_VALUES}, "req": base["req"]}
            if base is not None else None for base in best_curve_rows(candidates)
        ]
    return {"defence": defence, "weapons": weapons}


def compile_curves(bases: list[dict], source_by_id: dict[str, Base], expected: dict) -> tuple[dict, dict]:
    curves = build_curves(bases, source_by_id)
    armour_families = [family for family in DEFENCE_FAMILIES if family != "Shield"]
    if [row["level"] for row in expected["rows"]] != list(range(1, 101)):
        raise ValueError("Expected defence table must contain levels 1 through 100 in order")
    max_differences: dict[str, dict] = {}
    for row in expected["rows"]:
        level = row["level"]
        for key, (_, pob_key, _) in DEFENCES.items():
            points = [curves["defence"][family][key][level - 1] for family in armour_families]
            total = sum(point["value"] for point in points if point is not None)
            previous = row[f"best{pob_key}"]
            if total > previous:
                raise ValueError(f"Defence sum exceeds decision 252 for {key} at level {level}: {total} > {previous}")
            percent = (previous - total) / previous * 100 if previous else 0.0
            if key not in max_differences or percent > max_differences[key]["percent"]:
                max_differences[key] = {"level": level, "decision252": previous, "pool": total, "percent": percent}
    return curves, max_differences


def first_weight(weights: list[tuple[str, int]], tags: frozenset[str]) -> int:
    return next((weight for key, weight in weights if key in tags), 0)


def candidate_rows(table: dict, population: set[frozenset[str]]) -> list[tuple[str, dict, dict]]:
    result = []
    for key, raw_mod in table_fields(table):
        mod = lua_fields(raw_mod)
        if mod["type"] not in MOD_TYPES:
            continue
        weights = list(zip(table_array(mod["weightKey"]), table_array(mod["weightVal"]), strict=True))
        if any(first_weight(weights, tags) > 0 for tags in population):
            result.append((key, raw_mod, mod))
    return result


def summarize_mods(rows: list[tuple[str, dict, dict]]) -> dict:
    group_types: dict[str, set[str]] = defaultdict(set)
    for _, _, mod in rows:
        group_types[mod["group"]].add(mod["type"])
    cross_type = sorted(group for group, types in group_types.items() if len(types) > 1)
    return {"rows": len(rows), "groups": len(group_types), "crossTypeGroups": cross_type,
            "crossTypeGroupCount": len(cross_type)}


def compile_affixes(equipment: list, jewels: list, game: GameBases) -> list[dict]:
    korean_mods = {row["Id"]: row["Name"] for row in game.sources.table("korean/mods")}
    affixes = []
    for domain, mods in (("equipment", equipment), ("jewel", jewels)):
        for name, raw, row in mods:
            name_en = (row.get("affix") or "").strip()
            if not name_en or name_en != (game.mods[name]["Name"] or "").strip():
                raise ValueError(f"PoB affix name differs from the English game table: {name}")
            name_ko = (korean_mods[name] or "").strip() or name_en
            lines = [stat_line(text) for text in table_array(raw)]
            if not lines or sum(len(line["ranges"]) for line in lines) > 32:
                raise ValueError(f"Invalid affix lines on {name}")
            for line in lines:
                line["scope"] = affix_line_scope(row["group"], line["template"])
            affixes.append({
                "id": content_id("affix", name), "nameKo": name_ko, "nameEn": name_en,
                "domain": domain, "type": MOD_TYPES[row["type"]],
                "group": row["group"], "level": row["level"], "weightKey": table_array(row["weightKey"]),
                "weightVal": table_array(row["weightVal"]), "addTags": table_array(row["tags"]) if "tags" in row else [],
                "lines": lines,
            })
    if len({row["id"] for row in affixes}) != len(affixes):
        raise ValueError("Duplicate affix content ID")
    tier = Counter()
    for row in sorted(affixes, key=lambda row: (row["level"], row["id"])):
        key = (row["group"], row["type"])
        tier[key] += 1
        row["tier"] = tier[key]
    return sorted(affixes, key=lambda row: row["id"])


def compile_names(sources: Sources, bases: list[dict]) -> dict:
    active_tags = {tag for base in bases for tag in base["tags"]} | {"default"}
    wordlists = {"ITEM_PREFIX": "rarePrefixes", "ITEM_SUFFIX": "rareSuffixes"}
    names = {key: [] for key in wordlists.values()}
    korean_words = {(row["Wordlist"]["Id"], row["HASH32"]): row["Text2"]
                    for row in sources.table("korean/words")
                    if row.get("Wordlist") and row["Wordlist"]["Id"] in wordlists}
    for row in sources.table("words"):
        wordlist = (row.get("Wordlist") or {}).get("Id")
        if wordlist not in wordlists or not row.get("SpawnWeight_Tags"):
            continue
        # PoE takes the weight of the first tag an item has, so keep the source order and its zero weights.
        # A repeated tag (the source lists trinket twice in some words) can never be reached, so drop it.
        pairs = []
        for tag, weight in zip(row["SpawnWeight_Tags"]["Ids"], row["SpawnWeight_Values"], strict=True):
            if all(tag != seen for seen, _ in pairs):
                pairs.append((tag, weight))
        tags = [tag for tag, _ in pairs]
        # Decision 442. Crossbows share bow suffixes right after the bow tag; a native crossbow weight wins.
        if wordlist == "ITEM_SUFFIX" and "crossbow" not in tags:
            bow = next((index for index, (tag, weight) in enumerate(pairs) if tag == "bow" and weight > 0), None)
            if bow is not None:
                pairs.insert(bow + 1, ("crossbow", pairs[bow][1]))
        weights = [[tag, weight] for tag, weight in pairs if tag in active_tags]
        if not any(weight > 0 for _, weight in weights):
            continue
        text_en = row["Text"].strip()
        text_ko = korean_words[wordlist, row["HASH32"]].strip()
        if not text_en or not text_ko:
            raise ValueError(f"Empty rare name word: {wordlist} {row['HASH32']}")
        names[wordlists[wordlist]].append({"textKo": text_ko, "textEn": text_en, "spawnWeights": weights})

    format_ids = {"magicPrefix": "MagicNamePrefix", "magicSuffix": "MagicNameSuffix",
                  "magicPrefixSuffix": "MagicNamePrefixSuffix", "rareTwoWord": "RareNameFormat2Words"}
    names["formats"] = {}
    tables = [{row["Id"]: row["Text"].strip() for row in sources.table(table) if row["Id"] in format_ids.values()}
              for table in ("korean/clientstrings", "clientstrings")]
    for key, source_id in format_ids.items():
        ko, en = (table[source_id] for table in tables)
        if key == "rareTwoWord":
            # D1: words in the pack no longer carry the source's leading spaces.
            ko = en = "{0} {1}"
        names["formats"][key] = {"textKo": ko, "textEn": en}
    return names


def read_selection(selection: dict) -> dict[tuple[str, str], dict]:
    """Selection rows are keyed by (line template, local/global scope)."""
    entries = {}
    for row in selection["entries"]:
        template = row["template"]
        scope = row.get("scope")
        if scope not in ("local", "global"):
            raise ValueError(f"Invalid affix selection scope for {template!r}")
        key = (template, scope)
        if key in entries:
            raise ValueError(f"Duplicate affix selection entry {template!r} ({scope})")
        status = row["status"]
        if status not in SELECTION_STATUSES:
            raise ValueError(f"Invalid affix selection status for {template!r}: {status!r}")
        if status == "implemented" and not all(
            isinstance(row.get(field), str) and row[field].strip() for field in ("statKey", "test")
        ):
            raise ValueError(f"Implemented affix selection requires statKey, scope and test for {template!r}")
        if status in ("not_applicable", "skipped") and not (
            isinstance(row.get("reason"), str) and row["reason"].strip()
        ):
            raise ValueError(f"Affix selection status {status} requires a reason for {template!r}")
        entries[key] = row
    return entries


def check_line_scopes(affixes: list[dict], game: "GameBases") -> None:
    """The scope rule must match the game's local_ stat ids wherever a row has one line and one stat."""
    for row in affixes:
        mod = game.mods.get(row["id"].removeprefix("affix."), {})
        stats = [mod[f"Stat{i}"]["Id"] for i in range(1, 9) if mod.get(f"Stat{i}")]
        if len(row["lines"]) == len(stats) == 1:
            expected = "local" if stats[0].startswith("local_") else "global"
            if row["lines"][0]["scope"] != expected:
                raise ValueError(f"Line scope rule disagrees with game stat {stats[0]} on {row['id']}")


class KoreanLines:
    """Korean text of item lines from the game client. Rolled values are written {0}, {1}, ..."""

    GRANTED_SKILL = re.compile(r"Grants Skill: (Level # )?(.+)")

    def __init__(self, sources: Sources, stat_descriptions: Path):
        if not stat_descriptions.is_file():
            raise ValueError(f"Client stat descriptions not found: {stat_descriptions} (--stat-descriptions)")
        self.descriptions = csd_templates(sources.read(stat_descriptions, "game/stat_descriptions.csd"))
        strings = {row["Id"]: row["Text"] for row in sources.table("korean/clientstrings")}
        self.granted = {levelled: re.sub(r"<underline>\{\{(.*)\}\}", r"\1", strings[key]) for levelled, key in
                        ((True, "ItemDisplayGrantedSkill"), (False, "ItemDisplayGrantedSkillNoScaling"))}
        korean = {row["Id"]: row["DisplayedName"] for row in sources.table("korean/activeskills")}
        self.skills = defaultdict(set)
        for row in sources.table("activeskills"):
            # A skill without a Korean name keeps the English line.
            if name := game_display_text(korean.get(row["Id"]) or ""):
                self.skills[row["DisplayedName"]].add(name)

    def translate(self, template: str) -> str | None:
        if match := self.GRANTED_SKILL.fullmatch(template):
            names = self.skills.get(match[2], set())
            if len(names) != 1:
                return None
            # The client string puts the skill at {0} and its level at {1}.
            return self.granted[bool(match[1])].replace("{0}", next(iter(names))).replace("{1}", "{0}")
        return korean_template(template, self.descriptions)


def make_draft(bases: list[dict], affixes: list[dict], existing: dict[tuple[str, str], dict]) -> dict:
    users, groups = defaultdict(set), defaultdict(set)
    implicit_count = Counter()
    for row in affixes:
        for line in row["lines"]:
            key = (line["template"], line["scope"])
            users[key].add(row["id"])
            groups[key].add(row["group"])
    for base in bases:
        implicit_count.update({(line["template"], line["scope"]) for line in base["implicitLines"]})
    entries = []
    for key in sorted(users.keys() | implicit_count.keys() | existing.keys()):
        template, scope = key
        counts = {"affixCount": len(users[key]), "groups": sorted(groups[key]), "implicitBaseCount": implicit_count[key]}
        if key in existing:
            entries.append({**existing[key], **counts})
            continue
        entries.append({
            "template": template, "scope": scope, **counts, "status": "pending", "reason": "",
            "statKey": None, "test": None,
        })
    return {"entries": entries}


def compile_currencies(sources: Sources, game: GameBases) -> list[dict]:
    currency = linked_rows(sources.table("currencyitems"), "BaseItemType")
    tiered = linked_rows(sources.table("tieredcurrency"), "BaseItemType")
    rows = []
    source_keys = [(name, key, action, 1) for name, key, action in CURRENCIES]
    source_keys.extend((name + suffix, key + suffix, action, tier)
                       for name, key, action in TIERED_CURRENCIES
                       for tier, suffix in enumerate(("", "2", "3"), start=1))
    for name, key, action, tier in source_keys:
        game_id = f"Metadata/Items/Currency/{key}"
        base = game.by_id[game_id]
        row = {
            "id": content_id("currency", name), "action": action, "baseItemTypeId": game_id,
            "dropLevel": base["DropLevel"], "stackSize": currency[game_id]["StackSize"],
            "nameKo": game.korean.get(game_id) or None, "nameEn": base["Name"],
        }
        if tier > 1:
            tier_row = tiered[game_id]
            if tier_row["Tier"] != tier:
                raise ValueError(f"Unexpected tier for {game_id}")
            row["minModLevel"] = tier_row["MinimumModLevel"]
        if action == "jeweller":
            row["targetSockets"] = int(key[-1])
        rows.append(row)
    return sorted(rows, key=lambda row: row["id"])


def compile_charms(sources: Sources, source_bases: list[Base], game: GameBases) -> tuple[list[dict], list[dict]]:
    charms = [row for row in source_bases if row.loaded and row.kind == "Charm"]
    if not charms:
        path = Path("Data/Bases/flask.lua")
        statements = parse(sources.pob.lua(path), path.as_posix())
        bases = (Base(row["file"], row["key"], True, lua_fields(row["value"]))
                 for row in assignments(statements, path, "itemBases"))
        charms = [row for row in bases if row.kind == "Charm"]

    rows = []
    excluded = []
    for base in charms:
        if not base.name.endswith(" Charm"):
            raise ValueError(f"Unexpected charm name: {base.name!r}")
        identifier = content_id("charm", base.name.removesuffix(" Charm"))
        if base.name == "Cleansing Charm" and base.implicit == "Used when you become Cursed":
            excluded.append({"id": identifier, "nameEn": base.name, "reason": "Decision 354: curse immunity excluded"})
            continue
        trigger = CHARM_TRIGGERS.get(base.implicit)
        if trigger is None:
            raise ValueError(f"Unknown charm implicit for {base.name}: {base.implicit!r}")

        charm = lua_fields(base.values["charm"])
        buffs = indexed_lua_values(charm["buff"])
        if len(buffs) != 1 or not isinstance(buffs[0], str):
            raise ValueError(f"Expected one charm buff sentence for {base.name}")
        buff = buffs[0]
        for template, kind in CHARM_EFFECTS.items():
            if match := re.fullmatch(re.escape(template).replace(r"\#", f"({NUMBER})"), buff):
                effect = {"kind": kind, "value": numeric(match[1]) if match.groups() else 0}
                break
        else:
            raise ValueError(f"Unknown charm buff for {base.name}: {buff!r}")

        game_id = game.match(base)["Id"]
        rows.append({
            "id": identifier, "nameEn": base.name, "nameKo": game.korean.get(game_id) or None,
            "baseItemTypeId": game_id, "dropLevel": lua_fields(base.values["req"])["level"], "trigger": trigger,
            "durationSec": numeric_key(charm["duration"]), "chargesUsed": charm["chargesUsed"],
            "chargesMax": charm["chargesMax"], "buffText": buff, "effect": effect,
        })
    if len(rows) != 12:
        raise ValueError(f"Expected 12 charms, got {len(rows)}")
    if len({row["id"] for row in rows}) != len(rows):
        raise ValueError("Duplicate charm IDs")
    return sorted(rows, key=lambda row: row["id"]), excluded


def validate_drop_weights(rules: dict, key: str, rows: list[dict]) -> None:
    weights = rules.get(key)
    if (not isinstance(weights, dict)
            or set(weights) != {row["id"] for row in rows}
            or not all(type(weight) is int and 0 <= weight <= 0xFFFFFFFF for weight in weights.values())
            or not any(weights.values())):
        raise ValueError(f"{key} must cover all item IDs with non-negative u32 weights and at least one positive weight")


def compile_items(
    raw: Path = DEFAULT_RAW, pob: Path = DEFAULT_POB, game_tables: Path = DEFAULT_GAME_TABLES,
    affix_path: Path = AFFIXES_PATH, rules_path: Path = RULES_PATH, *, write_draft: bool = False,
    stat_descriptions: Path = DEFAULT_STAT_DESCRIPTIONS,
) -> tuple[dict, dict]:
    sources = Sources(pob, game_tables)
    raw_meta = sources.json(raw / "meta.json", "raw/meta.json")
    if (raw_meta["game"], raw_meta["gameVersion"], raw_meta["pobVersion"]) != ("poe2", "0.5", "0.23.1"):
        raise ValueError("PoE2 0.5 raw pack from PoB 0.23.1 required")
    manifest = ET.fromstring(sources.pob.read(Path("manifest.xml")))
    version = manifest.find("Version")
    if version is None or version.get("number") != raw_meta["pobVersion"]:
        raise ValueError("PoB distribution and raw pack versions differ")
    manifest_hashes = {entry.attrib["name"].replace("\\", "/"): entry.attrib["sha1"]
                       for entry in manifest.findall("File") if "sha1" in entry.attrib}
    sources_json = sources.json(raw / "bases.json", "raw/bases.json")
    source_bases = [Base(row["file"], row["key"], row["loaded"], lua_fields(row["value"])) for row in sources_json]
    mods = sources.json(raw / "mods.json", "raw/mods.json")
    for name in sorted({row.file for row in source_bases} | {"Data/ModItem.lua", "Data/ModJewel.lua"}):
        sources.pob.read(Path(name))

    game = GameBases(sources)
    bases, excluded, source_by_id = compile_bases(source_bases, game)
    rarity = {row["Id"]: tuple(row[key] for key in ("MinMods", "MaxMods", "MaxPrefix", "MaxSuffix"))
              for row in sources.table("rarity")}
    if any(rarity[key] != limits for key, limits in RARITY_LIMITS.items()):
        raise ValueError("Game rarity limits differ from PoE2 equipment roll rules")
    populations = {jewel: {frozenset(row["tags"]) for row in bases if (row["family"] == "Jewel") == jewel}
                   for jewel in (False, True)}
    equipment = candidate_rows(mods["ModItem"], populations[False])
    jewels = candidate_rows(mods["ModJewel"], populations[True])
    # The reference denominator counts the wider raw equipment declarations, including
    # TrapTool rows that the PoB loader omits. The identification pool uses loaded rows.
    broad_tags = {remove_genesis(base.tags) for base in source_bases
                  if base.kind not in NON_EQUIPMENT and not visibility_exclusion(base)}
    broad_equipment = candidate_rows(mods["ModItem"], broad_tags)
    affixes = compile_affixes(equipment, jewels, game)
    names = compile_names(sources, bases)
    mod_tables = {"ModItem": summarize_mods(equipment), "ModJewel": summarize_mods(jewels),
                  "broadModItem": summarize_mods(broad_equipment), "combinedAffixes": summarize_mods(equipment + jewels)}

    expected = sources.json(EXPECTED_DEFENCE, "data/poe2/expected-defense-0.5.json")
    curves, defence_differences = compile_curves(bases, source_by_id, expected)
    rules = sources.json(rules_path, "data/poe2/item-rules.json")
    currencies = compile_currencies(sources, game)
    charms, excluded_charms = compile_charms(sources, source_bases, game)
    validate_drop_weights(rules, "currencyDropWeights", currencies)
    validate_drop_weights(rules, "charmDropWeights", charms)
    for name, sha256 in sources.pob.sha256.items():
        if name in raw_meta["sourceSha256"] and raw_meta["sourceSha256"][name] != sha256:
            raise ValueError(f"PoB file differs from raw pack provenance: {name}")

    selection_key = "data/poe2/item-affixes.json"
    if write_draft:
        old = read_selection(sources.json(affix_path, selection_key)) if affix_path.is_file() else {}
        write_atomic(affix_path, json_bytes(make_draft(bases, affixes, old)))
    selection = read_selection(sources.json(affix_path, selection_key))
    check_line_scopes(affixes, game)
    korean = KoreanLines(sources, stat_descriptions)
    korean_lines = {}
    for lines in ([base["implicitLines"] for base in bases] + [affix["lines"] for affix in affixes]):
        for line in lines:
            template = line["template"]
            if template not in korean_lines:
                korean_lines[template] = korean.translate(template)
            if korean_lines[template]:
                line["templateKo"] = korean_lines[template]
            review = selection.get((template, line["scope"]), {})
            if review.get("status") == "implemented":
                line["statKey"] = review["statKey"]
    templates_by_group = defaultdict(set)
    for row in affixes:
        key = (row["group"], row["type"], row["domain"])
        templates_by_group[key].update((line["template"], line["scope"]) for line in row["lines"])
    rollable_groups = {
        key for key, templates in templates_by_group.items()
        if all(selection.get(line_key, {}).get("status") == "implemented" for line_key in templates)
    }
    for row in affixes:
        row["rollable"] = (row["group"], row["type"], row["domain"]) in rollable_groups

    meta = {
        "schema": "skyrimpoe.items", "schemaVersion": 5, "game": "poe2", "gameVersion": "0.5",
        "pobVersion": raw_meta["pobVersion"], "contentGeneration": 1, "extractorVersion": "compile_items_poe2/1",
        "sourceSha256": {**sources.pob.sha256, **sources.hashes},
        "pobManifestSha1": {name: manifest_hashes[name] for name in sources.pob.sha256 if name in manifest_hashes},
    }
    pack = {"meta": meta, "bases": bases, "curves": curves, "affixes": affixes, "currencies": currencies,
            "charms": charms, "rules": rules, "names": names}
    report = {
        "modCandidates": mod_tables,
        "baseCountsByFamily": dict(Counter(row["family"] for row in bases)),
        "excludedBases": excluded,
        "excludedCharms": excluded_charms,
        "missingKoreanNames": [row["id"] for row in bases + currencies + charms if row["nameKo"] is None],
        "missingKoreanLines": sorted(template for template, text in korean_lines.items() if text is None),
        "maxDefenceDifferenceFromDecision252": defence_differences,
    }
    return pack, report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--raw", type=Path, default=DEFAULT_RAW)
    parser.add_argument("--pob", type=Path, default=DEFAULT_POB)
    parser.add_argument("--game-tables", type=Path, default=DEFAULT_GAME_TABLES)
    parser.add_argument("--stat-descriptions", type=Path, default=DEFAULT_STAT_DESCRIPTIONS)
    parser.add_argument("--affixes", type=Path, default=AFFIXES_PATH)
    parser.add_argument("--rules", type=Path, default=RULES_PATH)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--write-affix-draft", action="store_true", help="Add newly discovered templates to the selection file")
    args = parser.parse_args(argv)
    try:
        pack, report = compile_items(args.raw, args.pob, args.game_tables, args.affixes, args.rules,
                                     write_draft=args.write_affix_draft, stat_descriptions=args.stat_descriptions)
        write_atomic(args.out, json_bytes(pack))
        if args.report:
            write_atomic(args.report, json_bytes(report))
        for table, counts in report["modCandidates"].items():
            print(f"{table}: {counts['rows']} rows / {counts['groups']} groups / "
                  f"{counts['crossTypeGroupCount']} cross-type groups")
        for key, difference in report["maxDefenceDifferenceFromDecision252"].items():
            print(f"{key} maximum reduction from decision 252: {difference['percent']:.2f}% at level {difference['level']}")
    except (OSError, ValueError, KeyError, TypeError, ET.ParseError) as error:
        parser.exit(1, f"Item pack compilation failed: {error}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
