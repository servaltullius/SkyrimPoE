"""Client-table equipment and first-roll comparison for decision 486."""

import pytest

import preview_items_poe2 as review


def test_fixed_roll_tags_require_the_known_implicit_link_and_stat():
    implicit = review.RING_IMPLICIT
    tags = {"Ids": ["ring", "genesis_tree_minion", "unrelated"]}
    row = {"Implicit_Mods": {"Ids": ["Other"]}}
    assert review.fixed_roll_tags(row, {"Other": {"Tags": tags}}) == set()

    row["Implicit_Mods"]["Ids"].append(implicit)
    mod = {"Tags": tags, "Stat1": {"Id": "display_item_can_also_roll_ring_mods"}}
    assert review.fixed_roll_tags(row, {implicit: mod}) == {"ring"}
    with pytest.raises(ValueError, match=implicit):
        review.fixed_roll_tags(row, {implicit: {**mod, "Tags": {"Ids": ["unrelated"]}}})


def test_client_roll_uses_first_matching_weight_and_preserves_domain():
    affix = {"id": "affix.Cold", "level": 5, "domain": "equipment", "type": "prefix", "rollable": True,
             "weightKey": ["blocked", "staff"], "weightVal": [0, 1]}
    mod = {"Id": "Cold", "Level": 5, "GenerationType": {"Id": "PREFIX"}, "Domain": "ITEM", "Families": [],
           "SpawnWeight_Tags": {"Ids": ["blocked", "staff"]}, "SpawnWeight_Values": [0, 1]}
    mods = {"Cold": mod}
    pack = {"affixes": [affix]}
    tags = ({"staff"}, {"blocked", "staff"}, set(), set())
    variants = {"staff": ("equipment", *tags), "jewel": ("jewel", *tags)}
    summary, rows, counts = review.compare_client_rolls(pack, variants, mods, mods)
    assert summary["firstRollPairCounts"] == {"removed": 1}
    assert rows["affix.Cold"]["firstRoll"] == {"staff": [1, 0]}
    assert counts["staff"]["before"] == 1 and counts["staff"]["after"] == 0
    assert counts["jewel"]["before"] == counts["jewel"]["after"] == 0
    with pytest.raises(ValueError, match="affix ID has disappeared"):
        review.compare_client_rolls(pack, variants, mods, {})


@pytest.fixture(scope="module")
def report():
    for game in (review.OLD_GAME, review.DEFAULT_GAME):
        if not (game / "extract-manifest.json").is_file():
            pytest.skip("Local client snapshots unavailable")
    if not (review.items.DEFAULT_POB / "Modules/Data.lua").is_file():
        pytest.skip("Local 0.23.1 PoB baseline unavailable")
    return review.build_client_review()


def test_shield_classes_and_name_exchanges_follow_stable_game_id(report):
    assert report["playable"] is False
    assert report["summary"]["bases"] == 695
    assert report["summary"]["classTransitions"] == {
        "Shield -> CrestShield": 21, "Shield -> Targe": 21, "Shield -> TowerShield": 23,
    }
    assert report["nameLookupScope"]["oldNameAtNewGameIds"] == {
        "population": "adoptedBases", "sameFamily": True,
    }
    bases = {row["gameId"].rsplit("/", 1)[-1]: row for row in report["bases"].values()}
    for left, right in (("FourBow11", "FourBow12"), ("FourBodyInt14", "FourBodyInt15")):
        lhs, rhs = bases[left], bases[right]
        assert lhs["fieldChanges"]["Name"] == rhs["fieldChanges"]["Name"][::-1]
        assert lhs["oldNameAtNewGameIds"] == [rhs["gameId"]]
        assert rhs["oldNameAtNewGameIds"] == [lhs["gameId"]]


def test_every_first_roll_impact_has_a_base_identity_and_candidate_counts(report):
    affected = {base_id for affix in report["affixes"].values() for base_id in affix["firstRoll"]}
    assert len(affected) == report["summary"]["firstRollBases"] == 210
    for base_id in affected:
        row = report["bases"][base_id]
        assert row["gameId"].startswith("Metadata/Items/")
        assert set(row["firstRollCandidates"]) == {"directBefore", "directAfter", "before", "after"}
    bow = report["bases"]["base.Adherent_Bow"]
    assert "base.Adherent_Bow" in affected and bow["fieldChanges"] == {}


def test_affix_english_name_changes_are_reported_separately(report):
    assert report["summary"]["changedAffixes"] == 378
    assert report["summary"]["changedAffixNamesEn"] == 3
    names = {affix_id: row["nameEnChange"] for affix_id, row in report["affixes"].items() if "nameEnChange" in row}
    assert names == {
        "affix.BeltFlaskManaRecoveryRate5": ["Galvanizing", "Galvanising"],
        "affix.FireDamagePrefixOnTwoHandWeapon5": ["Smoldering", "Smouldering"],
        "affix.JewelArmourBreakDuration": ["Resonating", "of Resonating"],
    }


def test_fixed_ring_exists_in_both_clients_and_staff_zero_blocks_roll(report):
    mail = report["bases"]["base.Grasping_Mail"]
    assert mail["fixedRollTags"] == [["ring"], ["ring"]]
    assert mail["firstRollCandidates"] == {
        "directBefore": 191, "directAfter": 191, "before": 299, "after": 299,
    }
    assert all("base.Grasping_Mail" not in row["firstRoll"] for row in report["affixes"].values())
    staff = report["bases"]["base.Spriggan_Staff"]
    assert staff["fieldChanges"]["Name"] == ["Spriggan Staff", "Druidic Staff"]
    assert set(staff["tagDelta"]["added"]) == {
        "no_fire_spell_mods", "no_cold_spell_mods", "no_lightning_spell_mods",
        "no_chaos_spell_mods", "physical_implicit_skill",
    }
    freeze = report["affixes"]["affix.FreezeDamageIncrease1"]
    assert freeze["firstRoll"]["base.Spriggan_Staff"] == [1, 0]
