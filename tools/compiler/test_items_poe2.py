"""Check the generation-1 item compiler against the PoE2 0.5 source data."""

from dataclasses import replace
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace

import pytest

from compile_items_poe2 import (
    AFFIXES_PATH, DEFAULT_GAME_TABLES, DEFAULT_OUT, DEFAULT_POB, DEFAULT_RAW, EXPECTED_DEFENCE, ROOT, RULES_PATH,
    Base, GameBases, Sources, compile_affixes, compile_bases, compile_charms, compile_items, compile_names,
    game_path, json_bytes, lua_fields,
    read_selection, stat_line,
)

ANSWER_PATH = ROOT / "data/poe2/answers/p5.json"


def test_name_compiler_uses_localized_tables_and_trims_tokens(tmp_path):
    words = [
        {"Wordlist": {"Id": "ITEM_PREFIX"}, "HASH32": 1, "Text": " Bright ",
         "SpawnWeight_Tags": {"Ids": ["weapon", "inactive", "default"]}, "SpawnWeight_Values": [4, 2, 0]},
        {"Wordlist": {"Id": "ITEM_SUFFIX"}, "HASH32": 2, "Text": "  Heart ",
         "SpawnWeight_Tags": {"Ids": ["bow"]}, "SpawnWeight_Values": [3]},
        {"Wordlist": {"Id": "ITEM_SUFFIX"}, "HASH32": 3, "Text": "Wood",
         "SpawnWeight_Tags": {"Ids": ["bow", "crossbow"]}, "SpawnWeight_Values": [4, 9]},
        {"Wordlist": {"Id": "ITEM_SUFFIX"}, "HASH32": 4, "Text": "Ward",
         "SpawnWeight_Tags": {"Ids": ["weapon", "bow", "weapon", "default"]}, "SpawnWeight_Values": [0, 5, 7, 0]},
        {"Wordlist": {"Id": "ITEM_SUFFIX"}, "HASH32": 5, "Text": "Void",
         "SpawnWeight_Tags": {"Ids": ["weapon", "default"]}, "SpawnWeight_Values": [0, 0]},
    ]
    formats = [{"Id": name, "Text": text} for name, text in (
        ("MagicNamePrefix", " {1} {0} "), ("MagicNameSuffix", " {0} {1} "),
        ("MagicNamePrefixSuffix", " {1} {0} {2} "), ("RareNameFormat2Words", "{0}{1}"),
    )]
    tables = {
        "words": words,
        "korean/words": [{**row, "Text2": name} for row, name in zip(words, (" 빛나는 ", " 중심부", "나무", "수호", "공허"), strict=True)],
        "clientstrings": formats,
        "korean/clientstrings": [{**formats[0], "Text": "{0} {1}"}, *formats[1:]],
        "korean/mods": [{"Id": "Jewel", "Name": " 호응하는 "}, {"Id": "Gear", "Name": " "}],
    }
    for name, rows in tables.items():
        path = tmp_path / game_path(name)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(json_bytes(rows))
    sources = Sources(tmp_path, tmp_path)
    names = compile_names(sources, [{"tags": ["weapon", "bow", "crossbow"]}])
    assert names["formats"]["magicPrefix"] == {"textKo": "{0} {1}", "textEn": "{1} {0}"}
    assert names["formats"]["rareTwoWord"] == {"textKo": "{0} {1}", "textEn": "{0} {1}"}
    # Source order and zero weights survive; a repeated tag and a word with no positive weight do not.
    assert names["rarePrefixes"] == [
        {"textKo": "빛나는", "textEn": "Bright", "spawnWeights": [["weapon", 4], ["default", 0]]}]
    assert names["rareSuffixes"] == [
        {"textKo": "중심부", "textEn": "Heart", "spawnWeights": [["bow", 3], ["crossbow", 3]]},
        {"textKo": "나무", "textEn": "Wood", "spawnWeights": [["bow", 4], ["crossbow", 9]]},
        {"textKo": "수호", "textEn": "Ward",
         "spawnWeights": [["weapon", 0], ["bow", 5], ["crossbow", 5], ["default", 0]]},
    ]
    game = SimpleNamespace(sources=sources, mods={"Jewel": {"Name": "Resonating"}, "Gear": {"Name": "Bright"}})
    raw = {"$table": {"array": ["+1 to Strength"]}}
    mod = {"group": "Strength", "type": "Suffix", "level": 1,
           "weightKey": {"$table": {"array": ["default"]}}, "weightVal": {"$table": {"array": [1]}}}
    affixes = compile_affixes([("Gear", raw, {**mod, "affix": " Bright "})],
                              [("Jewel", raw, {**mod, "affix": "Resonating"})], game)
    assert [(row["nameKo"], row["nameEn"]) for row in affixes] == [("Bright", "Bright"), ("호응하는", "Resonating")]
    assert sources.hashes.keys() == {f"game/{game_path(name)}" for name in tables}
    with pytest.raises(ValueError, match="differs from the English game table"):
        compile_affixes([("Gear", raw, {**mod, "affix": "Wrong"})], [], game)


def test_compiled_name_pools_and_provenance(pack):
    affixes = {row["id"]: row for row in pack["affixes"]}
    assert len(affixes) == 1235
    assert all(row[key] and row[key] == row[key].strip() for row in affixes.values() for key in ("nameKo", "nameEn"))
    resonating = affixes["affix.JewelArmourBreakDuration"]
    assert (resonating["nameKo"], resonating["nameEn"]) == ("호응하는", "Resonating")
    names = pack["names"]
    prefixes, suffixes = names["rarePrefixes"], names["rareSuffixes"]
    assert (len(prefixes), len(suffixes)) == (76, 213)
    assert names["formats"]["rareTwoWord"] == {"textKo": "{0} {1}", "textEn": "{0} {1}"}
    assert all(row[key] and row[key] == row[key].strip() for row in prefixes + suffixes for key in ("textKo", "textEn"))
    def tag_weight(word, base):
        return next((weight for tag, weight in word["spawnWeights"] if tag != "default" and tag in base["tags"]), 0)

    for word in prefixes + suffixes:
        tags = [tag for tag, _ in word["spawnWeights"]]
        assert len(set(tags)) == len(tags) and any(weight > 0 for _, weight in word["spawnWeights"])
    for base in (row for row in pack["bases"] if row["family"] == "Crossbow"):
        assert sum(tag_weight(word, base) > 0 for word in prefixes) == 68
        assert sum(tag_weight(word, base) > 0 for word in suffixes) == 24
    assert sum(any(tag == "crossbow" for tag, _ in word["spawnWeights"]) for word in suffixes) == 24
    hashes = pack["meta"]["sourceSha256"]
    assert {f"game/{locale}{table}.datc64.json" for locale in ("", "korean/")
            for table in ("mods", "words", "clientstrings")} | {"Data/ModItem.lua", "Data/ModJewel.lua"} <= hashes.keys()


@pytest.fixture(scope="module")
def inputs():
    paths = [DEFAULT_RAW / name for name in ("meta.json", "bases.json", "mods.json")]
    paths.extend(DEFAULT_POB / name for name in ("manifest.xml", "Data/Bases/flask.lua"))
    paths.extend(DEFAULT_GAME_TABLES / game_path(name) for name in (
        "baseitemtypes", "korean/baseitemtypes", "armourtypes", "attributerequirements",
        "mods", "korean/mods", "words", "korean/words", "clientstrings", "korean/clientstrings",
        "rarity", "currencyitems", "tieredcurrency",
    ))
    if missing := [path.name for path in paths if not path.is_file()]:
        pytest.skip(f"Local PoE2 item sources are missing: {', '.join(missing)}")


@pytest.fixture(scope="module")
def output_directory(inputs):
    build = ROOT / "build"
    build.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="pytest-p5-items-", dir=build) as temporary:
        yield Path(temporary)


def invoke_compiler(out, report, *extra):
    command = [sys.executable, "-I", "-B", str(ROOT / "tools/compiler/compile_items_poe2.py"),
               "--out", str(out), "--report", str(report), *map(str, extra)]
    completed = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
    assert completed.returncode == 0, completed.stderr
    return completed.stdout


@pytest.fixture(scope="module")
def compiled(output_directory):
    output = output_directory / "items.json"
    report_path = output_directory / "report.json"
    stdout = invoke_compiler(output, report_path)
    return output, report_path, stdout


@pytest.fixture(scope="module")
def pack(compiled):
    return json.loads(compiled[0].read_bytes())


@pytest.fixture(scope="module")
def report(compiled):
    return json.loads(compiled[1].read_bytes())


def test_byte_identical_cli_regeneration(compiled, output_directory):
    output, report, stdout = compiled
    regenerated = output_directory / "items-again.json"
    regenerated_report = output_directory / "report-again.json"
    assert invoke_compiler(regenerated, regenerated_report) == stdout
    assert regenerated.read_bytes() == output.read_bytes()
    assert regenerated.read_bytes() == DEFAULT_OUT.read_bytes()
    assert regenerated_report.read_bytes() == report.read_bytes()
    assert b"\r\n" not in output.read_bytes()


def test_pack_contract_and_candidate_denominators(pack, report, compiled):
    meta = pack["meta"]
    assert (meta["schema"], meta["schemaVersion"], meta["contentGeneration"]) == ("skyrimpoe.items", 5, 1)
    assert (meta["game"], meta["gameVersion"], meta["pobVersion"]) == ("poe2", "0.5", "0.23.1")
    assert {"raw/bases.json", "raw/mods.json", "game/baseitemtypes.datc64.json"} <= meta["sourceSha256"].keys()
    assert "Data/ModCharm.lua" not in meta["sourceSha256"]
    counts = report["modCandidates"]
    # Excluding Trarthan Cannon removes ten rows in its three grenade-only groups.
    # The historical count comes from the wider set of eligible raw declarations.
    assert (counts["ModItem"]["rows"], counts["ModItem"]["groups"]) == (1075, 158)
    assert counts["ModJewel"]["rows"] == 160
    assert (counts["broadModItem"]["rows"], counts["broadModItem"]["groups"]) == (1377, 187)
    assert counts["ModItem"]["crossTypeGroupCount"] == 0
    assert counts["ModJewel"]["crossTypeGroupCount"] == 0
    assert counts["combinedAffixes"]["crossTypeGroups"] == ["MovementVelocity"]
    assert "ModItem: 1075 rows / 158 groups" in compiled[2]
    assert "broadModItem: 1377 rows / 187 groups" in compiled[2]
    ids = [row["id"] for row in pack["affixes"]]
    assert len(ids) == len(set(ids)) == 1235
    # The reviewed vocabulary list (data/poe2/item-affixes.json) makes these rows rollable.
    rollable = [row for row in pack["affixes"] if row["rollable"]]
    assert len(rollable) == 1029
    assert len({(row["group"], row["type"], row["domain"]) for row in rollable}) == 231
    assert not report["missingKoreanNames"]
    # Accuracy has two Korean names, and the line cannot roll (decision 207).
    assert report["missingKoreanLines"] == ["#% increased Accuracy Rating"]


def test_item_lines_use_the_game_client_korean_text(pack):
    lines = {line["template"]: line.get("templateKo") for row in pack["affixes"] for line in row["lines"]}
    assert lines["Leeches #% of Physical Damage as Life"] == "물리 공격 피해의 {0}%를 생명력으로 흡수"
    assert lines["Adds # to # Cold damage to Attacks"] == "공격 시 냉기 피해 {0}~{1} 추가"
    assert lines["+# to maximum Life"] == "생명력 최대치 +{0}"
    implicit = {line["template"]: line.get("templateKo") for row in pack["bases"] for line in row["implicitLines"]}
    assert implicit["Grants Skill: Raise Shield"] == "스킬 부여: 방패 올리기"
    assert implicit["Grants Skill: Level # Firebolt"] == "스킬 부여: {0}레벨 화염 화살"


def test_life_affix_tiers_and_jewel_levels(pack):
    life = sorted((row for row in pack["affixes"] if row["group"] == "IncreasedLife"), key=lambda row: row["tier"])
    assert [row["id"] for row in life] == [f"affix.IncreasedLife{tier}" for tier in range(1, 14)]
    assert [row["tier"] for row in life] == list(range(1, 14))
    assert [row["level"] for row in life] == [1, 6, 16, 24, 33, 38, 46, 54, 60, 65, 70, 75, 80]
    assert all(row["type"] == "prefix" and row["domain"] == "equipment" for row in life)
    assert {row["level"] for row in pack["affixes"] if row["domain"] == "jewel"} == {1}


def test_identification_pool_exclusions_and_belt_slots(pack, report):
    bases = {row["id"]: row for row in pack["bases"]}
    by_name = {row["nameEn"] for row in bases.values()}
    assert {row["family"] for row in bases.values()} == {
        "OneHandMelee", "TwoHandMelee", "Bow", "Crossbow", "Staff", "Shield", "Helmet",
        "Body", "Gloves", "Boots", "Amulet", "Ring", "Belt", "Jewel",
    }
    assert {row["nameEn"] for row in bases.values() if row["family"] == "Jewel"} == {"Ruby", "Emerald", "Sapphire"}
    assert "Withered Wand" not in by_name and "Golden Obi" not in by_name
    assert bases["base.Wooden_Buckler"]["family"] == "Shield"
    assert bases["base.Wooden_Buckler"]["skyrimDefence"] == ["light"]
    assert bases["base.Rawhide_Belt"]["charmSlots"] == [1, 3]
    assert bases["base.Stalking_Belt"]["charmSlots"] == [1, 1]
    assert all(not tag.startswith("genesis_tree_") for row in bases.values() for tag in row["tags"])
    assert all("runeforged" not in row["tags"] and not row["nameEn"].startswith("Runeforged ") for row in bases.values())
    for row in bases.values():
        if row["family"] in ("OneHandMelee", "TwoHandMelee", "Bow", "Crossbow"):
            assert row["physMin"] > 0 and row["physMax"] >= row["physMin"]
    excluded = {row["name"]: row["reason"] for row in report["excludedBases"]}
    for name, reason in {
        "Lament Amulet": "granted_skill_variants", "Dusk Amulet": "changes_affix_limits",
        "Corona Amulet": "depends_on_socketed_items", "Unset Ring": "adds_skill_slots",
        "Breach Ring": "maximum_quality_ring", "Ring": "empty_ring_declaration",
        "Trarthan Cannon": "cannot_load_or_fire_ammunition", "Runeforged Morning Star": "runeforged",
    }.items():
        assert name not in by_name
        assert excluded[name] == reason


def test_duplicate_declarations_are_matched_to_game_bases(pack):
    bases = {row["id"]: row for row in pack["bases"]}
    rings = {row["id"]: row["implicitLines"][0]["template"] for row in bases.values() if row["nameEn"] == "Two-Stone Ring"}
    assert rings == {
        "base.Two_Stone_Ring_FourRing13a": "+#% to Fire and Cold Resistances",
        "base.Two_Stone_Ring_FourRing13b": "+#% to Fire and Lightning Resistances",
        "base.Two_Stone_Ring_FourRing13c": "+#% to Cold and Lightning Resistances",
    }
    for key, level, evasion in (
        ("Ascetic_Garb_FourBodyDexInt1Cruel", 45, 176), ("Ascetic_Garb_FourBodyDexInt8", 51, 197),
        ("Ornate_Buckler_FourShieldDex11", 52, 120), ("Ornate_Buckler_FourShieldDex3Endgame", 65, 148),
    ):
        row = bases[f"base.{key}"]
        assert (row["req"]["level"], row["dropLevel"], row["evasion"]) == (level, level, evasion)


def test_true_duplicate_base_fails(inputs):
    raw_bases = json.loads((DEFAULT_RAW / "bases.json").read_bytes())
    source, = (row for row in raw_bases if row["key"] == "Rawhide Belt")
    base = Base(source["file"], source["key"], source["loaded"], lua_fields(source["value"]))
    game = GameBases(Sources(DEFAULT_POB, DEFAULT_GAME_TABLES))
    with pytest.raises(ValueError, match=r"Duplicate base content ID base\.Rawhide_Belt_FourBelt1"):
        compile_bases([base, base], game)
    rows, _, _ = compile_bases([base, replace(base, values={**base.values, "hidden": True})], game)
    assert [row["id"] for row in rows] == ["base.Rawhide_Belt"]


def test_armour_curves_match_no_runeforged_baseline_by_level(pack, report):
    curves = pack["curves"]["defence"]
    original = json.loads(EXPECTED_DEFENCE.read_bytes())["rows"]
    revised = json.loads(ANSWER_PATH.read_bytes())["defenceSums"]
    assert [row["level"] for row in original] == [row["level"] for row in revised] == list(range(1, 101))
    for old, new in zip(original, revised, strict=True):
        for key in ("armour", "evasion", "energyShield"):
            points = [curves[family][key][new["level"] - 1] for family in ("Body", "Helmet", "Gloves", "Boots")]
            total = sum(point["value"] for point in points if point is not None)
            expected_key = f"best{key[0].upper()}{key[1:]}"
            assert total == new[expected_key] <= old[expected_key]
    differences = report["maxDefenceDifferenceFromDecision252"]
    assert differences["armour"] == {
        "level": 68, "decision252": 1326, "pool": 1301, "percent": pytest.approx(100 * 25 / 1326),
    }
    assert differences["evasion"]["percent"] == differences["energyShield"]["percent"] == 0


def test_curves_match_independent_p5_answers(pack):
    answers = json.loads(ANSWER_PATH.read_bytes())
    cases = answers["curveCases"]
    assert [case["level"] for case in cases] == [1, 20, 38, 65, 80, 100]
    for case in cases:
        index = case["level"] - 1
        defence = {family: {key: values[index] for key, values in curves.items()}
                   for family, curves in pack["curves"]["defence"].items()}
        weapons = {family: rows[index] for family, rows in pack["curves"]["weapons"].items()}
        assert defence == case["defence"]
        assert weapons == case["weapons"]
    assert all(point is None for point in pack["curves"]["defence"]["Shield"]["energyShield"])


def test_real_candidate_inputs_overlap_independent_p5_answers(pack):
    answers = json.loads(ANSWER_PATH.read_bytes())
    bases = {row["id"]: row for row in pack["bases"]}
    affixes = {row["id"]: row for row in pack["affixes"]}
    base_fields = ("id", "tags", "family", "req", "skyrimDefence", "armour", "evasion", "energyShield",
                   "blockChance", "physMin", "physMax", "critChance", "attackRate")
    affix_fields = ("id", "type", "domain", "group", "level", "weightKey", "weightVal", "addTags", "lines")
    cases = {case["name"]: case for case in answers["candidateCases"] if not case.get("synthetic")}
    assert {"ring-below-fire-resistance-tier", "ring-at-fire-resistance-tier",
            "staff-without-dynamic-tags", "staff-blocked-by-first-key"} <= cases.keys()
    for name, case in cases.items():
        base_id = case["baseId"]
        for field in base_fields:
            assert bases[base_id][field] == answers["bases"][base_id][field], (name, base_id, field)
        assert set(case["affixIds"]) <= affixes.keys(), name
        for affix_id in case["affixIds"]:
            for field in affix_fields:
                ours = affixes[affix_id][field]
                if field == "lines":  # The compiler adds these annotations.
                    ours = [{key: value for key, value in line.items() if key not in ("scope", "statKey", "templateKo")} for line in ours]
                assert ours == answers["affixes"][affix_id][field], (name, affix_id, field)
        expected = case["expected"]
        assert set(expected["prefix"] + expected["suffix"]) <= affixes.keys(), name


def test_currency_levels_and_rules(pack):
    currencies = {row["id"]: row for row in pack["currencies"]}
    assert len(currencies) == 24
    assert currencies["currency.Wisdom"]["stackSize"] == 40
    assert currencies["currency.Regret"]["baseItemTypeId"].endswith("/CurrencyPassiveRefund")
    assert {row["id"]: row["targetSockets"] for row in currencies.values() if "targetSockets" in row} == {
        "currency.LesserJeweller": 3, "currency.GreaterJeweller": 4, "currency.PerfectJeweller": 5,
    }
    for name, levels in (("Transmutation", (44, 70)), ("Augmentation", (44, 70)),
                         ("Regal", (35, 50)), ("Chaos", (35, 50)), ("Exalted", (35, 50))):
        assert "minModLevel" not in currencies[f"currency.{name}"]
        assert tuple(currencies[f"currency.{name}{tier}"]["minModLevel"] for tier in (2, 3)) == levels
    rules = pack["rules"]
    assert rules["source"] == "project"
    assert rules["currencyDropWeights"].keys() == currencies.keys()
    assert rules["currencyDropWeights"]["currency.Wisdom"] == 260
    assert rules["uncutGemDrops"]["monsterLevelAtMax"] == 65
    assert rules["magicModCountWeights"] == {"1": 50, "2": 50}
    assert rules["rareModCountWeights"] == {"4": 60, "5": 30, "6": 10}
    assert rules["jewelRareModCountWeights"] == {"3": 70, "4": 30}


def test_charm_rows_match_poe2(pack, report):
    expected = {
        "Amethyst": ("chaosHit", 4, 30, 40, 40, "+18% to Chaos Resistance", "chaosResist", 18),
        "Antidote": ("poison", 3, 20, 40, 24, "Immune to Poison", "immunePoison", 0),
        "Dousing": ("ignite", 3, 30, 40, 32, "Immune to Ignite", "immuneIgnite", 0),
        "Golden": ("rareOrUniqueKill", 1, 80, 80, 50, "15% increased Rarity of Items found", "itemRarity", 15),
        "Grounding": ("shock", 3, 30, 40, 32, "Immune to Shock", "immuneShock", 0),
        "Ruby": ("fireHit", 4, 20, 40, 5, "+25% to Fire Resistance", "fireResist", 25),
        "Sapphire": ("coldHit", 4, 20, 40, 5, "+25% to Cold Resistance", "coldResist", 25),
        "Silver": ("slow", 3, 20, 40, 10, "Your speed is unaffected by Slows", "ignoreSlows", 0),
        "Staunching": ("bleed", 3, 30, 40, 18, "You are Immune to Bleeding", "immuneBleed", 0),
        "Stone": ("stun", 3, 20, 40, 8, "Cannot be Stunned", "cannotBeStunned", 0),
        "Thawing": ("freeze", 3, 40, 40, 12, "Immune to Freeze", "immuneFreeze", 0),
        "Topaz": ("lightningHit", 4, 20, 40, 5, "+25% to Lightning Resistance", "lightningResist", 25),
    }
    assert [row["id"] for row in pack["charms"]] == [f"charm.{name}" for name in sorted(expected)]
    for row in pack["charms"]:
        name = row["id"].removeprefix("charm.")
        trigger, duration, used, maximum, level, buff, kind, value = expected[name]
        assert row["nameEn"] == f"{name} Charm"
        assert row["nameKo"].endswith(" 호신부")
        assert row["baseItemTypeId"].startswith("Metadata/Items/Flasks/")
        assert (row["trigger"], row["durationSec"], row["chargesUsed"], row["chargesMax"]) == (
            trigger, duration, used, maximum,
        )
        assert (row["dropLevel"], row["buffText"], row["effect"]) == (level, buff, {"kind": kind, "value": value})
    assert report["excludedCharms"] == [
        {"id": "charm.Cleansing", "nameEn": "Cleansing Charm", "reason": "Decision 354: curse immunity excluded"},
    ]
    # 결정 392: 해독은 플레이어 중독 경로가 생길 때까지 드롭하지 않는다(가중치 0).
    assert pack["rules"]["charmDropWeights"] == {row["id"]: 0 if row["id"] == "charm.Antidote" else 1 for row in pack["charms"]}
    assert "Data/Bases/flask.lua" in pack["meta"]["sourceSha256"]


def test_charms_fall_back_to_pob_lua(pack, report):
    sources = Sources(DEFAULT_POB, DEFAULT_GAME_TABLES)
    assert compile_charms(sources, [], GameBases(sources)) == (pack["charms"], report["excludedCharms"])
    assert sources.pob.sha256 == {"Data/Bases/flask.lua": pack["meta"]["sourceSha256"]["Data/Bases/flask.lua"]}


@pytest.mark.parametrize("weight", [None, -1, 0x100000000])
def test_invalid_charm_drop_weights_fail(output_directory, weight):
    rules = json.loads(RULES_PATH.read_bytes())
    if weight is None:
        del rules["charmDropWeights"]["charm.Ruby"]
    else:
        rules["charmDropWeights"]["charm.Ruby"] = weight
    rules_path = output_directory / "invalid-charm-weights.json"
    rules_path.write_bytes(json_bytes(rules))
    with pytest.raises(ValueError, match="charmDropWeights"):
        compile_items(rules_path=rules_path)


def test_unknown_charm_implicit_fails(inputs):
    raw = json.loads((DEFAULT_RAW / "bases.json").read_bytes())
    row = next(row for row in raw if row["key"] == "Thawing Charm")
    base = Base(row["file"], row["key"], row["loaded"], lua_fields(row["value"]))
    base.values["implicit"] += "!"
    sources = Sources(DEFAULT_POB, DEFAULT_GAME_TABLES)
    with pytest.raises(ValueError, match="Unknown charm implicit for Thawing Charm"):
        compile_charms(sources, [base], GameBases(sources))


def test_reviewed_selection_covers_every_live_line(pack):
    entries = json.loads(AFFIXES_PATH.read_bytes())["entries"]
    keys = [(row["template"], row["scope"]) for row in entries]
    assert len(keys) == len(set(keys))
    live = {(line["template"], line["scope"]) for row in pack["affixes"] for line in row["lines"]}
    live |= {(line["template"], line["scope"]) for row in pack["bases"] for line in row["implicitLines"]}
    assert set(keys) == live
    assert all(row["status"] != "pending" for row in entries)
    status = {(row["template"], row["scope"]): row["status"] for row in entries}
    stat_keys = {(row["template"], row["scope"]): row["statKey"] for row in entries if row["status"] == "implemented"}
    for rows, field in ((pack["affixes"], "lines"), (pack["bases"], "implicitLines")):
        for row in rows:
            for line in row[field]:
                assert line.get("statKey") == stat_keys.get((line["template"], line["scope"]))
    # The same sentence is local on armour and global on jewellery; the selection decides each separately.
    assert status[("+# to Armour", "local")] == "implemented"
    assert ("+# to Armour", "global") in status
    hybrid = next(row for row in pack["affixes"] if row["group"] == "LocalIncreasedArmourAndLife")
    assert [line["scope"] for line in hybrid["lines"]] == ["local", "global"]
    assert hybrid["rollable"]
    # Decision 352: flask lines have no effect; decision 207: accuracy has no meaning for the player.
    assert status[("#% increased Flask Charges gained", "global")] == "not_applicable"
    assert status[("+# to Accuracy Rating", "local")] == "not_applicable"


def test_selection_controls_rollable_and_draft_preserves_reviews(pack, output_directory):
    real = json.loads(AFFIXES_PATH.read_bytes())["entries"]
    pending = [{**row, "status": "pending", "reason": "", "statKey": None, "test": None} for row in real]
    life = next(row for row in pending if (row["template"], row["scope"]) == ("+# to maximum Life", "global"))
    life.update(status="implemented", reason="Covered by life tests", statKey="flatLife", test="TestLife")
    legacy = {**life, "template": "Old template", "affixCount": 0, "groups": [], "implicitBaseCount": 0}
    ammo = next(row for row in pending if row["template"] == "Loads an additional bolt")
    ammo.update(status="implemented", statKey="Ammo", test="TestAmmo")
    selection = output_directory / "affixes.json"
    selection.write_bytes(json_bytes({"entries": [*pending, legacy]}))

    out = output_directory / "items-with-selection.json"
    invoke_compiler(out, output_directory / "selection-report.json", "--affixes", selection, "--write-affix-draft")
    new_draft = {(row["template"], row["scope"]): row for row in json.loads(selection.read_bytes())["entries"]}
    assert new_draft[("Old template", "global")]["status"] == "implemented"
    assert new_draft[("+# to maximum Life", "global")]["statKey"] == "flatLife"
    implemented = {("+# to maximum Life", "global"), ("Old template", "global"), ("Loads an additional bolt", ammo["scope"])}
    assert all(row["status"] == "pending" for key, row in new_draft.items() if key not in implemented)
    affixes = json.loads(out.read_bytes())["affixes"]
    assert next(row for row in affixes if row["id"] == "affix.IncreasedLife1")["rollable"]
    ammo_rows = [row for row in affixes if row["group"] == "AdditionalAmmo"]
    assert ammo_rows and not any(row["rollable"] for row in ammo_rows)
    # A fully reviewed group rolls; a hybrid group whose other line waits does not.
    rolled = {row["group"] for row in affixes if row["rollable"]}
    assert "IncreasedLife" in rolled
    assert "LocalIncreasedArmourAndLife" not in rolled
    assert all(all((line["template"], line["scope"]) in implemented for line in row["lines"])
               for row in affixes if row["rollable"])


@pytest.mark.parametrize("selection, error", [
    ({"status": "pending"}, "Invalid affix selection scope"),
    ({"scope": "both", "status": "pending"}, "Invalid affix selection scope"),
    ({"scope": "global", "status": "irrelevant"}, "Invalid affix selection status"),
    ({"scope": "global", "status": "implemented", "statKey": "Life"}, "requires statKey, scope and test"),
    ({"scope": "global", "status": "not_applicable"}, "requires a reason"),
    ({"scope": "global", "status": "skipped", "reason": "   "}, "requires a reason"),
])
def test_invalid_selection_entries(selection, error):
    with pytest.raises(ValueError, match=error):
        read_selection({"entries": [{"template": "+# to Life", **selection}]})


def test_duplicate_selection_key_is_rejected():
    row = {"template": "+# to Life", "scope": "global", "status": "skipped", "reason": "x"}
    with pytest.raises(ValueError, match="Duplicate affix selection entry"):
        read_selection({"entries": [row, dict(row)]})
    read_selection({"entries": [row, {**row, "scope": "local"}]})


def test_template_value_order_and_precision():
    line = "Adds 1 to (20-30) Lightning damage and -(1.3-2.5)% to Resistance"
    assert stat_line(line) == {
        "template": "Adds # to # Lightning damage and -#% to Resistance",
        "ranges": [[1, 1], [20, 30], [1.3, 2.5]], "text": line,
    }
    assert stat_line("Rank V2 grants 15% Offence") == {
        "template": "Rank V2 grants #% Offence", "ranges": [[15, 15]], "text": "Rank V2 grants 15% Offence",
    }
