"""The 1.0 compiler is a local graph preview. Never refresh the 0.5 pack here."""

from collections import Counter
from copy import deepcopy
import hashlib
import json
import math
import re
from pathlib import Path
import subprocess
from types import SimpleNamespace

import pytest

import choice_answers
import compile_tree_poe2 as compiler
from client_version import CLIENT_TAG, CLIENT_VERSION
import extract_tree_game10 as extra
import preview_tree_poe2 as preview
import tree_game10 as client


def test_preview_cannot_be_finalized():
    source = {"tree": {"meta": {"schema": "skyrimpoe.treePreview", "gameVersion": "1.0-preview"}}}
    with pytest.raises(ValueError, match="pinned 0.5"):
        compiler.finalize_tree(source, {}, {})


@pytest.mark.parametrize("rows", [
    [{"Id": "x", "PassiveSkillGraphId": 1}, {"Id": "x", "PassiveSkillGraphId": 2}],
    [{"Id": "a", "PassiveSkillGraphId": 1}, {"Id": "b", "PassiveSkillGraphId": 1}],
])
def test_ambiguous_game_passives_are_rejected(rows):
    with pytest.raises(ValueError, match="Duplicate"):
        compiler.KoreanTables(Path("."), None, lambda key, path: json.dumps(rows).encode())


def test_choice_inherits_only_omitted_fields_and_keeps_effect_id():
    korean = SimpleNamespace(
        passive={i: {"Name": "Same", "Ascendancy": "X", "SkillPointsGranted": 0} for i in range(1, 4)},
        node_name=lambda key, name: f"{name} {key}", stats=lambda key, lines: list(lines))
    node = {"name": "Same", "stats": {1: "+10 damage"},
            "options": {1: {"effectId": 2}, 2: {"effectId": 3, "stats": {}}}}
    first, second = preview.read_choices(1, node, korean)
    assert first["effectId"] == 2 and first["nameKo"] == "Same 2" and first["stats"] == ["+10 damage"]
    assert second["effectId"] == 3 and second["stats"] == []
    assert "stats" not in node["options"][1]


@pytest.mark.parametrize("option", [{"id": 2}, {"id": 2, "effectId": 3}, {"effectId": True},
                                    {"effectId": -1}, {"effectId": "3"}, {}])
def test_bad_effect_id_is_not_a_graph_option(option):
    with pytest.raises(ValueError, match="Invalid effectId"):
        preview.read_choices(1, {"options": {1: option}}, None)


def test_effect_gates_do_not_replace_graph_prerequisites():
    nodes = {1: {"ascendancyName": "A"}, 2: {"ascendancyName": "A",
                                             "unlockConstraint": {"nodes": {1: 1}}}}
    rows = {1: {"Id": "a", "UnlockedBy": []}, 2: {"Id": "b", "UnlockedBy": {"Ids": ["a", "x"]}},
            3: {"Id": "x"}}
    choices = {1: [{"effectId": 3}]}
    assert preview.choice_requirements(nodes, choices, rows) == {2: [{"nodeId": 1, "effectId": 3}]}
    with pytest.raises(ValueError, match="Ambiguous effectId"):
        preview.choice_requirements(nodes, {**choices, 2: choices[1]}, rows)
    with pytest.raises(ValueError, match="Ambiguous effectId"):
        preview.choice_requirements(nodes, {1: [{"effectId": 2}]}, rows)
    nodes[2]["ascendancyName"] = "B"
    with pytest.raises(ValueError, match="Cross-ascendancy"):
        preview.choice_requirements(nodes, choices, rows)
    rows[2]["UnlockedBy"] = []
    with pytest.raises(ValueError, match="unlock prerequisites differ"):
        preview.choice_requirements(nodes, choices, rows)


def test_no_start_inference_from_unrelated_ascendancies():
    base = {"id": "A", "name": "A", "internalId": "A", "replaceBy": "B"}
    alt = {"id": "B", "name": "B", "internalId": "B", "replace": "A"}
    classes = {1: {"name": "C", "integerId": 1, "base_str": 1, "base_dex": 1, "base_int": 1,
                   "ascendancies": {1: base, 2: alt}}}
    korean = SimpleNamespace(classes={1: "C"}, characters={"C": {"Name": "C", "Id": "C", "BaseStrength": 1,
                                                               "BaseDexterity": 1, "BaseIntelligence": 1}},
                             asc={name: {"Name": name, "Character": {"Id": "C"}} for name in ("A", "B")})
    nodes = {10: {"isAscendancyStart": True, "ascendancyName": "A"}}
    with pytest.raises(ValueError, match="Inconsistent base"):
        preview.prepare_replacements(classes, nodes, korean)
    korean.asc["B"]["BaseAscendancy"] = {"Id": "A"}
    assert preview.prepare_replacements(classes, nodes, korean) == {"B": [10]}
    nodes[20] = {"isAscendancyStart": True, "ascendancyName": "B"}
    with pytest.raises(ValueError, match="Conflicting asc start"):
        compiler.compile_classes(classes, nodes, {}, korean, {})


def test_wrong_snapshot_is_rejected(monkeypatch, tmp_path):
    tree = tmp_path / "TreeData/1_0/tree.lua"
    tree.parent.mkdir(parents=True)
    tree.write_bytes(b"return {}")
    meta = {"pobVersion": "0.23.1", "pobManifestSha1": {}}
    monkeypatch.setattr(preview, "extract", lambda *args: {"meta": meta})
    with pytest.raises(ValueError, match="Expected preview PoB"):
        preview.load_inputs(tmp_path, tmp_path)
    meta["pobVersion"] = preview.POB_VERSION
    with pytest.raises(ValueError, match="PoB manifest"):
        preview.load_inputs(tmp_path, tmp_path)
    meta["pobManifestSha1"]["TreeData/1_0/tree.lua"] = hashlib.sha1(tree.read_bytes()).hexdigest()
    monkeypatch.setattr(preview, "read_game_manifest", lambda *args, **kwargs: {"tag": "poe2_production/tags/0.5.5h"})
    with pytest.raises(ValueError, match=f"{re.escape(CLIENT_VERSION)} client snapshot"):
        preview.load_inputs(tmp_path, tmp_path)


@pytest.fixture(scope="module")
def source():
    if not (preview.DEFAULT_POB / "TreeData/1_0/tree.lua").is_file() or not (
            preview.DEFAULT_GAME / "extract-manifest.json").is_file():
        pytest.skip("Local PoB 0.25.0 and 1.0 client tables unavailable")
    return preview.compile_preview(preview.DEFAULT_POB, preview.DEFAULT_GAME)


@pytest.fixture(scope="module")
def nodes(source):
    return {node["id"]: node for node in source["tree"]["nodes"]}


def test_real_preview_classes_and_replacements(source, nodes):
    tree = source["tree"]
    meta = tree["meta"]
    assert meta["schema"] == "skyrimpoe.treePreview" and meta["gameVersion"] == "1.0-preview"
    assert meta["gameDataVersion"] == CLIENT_VERSION and meta["pobVersion"] == "0.25.0"
    assert "TreeData/1_0/tree.lua" in meta["sourceSha256"] and compiler.TREE_FILE not in meta["sourceSha256"]
    assert len(nodes) == meta["nodeCount"] == 5002 and meta["onlyImageExcluded"] == 437
    assert source["preview"]["omittedStats"] == 106
    classes = {k["contentId"]: k for k in tree["classes"]}
    assert len(classes) == 10 and len({k["startNodeId"] for k in classes.values()}) == 6
    assert classes["cls.Duelist"]["startNodeId"] == classes["cls.Mercenary"]["startNodeId"] == 50986
    assert classes["cls.Shadow"]["startNodeId"] == classes["cls.Monk"]["startNodeId"] == 44683
    assert all(k["source"]["file"] == "TreeData/1_0/tree.lua" for k in classes.values())
    asc = {a["id"]: a for k in classes.values() for a in k["ascendancies"]}
    assert len(asc) == 26
    lich = asc["asc.Lich"]
    replacement, = lich["replacements"]
    assert replacement["startNodeId"] == lich["startNodeId"] == 23710
    assert nodes[23710]["variants"]["asc.AbyssalLich"]["nameKo"] == "심연의 리치"
    assert source["preview"]["inheritedReplacements"]["Abyssal Lich"] == [59, 17788, 23710, 28431, 33570, 58932]
    assert nodes[17788]["variants"]["asc.AbyssalLich"]["stats"] == nodes[17788]["stats"]
    assert nodes[2516]["variants"]["asc.AbyssalLich"]["name"] == "Steward of Kulemak"
    for key, entry in asc.items():
        allowed = {i for i, node in nodes.items() if node.get("asc") == key}
        assert traverse(nodes, [entry["startNodeId"]], allowed) == allowed
        if key == "asc.Lich":
            assert all(nodes[i]["variants"]["asc.AbyssalLich"]["asc"] == "asc.AbyssalLich" for i in allowed)


def traverse(nodes, seeds, allowed):
    reached = set()
    stack = list(seeds)
    while stack:
        key = stack.pop()
        if key not in allowed or key in reached:
            continue
        reached.add(key)
        stack.extend(nodes[key]["adj"])
    return reached


def test_real_preview_graph_and_edges(source, nodes):
    graph = source["graph"]
    main = {i for i, n in nodes.items() if not n.get("asc") and n["k"] != compiler.KIND_CLASS_START}
    for klass in source["tree"]["classes"]:
        seeds = klass["startNeighbors"]
        assert len(seeds) == 2
        unlocked = {i for i in main if "unlock" not in nodes[i]}
        assert len(traverse(nodes, seeds, unlocked)) == graph["ordinaryReachable"] == 4276
        for grants, count in [(set(), 4291), ({5571}, 4467)]:
            reached = set()
            while True:
                allowed = {i for i in main if set(nodes[i].get("unlock", [])) <= reached | grants}
                new = traverse(nodes, seeds, allowed)
                if new == reached:
                    break
                reached = new
            assert len(reached) == count
    assert sum(n.get("unlockAscendancy") == "asc.Oracle" for n in nodes.values()) == 176
    assert nodes[2024]["unlock"] == [10451] and nodes[10451]["unlock"] == [20677]
    assert graph["disconnectedMain"] == 23 and graph["recipeOnlyMain"] == 17 and graph["aliasSocketsMain"] == 6
    assert all("recipeOnly" not in n for n in nodes.values() if n.get("alias"))
    ordered = source["tree"]["nodes"]
    edges = source["tree"]["visualEdges"]
    assert len(edges) == 5676 and sum(len(edge) == 8 for edge in edges) == 3026
    for i, j, asc, *arc in edges:
        a, b = ordered[i], ordered[j]
        assert a["id"] in b["adj"] and b["id"] in a["adj"]
        assert a.get("asc") == b.get("asc") and bool(a.get("asc")) == bool(asc)
        if arc:
            x, y, radius, start, end = arc
            for node in (a, b):
                assert min(math.hypot(node["x"] - x - radius * math.cos(angle),
                                      node["y"] - y - radius * math.sin(angle)) for angle in (start, end)) < 1e-5


def test_real_preview_effects_and_gates(nodes):
    choices = {k: n["choiceEffects"] for k, n in nodes.items() if n.get("choiceEffects")}
    effects = {o["effectId"] for group in choices.values() for o in group}
    assert len(choices) == 15 and len(effects) == 47 and effects.isdisjoint(nodes)
    assert sum(len(n["attrOptions"]) for n in nodes.values() if "attrOptions" in n) == 915
    assert sum(n.get("mcParent") == 34566 for n in nodes.values()) == 3
    assert sum(bool(n.get("requiresWeaponSetReview")) for n in nodes.values()) == 9
    assert sum(not nodes[i]["stats"] for i in choices) == 9
    assert all(nodes[i]["deferred"] and "attrOptions" not in nodes[i] for i in choices)
    assert len(choices[15622]) == 4 and len({o["name"] for o in choices[15622]}) == 1
    assert choices[635][0]["nameKo"] == "적검단"
    assert all("Select a Skill" not in line for o in choices[635] for line in o["stats"])
    assert {(o["effectId"], o["grantStartClass"], o["grantPts"]) for o in choices[16433]} == {
        (12795, "cls.Sorceress", 4), (57253, "cls.Warrior", 4)}
    assert "grantPts" not in nodes[16433] and "grantStart" not in nodes[16433]
    gates = [node for node in nodes.values() if "requiresChoice" in node]
    assert len(gates) == 12 and all(node["deferred"] and "unlock" not in node for node in gates)
    assert Counter((g["nodeId"], g["effectId"]) for node in gates for g in node["requiresChoice"]) == {
        (635, 19007): 4, (635, 19993): 4, (635, 20051): 4}
    assert nodes[52449]["requiresChoice"] == [{"nodeId": 635, "effectId": 19007}]


def test_client_choice_answers_without_pob():
    if not (preview.DEFAULT_GAME / "extract-manifest.json").is_file() or not extra.DEFAULT_EXTRA.is_dir():
        pytest.skip("Local 1.0 client tables unavailable")
    tables = client.GameTables(preview.DEFAULT_GAME, extra.DEFAULT_EXTRA, {"sourceSha256": {}})
    choice_answers.verify_answers(tables)


def test_charge_windows_require_the_right_modifier_amount_and_trigger():
    key = "if you've consumed an endurance charge in the past 8 seconds.incFireDamagePct"
    expected = {"1865": [{key: 18}]}
    line = {"line": "18% increased Fire Damage if you've consumed an Endurance Charge in the past 8 seconds",
            "status": "full", "stats": {key: 18}}
    preview.check_charge_windows(expected, {"1865": {"node": [line]}})
    for bad in ([], [line, line], [dict(line, status="unsupported")], [dict(line, stats={key: 3})],
                [dict(line, stats={key.replace("8 seconds", "4 seconds"): 18})],
                [dict(line, stats={key.replace("endurance", "power"): 18})]):
        with pytest.raises(ValueError, match="1865"):
            preview.check_charge_windows(expected, {"1865": {"node": bad}})


@pytest.fixture(scope="module")
def combat_report(source, cpp_tests, tmp_path_factory):
    folder = tmp_path_factory.mktemp("combat-report")
    tree, parsed, mixed = (folder / name for name in ("tree.json", "parse.json", "mixed.json"))
    tree.write_bytes(preview.json_bytes(source))
    subprocess.run([cpp_tests, "--write-passive-parse-report", tree, parsed, mixed], check=True)
    annotated = deepcopy(source["tree"])
    records = json.loads(parsed.read_bytes())
    preview.attach_display_support(annotated, records, json.loads(mixed.read_bytes()))
    return annotated, records["nodes"]


def test_real_combat_effects_against_client_stats(combat_report):
    tree, records = combat_report
    # DAT stat order differs from display order, e.g. #52829 has its aftershock line second.
    fields = {
        "chance_to_fire_1_additional_projectile_%_with_rollover_with_bow_attacks": "bowExtraArrowChancePct",
        "faster_poison_%": "poison.damageFasterPct",
        "base_spirit_reservation_efficiency_+%": "spiritReservationEfficiencyPct",
        "non_skill_cold_damage_%_to_gain_as_fire_vs_frozen_enemies": "coldAsFireAgainstFrozenPct",
        "spell_damage_+%_while_wielding_martial_weapon": "martialWeaponSpellDamageIncPct",
        "attack_speed_+%_per_20_dex_up_to_12%": "attackSpeedPer20DexUpTo12Pct",
        "armour_break_+%_on_critical_strikes": "armourBreakOnCritIncPct",
        "your_slam_aftershock_chance_%": "aftershockChancePct",
        "slam_aftershock_chance_%": "aftershockChancePct",
        "your_mace_slam_aftershock_chance_%": "maceAftershockChancePct",
    }
    tables = client.GameTables(preview.DEFAULT_GAME, preview.DEFAULT_EXTRA, deepcopy(tree["meta"]))
    checked = set()
    for row in tables.table("passiveskills"):
        for index, key in enumerate(client.ids(row["Stats"]), 1):
            if key not in fields:
                continue
            node_id = row["PassiveSkillGraphId"]
            value = row[f"Stat{index}Value"]
            lines = records[str(node_id)]["node"]
            if key == "base_spirit_reservation_efficiency_+%" and value < 0:
                # Oracle's paired minion efficiency is unavailable. Do not enable the penalty in isolation.
                assert node_id == 37778 and all(line["status"] == "unsupported" for line in lines)
                continue
            expected = {fields[key]: value}
            assert [line["status"] for line in lines if line["stats"] == expected] == ["full"], (node_id, key)
            checked.add(node_id)
    assert len(checked) == 47
    levels, _, _ = preview.ordinary_support(tree)
    assert Counter(levels[i] for i in checked if i in levels) == {"full": 41, "partial": 4}
    assert {i for i in checked if levels.get(i) == "partial"} == {1466, 2745, 26278, 56959}
    nodes = {n["id"]: n for n in tree["nodes"]}
    assert "statSupport" not in nodes[42275]
    assert nodes[22050]["displayDeferred"]  # Necrotic Poison restriction is still missing.
    assert all(s["status"] == "unsupported" and s.get("reason") for s in nodes[22050]["statSupport"])


@pytest.mark.parametrize("stat, field, expected", [
    # The third area source is the Duelist variant of graph node 41210.
    ("projectile_damage_+%_per_pierced_enemy", "projectileHitDamagePerPiercePct", {27999: 5, 45777: 15}),
    ("two_handed_melee_area_of_effect_+%", "twoHandMeleeAreaIncPct", {11410: 6, 61487: 6, 33858: 15}),
], ids=["pierce", "two_hand_area"])
def test_real_combat_single_stat_against_client(combat_report, stat, field, expected):
    tree, records = combat_report
    tables = client.GameTables(preview.DEFAULT_GAME, preview.DEFAULT_EXTRA, deepcopy(tree["meta"]))
    levels, _, _ = preview.ordinary_support(tree)
    checked = {}
    for row in tables.table("passiveskills"):
        for index, key in enumerate(client.ids(row["Stats"]), 1):
            if key != stat:
                continue
            node_id = row["PassiveSkillGraphId"]
            value = row[f"Stat{index}Value"]
            if node_id == 33858:
                shared = next(n for n in tree["nodes"] if n["id"] == 41210)
                assert shared["variants"]["cls.Duelist"]["sourceId"] == node_id
                variants = records["41210"]["variants"]
                lines = variants["cls.Duelist"]
                assert all(line["status"] == "full" for line in lines)
                assert all(field not in line["stats"] for line in variants["cls.Mercenary"])
                assert levels[41210] == "partial"
            else:
                lines = records[str(node_id)]["node"]
                assert len(lines) == 1 and levels[node_id] == "full"
            assert [line["status"] for line in lines if line["stats"] == {field: value}] == ["full"], node_id
            checked[node_id] = value
    assert checked == expected


def test_real_opening_blow_damage_against_client(combat_report):
    tree, records = combat_report
    tables = client.GameTables(preview.DEFAULT_GAME, preview.DEFAULT_EXTRA, deepcopy(tree["meta"]))
    popup, = (r for r in tables.table("keywordpopups") if r["Id"] == "OpeningBlow")
    assert "before the damage" in popup["Definition"]
    assert re.findall(r"(Normal|Magic|Rare|Unique)[^%]*?(\d+)%", popup["Definition"]) == [
        ("Normal", "65"), ("Magic", "80"), ("Rare", "90"), ("Unique", "95")]
    levels, _, _ = preview.ordinary_support(tree)
    fields = {
        "opening_strike_damage_+%": "openingBlowDamageIncPct",
        "opening_strike_critical_damage_bonus_+": "critBonusOpeningPct",
        "cannot_be_blinded_while_on_full_life": "blindImmuneAtFullLife",
        "recover_x_life_on_hit_with_opening_strike_against_target": "lifePerOpeningBlow",
    }
    found = Counter()
    shadow = next(n for n in tree["nodes"] if n["id"] == 7344)["variants"]["cls.Shadow"]
    for row in tables.table("passiveskills"):
        for index, key in enumerate(client.ids(row["Stats"]), 1):
            if key not in fields:
                continue
            node_id = row["PassiveSkillGraphId"]
            if node_id == shadow["sourceId"]:
                lines = records["7344"]["variants"]["cls.Shadow"]
                node_id = 7344
            else:
                lines = records[str(node_id)]["node"]
            expected = {fields[key]: row[f"Stat{index}Value"]}
            assert [s["status"] for s in lines if s["stats"] == expected] == ["full"], (node_id, key)
            assert levels[node_id] == "full"
            found[fields[key]] += 1
    assert found == {"openingBlowDamageIncPct": 3, "critBonusOpeningPct": 3,
                     "blindImmuneAtFullLife": 1, "lifePerOpeningBlow": 1}
    assert all("lifePerOpeningBlow" not in s["stats"] for s in records["7344"]["variants"]["cls.Monk"])


def test_real_combat_windows_and_debuffs_against_client(source, combat_report):
    tree, records = combat_report
    tables = client.GameTables(preview.DEFAULT_GAME, preview.DEFAULT_EXTRA, deepcopy(tree["meta"]))
    nodes = {node["id"]: node for node in tree["nodes"]}
    fields = {
        "enemies_you_blind_have_critical_strike_chance_+%": "blindEnemyCritReductionPct",
        "you_have_stolen_sight_while_blind_enemy_in_your_presence": "stolenSight",
        "cannot_be_blinded": "blindImmune",
        "base_mana_leech_rate_+%": "manaLeechFasterPct",
        "non_skill_base_all_damage_%_to_gain_as_physical_against_pinned_enemies": "physicalAsExtraVsPinnedPct",
        "critical_strike_multiplier_+_per_enemy_pinned_in_past_8_seconds": "globalCritBonusIncPct",
        "physical_damage_+%_per_blind_enemy_in_your_presence": "incPhysicalDamagePct",
        "area_of_effect_+%_if_enemy_stunned_with_two_handed_melee_weapon_recently": "incAreaOfEffectPct",
        "damage_+%_for_4_seconds_when_you_kill_a_bleeding_enemy": "incGlobalDamagePct",
        "damage_+%_if_applied_damage_ailment_past_8_seconds": "incGlobalDamagePct",
        "block_chance_+%_if_blocked_with_active_block_recently": "incBlockChancePct",
        "enemies_intimidated_x_seconds_when_immobilised": "intimidateOnImmobiliseSeconds",
        "sword_notable_attack_speed_+%_per_enemy_killed_recently_with_cap": "swordSpeedIncPct",
        "sword_notable_area_of_effect_+%_per_enemy_killed_recently_with_cap": "swordAreaIncPct",
    }
    shadows = {nodes[i]["variants"]["cls.Shadow"]["sourceId"]: i for i in (32683, 36479)}
    found = set()
    for row in tables.table("passiveskills"):
        graph = row["PassiveSkillGraphId"]
        tags = client.ids(row["Stats"])
        for index, tag in enumerate(tags, 1):
            if tag not in fields:
                continue
            lines = (records[str(shadows[graph])]["variants"]["cls.Shadow"] if graph in shadows
                     else records[str(graph)]["node"])
            value = row[f"Stat{index}Value"]
            if fields[tag] == "blindEnemyCritReductionPct":
                assert value < 0
                value = -value
            field, = [s for line in lines if line["status"] == "full"
                      for s, v in line["stats"].items() if s.split(".")[-1] == fields[tag] and v == value]
            if tag.endswith("_with_cap"):
                cap = row[f"Stat{tags.index(tag.replace('_with_cap', '_cap')) + 1}Value"]
                assert f"up to {cap / value:g} stacks" in field
            found.add(tag)
    assert found == fields.keys()
    assert source["preview"]["pinnedBonus"]["5284"]["client"] == nodes[5284]["stats"][0] + ", up to 50%"
    assert "최대 50%" in nodes[5284]["statsKo"][0]
    assert [s["status"] for s in records["36479"]["variants"]["cls.Shadow"]] == ["unsupported", "full", "full"]
    assert [s["status"] for s in records["42347"]["node"]] == ["unsupported", "full"]
    assert "10% increased damage taken and 10% reduced damage dealt" in next(
        r["Definition"] for r in tables.table("keywordpopups") if r["Id"] == "Intimidate")


def test_real_target_critical_bonus_against_client(combat_report):
    tree, records = combat_report
    fields = {
        "critical_strike_multiplier_+_vs_stunned_enemies": "critBonusVsStunnedPct",
        "critical_strike_multiplier_+_vs_bleeding_enemies": "critBonusVsBleedingPct",
        "critical_strike_damage_+%_against_low_life_monsters": "critBonusVsLowLifePct",
        "critical_strike_damage_+%_against_enemies_with_fully_broken_armour": "critBonusVsFullyBrokenPct",
    }
    tables = client.GameTables(preview.DEFAULT_GAME, preview.DEFAULT_EXTRA, deepcopy(tree["meta"]))
    checked = {}
    for row in tables.table("passiveskills"):
        for index, key in enumerate(client.ids(row["Stats"]), 1):
            if key not in fields:
                continue
            node_id = row["PassiveSkillGraphId"]
            expected = {fields[key]: row[f"Stat{index}Value"]}
            lines = records[str(node_id)]["node"]
            assert [line["status"] for line in lines if line["stats"] == expected] == ["full"], (node_id, key)
            checked[node_id] = fields[key]
    assert Counter(checked.values()) == {"critBonusVsStunnedPct": 4, "critBonusVsBleedingPct": 2,
                                         "critBonusVsLowLifePct": 2, "critBonusVsFullyBrokenPct": 1}
    levels, _, _ = preview.ordinary_support(tree)
    assert {i: levels[i] for i in checked if levels[i] != "full"} == {61601: "partial"}
    assert [s["status"] for s in records["61601"]["node"]] == ["unsupported", "full"]
    assert records["43650"]["node"][0]["stats"] == {"globalCritBonusIncPct": 10}
    assert checked[2511] == "critBonusVsFullyBrokenPct"
    assert [s["stats"] for s in records["2511"]["node"]] == [
        {"armourBreakOnCritIncPct": 25}, {"critBonusVsFullyBrokenPct": 40}]


def test_real_charge_windows_against_cpp_report(source, combat_report):
    tree, records = combat_report
    expected = source["preview"]["chargeWindows"]
    assert len(expected) == 21 and sum(map(len, expected.values())) == 22
    reordered = {**records, "34543": {"node": list(reversed(records["34543"]["node"]))}}
    preview.check_charge_windows(expected, reordered)
    levels, _, _ = preview.ordinary_support(tree)
    assert all(levels[int(key)] == "full" for key in expected)
    compare = preview.summarize_support(tree, json.loads(compiler.PACK_PATH.read_bytes()))["fromPlayable"]
    assert (compare["common"], compare["added"], compare["removed"]) == (3813, 463, 96)
    lost = {row["id"]: row for row in compare["lostFull"]}
    assert not set(lost).intersection(map(int, expected))
    assert 7344 not in lost
    assert lost[36479] == {"id": 36479, "status": "partial", "baseTextChanged": False, "affectedVariants": ["cls.Shadow"]}
    assert lost[535]["baseTextChanged"]


@pytest.mark.parametrize(("case", "failure"), [
    ("reorder", None),
    ("swap branches", "requiresChoice"),
    ("drop effect", "choiceEffects"),
    ("swap owners", "owner"),
    ("swap skills", "grantSkill"),
    ("drop stat", "statValues"),
    ("swap starts", "grantStartClass"),
    ("change points", "grantPts"),
    ("move point", "grantPts"),
])
def test_cpp_choice_answers(source, cpp_tests, tmp_path, case, failure):
    tree = deepcopy(source["tree"])
    by_id = {node["id"]: node for node in tree["nodes"]}
    options = {node["id"]: node["choiceEffects"] for node in tree["nodes"] if "choiceEffects" in node}
    effects = {opt["effectId"]: opt for group in options.values() for opt in group}

    def swap(a, b, key):
        a[key], b[key] = b[key], a[key]

    if case == "reorder":
        tree["nodes"].reverse()
        for group in options.values():
            group.reverse()
    elif case == "swap branches":
        swap(by_id[2349], by_id[15234], "requiresChoice")
    elif case == "drop effect":
        options[3781].pop()
    elif case == "swap owners":
        swap(options[3781], options[52395], 0)
    elif case == "swap skills":
        swap(effects[19007], effects[20051], "grantSkill")
    elif case == "drop stat":
        effects[63530]["statValues"].clear()
    elif case == "swap starts":
        swap(effects[12795], effects[57253], "grantStartClass")
    elif case == "change points":
        effects[12795]["grantPts"] -= 1
    elif case == "move point":
        by_id[16433]["grantPts"] = by_id[12183].pop("grantPts")
    else:
        pytest.fail(case)
    path = tmp_path / "choices.json"
    path.write_bytes(preview.json_bytes({"tree": tree}))
    check = subprocess.run([cpp_tests, "--check-choice-tree", path], capture_output=True)
    if failure:
        assert check.returncode == 1 and failure.encode() in check.stderr, check.stderr
    else:
        assert check.returncode == 0 and b"subsets 48/12288" in check.stdout, check.stderr


def test_real_preview_preserves_constraints_and_translated_lines(nodes):
    assert nodes[8272]["weaponPointsGranted"] == 100 and nodes[50042]["weaponPointsGranted"] == 6
    assert nodes[50042]["deferred"] and len(nodes[50042]["stats"]) == 4
    free = [nodes[k] for k in nodes[50042]["adj"] if nodes[k].get("freeAlloc")]
    assert len(free) == 7 and all(n["deferred"] and n["requiresWeaponSetReview"] for n in free)
    assert {i for i, n in nodes.items() if "questFlag" in n and n["deferred"]} == {13254, 30100, 34567, 38813, 60251}
    assert nodes[30100]["questFlag"] == "AscendancyHuntress3HiddenNotableUnlocked"
    assert nodes[34567]["questFlag"] == "ChayulaAlternateSkin"
    for key, count in ((4367, 2), (11526, 1)):
        assert len(nodes[key]["stats"]) == count
        assert nodes[key]["statsKo"][0] != nodes[key]["stats"][0]


def test_display_support_keeps_runtime_flags_and_variants_independent():
    def line(value, status):
        return {"line": value, "status": status, "stats": {}}

    mixed = {"contentGeneration": 1, "nodes": [{"id": 18, "treatment": "deferred",
                                                  "unsupportedDrawbacks": ["drawback"]}]}
    node = {"id": 18, "k": 1, "stats": ["gain", "drawback"],
            "variants": {"cls.One": {"stats": ["gain"]}}}
    stone = {"id": 19, "k": compiler.KIND_KEYSTONE, "stats": ["unavailable"]}
    direct = {"id": 20, "k": 1, "stats": ["skill"], "grantSkill": {"id": "direct"}}
    tree = {"nodes": [node, stone, direct]}
    parsed = {"contentGeneration": 1, "nodes": {
        "18": {"node": [line("gain", "full"), line("drawback", "unsupported")],
               "variants": {"cls.One": [line("gain", "full")]}},
        "19": {"node": [line("unavailable", "unsupported")]},
        "20": {"node": [line("skill", "unsupported")]}}}
    preview.attach_display_support(tree, parsed, mixed)
    assert node["displayDeferred"] and "deferred" not in node
    assert [row["status"] for row in node["statSupport"]] == ["unsupported", "unsupported"]
    assert node["variants"]["cls.One"] == {"stats": ["gain"]}
    assert stone["displayDeferred"] and "deferred" not in stone
    assert "displayDeferred" not in direct and "statSupport" not in direct
    assert parsed["nodes"]["18"]["node"][0]["status"] == "full"
    parsed["nodes"]["19"]["node"][0]["status"] = "full"
    preview.attach_display_support(tree, parsed, mixed)
    assert "displayDeferred" not in stone and "statSupport" not in stone
    assert node["displayDeferred"] and "deferred" not in node
    mixed["nodes"][0]["unsupportedDrawbacks"] = ["unrelated"]
    with pytest.raises(ValueError, match="Stale mixed-node"):
        preview.attach_display_support(tree, parsed, mixed)
    mixed["nodes"][0]["id"] = 999
    with pytest.raises(ValueError, match="does not match"):
        preview.attach_display_support(tree, parsed, mixed)


def test_a_drawback_without_its_benefit_is_withheld():
    node = {"id": 18, "k": 1, "stats": ["cost", "gain"]}
    parsed = {"contentGeneration": 1, "nodes": {"18": {"node": [
        {"line": "cost", "status": "full", "stats": {}}, {"line": "gain", "status": "unsupported", "stats": {}}]}}}
    mixed = {"contentGeneration": 1, "nodes": [{"id": 18, "treatment": "deferred", "drawbacksWithoutBenefit": ["cost"]}]}
    preview.attach_display_support({"nodes": [node]}, parsed, mixed)
    assert node["displayDeferred"]
    cost, gain = node["statSupport"]
    assert cost["status"] == gain["status"] == "unsupported"
    assert "대가" in cost["reason"] and "reason" not in gain


def test_quality_of_all_skills_names_the_one_gem_that_gains_nothing():
    lines = ["+5% to Quality of all Skills", "+5 to all Attributes"]
    node = {"id": 20686, "k": 1, "stats": lines}
    parsed = {"contentGeneration": 1, "nodes": {"20686": {"node": [
        {"line": lines[0], "status": "full", "stats": {"allSkillQuality": 5.0}},
        {"line": lines[1], "status": "full", "stats": {"flatStr": 5.0, "flatDex": 5.0, "flatInt": 5.0}}]}}}
    preview.attach_display_support({"nodes": [node]}, parsed, {"contentGeneration": 1, "nodes": []})
    assert [row["status"] for row in node["statSupport"]] == ["partial", "full"]
    assert "회오리바람" in node["statSupport"][0]["reason"] and "displayDeferred" not in node


def test_support_summary_uses_reachable_displays_after_drawbacks_and_counts_sources():
    damage = "12% increased Damage"
    node = {"id": 1, "k": compiler.KIND_NORMAL, "stats": [damage, "skill"], "adj": [2, 3, 4, 5],
            "statSupport": [{"status": "unsupported"}, {"status": "full"}]}
    stone = {"id": 2, "k": compiler.KIND_KEYSTONE, "stats": [damage], "adj": [],
             "statSupport": [{"status": "unsupported"}], "displayDeferred": True}
    attribute = {"id": 3, "k": compiler.KIND_ATTRIBUTE, "stats": [damage], "adj": [],
                 "attrOptions": [{"id": 30, "stats": ["skill"]}]}
    structural = {"id": 4, "k": compiler.KIND_NORMAL, "stats": [], "adj": []}
    locked = {**node, "id": 5, "unlock": [2]}
    choices = {"id": 6, "k": compiler.KIND_NORMAL, "asc": "branch", "grantSkill": {"id": "direct"},
               "choiceEffects": [
                   {"effectId": 11, "deferred": False, "grantSkill": {"id": "first"}},
                   {"effectId": 12, "deferred": False, "grantSkill": {"id": "first"}},
                   {"effectId": 13, "deferred": True, "deferredReason": "Needs another system",
                    "grantSkill": {"id": "later"}}]}
    tree = {"classes": [{"startNeighbors": [1]}], "nodes": [node, stone, attribute, structural, locked, choices]}
    support = preview.summarize_support(tree)
    assert support["ordinaryPath"] == {"full": 2, "partial": 1, "unsupported": 0, "deferred": 1}
    assert support["decision213OrdinaryPath"] == {"full": 0, "partial": 0, "unsupported": 1, "deferred": 1}
    assert support["keystones"]["deferred"] == 1
    assert support["choices"] == {"supported": 2, "deferred": 1}
    assert support["choiceGrants"] == {"sources": 3, "distinct": 2, "executable": 1}
    assert support["directGrants"] == ["direct"]
    choices["choiceEffects"][-1].pop("deferredReason")
    with pytest.raises(ValueError, match="Inconsistent choice reason"):
        preview.summarize_support(tree)


def test_real_preview_keystone_review_and_report_validation(source):
    pack = json.loads(compiler.PACK_PATH.read_bytes())
    changes = preview.keystone_changes(source["tree"]["nodes"], pack)
    assert len(changes["added"]) == 6 and [k["id"] for k in changes["removed"]] == [14226]
    assert {k["id"] for k in changes["changed"]} == {14540, 49547, 55048}
    with pytest.raises(ValueError, match="node IDs"):
        preview.preview_report(source, {"contentGeneration": 1, "nodes": {}}, pack)
    with pytest.raises(ValueError, match="pinned 0.5"):
        compiler.finalize_tree(source, {}, {})


def test_preview_parser_report_requires_separate_choice_records():
    node = {"id": 9, "k": compiler.KIND_NOTABLE, "name": "Test", "nameKo": "시험",
            "stats": [], "statsKo": [], "deferred": True, "choiceEffects": [
                {"effectId": 12, "name": "A", "nameKo": "가", "stats": ["+1"], "statsKo": ["+1"]}]}
    source = {"tree": {"meta": {}, "classes": [], "nodes": [node]}, "graph": {}, "preview": {},
              "keywordPopupTranslations": 0}
    parsed = {"contentGeneration": 1, "nodes": {"9": {"node": []}}}
    reference = {"classes": [], "nodes": []}
    with pytest.raises(ValueError, match="choice effects differ"):
        preview.preview_report(source, parsed, reference)
    line = {"line": "+1", "status": "unsupported", "stats": {}}
    parsed["nodes"]["9"]["choiceEffects"] = {"12": [line]}
    report = preview.preview_report(source, parsed, reference)
    assert report["korean"]["choiceEffect"]["lines"] == 1
    assert report["parser"]["displayLineStatus"] == {}
    assert report["parser"]["choiceLineStatus"] == {"unsupported": 1}
    assert report["review"]["choiceEffects"][0]["options"][0]["effectId"] == 12
    line["line"] = "stale"
    with pytest.raises(ValueError, match="stale stat text"):
        preview.preview_report(source, parsed, reference)
    parsed["nodes"]["9"]["variants"] = {"cls.Old": []}
    with pytest.raises(ValueError, match="Parser choices differ"):
        preview.preview_report(source, parsed, reference)


def test_real_variant_membership_order_and_hints(source, nodes):
    expected = {
         635: [19007, 19993, 20051], 3781: [63530, 48096, 53592, 42427], 11312: [176, 7897],
         15622: [53147, 51605, 9043, 53928], 16433: [12795, 57253], 18158: [60556, 14424, 10155],
         30726: [19496, 49529, 52303], 36189: [20710, 21650, 44073, 55212, 4106],
         42151: [15108, 42117, 54955], 42416: [59542, 41875], 52121: [48839, 996],
         52395: [664, 26283, 56331], 57008: [60964, 14514, 25284],
         57141: [38004, 18940, 56618, 58379, 9710], 60287: [32952, 63259, 37397],
    }
    groups = source["preview"]["variantGroups"]
    assert {k: entry["order"] for k, entry in groups.items()} == expected
    assert {k for k, entry in groups.items() if entry["repeatedStats"]} == {15622, 52121, 52395}
    for parent, expected_ids in expected.items():
        options = nodes[parent]["choiceEffects"]
        assert [o["effectId"] for o in options] == expected_ids
        for option in options:
            enabled = (parent in (16433, 60287, 3781, 42416, 57008, 52121, 52395)
                       or (parent == 15622 and option["effectId"] in (53147, 51605))
                       or (parent == 30726 and option["effectId"] in (52303, 49529, 19496)))
            assert option["deferred"] is not enabled
            assert bool(option.get("deferredReason", "").strip()) is not enabled
    assert {k for k, n in nodes.items() if n.get("choiceHintFor") == 635} == {36093, 2714, 56149, 65349}
    for hint in source["preview"]["choiceHints"]:
        assert nodes[hint]["adj"] == [635] and nodes[hint]["deferred"]
        assert "requiresChoice" not in nodes[hint] and "choiceEffects" not in nodes[hint]
    assert [o["statValues"] for o in nodes[60287]["choiceEffects"]] == [
        {f"{attribute}_skill_gem_level_+": 2} for attribute in ("strength", "dexterity", "intelligence")]
    assert nodes[11312]["choiceEffects"][0]["grantSkill"] == nodes[11312]["choiceEffects"][1]["grantSkill"]


def test_real_skill_joins_and_level_rows(source, nodes):
    records = {o["effectId"]: o for n in nodes.values() for o in n.get("choiceEffects", [])}
    by_choice = {k: v["grantSkill"] for k, v in records.items() if "grantSkill" in v}
    unique = {v["id"]: v for v in by_choice.values()}
    assert len(by_choice) == 27 and len(unique) == 26
    assert Counter(g["activation"] for g in unique.values()) == {"manual": 14, "persistent": 9, "builtIn": 3}
    assert all(g["nameKo"] and g["nameKo"] != g["name"] and g["active"] and g["gem"].startswith("Metadata/")
               for g in unique.values())
    direct = nodes[50098]["grantSkill"]
    assert direct["id"] == "IntoTheBreachPlayer" and direct["activation"] == "persistent"
    assert nodes[50098]["statsKo"] == ["스킬 부여: 균열 속으로"]
    unique[direct["id"]] = direct
    assert set(client.GRANT_HELP) == set(unique)
    for key, grant in unique.items():
        assert "description" not in grant and grant["descriptionKo"] == client.GRANT_HELP[key]
        assert set(grant["descriptionSha256"]) == {"en", "ko"}
        assert all(len(v) == 64 for v in grant["descriptionSha256"].values())
        assert len(set(grant["descriptionSha256"].values())) == 2
    assert "피격" in by_choice[176]["descriptionKo"]
    assert all(g["requirements"] == [0, 0, 0] for g in unique.values())
    assert by_choice[42117]["id"] == "IzarosPrototypePlayer"  # ActiveSkills points back to a different ID
    assert by_choice[53147]["id"] == "AscendancyLeylinesPlayer"
    assert by_choice[19007]["nameKo"] == "녹아내린 신의 용광로"
    assert by_choice[19007]["gem"] == "Metadata/Items/Gem/SkillGemAscendancyRedbladeForge"
    assert by_choice[19007]["additional"] == ["RedbladeForgeFlarePlayer", "RedbladeForgeEruptionPlayer"]
    assert "grantItem" not in records[15108] and "grantSkill" not in records[15108]
    assert "아이템을 지급하지 않습니다" in records[15108]["deferredReason"]
    assert "토템" in records[42117]["deferredReason"]
    assert source["preview"]["itemReview"] == {
        "effectId": 15108, "status": "unconfirmed", "grant": False, "untypedRow": 5135,
        "candidateBaseItem": "Metadata/Items/MaligarosPerfectionArm"}
    data = source["tree"]["choiceSkillData"]
    assert data["levelRequirements"] == [0, 3, 6, 10, 14, 18, 22, 26, 31, 36, 41, 46, 52, 58, 64, 66, 72, 78, 84, 90]
    assert data["socketCounts"] == [2] * 9 + [3] * 5 + [4] * 5 + [5]
    assert len(data["costDivisors"]) == 18
    assert all(v == (60 if name.endswith("PerMinute") else 1) for name, v in data["costDivisors"].items())
    effects, stats = data["effects"], data["statSets"]
    extra_ids = {k for g in unique.values() for k in g["additional"]}
    assert len(extra_ids) == 13 and extra_ids.isdisjoint(unique)
    assert set(effects) == unique.keys() | extra_ids
    assert {k for k, s in effects.items() if s["isSupport"]} == {"SupportCulturalBannerEzomytePlayer"}
    assert {i for e in effects.values() for i in e["statSets"]} == set(stats)
    assert len(stats) == 49
    assert effects[direct["id"]]["levels"][19]["reservation"] == 0
    assert stats[direct["id"]]["levels"][19]["additionalStats"] == {
        "breach_flame_spawn_rate_ms": 1210, "remnant_effect_+%": 50}
    for row in [*effects.values(), *stats.values()]:
        assert [v["level"] for v in row["levels"]] == list(range(1, 41))
    for g in unique.values():
        effect = effects[g["id"]]
        assert effect["active"] == g["active"] and effect["statSets"] == g["statSets"]
    assert effects["CovenantOfBeidatPlayer"]["costTypes"] == ["ManaPercent", "ManaPercentPerMinute"]
    assert effects["CovenantOfBeidatPlayer"]["levels"][19]["costAmounts"] == [25, 300]
    assert [v / data["costDivisors"][k] for k, v in zip(effects["CovenantOfBeidatPlayer"]["costTypes"],
            effects["CovenantOfBeidatPlayer"]["levels"][19]["costAmounts"], strict=True)] == [25, 5]
    assert effects["RedbladeForgePlayer"]["levels"][19]["cooldown"] == 6000
    assert effects["AscendancyLeylinesPlayer"]["levels"][19]["reservation"] == 30
    assert stats["AscendancyLeylinesPlayer"]["levels"][19]["baseResolvedValues"] == [5582]
    assert "skill_is_infilitrator_stolen_kalguuran_skill" in stats["AscendancyLeylinesPlayer"]["implicit"]
    assert records[53147]["statValues"]["infilitrator_stolen_kalguuran_skill_no_reservation"] == 1
    for choice in nodes[57141]["choiceEffects"]:
        grant = choice["grantSkill"]
        assert stats[grant["statSets"][0]]["constants"]["flask_throw_base_charges_used"] == 5
        assert all(row["costAmounts"] == [0] for row in effects[grant["id"]]["levels"])


def test_real_text_provenance_and_conflicts(source, nodes):
    assert source["preview"]["choiceKorean"]["counts"] == {
        "base": 31, "passiveCsd": 15, "ItemDisplayGrantedSkillNoScaling": 27,
        "PassiveNodeGrantsPassivePoints": 2, "ItemDisplayGrantedItem": 1,
    }
    assert all(en != ko for n in nodes.values() for o in n.get("choiceEffects", [])
               for en, ko in zip(o["stats"], o["statsKo"], strict=True))
    assert all(en != ko for n in nodes.values() if "choiceEffects" in n
               for en, ko in zip(n["stats"], n["statsKo"], strict=True))
    assert sum(map(len, source["preview"]["parentKorean"].values())) == 4
    assert source["preview"]["keystoneKorean"]["counts"] == {
        "passiveCsd": 89, "keywordPopup": 1, "subjectConflict": 1}
    untranslated = {(k, i) for k, n in nodes.items() if n["k"] == compiler.KIND_KEYSTONE
                    for i, (en, ko) in enumerate(zip(n["stats"], n["statsKo"], strict=True), 1) if en == ko}
    assert untranslated == {(55048, 1)}
    assert nodes[40578]["statsKo"][0] == nodes[40578]["stats"][0]
    assert nodes[26959]["statsKo"] == nodes[26959]["stats"]
    assert source["preview"]["keystoneKorean"]["sources"][47759]["popup"] == "WhispersOfDoom"
    hashes = source["tree"]["meta"]["sourceSha256"]
    assert len(extra.ALL_FILES) == 18
    # Gem quality is in the same extract, but the tree does not read it.
    unused = {"progression/tables/data/balance/grantedeffectqualitystats.datc64.json"}
    assert {path: digest for path, digest in extra.ALL_FILES.items() if hashes.get("treeGame10/" + path) != digest}.keys() == unused
    assert all(hashes[f"ggpk/{locale}/activeskills.datc64.json"] for locale in ("ko", "en"))


def test_missing_or_corrupt_tree_snapshot_fails(tmp_path):
    base = {"tag": CLIENT_TAG, "tool": {"sha256": extra.TOOL_SHA}, "schema": {"sha256": extra.SCHEMA_SHA},
            "ggpk": {"sizeBytes": 100, "modifiedUtc": "test"}, "missingFiles": []}
    with pytest.raises(ValueError, match="Missing tree dataset"):
        extra.verify_extra(tmp_path, base)
    manifest = tmp_path / extra.MANIFEST
    manifest.write_bytes(b"{}")
    with pytest.raises(ValueError, match="Inconsistent"):
        extra.verify_extra(tmp_path, base)
    manifest.write_text(json.dumps(extra.fingerprint(base)), encoding="utf-8")
    first = tmp_path / next(iter(extra.FILES))
    first.parent.mkdir(parents=True)
    first.write_bytes(b"[]")
    with pytest.raises(ValueError, match="SHA-256"):
        extra.verify_extra(tmp_path, base)


def test_original_tree_snapshot_needs_separate_progression_provenance(tmp_path, monkeypatch):
    base = {"tag": CLIENT_TAG, "tool": {"sha256": extra.TOOL_SHA}, "schema": {"sha256": extra.SCHEMA_SHA},
            "ggpk": {"sizeBytes": 100, "modifiedUtc": "test"}, "missingFiles": []}
    (tmp_path / extra.MANIFEST).write_text(json.dumps(extra.fingerprint(base)), encoding="utf-8")
    monkeypatch.setattr(extra, "digest", lambda path: extra.ALL_FILES[path.relative_to(tmp_path).as_posix()])
    with pytest.raises(ValueError, match="progression-only"):
        extra.verify_extra(tmp_path, base)
    folder = tmp_path / "progression"
    folder.mkdir()
    manifest = folder / extra.MANIFEST
    other = {**base, "ggpk": {**base["ggpk"], "sizeBytes": 101}}
    manifest.write_text(json.dumps(extra.fingerprint(other, extra.PROGRESSION_FILES)), encoding="utf-8")
    with pytest.raises(ValueError, match="Inconsistent"):
        extra.verify_extra(tmp_path, base)
    manifest.write_text(json.dumps(extra.fingerprint(base, extra.PROGRESSION_FILES)), encoding="utf-8")
    extra.verify_extra(tmp_path, base)
    monkeypatch.setattr(extra, "digest", lambda path: extra.FILES.get(path.relative_to(tmp_path).as_posix(), "bad"))
    with pytest.raises(ValueError, match="SHA-256"):
        extra.verify_extra(tmp_path, base)


def test_bad_progression_rows_and_cost_units_fail():
    types = [{"Id": client.EXPERIENCE_TYPE}]
    levels = [{"ItemExperienceType": types[0], "ItemCurrentLevel": i, "Level": i - 1} for i in range(1, 21)]
    steps = [{"Level": level, "Sockets": count} for count, level in enumerate((1, 10, 15, 20), 2)]
    cost = {"Id": "ManaPercentPerMinute", "Divisor": 60, "PerMinute": True}
    used = {cost["Id"]}
    progress = client.skill_progression(types, levels[::-1], steps[::-1], [cost], used)
    assert progress["levelRequirements"] == list(range(20))
    assert progress["socketCounts"][8:10] == [2, 3]
    for changed in (levels[:-1], levels + levels[:1], [*levels[:-1], {**levels[-1], "Level": 0}]):
        with pytest.raises(ValueError, match="levels|duplicate|requirements"):
            client.skill_progression(types, changed, steps, [cost], used)
    with pytest.raises(ValueError, match="progression type"):
        client.skill_progression([], levels, steps, [cost], used)
    for changed in (steps[1:], steps + steps[:1], [*steps[:-1], {"Level": 20, "Sockets": 4}]):
        with pytest.raises(ValueError, match="socket|duplicate"):
            client.skill_progression(types, levels, changed, [cost], used)
    for changed in ([], [cost, cost], [{**cost, "Divisor": 1}], [{**cost, "PerMinute": False}]):
        with pytest.raises(ValueError, match="cost|duplicate"):
            client.skill_progression(types, levels, steps, changed, used)


def test_skill_descriptions_must_match_active_id_and_types():
    en = {"Id": "x", "ActiveSkillTypes": {"Ids": ["Triggered"]}, "IsManuallyCasted": False, "Description": "On Hit"}
    ko = {**en, "Description": "명중 시"}
    import hashlib
    assert client.skill_descriptions(en, ko) == {"descriptionSha256": {
        "en": hashlib.sha256(b"On Hit").hexdigest(), "ko": hashlib.sha256("명중 시".encode()).hexdigest()
    }}
    for wrong in ({"Id": "y"}, {"ActiveSkillTypes": []}, {"IsManuallyCasted": True}, {"Description": "On Hit"}):
        with pytest.raises(ValueError, match="bilingual"):
            client.skill_descriptions(en, {**ko, **wrong})


def test_missing_duplicate_or_wrong_level_joins_fail():
    rows = [{"GemLevel": lv, "StatSet": {"Id": "x"}} for lv in range(1, 41)]
    with pytest.raises(ValueError, match="Expected levels"):
        client.level_rows(rows[:-1], "StatSet", "GemLevel", {"x"})
    with pytest.raises(ValueError, match="duplicate level"):
        client.level_rows(rows + rows[:1], "StatSet", "GemLevel", {"x"})
    with pytest.raises(ValueError, match="Missing effect reference"):
        client.stat_level({**rows[0], "GrantedEffects": {"Ids": ["other"]}}, {"direct"})
    with pytest.raises(ValueError, match="Missing cost"):
        client.effect_level({"CostAmounts": [1], "GrantedEffect": {"Id": "x"}, "Level": 1}, ["Mana", "Life"])


def test_wrong_ownership_and_out_of_order_choices_fail():
    tables = object.__new__(client.GameTables)
    tables.table = lambda name: [{"Id": "A"}] if name == "passiveskillvarianttypes" else [
        {"Type": {"Id": "A"}, "Variant": {"Id": s}} for s in ("a", "b")]
    tables.csd = lambda name: ""
    passive = {1: {"Id": "parent", "VariantType": {"Id": "A"}, "IsNotable": True, "Stats": []},
               2: {"Id": "a", "Stats": []}, 3: {"Id": "b", "Stats": []}, 4: {"Id": "c", "Stats": []}}
    for order in ((3, 2), (2, 4), (2,), (2, 2)):
        with pytest.raises(ValueError, match="order or membership"):
            tables.check_variants({1: {"choiceEffects": [{"effectId": k} for k in order]}}, passive, {})


def test_parser_requires_drawbacks_and_separates_graph_grants():
    lines = [{"status": "full", "stats": {name: 1.0}}
             for name in ("painAttunementOnHit", "painAttunementCritPenalty")]
    preview.check_keystone_mappings(55048, lines)
    with pytest.raises(ValueError, match="drawback"):
        preview.check_keystone_mappings(55048, lines[:1])
    with pytest.raises(ValueError, match="drawback"):
        preview.check_keystone_mappings(59451, lines)
    turns = [{"status": "full", "stats": {"elementalEquilibrium": 1.0}}] * 3
    preview.check_keystone_mappings(46742, turns)
    with pytest.raises(ValueError, match="drawback"):
        preview.check_keystone_mappings(46742, turns[:2])
    with pytest.raises(ValueError, match="Deferred choice"):
        preview.check_choice_mappings(635, {"effectId": 19007, "deferred": True}, lines)
    option = {"effectId": 12795, "grantStartClass": "cls.Sorceress", "grantPts": 4}
    assert preview.check_choice_mappings(16433, option, [{"stats": {}}, {"stats": {}}]) == 2
    with pytest.raises(ValueError, match="Path Seeker"):
        preview.check_choice_mappings(16433, option, lines)
    with pytest.raises(ValueError, match="gem level"):
        preview.check_choice_mappings(60287, {"effectId": 32952, "statValues": {}}, lines)


def test_defensive_styles_require_both_effects_and_their_exact_values(nodes):
    for option in nodes[57008]["choiceEffects"]:
        fields = {60964: ("delayHitLifeLoss", "lessRageEffect"),
                  14514: ("overflowLifeLeech", "lessLeechAtFullLife"),
                  25284: ("deflectAfterGap", "frenzyAfterDeflectGap")}[option["effectId"]]
        lines = [{"status": "full", "stats": {field: 1.0}} for field in fields]
        assert preview.check_choice_mappings(57008, option, lines) == 0
        for wrong in ([], lines[:1], lines[1:], lines[::-1], [lines[0], {**lines[1], "status": "partial"}]):
            with pytest.raises(ValueError, match="defensive style"):
                preview.check_choice_mappings(57008, option, wrong)
        with pytest.raises(ValueError, match="defensive style"):
            preview.check_choice_mappings(57008, {**option, "statValues": {}}, lines)


def test_fixed_chaos_mapping_checks_both_game_and_parser_fields(nodes):
    options = {o["effectId"]: o for o in nodes[3781]["choiceEffects"]}
    for key, field in [(63530, "chaosCanIgnite"), (48096, "chaosCanFreeze"), (53592, "chaosCanShock")]:
        option = options[key]
        line = {"status": "full", "stats": {field: 1.0}}
        assert preview.check_choice_mappings(3781, option, [line]) == 0
        for wrong in ([], [line, line], [{**line, "status": "partial"}], [{**line, "stats": {"other": 1.0}}]):
            with pytest.raises(ValueError, match="chaos choice"):
                preview.check_choice_mappings(3781, option, wrong)
        with pytest.raises(ValueError, match="chaos choice"):
            preview.check_choice_mappings(3781, {**option, "statValues": {}}, [line])
    cycling = options[42427]
    lines = [{"status": "full", "stats": {"unravelling": 1.0}}]
    assert preview.check_choice_mappings(3781, cycling, lines) == 0
    with pytest.raises(ValueError, match="cycling chaos"):
        preview.check_choice_mappings(3781, {**cycling, "statValues": {}}, lines)
    with pytest.raises(ValueError, match="cycling chaos"):
        preview.check_choice_mappings(3781, cycling, [{"status": "full", "stats": {"chaosCanShock": 1.0}}])
    with pytest.raises(ValueError, match="Deferred choice"):
        preview.check_choice_mappings(3781, {**cycling, "deferred": True}, lines)
