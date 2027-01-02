"""Offline 1.0 trial item compilation and compatibility checks."""

import json
from types import SimpleNamespace

import pytest

import compile_items_game10 as trial
import compile_items_poe2 as items
from client_version import CLIENT_VERSION


@pytest.fixture(scope="module")
def packs():
    if not all((root / "extract-manifest.json").is_file() for root in (trial.OLD_GAME, trial.DEFAULT_GAME)):
        pytest.skip("Local 0.5 and 1.0 client snapshots unavailable")
    if not (items.DEFAULT_POB / "Modules/Data.lua").is_file():
        pytest.skip("Local 0.23.1 PoB baseline unavailable")
    if not all(path.is_file() for path in trial.equipment_files(trial.DEFAULT_GAME).values()):
        pytest.skip("Local 1.0 equipment tables unavailable")
    return json.loads(items.DEFAULT_OUT.read_bytes()), trial.compile_client_items()


def by_id(pack, section):
    return {row["id"]: row for row in pack[section]}


def test_client_trial_migrates_bases_without_changing_saved_ids(packs):
    baseline, candidate = packs
    meta = candidate["meta"]
    assert (meta["gameVersion"], meta["clientGameVersion"], meta["playable"]) == ("1.0-preview", CLIENT_VERSION, False)
    added = meta["trial"]["addedAffixes"]
    for section, count in (("bases", 695), ("affixes", 1235)):
        kept = tuple(by_id(candidate, section))[:count]
        assert tuple(by_id(baseline, section)) == kept
        assert tuple(by_id(candidate, section))[count:] == (tuple(added) if section == "affixes" else ())
    for section in ("rules", "names", "currencies", "charms"):
        assert candidate[section] == baseline[section]

    old, new = by_id(baseline, "bases"), by_id(candidate, "bases")
    bow = new["base.Greatbow"]
    assert (bow["nameEn"], bow["dropLevel"]) == ("Double Limb Bow", 54)
    assert old["base.Greatbow"]["implicitLines"] == []
    assert meta["trial"]["appliedFixedEffects"]["base.Greatbow"]["client"][0]["modId"] == "BowImplicitRepeatChance1"
    assert new["base.Abyssal_Cuirass"]["armour"] == 570
    assert "ring" in new["base.Grasping_Mail"]["tags"]
    assert new["base.Splintered_Tower_Shield"]["clientItemClass"] == "TowerShield"
    assert new["base.Splintered_Tower_Shield"]["family"] == "Shield"


def test_client_trial_affix_changes_keep_order_and_skip_unknown_effect_mappings(packs):
    baseline, candidate = packs
    old, new = by_id(baseline, "affixes"), by_id(candidate, "affixes")
    jewel = "affix.JewelArmourBreakDuration"
    assert new[jewel]["nameEn"] == "of Resonating"
    assert new[jewel]["lines"][0]["ranges"] == [[12, 18]]
    for kind in ("Stun", "Ailment"):
        key = f"affix.Jewel{kind}ThresholdfromEnergyShield"
        assert old[key]["lines"][0]["ranges"] == [[5, 15]]
        assert new[key]["lines"][0]["ranges"] == [[8, 12]]
        assert new[key]["lines"][0]["statKey"] == f"esAs{kind}ThresholdPct"
    assert new["affix.JewelCurseDelay"]["lines"][0]["text"] == "8% faster Curse Activation"
    assert new["affix.JewelSlowEffectOnSelf"]["lines"][0]["ranges"] == [[6, 6]]
    assert not candidate["meta"]["trial"]["baselineAffixMechanics"]
    assert new["affix.CastSpeedJewellery2"]["lines"][0]["ranges"] == [[13, 14]]
    freeze = new["affix.FreezeDamageIncrease1"]
    staff = by_id(candidate, "bases")["base.Spriggan_Staff"]
    weight = items.first_weight(zip(freeze["weightKey"], freeze["weightVal"], strict=True), frozenset(staff["tags"]))
    assert staff["nameEn"] == "Druidic Staff" and weight == 0


def test_affixes_that_1_0_added_replace_the_ones_it_switched_off(packs):
    _, candidate = packs
    affixes, staff = by_id(candidate, "affixes"), by_id(candidate, "bases")["base.Ashen_Staff"]
    rolls = lambda key: items.first_weight(list(zip(affixes[key]["weightKey"], affixes[key]["weightVal"], strict=True)), frozenset(staff["tags"]))
    assert rolls("affix.SpellDamageOnTwoHandWeapon8") == 0
    best = affixes["affix.MoreSpellDamageOnTwoHandWeapon8"]
    assert rolls(best["id"]) == 1 and best["rollable"] and best["level"] == 80
    assert [(line["template"], line["ranges"], line["statKey"]) for line in best["lines"]] == [
        ("#% more Spell Damage", [[88, 99]], "spellDamageMorePct")]
    hybrid = affixes["affix.MoreSpellDamageAndManaOnTwoHandWeapon7"]
    assert [line["ranges"] for line in hybrid["lines"]] == [[[35, 40]], [[83, 90]]]
    crit, = affixes["affix.LocalIncreasedCriticalStrikeChance6"]["lines"]
    assert (crit["scope"], crit["statKey"], crit["ranges"]) == ("local", "local.incCritChancePct", [[57, 66]])
    # What cannot roll yet is listed with the line that stands in the way.
    assert candidate["meta"]["trial"]["unsupportedNewAffixes"]["CurseMagnitude"] == ["#% increased Curse Magnitudes"]


def test_two_hand_damage_matches_client_in_runtime_min_max_order(packs):
    baseline, candidate = packs
    old, new = by_id(baseline, "affixes"), by_id(candidate, "affixes")
    client = trial.indexed(items.Sources(items.DEFAULT_POB, trial.DEFAULT_GAME / "tables/data/balance"), "mods")
    changed = {key for key in old if key.startswith(tuple(
        f"affix.LocalAdded{damage}DamageTwoHand" for damage in trial.DAMAGE_TYPES
    )) and old[key]["lines"] != new[key]["lines"]}
    assert len(changed) == 36
    for key in changed:
        row = client[key.removeprefix("affix.")]
        previous, = old[key]["lines"]
        line, = new[key]["lines"]
        assert line["ranges"] == [row["Stat1Value"], row["Stat2Value"]]
        assert all(line[field] == previous[field] for field in ("statKey", "scope", "template", "templateKo"))
        expected_weights = {}
        for tag, weight in trial.weights(row):
            expected_weights.setdefault(tag, weight)
        assert list(zip(new[key]["weightKey"], new[key]["weightVal"], strict=True)) == list(expected_weights.items())
    cold = new["affix.LocalAddedColdDamageTwoHand10"]
    assert cold["lines"][0]["text"] == "Adds (102-114) to (154-173) Cold Damage"


def test_jewel_mapping_rejects_unknown_stat_and_wrong_sign():
    raw = {field: None for field in trial.STATS}
    raw.update(Stat1={"Id": "curse_delay_+%"}, Stat1Value=[-15, -5])
    affix = {"id": "affix.JewelCurseDelay",
             "lines": [{"template": "#% faster Curse Activation", "ranges": [[5, 15]]}]}
    assert trial.affix_lines(affix, raw, {**raw, "Stat1Value": [8, 8]}) is None
    assert trial.affix_lines(affix, raw, {**raw, "Stat1": {"Id": "different"}}) is None


def test_two_hand_mapping_rejects_reversed_raw_and_runtime_stat_order():
    raw = {field: None for field in trial.STATS}
    raw.update(Stat1={"Id": "local_minimum_added_cold_damage"}, Stat1Value=[2, 4],
               Stat2={"Id": "local_maximum_added_cold_damage"}, Stat2Value=[8, 10])
    after = {**raw, "Stat2Value": [9, 11]}
    line = {"scope": "local", "statKey": "local.addedColdMin,local.addedColdMax",
            "template": "Adds # to # Cold Damage", "ranges": [[2, 4], [8, 10]]}
    affix = {"id": "affix.LocalAddedColdDamageTwoHand2", "lines": [line]}
    assert trial.affix_lines(affix, raw, after)[0]["ranges"] == [[2, 4], [9, 11]]
    assert trial.affix_lines(affix, raw, {**after, "Stat1": raw["Stat2"], "Stat2": raw["Stat1"]}) is None
    reversed_line = {**line, "statKey": "local.addedColdMax,local.addedColdMin"}
    assert trial.affix_lines({**affix, "lines": [reversed_line]}, raw, after) is None


def test_curves_reference_the_migrated_base_values(packs):
    _, candidate = packs
    bases = by_id(candidate, "bases")
    for family, curves in candidate["curves"]["defence"].items():
        for field, points in curves.items():
            for level, point in enumerate(points, 1):
                if point is not None:
                    base = bases[point["baseId"]]
                    assert base["family"] == family and base["req"]["level"] <= level
                    assert point["value"] == base[field]
    for family, points in candidate["curves"]["weapons"].items():
        for level, point in enumerate(points, 1):
            if point is not None:
                base = bases[point["baseId"]]
                assert base["family"] == family and base["req"]["level"] <= level
                assert all(base[key] == value for key, value in point.items() if key != "baseId")


def test_trial_crossbows_carry_verified_weapon_types_reload_ms(packs):
    baseline, candidate = packs
    expected = {
        "Alloy": 700, "Blackfire": 850, "Bleak": 1000, "Bombard": 750, "Cannonade": 750,
        "Construct": 1000, "Cumbrous": 900, "Dedalian": 850, "Desolate": 1000, "Dyad": 800,
        "Elegant": 850, "Engraved": 600, "Esoteric": 950, "Flexed": 850, "Gemini": 800,
        "Makeshift": 800, "Painted": 600, "Piercing": 850, "Robust": 750, "Siege": 750,
        "Stout": 750, "Sturdy": 750, "Taut": 850, "Tense": 850, "Twin": 800, "Varnished": 600,
    }
    actual = {row["id"]: row["reloadMs"] for row in candidate["bases"] if row["family"] == "Crossbow"}
    assert actual == {f"base.{name}_Crossbow": milliseconds for name, milliseconds in expected.items()}
    assert all("reloadMs" not in row for row in baseline["bases"])
    assert all("reloadMs" not in row for row in candidate["bases"] if row["family"] != "Crossbow")
    assert candidate["meta"]["trial"]["baseChangesByField"]["reloadMs"] == len(expected)


def test_trial_weapon_mapping_preserves_zero_reload_and_rejects_negative_reload():
    base = {"family": "Crossbow", **trial.weapon_fields(12, 18, 500, 690)}
    source = SimpleNamespace(values={"weapon": None})
    old = {"client": {"DamageMin": 12, "DamageMax": 18, "CritChance": 500, "Speed": 690}}
    args = (source, "client", old, {})
    zero = {"client": [500, 690, 12, 18, 120, 0]}
    negative = {"client": [500, 690, 12, 18, 120, -1]}
    assert not trial.apply_equipment_values(base, *args, zero, {})
    assert base["reloadMs"] == 0
    with pytest.raises(ValueError, match="Unexpected crossbow reload time"):
        trial.apply_equipment_values(base, *args, negative, {})


def test_client_weapon_normalization_and_baseline_level_gates(packs):
    baseline, candidate = packs
    old, new = by_id(baseline, "bases"), by_id(candidate, "bases")
    changes = candidate["meta"]["trial"]["baseChangesByField"]
    assert [changes[key] for key in ("physMin", "physMax", "critChance", "attackRate")] == [76, 80, 8, 55]
    assert "blockChance" not in changes
    assert all(new[key]["req"]["level"] == row["req"]["level"] for key, row in old.items())
    assert old["base.Oak_Greathammer"]["dropLevel"] == 4 and new["base.Oak_Greathammer"]["req"]["level"] == 1
    assert all(new[key]["blockChance"] == row["blockChance"] for key, row in old.items() if row["family"] == "Shield")
    mixed = candidate["meta"]["trial"]["baselineMixedWeaponDamage"]
    assert mixed == ["base.Calescent_Hammer", "base.Molten_Hammer", "base.Smithing_Hammer"]
    for key in mixed:
        assert (new[key]["physMin"], new[key]["physMax"]) == (old[key]["physMin"], old[key]["physMax"])
        assert (old[key]["attackRate"], new[key]["attackRate"]) == (1.45, 1.4)
    curve = candidate["curves"]["weapons"]["OneHandMelee"][9]
    assert (curve["baseId"], curve["physMin"], curve["physMax"], curve["attackRate"]) == ("base.Slim_Mace", 12, 18, 1.45)
    pending = candidate["meta"]["trial"]["baselineFixedEffects"]
    assert pending == {}
    assert old["base.Armoured_Vest"]["implicitLines"][0]["ranges"] == [[30, 40]]
    vest, = new["base.Armoured_Vest"]["implicitLines"]
    assert vest["statKey"] == "bleedImmune" and vest["ranges"] == []
    assert old["base.Tribal_Bow"]["implicitLines"] == []
    bow, = new["base.Tribal_Bow"]["implicitLines"]
    assert (bow["scope"], bow["statKey"], bow["ranges"]) == ("global", "additionalPoisonStacks", [[1, 1]])


def test_every_trial_fixed_effect_has_a_runtime_key(packs):
    baseline, candidate = packs
    old, new = by_id(baseline, "bases"), by_id(candidate, "bases")
    meta = candidate["meta"]["trial"]
    applied = meta["appliedFixedEffects"]
    new_rolled = {"base.Alloy_Crossbow", "base.Champion_Cuirass", "base.Crown_Mace", "base.Marching_Mace", "base.Plated_Mace",
                  "base.Morning_Star", "base.Esoteric_Crossbow", "base.Glorious_Plate", "base.Greatbow",
                  "base.Havoc_Raiment", "base.Strider_Vest"}
    extra_bolt_bases = {"base.Bleak_Crossbow", "base.Engraved_Crossbow", "base.Varnished_Crossbow"}
    rain_bolt_bases = {"base.Dyad_Crossbow", "base.Gemini_Crossbow", "base.Twin_Crossbow"}
    new_constant = extra_bolt_bases | {
        "base.Lumen_Mace", "base.Colosseum_Plate", "base.Blackfire_Crossbow", "base.Dedalian_Crossbow",
        "base.Execratus_Hammer", "base.Exquisite_Vest", "base.Double_Limb_Bow", "base.Gladiator_Armour",
        "base.Heavy_Bow", "base.Spiked_Club", "base.Torment_Jacket",
    }
    new_applied = new_rolled | new_constant
    active_replacements = {"base.Conqueror_Plate": ("global", "intimidateWhenHitSeconds"),
                           "base.Artillery_Bow": ("local", "local.bowRainIncreasedPct"),
                           "base.Obliterator_Bow": ("local", "local.bowRainIncreasedPct"),
                           "base.Construct_Hammer": ("global", "slamJaggedGroundChancePct"),
                           "base.Fortified_Hammer": ("global", "slamJaggedGroundChancePct"),
                           "base.Enlightened_Robe": ("global", "maxElementalInfusions"),
                           "base.Elegant_Crossbow": ("local", "local.boltPierceCount"),
                           "base.Piercing_Crossbow": ("local", "local.boltPierceCount"),
                           "base.Corvus_Mantle": ("global", "temporaryMinionLimit"),
                           "base.Devout_Garb": ("global", "accuracyFromIntelligence"),
                           "base.Heroic_Armour": ("global", "bannerAuraMagnitudeIncPct"),
                           "base.Revered_Vestments": ("global", "immuneToCurses")}
    kill_glory_bases = {"base.Akoyan_Club", "base.Jade_Club"}
    assert set(applied) == active_replacements.keys() | new_applied | rain_bolt_bases | kill_glory_bases | {
        "base.Brigand_Mace", "base.Marauding_Mace",
    }
    assert meta["baselineFixedEffects"] == {}
    for key, proof in applied.items():
        assert proof["runtimeStatus"] == "implemented" and proof["requiresFreshTrialRecord"]
        assert all(line["statKey"] and line["templateKo"] for line in new[key]["implicitLines"])
        if key in kill_glory_bases:
            before, = old[key]["implicitLines"]
            after, = new[key]["implicitLines"]
            assert not proof["baselinePackStatKeys"]
            assert proof["rollRanges"] == {"baseline": before["ranges"], "trial": []}
            assert after["templateKo"] != before["templateKo"]
            assert (after["scope"], after["statKey"], after["ranges"]) == ("global", "gloryOnKill", [])
            continue
        if key in ("base.Brigand_Mace", "base.Marauding_Mace"):
            assert proof["implicitLineCounts"] == {"baseline": 0, "trial": 1}
            assert proof["rollRanges"] == {"baseline": [], "trial": new[key]["implicitLines"][0]["ranges"]}
            continue
        if key in rain_bolt_bases:
            before, = old[key]["implicitLines"]
            after, = new[key]["implicitLines"]
            assert before["template"] == "Loads an additional bolt" and "statKey" not in before
            assert (after["scope"], after["statKey"]) == ("local", "local.rainAdditionalCount")
            assert proof["rollRanges"] == {"baseline": [], "trial": []} and not before["ranges"] and not after["ranges"]
            assert proof["before"][0]["stats"] == [{"id": "base_number_of_crossbow_bolts", "range": [1, 1]}]
            assert proof["client"][0]["stats"] == [{"id": "rain_skills_fire_X_additional_projectiles", "range": [1, 1]}]
            continue
        if key in new_applied:
            lines = new[key]["implicitLines"]
            assert not old[key]["implicitLines"] and not proof["before"] and not proof["baselinePackStatKeys"]
            assert len(proof["client"]) == 1 and proof["client"][0]["stats"]
            assert proof["implicitLineCounts"] == {"baseline": 0, "trial": 2 if key == "base.Double_Limb_Bow" else 1}
            assert len(lines) == proof["implicitLineCounts"]["trial"]
            assert proof["rollRanges"] == {"baseline": [], "trial": [bounds for line in lines for bounds in line["ranges"]]}
            for line in lines:
                source_range = proof["client"][0]["stats"][0]["range"]
                if key == "base.Alloy_Crossbow":
                    assert source_range == [-15, -10]
                    source_range = [10, 15]
                assert line["ranges"] == ([source_range] if key in new_rolled else [])
                if key in extra_bolt_bases:
                    assert (line["scope"], line["statKey"]) == ("local", "local.additionalBolts")
                    assert proof["client"][0]["stats"] == [{"id": "base_number_of_crossbow_bolts", "range": [1, 1]}]
            continue
        before, = old[key]["implicitLines"]
        after, = new[key]["implicitLines"]
        rolled = {"base.Corvus_Mantle": [[1, 2]], "base.Heroic_Armour": [[12, 20]]}.get(key, [])
        assert proof["rollRanges"] == {"baseline": before["ranges"], "trial": rolled}
        assert len(before["ranges"]) == 1 and after["ranges"] == rolled
        assert proof["implicitLineCounts"] == {"baseline": 1, "trial": 1}
        assert proof["baselinePackStatKeys"] == ([before["statKey"]] if "statKey" in before else [])
        assert proof["before"][0]["modId"] != proof["client"][0]["modId"]
        assert (after["scope"], after["statKey"]) == active_replacements[key]
    assert applied["base.Conqueror_Plate"]["client"][0]["stats"] == [
        {"id": "intimidate_enemies_for_X_seconds_when_they_hit_you", "range": [4, 4]},
    ]
    assert applied["base.Execratus_Hammer"]["client"][0]["stats"] == [
        {"id": "gain_X_reckoning_when_hit", "range": [1, 1]},
    ]
    for key in ("base.Artillery_Bow", "base.Obliterator_Bow"):
        assert applied[key]["client"][0]["stats"] == [
            {"id": "bow_rain_skills_number_of_arrows_+%", "range": [50, 50]},
        ]
        assert applied[key]["rollRanges"] == {"baseline": [[50, 50]], "trial": []}


def test_client_literal_display_keeps_signed_units_and_hidden_numbers_out_of_tooltips(packs):
    _, candidate = packs
    bases = by_id(candidate, "bases")
    assert [(line["statKey"], line["text"]) for line in bases["base.Double_Limb_Bow"]["implicitLines"]] == [
        ("local.projectileRangeIncPct", "50% reduced Projectile Range"),
        ("local.maximumQualityBonus", "+20% to Maximum Quality"),
    ]
    for key, scope, stat, text in [
        ("base.Lumen_Mace", "local", "local.holyflame", "Your Strikes are Holyflame Boosted once every 8 seconds"),
        ("base.Colosseum_Plate", "global", "avoidLightStun", "Cannot be Light Stunned"),
    ]:
        line, = bases[key]["implicitLines"]
        assert (line["scope"], line["statKey"], line["ranges"], line["text"]) == (scope, stat, [], text)
    blackfire = bases["base.Blackfire_Crossbow"]
    assert (blackfire["physMin"], blackfire["physMax"]) == (18, 103)
    assert [line["text"] for line in blackfire["implicitLines"]] == ["20% more Ignite duration"]
    assert candidate["meta"]["trial"]["appliedFixedEffects"]["base.Blackfire_Crossbow"]["client"][0]["stats"] == [
        {"id": "local_weapon_implicit_hidden_%_base_damage_is_fire", "range": [35, 35]},
        {"id": "local_blackfire_implicit_ignite_duration_+%_final", "range": [20, 20]},
    ]
    assert candidate["meta"]["trial"]["appliedFixedEffects"]["base.Dedalian_Crossbow"]["client"][0]["stats"] == [
        {"id": "critical_strike_chance_+%_from_far_combat_distance", "range": [100, 100]},
    ]


def test_trial_armour_movement_uses_only_body_and_shield_source_rows(packs):
    baseline, candidate = packs
    assert not any("armourMovementPenaltyPct" in row for row in baseline["bases"])
    rows = by_id(candidate, "bases")
    assert {row["family"] for row in rows.values() if "armourMovementPenaltyPct" in row} == {"Body", "Shield"}
    for name, penalty in {"Exquisite_Vest": 3, "Chain_Mail": 4, "Conqueror_Plate": 5,
                          "Splintered_Tower_Shield": 3, "Aureate_Targe": 1.5}.items():
        assert rows[f"base.{name}"]["armourMovementPenaltyPct"] == penalty
    assert "armourMovementPenaltyPct" not in rows["base.Alloy_Crossbow"]
    line, = rows["base.Exquisite_Vest"]["implicitLines"]
    assert (line["scope"], line["statKey"], line["ranges"]) == ("global", "ignoreArmourMovementPenalties", [])
    line, = rows["base.Alloy_Crossbow"]["implicitLines"]
    assert (line["scope"], line["statKey"], line["ranges"]) == ("global", "skillMovementPenaltyReductionPct", [[10, 15]])
    assert line["text"] == "(10-15)% reduced Movement Speed Penalty from using Skills while moving"


def test_armour_movement_rejects_unverified_units():
    with pytest.raises(ValueError, match="Unverified ArmourTypes movement penalty"):
        trial.armour_movement_penalty("Body", {"IncreasedMovementSpeed": -3}, "fake")
    with pytest.raises(ValueError, match="Unverified ArmourTypes movement penalty"):
        trial.armour_movement_penalty("Boots", {"IncreasedMovementSpeed": -300}, "fake")


def test_base_ordinals_require_exact_utf16_row_order():
    first = "First".encode("utf-16-le") + b"\0\0"
    second = "Second".encode("utf-16-le") + b"\0\0"
    record = lambda offset: offset.to_bytes(8, "little") + bytes(357)
    data = b"\x02\0\0\0" + record(8) + record(8 + len(first)) + b"\xbb" * 8 + first + second
    trial.verify_base_ordinals(data, ["First", "Second"])
    with pytest.raises(ValueError, match="Unexpected DAT base ordinal"):
        trial.verify_base_ordinals(data, ["Second", "First"])
    with pytest.raises(ValueError, match="Unexpected DAT base ordinal"):
        trial.verify_base_ordinals(data, ["First", "Sec"])


def test_decoded_client_equipment_checks_ordinal_and_weapon_units():
    row = trial.Struct("<Q8xi16x5i")
    marker = b"\xbb" * 8
    one = (1).to_bytes(4, "little")
    fields = (500, 690, 12, 18, 13, 0)
    data = one + row.pack(1, *fields) + marker
    assert trial.decode_equipment_rows(data, ["First", "Second"], "weapontypes") == {"Second": list(fields)}
    with pytest.raises(ValueError, match="base reference"):
        trial.decode_equipment_rows(data, ["First"], "weapontypes")
    with pytest.raises(ValueError, match="Unexpected DAT layout"):
        trial.decode_equipment_rows(data[:-1], ["First", "Second"], "weapontypes")
    assert trial.weapon_fields(12, 18, 500, 690) == {"physMin": 12, "physMax": 18, "critChance": 5, "attackRate": 1.45}
    with pytest.raises(ValueError, match="Unexpected weapon value"):
        trial.weapon_fields(12, 18, 500, 0)


def test_defence_and_shield_trial(packs):
    _, candidate = packs
    old = json.loads(items.EXPECTED_DEFENCE.read_bytes())["rows"]
    rows = candidate["meta"]["trial"]["expectedDefense"]
    assert [r["level"] for r in rows] == list(range(1, 101))
    assert [sum(a[k] != b[k] for a, b in zip(old, rows, strict=True)) for k in
            ("bestArmour", "bestEvasion", "bestEnergyShield", "bestResistTier")] == [40, 5, 3, 0]
    assert old[79]["bestArmour"] == 1436 and rows[79]["bestArmour"] == 1411
    bases = by_id(candidate, "bases")
    assert not bases["base.Abyssal_Cuirass"]["implicitLines"]
    assert not bases["base.Assassin_Garb"]["implicitLines"]
    assert bases["base.Aureate_Targe"]["implicitLines"][0]["text"] == "Grants Skill: Parry"
    assert bases["base.Splintered_Tower_Shield"]["implicitLines"][0]["text"] == "Grants Skill: Raise Shield"


@pytest.mark.parametrize(("base", "bounds"), [("base.Brigand_Mace", [15, 25]), ("base.Marauding_Mace", [150, 250])])
def test_new_local_armour_break_is_exclusive_to_the_weapon(packs, base, bounds):
    baseline, candidate = packs
    assert not by_id(baseline, "bases")[base]["implicitLines"]
    line, = by_id(candidate, "bases")[base]["implicitLines"]
    assert (line["scope"], line["statKey"], line["ranges"]) == ("local", "local.flatArmourBreak", [bounds])
    assert line["templateKo"] == "명중 시 방어구 {0} 파괴"
