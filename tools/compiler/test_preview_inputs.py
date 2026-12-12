"""Regression checks for the P7 comparison. These snapshots must not replace the playable pack."""

from collections import Counter
import hashlib
import json
from pathlib import Path

import pytest

import compile_items_poe2 as items
from build_rules import keyword_sentences
from diffinputs import read_game_manifest, used_affix_changes
from extract_tree_game10 import DEFAULT_GAME


ROOT = items.ROOT
RAW = ROOT / "data/poe2/raw"
PREVIEW = RAW / "1.0-preview-pob-0.25.0"
PLAYABLE = ROOT / "data/packs/gen1"
OLD_GAME = DEFAULT_GAME.with_name("out-0.5.5h")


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
                                    (DEFAULT_GAME, PREVIEW, "1.0.0", "0.25.0")]:
        if not (game / "extract-manifest.json").exists() or not (raw / "meta.json").exists():
            pytest.skip(f"Local {version} game and PoB snapshots unavailable")
        manifest = read_game_manifest(game, set(), required=True)
        assert manifest["tag"] == f"poe2_production/tags/{version}"
        assert not manifest["missingFiles"] and not manifest.get("schemaErrors")
        assert read(raw / "meta.json")["pobVersion"] == pob
    return OLD_GAME / "tables/data/balance", DEFAULT_GAME / "tables/data/balance"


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


def test_p4_missing_cyclone_and_changed_skill_calculations(snapshots):
    old, new = snapshots
    cyclone = "Metadata/Items/Gem/SkillGemCyclone"
    assert cyclone not in table(old, "baseitemtypes") and cyclone in table(new, "baseitemtypes")
    assert table(new, "activeskills")["cyclone"]["GrantedEffect"] == "CyclonePlayer"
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
