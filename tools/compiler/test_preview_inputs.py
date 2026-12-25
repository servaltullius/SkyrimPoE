"""Regression checks for the P7 comparison. These snapshots must not replace the playable pack."""

from collections import Counter
import hashlib
import json
from pathlib import Path

import pytest

import compile_items_poe2 as items
import preview_gems_poe2 as gem_review
import preview_items_poe2 as item_review
from build_rules import keyword_sentences
from diffinputs import read_game_manifest, used_affix_changes
from client_version import CLIENT_GAME, CLIENT_VERSION


ROOT = items.ROOT
RAW = ROOT / "data/poe2/raw"
PREVIEW = RAW / "1.0-preview-pob-0.25.0"
PLAYABLE = ROOT / "data/packs/gen1"
OLD_GAME = CLIENT_GAME.with_name("out-0.5.5h")


def read(path):
    return json.loads(path.read_bytes())


def table(root, name):
    rows = read(root / f"{name}.datc64.json")
    result = {row["Id"]: row for row in rows}
    assert len(result) == len(rows)
    return result


@pytest.fixture(scope="module")
def snapshots():
    for game, raw, version, pob in [(OLD_GAME, items.DEFAULT_RAW, "0.5.5h", "0.23.1"),
                                    (CLIENT_GAME, PREVIEW, CLIENT_VERSION, "0.25.0")]:
        if not (game / "extract-manifest.json").exists() or not (raw / "meta.json").exists():
            pytest.skip(f"Local {version} game and PoB snapshots unavailable")
        manifest = read_game_manifest(game, set(), required=True)
        assert manifest["tag"] == f"poe2_production/tags/{version}"
        assert not manifest["missingFiles"] and not manifest.get("schemaErrors")
        for name in ("keywordpopups", "activeskills", "baseitemtypes", "mods"):
            key = f"tables/data/balance/{name}.datc64.json"
            assert hashlib.sha256((game / key).read_bytes()).hexdigest() == manifest["files"][key]
        assert read(raw / "meta.json")["pobVersion"] == pob
    return OLD_GAME / "tables/data/balance", CLIENT_GAME / "tables/data/balance"


def test_p2_keyword_changes_conflict_with_old_calculation_values(snapshots):
    evidence = read(ROOT / "data/poe2/rules-provenance.json")["excerpts"]
    assert len(evidence) == 18
    for game, changes in zip(snapshots, [{}, {"ArmourBreak": 2, "Bleeding": 1, "Ignite": 1}], strict=True):
        rows = table(game, "keywordpopups")
        missing = Counter()
        for ref in evidence:
            sentences = keyword_sentences(rows[ref["id"]]["Definition"])
            if ref["sentenceSha256"] not in {hashlib.sha256(s.encode()).hexdigest() for s in sentences}:
                missing[ref["id"]] += 1
        assert missing == changes
    for raw in (items.DEFAULT_RAW, PREVIEW):
        constants, = (items.lua_fields(row["value"]) for row in read(raw / "misc.json") if row["key"] == "gameConstants")
        assert constants["BleedingHitDamagePercentPerMinute"] == 900
        assert constants["BaseBleedingDuration"] == 5 and constants["BaseIgniteDuration"] == 4


def test_p2_client_ailment_durations_and_bleed_basis(snapshots):
    # Decision 486. The earlier excerpt hashes did not cover the poison duration.
    old, new = (table(root, "keywordpopups") for root in snapshots)
    for key, before, after in (("Poison", 2, 4), ("Ignite", 4, 5)):
        assert f"{before} seconds by default" in old[key]["Definition"]
        assert f"{after} seconds by default" in new[key]["Definition"]
    assert "lasts 5 seconds by default" in old["Bleeding"]["Definition"]
    bleed = new["Bleeding"]["Definition"]
    assert "5 seconds on players and 8 seconds on non-players" in bleed
    assert "30% of the [Premitigation|Pre-mitigation] [Physical] damage" in bleed


def test_p4_missing_cyclone_and_changed_skill_calculations(snapshots):
    old, new = snapshots
    cyclone = "Metadata/Items/Gem/SkillGemCyclone"
    assert cyclone not in table(old, "baseitemtypes") and cyclone in table(new, "baseitemtypes")
    skills10 = table(new, "activeskills")
    cyclone10 = skills10["cyclone"]
    assert cyclone10["GrantedEffect"] == "CyclonePlayer"
    assert cyclone10["WeaponRequirements"]["Id"] == "Dual or Two Hand Swords"
    assert "InteractsWithElementalGround" in cyclone10["ActiveSkillTypes"]["Ids"]
    # An effect-only lookup can silently pick the older row with different requirements.
    assert skills10["cyclone_channelled"]["GrantedEffect"] == cyclone10["GrantedEffect"]
    assert skills10["cyclone_channelled"]["WeaponRequirements"]["Id"] == "Any Axe"
    pack = read(PLAYABLE / "gems.json")["gems"]
    assert len(pack) == 54
    for raw, cost, fake_hit in [(items.DEFAULT_RAW, "ManaCostNoMult", False), (PREVIEW, "ManaCostBase", True)]:
        gems = read(raw / "gems.json")
        skills = read(raw / "skills.json")["entries"]
        assert not any(row["key"] == "CyclonePlayer" for row in skills)
        assert not any(items.lua_fields(row["value"]).get("gameId") == cyclone for row in gems)
        missing = []
        for key, gem in pack.items():
            source = gem["source"]
            matches = [row for row in gems if row["key"] == source["key"]]
            if not matches:
                missing.append(key)
                continue
            match, = matches
            fields = items.lua_fields(match["value"])
            assert all(fields.get(k) == source.get(k) for k in ("gameId", "variantId", "grantedEffectId"))
        assert missing == ["gem.Cyclone"]

        def stat_set(key, number):
            skill, = (items.lua_fields(row["value"]) for row in skills if row["key"] == key)
            return items.lua_fields(items.lua_fields(skill["statSets"])[number])

        mapping = items.lua_fields(stat_set("ArchmagePlayer", 1)["statMap"])
        mana = mapping["archmage_max_mana_permyriad_to_add_to_non_channelled_spell_mana_cost"]
        assert mana["$table"]["array"][0]["args"][0] == cost
        flags = items.lua_fields(stat_set("BallLightningPlayer", 3)["baseFlags"])
        assert flags.get("fakeHit", False) is fake_hit


def test_gem_review_reports_only_recompiled_differences(snapshots):
    if not all((p / "manifest.xml").is_file() for p in (gem_review.gems.DEFAULT_POB, gem_review.DEFAULT_POB)):
        pytest.skip("Local PoB distributions unavailable")
    result = gem_review.build_review()
    assert result["playable"] is False
    assert result["summary"] == {"unchanged": 47, "sourceLine": 3, "data": 2, "description": 1, "borrowed": 1}
    rows = result["review"]
    assert {k for k, r in rows.items() if r.get("fingerprintChanged")} == {
        "gem.Archmage", "gem.BallLightning", "gem.HeraldOfThunder"}
    assert {k for k, r in rows.items() if r["change"] == "sourceLine"} == {
        "gem.FrostDarts", "gem.IceShot", "gem.IronWard"}
    assert rows["gem.HeraldOfThunder"]["fields"] == ["effects[0].description"]
    assert rows["gem.Archmage"]["fields"] == [
        f"effects[0].statSets[0].statMap.{gem_review.ARCHMAGE}.array[0].args[0]"]
    assert rows["gem.BallLightning"]["fields"] == ["effects[0].statSets[2].baseFlags.fakeHit"]
    assert result["ballLightningGround"] == {"index": 3, "fakeHit": True, "status": "required", "stage": None}
    assert {key: r["missingReferences"] for key, r in rows.items() if r.get("missingReferences")} == {
        "gem.IceNova": ["IceNovaPlayerOnFrostbolt"]}
    assert not rows["gem.Cyclone"]["pobGem"] and not rows["gem.Cyclone"]["pobEffect"]
    costs = {r["id"]: (r["before"]["cost"], r["after"]["cost"]) for r in result["archmageSpark"]}
    assert len(costs) == 8
    for spark, arch, bare, old, new in [(1, 1, 25, 27, 37), (1, 20, 21, 23, 31),
                                         (20, 1, 76, 104, 114), (20, 20, 72, 100, 108)]:
        key = f"archmage-spark-cost-sparkLv{spark}-archLv{arch}-mana250"
        assert costs[key + "-bare"] == (bare, bare)
        assert costs[key + "-unleash"] == (old, new)


def test_review_rejects_ambiguous_sources_and_separates_values_from_locations():
    duplicates = [{"key": "used"}, {"key": "used"}]
    with pytest.raises(ValueError, match="Ambiguous adopted source"):
        gem_review.by_key(duplicates, "key", {"used"})
    assert gem_review.by_key(duplicates, "key", {"other"}) == {"used": {"key": "used"}}
    old = {"effects": [{"description": "a", "levels": {"1": {"mana": 8}}}], "references": [{"where": "a"}]}
    new = {"effects": [{"description": "b", "levels": {"1": {"mana": 9}}}], "references": [{"where": "b"}]}
    paths = list(gem_review.changed_paths(old, new))
    assert paths == ["effects[0].description", "effects[0].levels.1.mana", "references[0].where"]
    assert gem_review.classify(paths, False) == "data"
    assert gem_review.classify([], True) == "fingerprint"


def test_p5_game_identity_and_localized_base_changes(snapshots):
    old, new = snapshots
    game = items.GameBases(items.Sources(items.DEFAULT_POB, old))
    bases = [items.Base(r["file"], r["key"], r["loaded"], items.lua_fields(r["value"]))
             for r in read(items.DEFAULT_RAW / "bases.json")]
    compiled, _, sources = items.compile_bases(bases, game)
    packed = read(PLAYABLE / "items.json")["bases"]
    assert len(compiled) == len(packed) == 695
    assert [(r["id"], r["nameEn"], r["nameKo"]) for r in compiled] == [
        (r["id"], r["nameEn"], r["nameKo"]) for r in packed]
    keys = {game.match(base)["Id"] for base in sources.values()}
    assert len(keys) == len(compiled)
    current, korean = table(new, "baseitemtypes"), table(new, "korean/baseitemtypes")
    rows = read(PREVIEW / "bases.json")
    pob = {row["key"]: items.lua_fields(row["value"]) for row in rows}
    assert len(rows) == len(pob) and keys <= current.keys() & korean.keys() & pob.keys()
    assert all(pob[k]["name"] == game.by_id[k]["Name"] for k in keys)
    columns = ("Name", "DropLevel", "ItemClass", "Implicit_Mods")
    changed = {name: {k for k in keys if current[k][name] != game.by_id[k][name]} for name in columns}
    assert {k: len(v) for k, v in changed.items()} == {
        "Name": 14, "DropLevel": 93, "ItemClass": 65, "Implicit_Mods": 143}
    assert Counter(current[k]["ItemClass"]["Id"] for k in changed["ItemClass"]) == {
        "TowerShield": 23, "Targe": 21, "CrestShield": 21}
    affected = set.union(*changed.values())
    localized = {k for k in keys if korean[k]["Name"] != game.korean[k]}
    assert len(affected) == 205 and len(localized) == 17
    assert {k.rsplit("/", 1)[-1] for k in localized - affected} == {
        "FourTwoHandMace1", "FourBodyStrDex3", "FourGlovesDex5"}


def test_grasping_mail_ring_candidates_come_from_a_client_implicit(snapshots):
    pack = read(PLAYABLE / "items.json")
    base = next(b for b in pack["bases"] if b["id"] == "base.Grasping_Mail")
    original = frozenset(base["tags"])
    key = "Metadata/Items/Armours/BodyArmours/FourBodyStrDexInt3"
    for root in snapshots:
        row = table(root, "baseitemtypes")[key]
        mods = table(root, "mods")
        assert "ring" not in item_review.tags(row)
        assert "ItemCanAlsoRollRingMods" in row["Implicit_Mods"]["Ids"]
        implicit = mods["ItemCanAlsoRollRingMods"]
        assert implicit["Stat1"]["Id"] == "display_item_can_also_roll_ring_mods"
        inherited = items.remove_genesis(frozenset(item_review.tags(implicit)))
        assert inherited == {"ring"}

        def candidates(tags):
            return {a["id"] for a in pack["affixes"] if a["rollable"] and a["domain"] == "equipment"
                    and items.first_weight(item_review.weights(mods[a["id"].removeprefix("affix.")]), tags) > 0}

        before, after = candidates(original), candidates(original | inherited)
        assert len(before) == 191 and len(after) == 299 and before < after


def test_first_roll_weight_and_tag_deltas_remain_separate(snapshots):
    if not all((p / "Modules/Data.lua").is_file() for p in (items.DEFAULT_POB, item_review.DEFAULT_POB)):
        pytest.skip("Local PoB distributions unavailable")
    report = item_review.build_review()
    assert report["playable"] is False
    summary = report["summary"]
    assert (summary["bases"], summary["baseFieldsChanged"]) == (695, 208)
    assert (summary["adopted"], summary["rollable"], summary["changed"], summary["rollableChanged"]) == (
        1235, 1029, 378, 294)
    assert summary["byScenario"] == {
        "weightsOnly": {"affixes": 85, "bases": 210},
        "pobTags": {"affixes": 193, "bases": 211},
        "clientTagDelta": {"affixes": 100, "bases": 210}}
    assert summary["pairCounts"] == {"weightsOnly.added": 443, "weightsOnly.removed": 1596,
                                     "pobTags.added": 551, "pobTags.removed": 1596,
                                     "clientTagDelta.added": 443, "clientTagDelta.removed": 1611}
    assert report["bases"]["base.Grasping_Mail"]["pobAdded"] == ["ring"]
    pairs = [(base, values) for row in report["affixes"].values() for base, values in row["firstRoll"].items()]
    assert Counter(base for base, w in pairs if w["pobTags"] != w["weightsOnly"]) == {"base.Grasping_Mail": 108}
    assert Counter(base for base, w in pairs if w["clientTagDelta"] != w["weightsOnly"]) == {"base.Spriggan_Staff": 15}
    assert report["affixes"]["affix.FreezeDamageIncrease1"]["firstRoll"]["base.Spriggan_Staff"] == {
        "before": 1, "weightsOnly": 1, "pobTags": 1, "clientTagDelta": 0}


def test_first_roll_preserves_domain_zero_precedence_and_rejects_level_changes():
    affix = {"id": "affix.Cold", "level": 5, "domain": "equipment", "type": "prefix", "rollable": True,
             "weightKey": ["blocked", "staff"], "weightVal": [0, 1]}
    mod = {"Id": "Cold", "Level": 5, "GenerationType": {"Id": "PREFIX"}, "Domain": "ITEM", "Families": [],
           "SpawnWeight_Tags": {"Ids": ["blocked", "staff"]}, "SpawnWeight_Values": [0, 1]}
    variants = {"staff": ("equipment", {"staff"}, {"staff"}, {"blocked", "staff"}),
                "jewel": ("jewel", {"staff"}, {"staff"}, {"blocked", "staff"})}
    before = {"Cold": mod}
    pack = {"affixes": [affix]}
    summary, rows = item_review.compare_weights(pack, variants, before, before)
    assert summary["pairCounts"] == {"clientTagDelta.removed": 1}
    assert rows["affix.Cold"]["minAffixLevel"] == 5
    assert rows["affix.Cold"]["firstRoll"].keys() == {"staff"}
    with pytest.raises(ValueError, match="Review level"):
        item_review.compare_weights(pack, variants, before, {"Cold": {**mod, "Level": 6}})


def test_p5_rollable_changes_count_stat_and_weight_overlap_once(snapshots):
    old, new = snapshots
    pack = read(PLAYABLE / "items.json")
    changes = used_affix_changes({"items": pack}, table(old, "mods"), table(new, "mods"))
    enabled = {r["id"] for r in pack["affixes"] if r["rollable"]}
    assert len(pack["affixes"]) == 1235 and len(enabled) == 1029
    assert len(changes) == 378 and all("absent" not in r for r in changes)
    affected = {r["id"] for r in changes} & enabled

    def owners(prefix):
        return {r["id"] for r in changes if any(field.startswith(prefix) for field in r["fields"])} & enabled

    stats, weights = owners("Stat"), owners("SpawnWeight")
    assert len(stats) == 168 and len(weights) == 166 and len(stats & weights) == 40
    assert stats | weights == affected and len(affected) == 294
