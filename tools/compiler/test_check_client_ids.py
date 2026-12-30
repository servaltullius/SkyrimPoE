import pytest

from check_client_ids import choice_links, compare, index


def test_reused_branch_id_requires_its_own_parent_and_grant():
    parent = {"id": 1, "choiceEffects": [{"effectId": 2, "grantSkill": {"id": "X", "active": "x"}}]}
    branch = {"id": 3, "requiresChoice": [{"nodeId": 1, "effectId": 2}]}
    tree = {"nodes": [parent, branch],
            "choiceSkillData": {"effects": {"X": {"active": "x", "statSets": ["Y"]}}, "statSets": {"Y": {}}}}
    assert choice_links(tree) == [{"node": 1, "effect": 2, "deferred": False, "grant": "X"}]
    branch["requiresChoice"][0]["nodeId"] = 3
    with pytest.raises(ValueError, match="Broken branch"):
        choice_links(tree)
    tree["choiceSkillData"]["effects"]["X"]["active"] = "other"
    with pytest.raises(ValueError, match="Broken skill grant"):
        choice_links(tree)


def test_distinguishes_removed_added_changed_and_duplicate():
    assert compare({"1": "a", "2": "b"}, {"2": "c", "3": "a"}) == {
        "added": ["3"], "removed": ["1"], "changed": ["2"]}
    with pytest.raises(ValueError, match="Duplicate"):
        index([{"id": "a"}, {"id": "a"}])


def test_penetration_form_patch_preserves_inventory_ids_and_source():
    import json
    from check_client_ids import ROOT, gem_forms
    ledger = json.loads((ROOT / "esp/formid-ledger.json").read_bytes())
    records = json.loads((ROOT / "esp/records.json").read_bytes())
    before = json.dumps(records)
    keys = ("sup.FirePenetration1", "sup.ColdPenetration", "sup.LightningPenetration")
    gems = {key: {"contentId": key, "nameKo": "원소 관통", "effects": [{"color": 3}],
                  "source": {"variantId": "ElementalPenetrationSupport"}} for key in keys}
    result = gem_forms(gems, ledger, records)
    assert json.dumps(records) == before
    assert len({v["formId"] for v in result["forms"].values()}) == 3
    for key in keys:
        delta = result["recordChanges"][key]
        assert delta["Name"]["after"] == "보조 젬: 원소 관통"
        assert ("Model.File" in delta) == (key != "sup.ColdPenetration")
        if "Model.File" in delta:
            assert delta["Model.File"]["after"].endswith("Sapphire.nif")
    with pytest.raises(ValueError, match="Missing gem form"):
        gem_forms(gems, {"entries": []}, records)
    with pytest.raises(ValueError, match="Invalid gem form"):
        gem_forms(gems, {"entries": ledger["entries"] * 2}, records)


def test_development_gems_use_their_own_forms_and_identities():
    from check_client_ids import DEVELOPMENT_GEMS, gem_forms
    assert len({form["formId"] for form, *_ in DEVELOPMENT_GEMS.values()}) == len(DEVELOPMENT_GEMS) == 89
    assert len({form["editorId"] for form, *_ in DEVELOPMENT_GEMS.values()}) == 89
    gems = {key: {"contentId": key, "nameKo": name_ko, "shape": shape, "ready": True,
                  "source": {"grantedEffectId": effects[0]}, "effects": [{"color": colour, "grantedEffectId": e} for e in effects]}
            for key, (_, _, name_ko, shape, effects, colour) in DEVELOPMENT_GEMS.items()}
    assert gem_forms(gems, {"entries": []}, [])["forms"] == {key: row[0] for key, row in DEVELOPMENT_GEMS.items()}
    secondary = gems["gem.WindDancer"]["effects"][1]
    secondary["grantedEffectId"] = "InfernalCryCorpseExplosionPlayer"
    with pytest.raises(ValueError, match="Wind Dancer"):
        gem_forms(gems, {"entries": []}, [])
    secondary["grantedEffectId"] = "TriggeredWindDancerPlayer"
    gems["gem.SiphonElements"]["shape"] = "S7"
    with pytest.raises(ValueError, match="Siphon Elements"):
        gem_forms(gems, {"entries": []}, [])


def test_rain_development_identity_and_colliding_form():
    from check_client_ids import RAIN, RAIN_FORM, gem_forms
    candidate = {RAIN: {"contentId": RAIN, "nameKo": "화살비", "shape": "S7", "ready": True,
                        "source": {"grantedEffectId": "RainOfArrowsPlayer"}, "effects": [{"color": 2, "grantedEffectId": "RainOfArrowsPlayer"}]}}
    assert gem_forms(candidate, {"entries": []}, [])["forms"] == {RAIN: RAIN_FORM}
    with pytest.raises(ValueError, match="Rain of Arrows"):
        gem_forms(candidate, {"entries": [dict(RAIN_FORM, contentId="occupied")]}, [])
    candidate[RAIN]["ready"] = False
    with pytest.raises(ValueError, match="Rain of Arrows"):
        gem_forms(candidate, {"entries": []}, [])


def test_popular_gems_follow_rank_order_and_reject_missing_commands():
    from check_client_ids import DEVELOPMENT_GEMS, gem_forms
    from popular_catalog_game10 import CATALOG

    assert [row.form for row in CATALOG.values()] == list(range(0x964, 0x9A4))
    assert list(DEVELOPMENT_GEMS)[-64:] == list(CATALOG)
    key = "gem.SkeletalStormMage"
    form, _, ko, shape, effects, colour = DEVELOPMENT_GEMS[key]
    assert effects == ["SummonSkeletalStormMagesPlayer", "CommandSkeletalStormMagePlayer"]
    gem = {"contentId": key, "nameKo": ko, "ready": True, "shape": shape, "source": {"grantedEffectId": effects[0]},
           "effects": [{"grantedEffectId": effect, "color": colour} for effect in effects]}
    assert gem_forms({key: gem}, {"entries": []}, [])["forms"] == {key: form}
    gem["effects"].pop()
    with pytest.raises(ValueError, match="Skeletal Storm Mage"):
        gem_forms({key: gem}, {"entries": []}, [])
