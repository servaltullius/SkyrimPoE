"""Verify the P5 independent answer artifact and representative expectations."""

from __future__ import annotations

import ast
from collections import Counter, defaultdict
import json
import math
from pathlib import Path
import subprocess
import sys

import pytest


sys.path.insert(0, str(Path(__file__).resolve().parent))
import answers_p5 as p5


SCRIPT = Path(p5.__file__)
SOURCE_FILES = [
    p5.DEFAULT_POB / "manifest.xml",
    p5.DEFAULT_POB / "Classes/Item.lua",
    p5.DEFAULT_POB / "Modules/Common.lua",
    p5.DEFAULT_POB / "Data/ModItem.lua",
    p5.DEFAULT_POB / "Data/ModJewel.lua",
    *(p5.DEFAULT_POB / f"Data/Bases/{name}.lua" for name, _ in p5.FAMILIES.values()),
    *(p5.DEFAULT_GAME_TABLES / f"{name}.datc64.json"
      for name in ("baseitemtypes", "korean/baseitemtypes", "tieredcurrency", "rarity")),
    p5.DEFAULT_RULES,
]
pytestmark = pytest.mark.skipif(not all(path.is_file() for path in SOURCE_FILES),
                                reason="local P5 source files are unavailable")


@pytest.fixture(scope="module")
def answers():
    return json.loads(p5.DEFAULT_OUT.read_bytes())


def test_check_and_independence():
    imports = []
    for node in ast.walk(ast.parse(SCRIPT.read_text(encoding="utf-8"))):
        if isinstance(node, ast.Import):
            imports.extend(alias.name for alias in node.names)
        elif isinstance(node, ast.ImportFrom):
            imports.append(node.module or "")
            imports.extend(alias.name for alias in node.names)
    assert not any("compile_items_poe2" in name for name in imports)
    result = subprocess.run([sys.executable, "-I", "-B", str(SCRIPT), "--check"],
                            cwd=p5.ROOT, capture_output=True, text=True, encoding="utf-8",
                            errors="replace", timeout=60)
    assert result.returncode == 0, result.stderr


def test_candidate_inputs_and_boundaries(answers):
    cases = {case["name"]: case for case in answers["candidateCases"]}
    assert len(cases) == len(answers["candidateCases"]) == 33
    representatives = [cases[name] for name in
                       ("body", "gloves", "buckler", "mace", "bow", "ring", "belt", "ruby", "staff")]
    assert len({case["baseId"] for case in representatives}) == 9
    assert answers["bases"][cases["gloves"]["baseId"]]["skyrimDefence"] == ["light", "clothing"]
    assert answers["bases"][cases["buckler"]["baseId"]]["skyrimDefence"] == ["light"]
    assert answers["bases"][cases["belt"]["baseId"]]["charmSlots"] == [1, 3]
    rows = answers["affixes"]
    for case in cases.values():
        base = answers["bases"][case["baseId"]]
        assert set(case["affixIds"]) <= rows.keys()
        assert set(case["attached"]) <= set(case["affixIds"])
        for kind, ids in case["expected"].items():
            assert ids == sorted(set(ids))
            assert all(rows[affix_id]["type"] == kind for affix_id in ids)
            assert set(ids) <= set(case["affixIds"])
        if not case.get("synthetic"):
            assert all(not tag.startswith("genesis_tree_") for tag in base["tags"])

    assert "affix.IncreasedLife6" in cases["body-at-life-tier"]["expected"]["prefix"]
    assert "affix.IncreasedLife6" not in cases["body-below-life-tier"]["expected"]["prefix"]
    assert cases["ring-below-fire-resistance-tier"]["expected"]["suffix"] == ["affix.FireResist1"]
    assert cases["ring-at-fire-resistance-tier"]["expected"]["suffix"] == [
        "affix.FireResist1", "affix.FireResist2",
    ]
    assert rows["affix.FireResist2"]["lines"][0]["ranges"] == [[11, 15]]
    for minimum in (35, 44, 50, 70):
        below = cases[f"body-min-{minimum}-level-{minimum - 1}"]
        at = cases[f"body-min-{minimum}-level-{minimum}"]
        assert below["minModLevel"] == at["minModLevel"] == minimum
        assert below["expected"] == {"prefix": [], "suffix": []}
        at_ids = at["expected"]["prefix"] + at["expected"]["suffix"]
        assert at_ids and all(rows[affix_id]["level"] == minimum for affix_id in at_ids)
    assert cases["ruby-tiered-orb"]["expected"] == {"prefix": [], "suffix": []}
    cold = "affix.ColdDamagePrefixOnTwoHandWeapon1"
    assert cases["staff-without-dynamic-tags"]["expected"]["prefix"] == [
        cold, "affix.FireDamagePrefixOnTwoHandWeapon1",
    ]
    assert cases["staff-blocked-by-first-key"]["expected"] == {"prefix": [], "suffix": []}
    assert rows[cold]["weightKey"][:2] == ["no_cold_spell_mods", "staff"]
    assert rows[cold]["weightVal"][:2] == [0, 1]
    assert "affix.MinionLifeRing1" not in cases["ring-genesis-removed"]["expected"]["prefix"]
    for name in ("cross-type-group-unoccupied", "cross-type-group-prefix", "cross-type-group-suffix"):
        assert cases[name]["synthetic"] and cases[name]["reason"]
    assert cases["cross-type-group-unoccupied"]["expected"] == {
        "prefix": ["affix.MinionLifeRing1"], "suffix": ["affix.MinionLife1"],
    }
    assert cases["cross-type-group-prefix"]["expected"] == {"prefix": [], "suffix": []}
    assert cases["cross-type-group-suffix"]["expected"] == {"prefix": [], "suffix": []}


def test_probabilities_and_reference_curves(answers):
    assert len(answers["probabilityCases"]) == 4
    assert len(answers["countDistributions"]) == 4
    for case in answers["probabilityCases"]:
        assert math.isclose(sum(case["groupProbabilities"].values()), 1)
        sums = defaultdict(float)
        for row, probability in case["tierProbabilities"].items():
            sums[answers["affixes"][row]["group"]] += probability
        assert sums.keys() == case["groupProbabilities"].keys()
        assert all(math.isclose(total, 1) for total in sums.values())
    life_case = next(case for case in answers["probabilityCases"] if case["name"] == "body-at-life-tier-prefix")
    assert math.isclose(life_case["tierProbabilities"]["affix.IncreasedLife1"], 32 / 63)
    assert math.isclose(life_case["tierProbabilities"]["affix.IncreasedLife6"], 1 / 63)
    mana_case = next(case for case in answers["probabilityCases"] if case["name"] == "ring-mana-tier-gap-prefix")
    mana_ids = ["affix.IncreasedMana1", "affix.IncreasedMana2", "affix.IncreasedMana3"]
    assert [answers["affixes"][row]["tier"] for row in mana_ids] == [1, 3, 5]
    assert [mana_case["tierProbabilities"][row] for row in mana_ids] == [4 / 7, 2 / 7, 1 / 7]
    counts = {(row["itemClass"], row["rarity"]): row["probabilities"]
              for row in answers["countDistributions"]}
    assert counts["equipment", "rare"] == {"4": .6, "5": .3, "6": .1}
    assert counts["jewel", "rare"] == {"3": .7, "4": .3}
    assert counts["equipment", "magic"] == counts["jewel", "magic"] == {"1": .5, "2": .5}

    reference_path = p5.ROOT / "data/poe2/expected-defense-0.5.json"
    reference = {row["level"]: row for row in json.loads(reference_path.read_bytes())["rows"]}
    current = {row["level"]: row for row in answers["defenceSums"]}
    assert len(answers["defenceSums"]) == len(current) == 100
    assert current.keys() == reference.keys()
    for level in range(1, 101):
        legacy = reference[level]
        assert current[level]["bestArmour"] == legacy["bestArmour"] - (25 if level >= 68 else 0)
        assert current[level]["bestEvasion"] == legacy["bestEvasion"]
        assert current[level]["bestEnergyShield"] == legacy["bestEnergyShield"]

    bases = answers["bases"]
    assert [case["level"] for case in answers["curveCases"]] == [1, 20, 38, 65, 80, 100]
    for case in answers["curveCases"]:
        assert set(case["defence"]) == set(p5.DEFENCE_FAMILIES)
        assert set(case["weapons"]) == set(p5.WEAPON_FAMILIES)
        for key in ("armour", "evasion", "energyShield"):
            total = 0
            for family, points in case["defence"].items():
                point = points[key]
                if point is None:
                    assert family == "Shield" and key == "energyShield"
                    continue
                base = bases[point["baseId"]]
                assert base["family"] == family
                assert base[key] == point["value"] > 0
                assert base["req"]["level"] <= case["level"]
                assert len(base["skyrimDefence"]) == 1
                if family != "Shield":
                    total += point["value"]
            assert total == current[case["level"]]["best" + key[0].upper() + key[1:]]
        for family, weapon in case["weapons"].items():
            if weapon is not None:
                assert 0 <= weapon["physMin"] <= weapon["physMax"] and weapon["physMax"] > 0
                assert weapon["req"]["level"] <= case["level"]
                base = bases[weapon["baseId"]]
                assert base["family"] == family
                assert all(base[field] == weapon[field] for field in (*p5.WEAPON_FIELDS, "req"))


def test_currency_scenarios(answers):
    cases = {case["name"]: case for case in answers["currencyCases"]}
    assert len(cases) == len(answers["currencyCases"]) == 63
    outcomes = defaultdict(Counter)
    for case in cases.values():
        outcomes[case["action"]][case["expected"]["result"]] += 1
        assert case["record"]["baseId"] == case["baseId"] in answers["bases"]
        assert set(case["affixIds"]) <= answers["affixes"].keys()
        if case["expected"]["result"] == "Applied":
            assert case["expected"]["rarity"] in ("magic", "rare", "unique")
            assert case["expected"]["affixCount"] >= 0
            assert len(case["expected"]["unchanged"]) >= 5
    assert set(outcomes) == {"transmute", "augment", "regal", "alchemy", "chaos",
                             "exalt", "annul", "divine", "chance"}
    assert all(counts["Applied"] and counts["WrongRarity"] for counts in outcomes.values())
    assert outcomes["chance"]["Destroyed"] == 1
    assert cases["chance-destroyed"]["expected"]["dryRunResult"] == "Applied"
    assert cases["chance-quest-item"]["questItem"] and outcomes["chance"]["QuestItem"] == 1
    assert cases["chance-success"]["expected"]["uniqueId"] == "unique.Fixture"
    assert cases["chaos-recomputes-tags-before-removal"]["expected"]["affixIds"] == [
        "affix.ColdDamagePrefixOnTwoHandWeapon5_", "affix.Intelligence1",
    ]
    assert cases["annul-last-rare-affix"]["expected"]["affixCount"] == 0
    assert cases["alchemy-jewel"]["record"]["itemClass"] == "jewel"
    assert cases["alchemy-jewel"]["expected"]["affixCount"] == 4
    assert cases["divine-keeps-unknown-affix"]["expected"]["preservedAffixIds"] == ["affix.LightningResist1"]
    for action in p5.TIERS:
        for tier in (2, 3):
            case = cases[f"{action}-tier-{tier}-jewel"]
            assert case["expected"]["result"] == "NoCandidates"
            assert case["minModLevel"] > 1
            assert all(answers["affixes"][affix_id]["level"] == 1 for affix_id in case["affixIds"])


def test_local_stat_reference_rounding_and_untracked_bases(answers):
    cases = {case["name"]: case for case in answers["localStatCases"]}
    assert len(cases) == len(answers["localStatCases"]) == 9
    assert cases["armour-flat-before-summed-increases"]["expected"]["local"]["armour"] == 85
    buckler = cases["block-rounds-down-and-evasion-rounds-to-nearest"]["expected"]["local"]
    assert (buckler["blockChance"], buckler["evasion"]) == (23, 28)
    mace = cases["mace-local-damage-speed-crit-and-requirements"]["expected"]
    assert mace["requirements"] == {"level": 48, "str": 26, "dex": 0, "int": 0}
    assert (mace["local"]["physMin"], mace["local"]["physMax"]) == (29, 41)
    assert (mace["local"]["attackRate"], mace["local"]["critChance"]) == (1.55, 8.25)
    assert mace["local"]["critDamageBonusPct"] == 7
    assert answers["attributeRequirementCases"] == [
        {"base": 100, "reducedPct": 7, "expected": 93},
        {"base": 100, "reducedPct": 57, "expected": 43},
    ]

    untracked = answers["untrackedStatCases"]
    assert len(untracked) == 10
    assert {case["exileLevel"] for case in untracked} == {1, 100}
    assert {case["defence"] for case in untracked} == {"heavy", "light", "clothing", None}
    assert all(case["expected"]["baseId"] in answers["bases"] for case in untracked)
