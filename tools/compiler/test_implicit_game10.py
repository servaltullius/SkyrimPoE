"""Check fixed effect migration against both verified client snapshots."""

from copy import deepcopy

import pytest

import compile_items_poe2 as items
import implicit_game10 as compiler
from client_version import CLIENT_VERSION
from preview_items_poe2 import DEFAULT_GAME, OLD_GAME, game_manifest, indexed, verified_hashes


@pytest.fixture(scope="module")
def inputs():
    if not all((root / "extract-manifest.json").is_file() for root in (OLD_GAME, DEFAULT_GAME)):
        pytest.skip("Local 0.5 and 1.0 client snapshots unavailable")
    sources = []
    for root, version in ((OLD_GAME, "0.5.5h"), (DEFAULT_GAME, CLIENT_VERSION)):
        manifest = game_manifest(root, version)
        source = items.Sources(items.DEFAULT_POB, root / "tables/data/balance")
        sources.append((indexed(source, "baseitemtypes"), indexed(source, "mods")))
        verified_hashes(source, manifest)
    pack = {row["id"]: row for row in items.Sources(items.DEFAULT_POB, DEFAULT_GAME).json(
        items.DEFAULT_OUT, "pack")["bases"]}
    return pack, *sources


def migrate(inputs, pack_id, old_name, *, fresh_trial=False):
    pack, (old_bases, old_mods), (new_bases, new_mods) = inputs
    before, = [row for row in old_bases.values() if row["Name"] == old_name and row["Id"] in new_bases]
    return compiler.migrate_implicit(pack[pack_id], before, new_bases[before["Id"]], old_mods, new_mods,
                                     fresh_trial=fresh_trial)


@pytest.mark.parametrize(("name", "expected"), [
    ("Rawhide Belt", [30, 40]), ("Linen Belt", [30, 40]), ("Fine Belt", [0.25, 0.33]),
])
def test_belt_values_change_in_place_with_no_runtime_flask_bonus(inputs, name, expected):
    pack_id = "base." + name.replace(" ", "_")
    original = inputs[0][pack_id]
    snapshot = deepcopy(original)
    result = migrate(inputs, pack_id, name)
    assert result.keys() == {"implicitLines"}
    for before, after in zip(original["implicitLines"], result["implicitLines"], strict=True):
        assert before["template"] == after["template"]
        if before.get("statKey") == "item.charmSlots":
            assert before == after and original["charmSlots"] == [1, 3]
        else:
            assert "statKey" not in after and after["ranges"] == [expected]
            assert items.stat_line(after["text"])["ranges"] == [expected]
    assert original == snapshot


@pytest.mark.parametrize(("name", "key", "expected"), [
    ("Construct Crossbow", "cooldownRecoveryIncPct", [15, 25]),
    ("Desolate Crossbow", "cooldownRecoveryIncPct", [15, 25]),
    ("Lamellar Mail", "cooldownRecoveryIncPct", [15, 20]),
    ("Hardleather Coat", "evasionAsDeflectionPct", [15, 20]),
    ("Slayer Armour", "evasionAsExtraArmourPct", [5, 8]),
])
def test_runtime_globals_add_a_new_roll_only_to_previously_empty_bases(inputs, name, key, expected):
    pack_id = "base." + name.replace(" ", "_")
    line, = migrate(inputs, pack_id, name)["implicitLines"]
    assert line["scope"] == "global" and line["statKey"] == key and line["ranges"] == [expected]
    assert inputs[0][pack_id]["implicitLines"] == []


def test_replacement_effects_do_not_reinterpret_old_saved_rolls(inputs):
    assert migrate(inputs, "base.Arcane_Raiment", "Arcane Raiment") is None
    assert migrate(inputs, "base.Mail_Coat", "Mail Coat") is None
    assert migrate(inputs, "base.Piercing_Crossbow", "Piercing Crossbow") is None


@pytest.mark.parametrize(("name", "old_key", "new_key", "expected"), [
    ("Arcane Raiment", "incEsRechargeRatePct", "arcaneSurgeEffectIncPct", [25, 35]),
    ("Mail Coat", "incomingSlowPotencyRedPct", "charmEffectIncPct", [15, 25]),
])
def test_fresh_trial_replaces_only_the_verified_old_line(inputs, name, old_key, new_key, expected):
    pack_id = "base." + name.replace(" ", "_")
    baseline, = inputs[0][pack_id]["implicitLines"]
    assert baseline["statKey"] == old_key
    line, = migrate(inputs, pack_id, name, fresh_trial=True)["implicitLines"]
    assert line["scope"] == "global" and line["statKey"] == new_key and line["ranges"] == [expected]
    assert items.stat_line(line["text"])["ranges"] == [expected]
    assert baseline["statKey"] == old_key


def test_fresh_trial_replacement_rejects_an_unrecognized_old_roll(inputs):
    pack, (old_bases, old_mods), (new_bases, new_mods) = inputs
    old, = [row for row in old_bases.values() if row["Name"] == "Mail Coat"]
    row = deepcopy(pack["base.Mail_Coat"])
    row["implicitLines"][0]["ranges"] = [[15, 25]]
    assert compiler.migrate_implicit(row, old, new_bases[old["Id"]], old_mods, new_mods, fresh_trial=True) is None


def test_armoured_vest_gains_independent_bleeding_immunity_without_a_roll(inputs):
    pack_id = "base.Armoured_Vest"
    assert migrate(inputs, pack_id, "Armoured Vest") is None
    line, = migrate(inputs, pack_id, "Armoured Vest", fresh_trial=True)["implicitLines"]
    assert line == {"ranges": [], "scope": "global", "statKey": "bleedImmune",
                    "template": "You are Immune to Bleeding", "templateKo": "출혈에 면역",
                    "text": "You are Immune to Bleeding"}
    assert inputs[0][pack_id]["implicitLines"][0]["ranges"] == [[30, 40]]


def test_armoured_vest_rejects_an_unrecognized_client_immunity_flag(inputs):
    pack, (old_bases, old_mods), (new_bases, new_mods) = inputs
    before, = [base for base in old_bases.values() if base["Name"] == "Armoured Vest"]
    key = "BodyArmourImplicitImmuneToBleed1"
    mods = {**new_mods, key: {**new_mods[key], "Stat1Value": [2, 2]}}
    assert compiler.migrate_implicit(pack["base.Armoured_Vest"], before, new_bases[before["Id"]],
                                     old_mods, mods, fresh_trial=True) is None


def test_tribal_bow_applies_the_client_global_poison_stack_in_a_fresh_trial(inputs):
    pack_id = "base.Tribal_Bow"
    assert migrate(inputs, pack_id, "Tribal Bow") is None
    line, = migrate(inputs, pack_id, "Tribal Bow", fresh_trial=True)["implicitLines"]
    assert line["scope"] == "global" and line["statKey"] == "additionalPoisonStacks"
    assert line["ranges"] == [[1, 1]]
    assert line["text"] == "Targets can be affected by +1 of your Poisons at the same time"
    assert inputs[0][pack_id]["implicitLines"] == []


def test_pending_evidence_records_removed_and_client_stats_without_mutating_the_baseline(inputs):
    pack, (old_bases, old_mods), (new_bases, new_mods) = inputs
    row = pack["base.Piercing_Crossbow"]
    old, = [base for base in old_bases.values() if base["Name"] == "Piercing Crossbow"]
    new = new_bases[old["Id"]]
    original = deepcopy(row)
    report = compiler.pending_implicit_evidence(row, old, new, old_mods, new_mods)
    assert report["runtimeStatus"] == "deferred"
    assert report["baselinePackStatKeys"] == ["projectilePierceChancePct"]
    assert report["before"][0]["modId"] == "CrossbowImplicitChanceToPierce1"
    assert report["client"][0]["stats"] == [
        {"id": "crossbow_bolt_additional_number_of_targets_to_pierce", "range": [1, 1]},
    ]
    preview = compiler.migrate_implicit(row, old, new, old_mods, new_mods, fresh_trial=True)
    line, = preview["implicitLines"]
    assert line["ranges"] == [] and line["statKey"] == "local.boltPierceCount"
    assert row == original


@pytest.mark.parametrize(("name", "old_range", "stat_key", "bounds", "english"), [
    ("Corvus Mantle", [20, 30], "temporaryMinionLimit", [[1, 2]],
     "Temporary Minion Skills have +(1-2) to Limit of Minions summoned"),
    ("Devout Garb", [7, 13], "accuracyFromIntelligence", [], "Gain Accuracy Rating equal to your Intelligence"),
    ("Heroic Armour", [60, 80], "bannerAuraMagnitudeIncPct", [[12, 20]],
     "Banner Skills have (12-20)% increased Aura Magnitudes"),
    ("Revered Vestments", [1, 1], "immuneToCurses", [], "Immune to Curses"),
])
def test_fresh_replacement_discards_the_old_roll(inputs, name, old_range, stat_key, bounds, english):
    key = "base." + name.replace(" ", "_")
    before, = inputs[0][key]["implicitLines"]
    assert before["ranges"] == [old_range] and "statKey" in before
    assert migrate(inputs, key, name) is None
    line, = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    assert (line["scope"], line["statKey"], line["ranges"], line["text"]) == ("global", stat_key, bounds, english)
    assert any("가" <= char <= "힣" for char in line["templateKo"]) and ("{0}" in line["templateKo"]) == bool(bounds)


@pytest.mark.parametrize(("name", "expected"), [
    ("Double Limb Bow", [("local", "local.projectileRangeIncPct", "50% reduced Projectile Range"),
                         ("local", "local.maximumQualityBonus", "+20% to Maximum Quality")]),
    ("Gladiator Armour", [("global", "gloryWhenHit", "Generate 1 Glory when Hit by an Enemy")]),
    ("Heavy Bow", [("global", "additionalMarks", "Mark Skills have +1 to Limit")]),
    ("Spiked Club", [("local", "local.meleeStrikeRangeIncPct", "25% increased Melee Strike Range with this weapon")]),
    ("Torment Jacket", [("global", "tailwindOnStealth", "Gain 1 Tailwind when you enter Stealth")]),
])
def test_new_constant_effect_applies_only_to_fresh_trial(inputs, name, expected):
    key = "base." + name.replace(" ", "_")
    assert inputs[0][key]["implicitLines"] == []
    assert migrate(inputs, key, name) is None
    lines = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    assert [(line["scope"], line["statKey"], line["text"]) for line in lines] == expected
    assert all(line["template"] == line["text"] and not line["ranges"] and line["templateKo"] for line in lines)


def test_fresh_enlightened_robe_raises_every_infusion_maximum(inputs):
    key, name = "base.Enlightened_Robe", "Enlightened Robe"
    before, = inputs[0][key]["implicitLines"]
    assert before["ranges"] == [[40, 50]]
    assert migrate(inputs, key, name) is None
    line, = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    english = "+1 to maximum number of Elemental Infusions"
    assert line == {"scope": "global", "statKey": "maxElementalInfusions", "ranges": [],
                    "template": english, "text": english, "templateKo": "원소 주입 수치 최대치 +1"}


@pytest.mark.parametrize("name", ["Construct Hammer", "Fortified Hammer"])
def test_fresh_hammer_uses_fixed_jagged_ground_chance_in_place_of_daze(inputs, name):
    key = "base." + name.replace(" ", "_")
    before, = inputs[0][key]["implicitLines"]
    assert before["statKey"] == "dazeChancePct" and before["ranges"] == [[40, 40]]
    assert migrate(inputs, key, name) is None
    line, = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    english = "25% chance for Slam Skills to create Jagged Ground"
    assert line == {"scope": "global", "statKey": "slamJaggedGroundChancePct", "ranges": [],
                    "template": english, "text": english, "templateKo": "강타 스킬이 25% 확률로 요철 지대 생성"}


def test_fresh_dedalian_adds_local_aimed_shot_without_a_saved_roll(inputs):
    key, name = "base.Dedalian_Crossbow", "Dedalian Crossbow"
    assert inputs[0][key]["implicitLines"] == []
    assert migrate(inputs, key, name) is None
    line, = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    assert line == {"scope": "local", "statKey": "local.aimedShot", "ranges": [],
                    "template": "Aimed Shot", "text": "Aimed Shot", "templateKo": "조준 사격"}


def test_fresh_execratus_adds_one_reckoning_on_enemy_hit_without_a_saved_roll(inputs):
    key, name = "base.Execratus_Hammer", "Execratus Hammer"
    assert inputs[0][key]["implicitLines"] == []
    assert migrate(inputs, key, name) is None
    line, = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    english = "Gain 1 Reckoning when Hit by an Enemy"
    assert line == {"scope": "global", "statKey": "reckoningWhenHit", "ranges": [],
                    "template": english, "text": english, "templateKo": "적에게 명중당하면 역습 1 획득"}


@pytest.mark.parametrize("name", ["Elegant Crossbow", "Piercing Crossbow"])
def test_fresh_crossbow_uses_fixed_local_bolt_pierce(inputs, name):
    key = "base." + name.replace(" ", "_")
    before, = inputs[0][key]["implicitLines"]
    assert before["statKey"] == "projectilePierceChancePct" and before["ranges"] == [[20, 30]]
    assert migrate(inputs, key, name) is None
    line, = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    assert line == {"scope": "local", "statKey": "local.boltPierceCount", "ranges": [],
                    "template": "Bolts Pierce 1 additional target", "text": "Bolts Pierce 1 additional target",
                    "templateKo": "볼트가 추가 대상 1마리 관통"}


@pytest.mark.parametrize(("name", "scope", "stat_key", "bounds", "korean"), [
    ("Alloy Crossbow", "global", "skillMovementPenaltyReductionPct", [10, 15],
     "이동 중 스킬 사용 시 적용되는 이동 속도 페널티 {0}% 감소"),
    ("Champion Cuirass", "local", "local.allyArmourPct", [10, 15],
     "이 아이템의 방어도의 {0}%가 접근해 있는 동료들에게 부여됨"),
    ("Crown Mace", "global", "empoweredSlamAftershockChancePct", [20, 25],
     "강화된 강타가 {0}%의 초과 확률로 여진 유발"),
    ("Marching Mace", "global", "empoweredSlamAftershockChancePct", [20, 25],
     "강화된 강타가 {0}%의 초과 확률로 여진 유발"),
    ("Plated Mace", "global", "empoweredSlamAftershockChancePct", [20, 25],
     "강화된 강타가 {0}%의 초과 확률로 여진 유발"),
    ("Morning Star", "local", "local.sunderChancePct", [15, 20],
     "명중 시 {0}%의 확률로 완전히 파괴된 방어구를 산산조각 냄"),
    ("Esoteric Crossbow", "local", "local.mergingDoubleChancePct", [15, 20],
     "{0}% 확률로 합쳐지는 스킬의 투사체 2배"),
    ("Greatbow", "local", "local.attackRepeatChancePct", [20, 25], "반복 가능 공격이 {0}% 확률로 1회 추가로 반복"),
    ("Glorious Plate", "global", "gloryOnWarcry", [3, 5], "함성 사용 시 스킬이 영광 {0} 생성"),
    ("Havoc Raiment", "global", "offeringEffectIncPct", [20, 30], "공물 스킬의 버프 효과 {0}% 증가"),
    ("Strider Vest", "global", "markEffectIncPct", [15, 20], "플레이어의 징표 스킬의 효과 {0}% 증가"),
])
def test_new_rolled_effect_applies_only_to_fresh_trial(inputs, name, scope, stat_key, bounds, korean):
    key = "base." + name.replace(" ", "_")
    assert inputs[0][key]["implicitLines"] == []
    assert migrate(inputs, key, name) is None
    line, = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    assert (line["scope"], line["statKey"], line["ranges"], line["templateKo"]) == (scope, stat_key, [bounds], korean)
    assert "Inactive" not in line["text"]


def test_fresh_blackfire_requires_both_client_stats_and_an_empty_baseline(inputs):
    pack, (old_bases, old_mods), (new_bases, new_mods) = inputs
    key = "base.Blackfire_Crossbow"
    row = deepcopy(pack[key])
    before, = [base for base in old_bases.values() if base["Name"] == "Blackfire Crossbow" and base["Id"] in new_bases]
    after = new_bases[before["Id"]]
    mod_id = "CrossbowImplicitFireDamageAndIgniteDuration1"
    assert compiler.migrate_implicit(row, before, after, old_mods, new_mods) is None
    line, = compiler.migrate_implicit(row, before, after, old_mods, new_mods, fresh_trial=True)["implicitLines"]
    assert line == {"scope": "local", "statKey": "local.blackfire", "ranges": [],
                    "template": "20% more Ignite duration", "text": "20% more Ignite duration",
                    "templateKo": "점화 지속시간 20% 증폭"}
    for field, value in (("Stat1Value", [36, 36]), ("Stat2Value", [21, 21])):
        changed = {**new_mods, mod_id: {**new_mods[mod_id], field: value}}
        assert compiler.migrate_implicit(row, before, after, old_mods, changed, fresh_trial=True) is None
    row["implicitLines"].append(line)
    assert compiler.migrate_implicit(row, before, after, old_mods, new_mods, fresh_trial=True) is None


def test_conqueror_replacement_has_constant_text_and_no_saved_roll(inputs):
    key, name = "base.Conqueror_Plate", "Conqueror Plate"
    before, = inputs[0][key]["implicitLines"]
    assert before["statKey"] == "stunThresholdIncPct" and before["ranges"] == [[30, 40]]
    assert migrate(inputs, key, name) is None
    line, = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    assert line == {"scope": "global", "statKey": "intimidateWhenHitSeconds", "ranges": [],
                    "template": "Intimidate Enemies for 4 seconds when they Hit you",
                    "templateKo": "적에게 명중당할 시 해당 적을 4초간 위협",
                    "text": "Intimidate Enemies for 4 seconds when they Hit you"}


def test_literal_replacement_rejects_changed_roll_shape_or_client_range(inputs):
    pack, (old_bases, old_mods), (new_bases, new_mods) = inputs
    row = deepcopy(pack["base.Heroic_Armour"])
    before, = [base for base in old_bases.values() if base["Name"] == "Heroic Armour"]
    after = new_bases[before["Id"]]
    mod_id = "BodyArmourImplicitBannerEffect1"
    changed_mods = {**new_mods, mod_id: {**new_mods[mod_id], "Stat1Value": [12, 19]}}
    assert compiler.migrate_implicit(row, before, after, old_mods, changed_mods, fresh_trial=True) is None
    row["implicitLines"][0]["ranges"].append([60, 80])
    assert compiler.migrate_implicit(row, before, after, old_mods, new_mods, fresh_trial=True) is None


def test_unreviewed_mod_with_an_extra_mechanic_stays_pending(inputs):
    pack, (old_bases, old_mods), (new_bases, new_mods) = inputs
    old, = [row for row in old_bases.values() if row["Name"] == "Hardleather Coat"]
    mod_id = "BodyArmourImplicitDeflection1"
    row = pack["base.Hardleather_Coat"]
    tampered = {**new_mods, mod_id: {**new_mods[mod_id], "Stat2": {"Id": "Other"}}}
    assert compiler.migrate_implicit(row, old, new_bases[old["Id"]], old_mods, tampered) is None


@pytest.mark.parametrize("name", ["Brigand Mace", "Marauding Mace"])
def test_local_break_rejects_old_records_and_changed_source(inputs, name):
    base_id = "base." + name.replace(" ", "_")
    assert migrate(inputs, base_id, name) is None
    assert migrate(inputs, base_id, name, fresh_trial=True)
    pack, old, (bases, mods) = inputs
    key = next(key for key, (item, _, _) in compiler.TRIAL_ARMOUR_BREAK.items() if item == base_id)
    changed = {**mods, key: {**mods[key], "Stat1Value": [1, 2]}}
    assert migrate((pack, old, (bases, changed)), base_id, name, fresh_trial=True) is None


@pytest.mark.parametrize("name", ["Akoyan Club", "Jade Club"])
def test_club_replaces_the_obsolete_always_hit_line_with_glory_on_kill(inputs, name):
    pack, (old, old_mods), (new, new_mods) = inputs
    base, = [b for b in old.values() if b["Name"] == name and b["Id"] in new]
    row = deepcopy(pack["base." + name.replace(" ", "_")])
    args = base, new[base["Id"]], old_mods, new_mods
    assert compiler.migrate_implicit(row, *args) is None
    line, = compiler.migrate_implicit(row, *args, fresh_trial=True)["implicitLines"]
    assert (line["scope"], line["statKey"], line["ranges"]) == ("global", "gloryOnKill", [])
    assert line["templateKo"] == "적 처치 시 영광 1 생성"
    row["implicitLines"][0]["statKey"] = "unexpected"
    assert compiler.migrate_implicit(row, *args, fresh_trial=True) is None
    del row["implicitLines"][0]["statKey"]
    row["implicitLines"][0]["ranges"].append([1, 1])
    assert compiler.migrate_implicit(row, *args, fresh_trial=True) is None


@pytest.mark.parametrize("name", ["Artillery Bow", "Obliterator Bow"])
def test_fresh_rain_bow_replaces_projectile_range_with_an_active_local_bonus(inputs, name):
    key = "base." + name.replace(" ", "_")
    old, = inputs[0][key]["implicitLines"]
    assert old["template"] == "#% reduced Projectile Range" and old["ranges"] == [[50, 50]]
    assert "statKey" not in old
    assert migrate(inputs, key, name) is None
    line, = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    english = "Bow Rain Skills fire 50% increased number of Projectiles"
    assert line == {"scope": "local", "statKey": "local.bowRainIncreasedPct", "ranges": [],
                    "template": english, "text": english, "templateKo": "활 비 스킬이 발사하는 투사체 개수 50% 증가"}


@pytest.mark.parametrize("name", ["Bleak Crossbow", "Engraved Crossbow", "Varnished Crossbow"])
def test_fresh_crossbow_gains_one_loaded_bolt_without_a_roll(inputs, name):
    key = "base." + name.replace(" ", "_")
    assert inputs[0][key]["implicitLines"] == []
    assert migrate(inputs, key, name) is None
    line, = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    english = "Loads an additional bolt"
    assert line == {"scope": "local", "statKey": "local.additionalBolts", "ranges": [],
                    "template": english, "text": english, "templateKo": "볼트 1개 추가 장전"}


@pytest.mark.parametrize("name", ["Dyad Crossbow", "Gemini Crossbow", "Twin Crossbow"])
def test_fresh_crossbow_replaces_extra_ammo_display_with_one_active_rain_projectile(inputs, name):
    key = "base." + name.replace(" ", "_")
    old, = inputs[0][key]["implicitLines"]
    assert old["text"] == "Loads an additional bolt" and "statKey" not in old and old["ranges"] == []
    assert migrate(inputs, key, name) is None
    line, = migrate(inputs, key, name, fresh_trial=True)["implicitLines"]
    english = "Rain Skills fire an additional Projectile"
    assert line == {"scope": "local", "statKey": "local.rainAdditionalCount", "ranges": [],
                    "template": english, "text": english, "templateKo": "비 스킬이 투사체 1개 추가 발사"}
