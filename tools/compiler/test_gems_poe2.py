"""Check the P4a/P4b-1 gem bundle, effect selection, and outputs against the two PoB distributions."""

from collections import Counter
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

import pytest

from compile_gems_poe2 import (
    BASELINE_PATH, BUNDLE_PATH, CORE_PATH, DEFAULT_POB, DEFAULT_RAW, EFFECTS_PATH,
    PACK_PATH, REPORT_PATH, ROOT, STATUSES, StatDescriptions,
    convert_borrowed_weapon_types, extract_common_active_level_curve, fingerprint,
    gem_requirement, rebuild, validate_effect_selection, validate_gem_levels_and_interpolation,
)
from extract import InputFiles, returned
from id_baseline import ACCEPTED_CHANGES_PATH, GEM_KINDS, load_accepted_changes, merge_owned
from luadata import field, table_array, table_fields

POE1 = Path("G:/poe/PathOfBuilding-2.68.1")

# P4b-1 래칫(결정 271): ready 젬의 미구현 required 효과 목록을 고정한다.
# 이 목록이 늘어나면 실패하고, 구현이 끝나 줄어들면 이 상수를 함께 줄여야 한다.
READY_GEM_BLOCKERS = {
    "sup.EnduringImpact1": [],
    "sup.EnduringImpact2": [],
    "gem.CombatFrenzy": [],
    "gem.ChargeRegulation": [],
    "gem.HeraldOfPlague": [],
    "gem.StormcallerArrow": [],
    "sup.Poison1": [],
    "sup.RapidCasting2": [],
    "sup.Aftershock2": [],
    "sup.Pierce2": [],
    "sup.Multishot2": [],
    # P4b-2: 남아 있던 다섯 효과를 statSet 플래그 시험(주문·투사체 피해 증가가 피해원에 붙음)과
    # 지속 시험(데이터 지속 2초 → 수명, 지속 증가 +50% → 3초)에 연결해 0이 됨.
    "gem.Spark": [],
    # P4b-5: 활 젬 3종은 모든 필수 효과에 시험을 연결했다.
    "gem.LightningArrow": [],
    "gem.IceShot": [],
    "gem.PoisonBurstArrow": [],
    # P4b-1(결정 281): 필수 효과 3개가 모두 시험에 연결된 뒤 ready로 켬. 새 ready 젬은 차단 항목 0으로만 켠다.
    "gem.Archmage": [],
    # P4b-2: 주문 6종과 주문 보조 14종. 효과 선택 목록의 필수 효과를 모두 시험에 연결한 뒤 켬(결정 288·289 반영).
    **{content_id: [] for content_id in (
        "gem.Fireball", "gem.FrostBolt", "gem.FrostDarts", "gem.BallLightning", "gem.Arc", "gem.IceNova",
        "sup.Fork", "sup.Chain1", "sup.Pierce1", "sup.Multishot1", "sup.SpellEcho", "sup.Unleash",
        "sup.ControlledDestruction", "sup.MagnifiedArea1", "sup.ConcentratedArea", "sup.PinpointCritical",
        "sup.FirePenetration1", "sup.ColdPenetration", "sup.LightningPenetration", "sup.RapidCasting1",
    )},
    # P4b-3(P3-1): 메타 2종·버프 3종. 미준비 사유 40키를 코드 읽기와 시험에 연결하고, 연결하지 않은 것은
    # 사유를 적음(긴요한 시기 duration notApplicable, 부분 2: 철의 수호 노바 범위 피해 증가·긴요한 시기 저주 해제의 gap).
    # 철의 수호 기절 배율은 결정 515에서 연결.
    **{content_id: [] for content_id in (
        "gem.IronWard", "gem.ArcticArmour", "gem.TimeOfNeed", "gem.CastOnCriticalStrike", "gem.CastOnElementalAilment",
    )},
    # P4b-4(R9): 전령 3종·근접 보조 5종·사이클론. 빌린 사이클론의 PoE1 전용 두 키는 1.0 데이터(P7)로 넘김.
    **{content_id: [] for content_id in (
        "gem.HeraldOfIce", "gem.HeraldOfAsh", "gem.HeraldOfThunder", "gem.Cyclone",
        "sup.Brutality1", "sup.HeavySwing", "sup.DeadlyHerald", "sup.Aftershock1", "sup.FistOfWar1",
    )},
}


def read_json(path):
    return json.loads(path.read_bytes())


@pytest.fixture(scope="module")
def bundle():
    return read_json(BUNDLE_PATH)


@pytest.fixture(scope="module")
def catalog():
    return read_json(PACK_PATH)["gems"]


@pytest.fixture(scope="module")
def report():
    return read_json(REPORT_PATH)


@pytest.fixture(scope="module")
def selection():
    return read_json(EFFECTS_PATH)


@pytest.fixture(scope="module")
def raw_gems():
    path = DEFAULT_RAW / "gems.json"
    if not path.is_file():
        pytest.skip("PoE2 0.5 raw gems.json unavailable")
    return {entry["key"]: entry["value"] for entry in read_json(path)}


@pytest.fixture(scope="module")
def raw_skills():
    path = DEFAULT_RAW / "skills.json"
    if not path.is_file():
        pytest.skip("PoE2 0.5 raw skills.json unavailable")
    return {entry["key"]: entry["value"] for entry in read_json(path)["entries"]}


def test_published_gem_effects_omit_source_descriptions(catalog):
    for gem in catalog.values():
        for effect in gem["effects"]:
            assert "description" not in effect


def test_bundle_ids_plans_inputs_and_ready(bundle, catalog):
    assert len(bundle) == 54
    assert Counter(row["form"]["plan"] for row in bundle) == {"keep": 9, "new": 45}
    assert len({row["form"]["formId"] for row in bundle}) == 54
    assert len({row["form"]["editorId"] for row in bundle}) == 54
    assert {row["contentId"] for row in bundle if row["ready"]} == READY_GEM_BLOCKERS.keys()
    assert all(type(row["dropCandidate"]) is bool for row in bundle)
    assert {row["shape"] for row in bundle} == {f"S{index}" for index in range(1, 13)}
    ids = [row["contentId"] for row in bundle]
    assert len(set(ids)) == 54
    assert set(ids) == catalog.keys()
    assert all(re.fullmatch(r"(gem|sup)\.[A-Za-z0-9._]+", key) and len(key.encode()) <= 64 for key in ids)
    assert all(row["contentId"].startswith("sup.") == (row["shape"] == "S11") for row in bundle)


def test_poe2_bundle_keys_match_source(bundle, raw_gems, raw_skills):
    poe2 = [row for row in bundle if "borrowedFrom" not in row]
    assert len(poe2) == 53
    for row in poe2:
        raw = raw_gems[row["sourceKey"]]
        for key in ("gameId", "variantId", "grantedEffectId", "Tier", "gemFamily"):
            assert field(raw, key) == row[key], (row["contentId"], key)
        assert row["grantedEffectId"] in raw_skills
        if row["displayGrade"]:
            assert field(raw, "name").endswith(" " + row["displayGrade"])


def test_decision_408_preserves_the_existing_gem_records(catalog):
    frozen = read_json(ROOT / "esp/gen0/formid-ledger.json")
    existing_ids = {row["contentId"] for row in frozen["entries"]
                    if row["category"] == "gem" and row.get("contentId")}
    assert len(existing_ids) == 43
    unchanged = {content_id: deepcopy(catalog[content_id]) for content_id in existing_ids}
    # 결정 453에 따라 공개 팩에서 빠진 원문 스킬 설명과, 결정 557에서 더한 짧은 효과 글은 비교에서 제외한다.
    for gem in unchanged.values():
        gem.pop("effectKo", None)
        for effect in gem["effects"]:
            effect.pop("description", None)
    # 결정 581이 원작 한국어판의 이름으로 고쳤다.
    for content_id, key in (("gem.Cyclone", "nameKo"), ("gem.CastOnCriticalStrike", "helpKo")):
        assert "회오리바람" in unchanged[content_id][key]
        unchanged[content_id][key] = unchanged[content_id][key].replace("회오리바람", "사이클론")
    payload = json.dumps(unchanged, sort_keys=True, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    # 결정 408 직전 팩의 43종. 의미 지문과 달리 레벨별 수치와 폼·표시 필드를 함께 고정한다.
    assert hashlib.sha256(payload).hexdigest() == "90a08447d3a45d95d0ed9d5ff5a6f3d275d1909bf286ebc2a66f62bbe3c307f9"


def test_borrowed_cyclone_keys_match_poe1(bundle):
    if not (POE1 / "Data/Gems.lua").is_file():
        pytest.skip("PoE1 3.30 Gems.lua unavailable")
    cyclone, = [row for row in bundle if "borrowedFrom" in row]
    assert (cyclone["contentId"], cyclone["borrowedFrom"]) == ("gem.Cyclone", "poe1-3.30")
    raw = field(returned(InputFiles(POE1), "Data/Gems.lua"), cyclone["sourceKey"])
    for key in ("gameId", "variantId", "grantedEffectId", "naturalMaxLevel"):
        assert cyclone[key] == field(raw, key)
    assert cyclone["attributeMultipliers"] == {
        key: field(raw, key) for key in ("reqStr", "reqDex", "reqInt")
    } == {"reqStr": 40, "reqDex": 60, "reqInt": 0}
    assert cyclone["Tier"] == 1
    assert cyclone["tags"] == [tag for tag, enabled in table_fields(field(raw, "tags")) if enabled]


def test_borrowed_cyclone_adapted_to_poe2_rules(catalog):
    source = read_json(CORE_PATH)["gems"]["Cyclone"]
    cyclone = catalog["gem.Cyclone"]
    spark_levels = catalog["gem.Spark"]["effects"][0]["levels"]
    assert cyclone["borrowedFrom"] == "poe1-3.30"
    assert cyclone["borrowedAdaptations"]["decision"] == 271
    assert cyclone["source"]["Tier"] == 1
    assert cyclone["attributeMultipliers"] == {"reqStr": 40, "reqDex": 60, "reqInt": 0}
    assert cyclone["naturalMaxLevel"] == cyclone["calculationLevelCount"] == 20
    effect, = cyclone["effects"]
    assert effect["source"]["file"] == "data/packs/gen0/core.json"
    assert "Channel" in effect["skillTypes"]
    assert effect["weaponTypes"] == [
        "Claw", "Dagger", "None", "One Hand Axe", "One Hand Mace", "One Hand Sword",
        "Sceptre", "Staff", "Two Hand Axe", "Two Hand Mace", "Two Hand Sword",
    ]
    assert "Thrusting One Handed Sword" not in effect["weaponTypes"]
    assert all("Handed" not in weapon for weapon in effect["weaponTypes"])
    stat_set, = effect["statSets"]
    assert stat_set["levelValuesIncludeConstants"]
    for level, row in source["levels"].items():
        compiled = effect["levels"][level]
        expected_lvl_req = spark_levels[level]["levelRequirement"]
        assert compiled["levelRequirement"] == expected_lvl_req
        assert compiled["requirements"] == {
            key: gem_requirement(expected_lvl_req, cyclone["attributeMultipliers"][key], False)
            for key in ("reqStr", "reqDex", "reqInt")
        }
        for key in ("attackSpeedMultiplier", "baseMultiplier", "damageEffectiveness", "critChance"):
            assert compiled[key] == row[key]
        assert compiled["cost"] == {"Mana": row["manaCost"]}
        assert dict(zip(stat_set["stats"], stat_set["levels"][level]["values"], strict=True)) == row["stats"]
    assert effect["levels"]["1"]["levelRequirement"] == 0
    assert effect["levels"]["1"]["requirements"] == {"reqStr": 0, "reqDex": 0, "reqInt": 0}
    assert effect["levels"]["2"]["levelRequirement"] == 3
    assert effect["levels"]["5"]["levelRequirement"] == 14
    assert effect["levels"]["20"]["levelRequirement"] == 90
    assert effect["levels"]["20"]["requirements"] == {"reqStr": 71, "reqDex": 101, "reqInt": 0}


def test_borrowed_cyclone_helpers_reject_unknown_weapon_and_curve_mismatch(catalog):
    with pytest.raises(ValueError, match="빌린 무기"):
        convert_borrowed_weapon_types(["One Handed Axe", "Unknown Blade"])
    assert extract_common_active_level_curve(catalog)[1] == 0
    assert extract_common_active_level_curve(catalog)[20] == 90
    divergent = deepcopy(catalog)
    divergent["gem.Fireball"]["effects"][0]["levels"]["1"]["levelRequirement"] = 5
    with pytest.raises(ValueError, match="levelRequirement 곡선"):
        extract_common_active_level_curve(divergent)


def test_spark_keeps_separate_stat_sets_and_raw_base_values(catalog, raw_skills):
    raw = raw_skills["SparkPlayer"]
    spark = catalog["gem.Spark"]
    effect, = spark["effects"]
    assert spark["naturalMaxLevel"] == 20
    assert spark["calculationLevelCount"] == len(table_fields(field(raw, "levels"))) == 40
    raw_level = field(field(raw, "levels"), 1)
    assert effect["levels"]["1"]["cost"]["Mana"] == field(field(raw_level, "cost"), "Mana") == 5
    assert effect["levels"]["1"]["critChance"] == field(raw_level, "critChance") == 9
    # PoB passes character level requirement, rather than gem row number, to the formula.
    assert effect["levels"]["1"]["requirements"] == {"reqStr": 0, "reqDex": 0, "reqInt": 0}
    assert effect["levels"]["20"]["requirements"] == {"reqStr": 0, "reqDex": 0, "reqInt": 157}
    base, infused = effect["statSets"]
    assert (base["label"], infused["label"]) == ("Base", "Cold-Infused")
    raw_base = field(field(raw, "statSets"), 1)
    assert base["stats"][:3] == table_array(field(raw_base, "stats"))[:3] == [
        "spell_minimum_base_lightning_damage", "spell_maximum_base_lightning_damage", "base_number_of_projectiles",
    ]
    assert base["levels"]["1"]["values"] == table_array(field(field(raw_base, "levels"), 1)) == [1, 10, 4]
    # The infused set contains repeated keys at separate source positions.
    assert infused["stats"].count("base_number_of_projectiles") == 2
    assert infused["levels"]["1"]["values"] == [0, 0, 1, 10, 7, 11, 0, 12]
    reference, = spark["references"]
    assert reference["statSet"] == 2
    assert reference["condition"] == "Consuming a Cold Infusion"


def test_source_meta_support_reservation_and_level_values(catalog, raw_skills):
    coc = catalog["gem.CastOnCriticalStrike"]
    primary, hidden = coc["effects"]
    raw_coc = field(field(raw_skills["MetaCastOnCritPlayer"], "levels"), 1)
    assert primary["levels"]["1"]["spiritReservationFlat"] == field(raw_coc, "spiritReservationFlat") == 100
    assert hidden["grantedEffectId"] == coc["references"][0]["grantedEffectId"] == "SupportMetaCastOnCritPlayer"
    hidden_source = field(field(raw_skills[hidden["grantedEffectId"]], "statSets"), 1)
    constants = dict(table_array(pair) for pair in table_array(field(hidden_source, "constantStats")))
    assert dict(hidden["statSets"][0]["constantStats"])["trigger_meta_gem_damage_+%_final"] == constants[
        "trigger_meta_gem_damage_+%_final"
    ] == -20
    assert hidden["requireSkillTypes"] == ["Spell", "Triggerable", "AND"]
    coea_hidden = catalog["gem.CastOnElementalAilment"]["effects"][1]
    assert "trigger_meta_gem_damage_+%_final" not in dict(coea_hidden["statSets"][0]["constantStats"])
    assert catalog["gem.IronWard"]["effects"][1]["grantedEffectId"] == "IronWardNovaPlayer"
    chain = catalog["sup.Chain1"]
    assert chain["naturalMaxLevel"] == chain["calculationLevelCount"] == 1
    assert len(table_fields(field(raw_skills["SupportChainPlayer"], "levels"))) == 1
    deadly = catalog["sup.DeadlyHerald"]["effects"][0]
    source = field(field(raw_skills["SupportDeadlyHeraldsPlayer"], "levels"), 1)
    assert deadly["levels"]["1"]["spiritReservationFlat"] == field(source, "spiritReservationFlat") == 20
    echo = catalog["sup.SpellEcho"]["effects"][0]
    assert echo["requireSkillTypes"] == ["Cascadable"]
    assert echo["excludeSkillTypes"] == ["Triggered", "UsedByProxy", "Persistent"]
    assert echo["levels"]["1"]["manaMultiplier"] == 50
    assert echo["levels"]["1"]["costMultiplier"] == 1.5
    assert deadly["levels"]["1"]["costMultiplier"] == 1.0
    weapons = catalog["gem.HeraldOfIce"]["effects"][0]["weaponTypes"]
    assert "Staff" in weapons and "Wand" not in weapons


def test_every_source_reference_resolves_or_is_recorded(bundle, catalog, raw_gems):
    missing_refs = []
    for row in bundle:
        if row.get("borrowedFrom"):
            continue
        gem = catalog[row["contentId"]]
        raw = raw_gems[row["sourceKey"]]
        effects = {effect["grantedEffectId"]: effect for effect in gem["effects"]}
        assert gem["effects"][0]["grantedEffectId"] == field(raw, "grantedEffectId")
        expected = [(key, ref) for key, ref in table_fields(raw)
                    if re.fullmatch(r"additional(?:GrantedEffectId|StatSet)\d*", key)]
        assert [(ref["field"], ref["ref"]) for ref in gem["references"]] == expected
        misses = {item["ref"]: item for item in gem["missingInSource"]}
        for ref in gem["references"]:
            assert ref["condition"] and ref["conditionSource"]["field"] == "description"
            if ref["ref"] in misses:
                assert "grantedEffectId" not in ref
                assert ref["where"] == misses[ref["ref"]]["where"]
            else:
                effect = effects[ref["grantedEffectId"]]
                if ref["field"].startswith("additionalStatSet"):
                    assert ref["statSet"] in {item["index"] for item in effect["statSets"]}
                else:
                    assert effect["grantedEffectId"] == ref["ref"]
        assert misses.keys() <= {ref for _, ref in expected}
        missing_refs.extend(misses)
    assert missing_refs == ["IceNovaPlayerOnFrostbolt"]


def test_ice_nova_missing_reference_in_catalog_and_report(catalog, report):
    expected = [{"ref": "IceNovaPlayerOnFrostbolt", "where": "Data/Gems.lua:11 additionalStatSet1",
                 "reason": "PoB 0.23.1 Skills에 정의 없음"}]
    gem = catalog["gem.IceNova"]
    assert gem["missingInSource"] == expected
    row = next(row for row in report["gems"] if row["contentId"] == gem["contentId"])
    assert row["missingInSource"] == expected
    missing_effect, = [effect for effect in row["effects"] if effect.get("ref") == "IceNovaPlayerOnFrostbolt"]
    assert missing_effect["status"] == "deferred"
    assert missing_effect["stage"] == "P7"
    assert missing_effect["reason"]
    assert missing_effect["evidence"] == expected[0]
    assert gem["references"][1]["statSet"] == 2
    assert gem["effects"][0]["statSets"][1]["label"] == "Cold-Infused"


def test_report_has_all_columns_with_five_status_counts_and_selection_fields(bundle, report):
    assert len(report["gems"]) == 54
    assert [row["contentId"] for row in report["gems"]] == [row["contentId"] for row in bundle]
    # 드롭 후보 = ready 젬(묶음 순서). 세대 1은 P5 전까지 드롭이 꺼져 있다(ContentFeatures.itemDrops).
    assert [row["contentId"] for row in report["gems"] if row["acquisition"]["readyDrop"]] == [
        row["contentId"] for row in bundle if row["ready"]
    ]
    assert len([row for row in report["gems"] if row["acquisition"]["readyDrop"]]) == 50
    total = Counter()
    for row in report["gems"]:
        fields = ("contentId", "name", "acquisition", "form", "input", "cost", "requirements", "shape", "effects",
                  "effectCounts", "storage")
        assert all(row[key] for key in fields)
        assert "readyBlockers" in row and isinstance(row["readyBlockers"], list)
        assert set(row["requirements"]) == {"level1", "level20"}
        assert type(row["ready"]) is bool
        assert row["input"].get("default") or row["input"]["reason"]
        assert row["storage"] == {"inventory": "폼 아이템", "GENR": 1, "CORE": "v3 콘텐츠 ID", "GKEY": "v2 콘텐츠 ID"}
        for cost in row["cost"]:
            assert cost["values"]
            for value in cost["values"]:
                assert all(value[key] not in (None, "") for key in ("unit", "level1", "level20"))
                if row["shape"] == "S11":
                    assert value["level20"] == "해당 없음"
        counts = Counter(effect["status"] for effect in row["effects"])
        assert counts.keys() <= set(STATUSES)
        assert row["effectCounts"] == {status: counts[status] for status in STATUSES}
        expected_blockers = []
        for effect in row["effects"]:
            assert {"status", "reason", "stage", "test", "gap", "evidence"} <= effect.keys()
            if effect["status"] == "implemented":
                assert effect["test"] and not effect["gap"]
            elif effect["status"] == "partial":
                assert effect["test"] and effect["gap"]
            elif effect["status"] == "notApplicable":
                assert effect["reason"]
            elif effect["status"] == "deferred":
                assert effect["reason"] and effect["stage"]
            elif effect["status"] == "unsupported":
                if "ref" in effect:
                    expected_blockers.append({"ref": effect["ref"]})
                else:
                    expected_blockers.append({
                        "grantedEffectId": effect["grantedEffectId"],
                        "statSet": effect["statSet"],
                        "key": effect["key"],
                    })
        assert row["readyBlockers"] == expected_blockers
        total.update(counts)
    assert report["effectCounts"] == {status: total[status] for status in STATUSES}
    assert sum(report["effectCounts"].values()) == 737
    # P4b-3(P3-1): 긴요한 시기 duration을 해당 없음으로(195 → 196).
    # P4b-4(R9): 전령의 상태 이상·명중·근접 구분 플래그 6개를 해당 없음으로(196 → 202), 빌린 사이클론 두 키를 P7로(140 → 142).
    # P4b-5: 즉발 번개 줄기·무적중 독 폭발의 엔진 화살 플래그 4개는 해당 없음.
    # 결정 288·504: 주입이 없는 얼음 노바의 base_skill_effect_duration은 해당 없음(232 → 233).
    assert report["effectCounts"]["notApplicable"] == 233
    # 결정 504: 주입을 소모하는 여섯 스킬의 효과 131개를 넘김에서 필수로(142 → 10, 363 → 494).
    # 결정 515: 넘겨 둔 철의 수호 기절 배율을 필수로(10 → 9, 494 → 495).
    assert report["effectCounts"]["deferred"] == 9
    assert report["effectCounts"]["implemented"] + report["effectCounts"]["partial"] + report["effectCounts"]["unsupported"] == 495


def test_spark_selection_and_ready_blockers_ratchet(report):
    ready_rows = {row["contentId"]: row for row in report["gems"] if row["ready"]}
    assert ready_rows.keys() == READY_GEM_BLOCKERS.keys()
    for content_id, row in ready_rows.items():
        actual = row["readyBlockers"]
        expected = READY_GEM_BLOCKERS[content_id]
        actual_keys = [json.dumps(item, sort_keys=True) for item in actual]
        expected_keys = [json.dumps(item, sort_keys=True) for item in expected]
        added = [item for item, key in zip(actual, actual_keys) if key not in expected_keys]
        removed = [item for item, key in zip(expected, expected_keys) if key not in actual_keys]
        if added:
            pytest.fail(f"{content_id}: readyBlockers가 늘었습니다: {added}")
        if removed:
            pytest.fail(
                f"{content_id}: readyBlockers가 줄었습니다. "
                f"test_gems_poe2.py의 READY_GEM_BLOCKERS 목록을 줄이세요: {removed}"
            )
        assert actual == expected

    spark = ready_rows["gem.Spark"]
    assert spark["requirements"]["level20"] == {"reqStr": 0, "reqDex": 0, "reqInt": 157}
    by_key = {(e["statSet"], e["key"]): e for e in spark["effects"]}
    for key in ("spell_minimum_base_lightning_damage", "spell_maximum_base_lightning_damage", "base_number_of_projectiles"):
        assert by_key[(1, key)]["status"] == "implemented"
        assert by_key[(1, key)]["test"]
    # 결정 504: 냉기 주입을 소모한 Spark. 시전 시간 +0.5초만 아직 빠져 있다.
    infused = [effect for effect in spark["effects"] if effect.get("statSet", 1) != 1]
    assert infused and {effect["key"] for effect in infused if effect["status"] != "implemented"} == {"base_spell_cast_time_ms"}


def test_effect_selection_validation_rejects_negative_inputs(catalog, selection):
    # 기준 선택 목록은 통과해야 한다.
    validate_effect_selection(selection, catalog, ROOT)

    # 1. 잘못된 상태
    bad = deepcopy(selection)
    bad["keys"]["active_skill_show_crush_range"]["status"] = "ignored"
    with pytest.raises(ValueError, match="알 수 없는 status"):
        validate_effect_selection(bad, catalog, ROOT)

    # 2. 낡은 키 규칙
    bad = deepcopy(selection)
    bad["keys"]["nonexistent_stale_stat_key"] = {"status": "notApplicable", "reason": "낡은 키"}
    with pytest.raises(ValueError, match="낡은 규칙"):
        validate_effect_selection(bad, catalog, ROOT)

    # 3. 낡은 statSet 규칙
    bad = deepcopy(selection)
    bad["statSets"].append({
        "contentId": "gem.Spark", "grantedEffectId": "SparkPlayer", "statSet": 99,
        "status": "deferred", "stage": "P7", "reason": "없는 statSet",
    })
    with pytest.raises(ValueError, match="낡은 statSet"):
        validate_effect_selection(bad, catalog, ROOT)

    # 4. 낡은 effects 규칙
    bad = deepcopy(selection)
    bad["effects"].append({
        "contentId": "gem.Spark", "grantedEffectId": "SparkPlayer", "statSet": 1,
        "key": "no_such_key", "status": "required",
    })
    with pytest.raises(ValueError, match="낡은 효과"):
        validate_effect_selection(bad, catalog, ROOT)

    # 5. 사유 없음 (notApplicable / deferred)
    bad = deepcopy(selection)
    bad["keys"]["active_skill_show_crush_range"] = {"status": "notApplicable"}
    with pytest.raises(ValueError, match="reason이 필수"):
        validate_effect_selection(bad, catalog, ROOT)

    bad = deepcopy(selection)
    bad["keys"]["active_skill_show_crush_range"] = {"status": "deferred", "stage": "P5", "reason": "  "}
    with pytest.raises(ValueError, match="reason이 필수"):
        validate_effect_selection(bad, catalog, ROOT)

    # 6. stages에 없는 단계
    bad = deepcopy(selection)
    bad["keys"]["active_skill_show_crush_range"] = {"status": "deferred", "stage": "P99", "reason": "없는 단계"}
    with pytest.raises(ValueError, match="stages에 정의되어 있지 않습니다"):
        validate_effect_selection(bad, catalog, ROOT)

    # 7. 시험 형식 오류 및 없는 시험(pytest / unit / autotest)
    for bad_test, pattern in (
        ("badprefix:foo", "지원하지 않는 test 접두사"),
        ("pytest:tools/compiler/test_gems_poe2.py::no_such_test_fn", "def no_such_test_fn"),
        ("unit:plugin/tests/test_gem_generation.cpp::No Such Unit Test", "POE_TEST"),
        ("autotest:GM999_NoSuchCheck", "GM999_NoSuchCheck"),
    ):
        bad = deepcopy(selection)
        bad["effects"].append({
            "contentId": "gem.Spark", "grantedEffectId": "SparkPlayer", "statSet": 1,
            "key": "base_is_projectile", "status": "required", "test": bad_test,
        })
        with pytest.raises(ValueError, match=pattern):
            validate_effect_selection(bad, catalog, ROOT)

    # 8. 규칙 없는 레벨 행 필드 / statSet 필드
    bad_catalog = deepcopy(catalog)
    bad_catalog["gem.Spark"]["effects"][0]["levels"]["1"]["unexpectedLevelField"] = 1
    with pytest.raises(ValueError, match="levelFields에 규칙이 없는"):
        validate_effect_selection(selection, bad_catalog, ROOT)

    bad_catalog = deepcopy(catalog)
    bad_catalog["gem.Spark"]["effects"][0]["statSets"][0]["unexpectedStatSetField"] = 1
    with pytest.raises(ValueError, match="statSetFields에 규칙이 없는"):
        validate_effect_selection(selection, bad_catalog, ROOT)


def test_tier_zero_active_gem_exempt_from_20_level_requirement(catalog):
    tier0 = deepcopy(catalog["gem.Spark"])
    tier0["contentId"] = "gem.SyntheticGranted"
    tier0["source"]["Tier"] = 0
    tier0["naturalMaxLevel"] = 1
    tier0["effects"][0]["levels"] = {"1": tier0["effects"][0]["levels"]["1"]}
    validate_gem_levels_and_interpolation(tier0)

    tier1_bad_max = deepcopy(tier0)
    tier1_bad_max["source"]["Tier"] = 1
    with pytest.raises(ValueError, match="naturalMaxLevel은 20"):
        validate_gem_levels_and_interpolation(tier1_bad_max)

    tier1_short = deepcopy(tier1_bad_max)
    tier1_short["naturalMaxLevel"] = 20
    with pytest.raises(ValueError, match="레벨 행이 20개 이상"):
        validate_gem_levels_and_interpolation(tier1_short)


@pytest.mark.parametrize("bad_mode", [2, 3, 0])
def test_stat_interpolation_other_than_one_rejected(catalog, bad_mode):
    gem = deepcopy(catalog["gem.Spark"])
    gem["effects"][0]["statSets"][0]["levels"]["1"]["statInterpolation"] = [1, bad_mode, 1]
    with pytest.raises(ValueError, match=r"CalcTools\.lua:161-190"):
        validate_gem_levels_and_interpolation(gem)


def test_semantic_id_baseline_includes_every_gem(catalog):
    baseline = read_json(BASELINE_PATH)
    assert baseline["contentGeneration"] == 1
    # 한 기준선 파일을 트리와 나눠 쓴다. 젬 생성기는 gem·sup만 맡는다(id_baseline.py).
    assert list(baseline["entries"]) == ["cls", "asc", "node", "gem", "sup"]
    assert {kind: len(baseline["entries"][kind]) for kind in ("gem", "sup")} == {"gem": 28, "sup": 26}
    for kind in ("gem", "sup"):
        for content_id, (name, digest) in baseline["entries"][kind].items():
            assert content_id.startswith(kind + ".")
            assert name == catalog[content_id]["name"]
            assert re.fullmatch(r"[0-9a-f]{64}", digest)


def test_baseline_accepts_only_registered_changes():
    baseline = read_json(BASELINE_PATH)
    changes = load_accepted_changes(ACCEPTED_CHANGES_PATH)
    cyclone_change, = [c for c in changes if c["id"] == "gem.Cyclone"]
    assert cyclone_change["decision"] == 271
    old_digest = cyclone_change["from"]
    new_digest = cyclone_change["to"]
    assert baseline["entries"]["gem"]["gem.Cyclone"][1] == new_digest

    # 옛 기준선 -> 새 지문: 등록된 변경이면 허용
    old_baseline = deepcopy(baseline)
    old_baseline["entries"]["gem"]["gem.Cyclone"][1] = old_digest
    rebuilt = {kind: deepcopy(baseline["entries"][kind]) for kind in GEM_KINDS}
    merged = merge_owned(old_baseline, GEM_KINDS, rebuilt, accepted_changes=changes)
    assert merged["entries"]["gem"]["gem.Cyclone"][1] == new_digest

    # 등록 목록 없이 같은 변경 시도 -> 거부
    with pytest.raises(ValueError, match="뜻이 바뀌었습니다"):
        merge_owned(old_baseline, GEM_KINDS, rebuilt)

    # 새 지문이 등록된 to와 다르면 거부
    wrong_to = deepcopy(rebuilt)
    wrong_to["gem"]["gem.Cyclone"][1] = "0" * 64
    with pytest.raises(ValueError, match="뜻이 바뀌었습니다"):
        merge_owned(old_baseline, GEM_KINDS, wrong_to, accepted_changes=changes)

    # 역방향(to -> from) 되돌리기도 거부
    reverted = deepcopy(rebuilt)
    reverted["gem"]["gem.Cyclone"][1] = old_digest
    with pytest.raises(ValueError, match="뜻이 바뀌었습니다"):
        merge_owned(baseline, GEM_KINDS, reverted, accepted_changes=changes)

    # 등록되지 않은 다른 젬의 변경은 거부
    other = deepcopy(rebuilt)
    other["gem"]["gem.Spark"][1] = "1" * 64
    with pytest.raises(ValueError, match="뜻이 바뀌었습니다"):
        merge_owned(baseline, GEM_KINDS, other, accepted_changes=changes)


def test_fingerprint_distinguishes_semantic_and_magnitude_changes(catalog):
    if not (DEFAULT_POB / "manifest.xml").is_file():
        pytest.skip("PoB 0.23.1 descriptions unavailable")
    descriptions = StatDescriptions(InputFiles(DEFAULT_POB))
    original = catalog["gem.Spark"]
    digest = fingerprint(original, descriptions)
    changed = deepcopy(original)
    changed["effects"][0]["statSets"][0]["levels"]["1"]["values"][1] += 1
    assert fingerprint(changed, descriptions) == digest
    changed["effects"][0]["statSets"][0]["stats"][:2] = reversed(changed["effects"][0]["statSets"][0]["stats"][:2])
    assert fingerprint(changed, descriptions) != digest
    changed = deepcopy(original)
    changed["references"][0]["condition"] = "Always"
    assert fingerprint(changed, descriptions) != digest


def test_regeneration_identical_to_checked_in_outputs():
    if not (DEFAULT_POB / "manifest.xml").is_file() or not (DEFAULT_RAW / "meta.json").is_file():
        pytest.skip("PoB 0.23.1 and the PoE2 0.5 raw pack are needed for regeneration")
    first = rebuild()
    assert first == rebuild()
    assert set(first) == {PACK_PATH, REPORT_PATH, BASELINE_PATH}
    assert all(contents == path.read_bytes() for path, contents in first.items())
    meta = json.loads(first[PACK_PATH])["meta"]
    assert (meta["schema"], meta["game"], meta["contentGeneration"], meta["pobVersion"]) == (
        "skyrimpoe.gems", "poe2", 1, "0.23.1",
    )
    assert "Modules/CalcTools.lua" in meta["sourceSha256"]
    assert "Modules/CalcTools.lua" in meta["pobManifestSha1"]
    subprocess.run(
        [sys.executable, "-I", str(ROOT / "tools/compiler/compile_gems_poe2.py"), "--check"],
        check=True,
    )
