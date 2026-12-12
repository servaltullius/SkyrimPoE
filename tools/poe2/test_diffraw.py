"""Small raw packs with one known difference per regression case."""

from pathlib import Path
import unittest

import pytest

from test_extract import ScratchTest, read_json, run_cli
import diffraw
from diffraw import _STAT_NUMBER, compare_folders
from extract import json_bytes
from luadata import parse


def lua(source):
    return parse("return " + source)[0].value


def entry(key, source):
    return {"key": key, "value": lua(source)}


def tree(source):
    return lua("{ nodes = { [17] = " + source + " } }")


class ComparisonTests(ScratchTest):
    def folder(self, name, pack):
        directory = self.scratch / name
        directory.mkdir()
        for kind, value in pack.items():
            (directory / f"{kind}.json").write_bytes(json_bytes(value))
        return directory

    def compare(self, old, new):
        output = self.scratch / "diff.json"
        self.cli("diffraw.py", "--old", old, "--new", new, "--out", output)
        return read_json(output)["kinds"]

    def expect_one(self, file, before, after, kind, key, category, fields):
        old = self.folder("old", {file: before})
        new = self.folder("new", {file: after})
        report = self.compare(old, new)
        self.assertEqual(set(report), {kind})
        data = report[kind]
        self.assertEqual({name: n for name, n in data["counts"].items() if n}, {category: 1})
        self.assertEqual(data["items"], [
            {"key": key, "classification": category, "changedFields": fields},
        ])
        self.assertEqual(data["possibleRename"], [])

    def test_number_change(self):
        self.expect_one("gems", [entry("a", "{ cost = 1.5 }")], [entry("a", "{ cost = 2 }")],
                        "gems", "a", "numericChange", ["/cost"])

    def test_removed_entry(self):
        self.expect_one("essences", lua("{ a = {} }"), lua("{}"),
                        "essences", "a", "removed", [])

    def test_same_key_with_different_name_and_stats(self):
        self.expect_one("tree", tree('{ name = "Before", stats = { "Adds one" } }'),
                        tree('{ name = "After", stats = { "Adds two" } }'),
                        "tree", 17, "meaningChange", ["/name", "/stats/$array/1"])

    def test_different_connection_target(self):
        self.expect_one("tree", tree("{ connections = { [1] = { id = 1, orbit = 0 } } }"),
                        tree("{ connections = { [1] = { id = 2, orbit = 0 } } }"),
                        "tree", 17, "meaningChange", ["/connections/1"])

    def test_connection_order_and_duplicate_targets_do_not_change_meaning(self):
        self.expect_one("tree", tree("{ connections = { 1, 2 } }"), tree("{ connections = { 2, 1, 1 } }"),
                        "tree", 17, "unchanged", [])

    def test_absent_and_empty_connection_lists_are_the_same_set(self):
        self.expect_one("tree", tree("{ connections = {} }"), tree("{ }"),
                        "tree", 17, "unchanged", [])

    def test_weight_key_order_change(self):
        self.expect_one("mods", {"ModItem": lua('{ a = { weightKey = { "axe", "default" } } }')},
                        {"ModItem": lua('{ a = { weightKey = { "default", "axe" } } }')},
                        "ModItem", "a", "meaningChange", ["/weightKey/$array/1", "/weightKey/$array/2"])

    def test_additional_effect_reference_change(self):
        self.expect_one("gems", [entry("a", '{ additionalStatSet1 = "A" }')],
                        [entry("a", '{ additionalStatSet1 = "B" }')],
                        "gems", "a", "meaningChange", ["/additionalStatSet1"])

    def test_stat_order_numeric_change_is_meaning_change(self):
        self.expect_one("mods", {"ModRunes": lua("{ a = { statOrder = { 99 } } }")},
                        {"ModRunes": lua("{ a = { statOrder = { 100 } } }")},
                        "ModRunes", "a", "meaningChange", ["/statOrder/$array/1"])

    def test_numeric_range_order_change(self):
        self.expect_one("misc", [entry("a", "{ lower = 1, upper = 3 }")],
                        [entry("a", "{ lower = 3, upper = 1 }")],
                        "misc", "a", "meaningChange", ["/lower", "/upper"])

    def test_layout_only(self):
        self.expect_one("tree", tree("{ x = 1, orbitIndex = 1 }"), tree("{ x = 7, orbitIndex = 2 }"),
                        "tree", 17, "layoutChange", ["/x", "/orbitIndex"])

    def test_comparing_a_folder_to_itself(self):
        pack = self.folder("identical", {
            "gems": [entry("g", "{ a = 1 }")],
            "skills": {"entries": [entry("s", "{ a = function() end }")], "fileReturns": {}},
            "tree": tree("{ }"),
            "bases": [{**entry("b", "{ }"), "loaded": False}],
            "mods": {"ModItem": lua("{ m = {} }"), "ModRune": lua("{ r = {} }")},
            "uniques": [{"name": "U", "base": "C", "text": "\nU\nC\n"}],
            "misc": [entry("q", "{ }")],
            "essences": lua("{ e = {} }"),
        })
        groups = self.compare(pack, pack)
        self.assertEqual(set(groups), {
            "gems", "skills", "tree", "bases", "ModItem", "ModRune", "uniques", "misc", "essences",
        })
        for kind, group in groups.items():
            with self.subTest(kind=kind):
                self.assertEqual({name: n for name, n in group["counts"].items() if n}, {"unchanged": 1})
                self.assertEqual([item["changedFields"] for item in group["items"]], [[]])
                self.assertEqual(group["possibleRename"], [])

    def test_same_fingerprint_is_a_possible_rename(self):
        old = self.folder("old", {"gems": [entry("old", '{ name = "Same", damage = 10 }')]})
        new = self.folder("new", {"gems": [entry("new", '{ name = "Same", damage = 11 }')]})
        data = self.compare(old, new)["gems"]
        self.assertEqual({name: n for name, n in data["counts"].items() if n}, {"removed": 1, "added": 1})
        self.assertEqual(data["possibleRename"], [{"removed": {"key": "old"}, "added": {"key": "new"}}])

    def test_duplicate_removal_keeps_effective_declaration_aligned(self):
        older = entry("a", "{ value = 5 }")
        winner = entry("a", "{ value = 10 }")
        old = self.folder("old", {"gems": [older, winner]})
        new = self.folder("new", {"gems": [winner]})
        group = self.compare(old, new)["gems"]
        self.assertEqual(group["items"], [
            {"key": "a", "occurrenceFromEnd": 2, "classification": "removed", "changedFields": []},
            {"key": "a", "classification": "unchanged", "changedFields": []},
        ])


def wrap_value(kind, source, key="a"):
    if kind == "tree":
        return tree(source)
    if kind == "ModTest":
        return {kind: lua("{ a = " + source + " }")}
    if kind == "skills":
        return {"entries": [entry(key, source)]}
    if kind == "bases":
        return [{**entry(key, source), "loaded": True}]
    if kind == "essences":
        return lua("{ a = " + source + " }")
    if kind == "classes":
        return lua("{nodes = {}, classes = {[8] = " + source + "}}")
    if kind == "questRewards":
        return lua('{ { Act=2, Area="Valley", Info="Trial", ' + source + ' } }')
    return [entry(key, source)]


@pytest.mark.parametrize("kind,source,path,rule", [
    ("ModTest", "{weightVal={0, %s}}", "/weightVal/$array/2", "spawnWeightZero"),
    ("ModTest", "{level=%s}", "/level", "itemLevelRequirement"),
    ("gems", "{reqStr=%s}", "/reqStr", "attributeRequirement"),
    ("gems", "{reqDex=%s}", "/reqDex", "attributeRequirement"),
    ("gems", "{reqInt=%s}", "/reqInt", "attributeRequirement"),
    ("gems", "{Tier=%s}", "/Tier", "gemTier"),
    ("gems", "{naturalMaxLevel=%s}", "/naturalMaxLevel", "gemMaxLevel"),
    ("skills", "{levels={[3]={levelRequirement=%s}}}", "/levels/3/levelRequirement", "levelRequirement"),
    ("skills", "{levels={[3]={spiritReservationFlat=%s}}}", "/levels/3/spiritReservationFlat", "reservation"),
    ("skills", "{levels={[3]={reservationMultiplier=%s}}}", "/levels/3/reservationMultiplier", "reservation"),
    ("skills", "{levels={{extraReservation=%s}}}", "/levels/$array/1/extraReservation", "reservation"),
    ("skills", "{levels={[3]={storedUses=%s}}}", "/levels/3/storedUses", "storedUses"),
    ("bases", "{req={level=%s}}", "/req/level", "baseRequirement"),
    ("bases", "{socketLimit=%s}", "/socketLimit", "baseCap"),
    ("bases", "{charmLimit=%s}", "/charmLimit", "baseCap"),
    ("bases", "{spirit=%s}", "/spirit", "baseCap"),
    ("bases", "{charm={chargesMax=%s}}", "/charm/chargesMax", "baseCap"),
    ("bases", "{flask={chargesMax=%s}}", "/flask/chargesMax", "baseCap"),
    ("essences", "{tierLevel=%s}", "/tierLevel", "essenceTier"),
    ("misc", "{max_test=%s}", "/max_test", "constantCap"),
    ("misc", "{maximum_test=%s}", "/maximum_test", "constantCap"),
    ("misc", "{base_maximum_test=%s}", "/base_maximum_test", "constantCap"),
    ("classes", '{name="Scholar", base_str=%s}', "/base_str", "classBaseAttribute"),
    ("classes", '{name="Scholar", base_dex=%s}', "/base_dex", "classBaseAttribute"),
    ("classes", '{name="Scholar", base_int=%s}', "/base_int", "classBaseAttribute"),
    ("questRewards", "questPoints=%s", "/questPoints", "questPoints"),
])
def test_semantic_numeric_rule(tmp_path, kind, source, path, rule):
    file = {"classes": "tree", "ModTest": "mods"}.get(kind, kind)
    key = "characterConstants" if kind == "misc" else "a"
    old, new = write_packs(tmp_path, file, wrap_value(kind, source % 0, key),
                           wrap_value(kind, source % 7, key))
    group = compare_folders(old, new)["kinds"][kind]
    assert group["counts"]["semanticReview"] == 1
    assert group["items"][0]["changedFields"] == [path]
    assert group["items"][0]["semanticReview"] == [{"path": path, "rule": rule}]


def write_packs(tmp_path, kind, before, after):
    old, new = tmp_path / "old", tmp_path / "new"
    for directory, value in ((old, before), (new, after)):
        directory.mkdir(exist_ok=True)
        write_pack(directory, kind, value)
    return old, new


def write_pack(directory, name, value):
    (directory / f"{name}.json").write_bytes(json_bytes(value))


def base(key, fields="", *, name=None, loaded=True):
    display = f'name="{name}", ' if name is not None else ""
    return {**entry(key, "{" + display + fields + "}"), "loaded": loaded}


def test_base_key_format_change_preserves_source_and_compares_values(tmp_path):
    before = [base("Bow", "damage=1"), base("Axe", "socketLimit=2"), base("Shield"), base("Gone")]
    after = [base("Metadata/A", "socketLimit=3", name="Axe"), base("Metadata/B", "damage=2", name="Bow"),
             base("Metadata/S", name="Shield"), base("Metadata/N", name="New")]
    old, new = write_packs(tmp_path, "bases", before, after)
    pack = {"bases": [{"id": "base.S", "nameEn": "Shield"}, {"id": "base.G", "nameEn": "Gone"},
                      {"id": "base.B", "source": {"file": "Data/Bases/bow.lua", "key": "Bow"}}]}
    baseline = {"contentGeneration": 1, "entries": {"base": {"base.B": {}, "base.G": {}, "base.S": {}}}}
    report = compare_folders(old, new, packs=[pack], baseline=baseline)
    bow, axe, shield, gone, added = report["kinds"]["bases"]["items"]
    assert bow == {"key": "Bow", "newKey": "Metadata/B", "name": "Bow", "matchBasis": "displayName",
                   "classification": "numericChange", "changedFields": ["/damage"]}
    assert axe["semanticReview"] == [{"path": "/socketLimit", "rule": "baseCap"}]
    assert shield["classification"] == "unchanged" and shield["changedFields"] == []
    assert gone["classification"] == "removed" and added["classification"] == "added"
    assert added["key"] == "Metadata/N" and added["name"] == "New"
    assert report["triage"]["ourIds"]["baseKeyReview"] == ["base.B", "base.S"]
    assert report["migrationInput"]["needsDecisionReasons"]["base"] == {
        "base.B": ["baseKeyReview"], "base.G": ["removed"], "base.S": ["baseKeyReview"]}
    assert read_json(old / "bases.json") == before and read_json(new / "bases.json") == after
    reverse = compare_folders(new, old)["kinds"]["bases"]["items"]
    assert reverse[0]["key"] == "Metadata/A" and reverse[0]["newKey"] == "Axe"
    assert reverse[0]["changedFields"] == ["/socketLimit"]


@pytest.mark.parametrize("old_count,new_count", [(1, 2), (2, 1), (2, 2)])
def test_base_display_name_collision_keeps_all_candidates_for_review(tmp_path, old_count, new_count):
    keys = ["Metadata/Ring/A", "Metadata/Ring/B"][:new_count]
    old, new = write_packs(tmp_path, "bases", [base("Band") for _ in range(old_count)],
                           [base(key, name="Band") for key in keys])
    pack = {"bases": [{"id": "base.Band_1", "nameEn": "Band"}, {"id": "base.Band_2", "nameEn": "Band"}]}
    report = compare_folders(old, new, packs=[pack])
    group = report["kinds"]["bases"]
    assert not group["items"] and not any(group["counts"].values())
    collision, = group["ambiguousNames"]
    assert collision == {"name": "Band",
                         "old": [{"key": "Band", "occurrenceFromEnd": 2}, {"key": "Band"}][-old_count:],
                         "new": [{"key": key} for key in keys]}
    owners = ["base.Band_1", "base.Band_2"]
    assert report["adopted"]["baseKeyReview"] == [{**collision, "contentIds": owners, "ambiguous": True}]
    assert report["triage"]["ourIds"]["baseKeyReview"] == owners
    assert report["triage"]["reopen"]["P5"]["ambiguousBaseNames"] == ["Band"]
    assert not report["triage"]["ourIds"]["removed"]
    assert "동명 1그룹" in diffraw.markdown(report)


def test_stale_raw_skill_loader_is_not_a_mass_deletion(tmp_path):
    old, new = write_packs(tmp_path, "skills", {"entries": [entry("Spark", "{}")]},
                           {"entries": [], "fileReturns": {"act.lua": {"$function": "function() end"}}})
    for before, after in ((old, new), (new, old)):
        with pytest.raises(ValueError, match=r"act.lua: unparsed skill loader"):
            compare_folders(before, after)


def test_metadata_identity_precedes_the_name_and_preserves_renames(tmp_path):
    old, new = write_packs(tmp_path, "bases",
                           [base("Metadata/A", name="Band"), base("Metadata/B", name="Band")],
                           [base("Metadata/C", name="Band"), base("Metadata/A", name="New Band")])
    group = compare_folders(old, new)["kinds"]["bases"]
    renamed, removed, added = group["items"]
    assert renamed == {"key": "Metadata/A", "name": "Band", "newName": "New Band",
                       "classification": "meaningChange", "changedFields": ["/name"]}
    assert removed["key"] == "Metadata/B" and removed["classification"] == "removed"
    assert added["key"] == "Metadata/C" and added["classification"] == "added"
    assert "ambiguousNames" not in group


def test_redeclared_metadata_path_with_two_names_keeps_occurrences(tmp_path):
    old, new = write_packs(tmp_path, "bases", [base("First"), base("Second")],
                           [base("Metadata/A", name="First"), base("Metadata/A", name="Second")])
    group = compare_folders(old, new)["kinds"]["bases"]
    assert group["items"] == []
    assert group["ambiguousNames"] == [
        {"name": "First", "old": [{"key": "First"}],
         "new": [{"key": "Metadata/A", "occurrenceFromEnd": 2}]},
        {"name": "Second", "old": [{"key": "Second"}], "new": [{"key": "Metadata/A"}]}]


def test_metadata_path_change_with_same_name_is_only_a_candidate(tmp_path):
    old, new = write_packs(tmp_path, "bases",
                           [base("Metadata/A", 'type="Ring"', name="Band")],
                           [base("Metadata/B", 'type="Belt"', name="Band")])
    report = compare_folders(old, new)
    assert [row["classification"] for row in report["kinds"]["bases"]["items"]] == ["removed", "added"]
    assert report["candidates"] == [{"kind": "bases", "removed": ["Metadata/A"], "added": ["Metadata/B"],
                                     "kept": [], "shape": "1:1", "evidence": ["name"]}]


def test_same_legacy_base_keys_preserve_duplicate_declarations_and_report_shape(tmp_path):
    rows = [base("Band", "height=1"), base("Band", "height=2")]
    old, new = write_packs(tmp_path, "bases", rows, rows)
    report = compare_folders(old, new, packs=[{"bases": [{"id": "base.Band", "nameEn": "Band"}]}])
    assert report["kinds"]["bases"]["items"] == [
        {"key": "Band", "occurrenceFromEnd": 2, "classification": "unchanged", "changedFields": []},
        {"key": "Band", "classification": "unchanged", "changedFields": []}]
    assert "baseKeyReview" not in report["adopted"] and not report["adopted"]["resolved"]


@pytest.mark.parametrize("fields", ["", 'name=""', 'name="A",name="B"'])
def test_metadata_base_rejects_missing_or_ambiguous_display_field(tmp_path, fields):
    old, new = write_packs(tmp_path, "bases", [base("Bow")], [base("Metadata/Bow", fields)])
    with pytest.raises(ValueError, match="Metadata/Bow"):
        compare_folders(old, new)


@pytest.mark.parametrize("scope", ["characterConstants", "gameConstants", "monsterConstants"])
def test_misc_constant_cap_patterns(tmp_path, scope):
    keys = ["ResourceMax", "itemLimit", "effects_allowed", "number_of_tokens", "resource_cap", "ZoneStartLevel"]
    old, new = write_packs(tmp_path, "misc", *(
        [entry(scope, "{" + ", ".join(f"{key}={amount}" for key in (*keys, "ordinary")) + "}")]
        for amount in (2, 3)
    ))
    item, = compare_folders(old, new)["kinds"]["misc"]["items"]
    assert item["classification"] == "semanticReview"
    assert item["semanticReview"] == [{"path": f"/{key}", "rule": "constantCap"} for key in keys]


@pytest.mark.parametrize("kind,before,after,path,category,rule", [
    ("tree", '{stats={"+.5  to Reach"}, x=1}', '{stats={"+2.5 to Reach"}, x=2}',
     "/stats/$array/1", "numericChange", None),
    ("tree", '{stats={"Grants 1 Passive Skill Point"}}', '{stats={"Grants 3 Passive Skill Points"}}',
     "/stats/$array/1", "semanticReview", "passivePoints"),
    # PoB tree.lua spells node stats with explicit integer keys.
    ("tree", '{stats={[1]="15% increased chance to Shock"}}', '{stats={[1]="20% increased chance to Shock"}}',
     "/stats/1", "numericChange", None),
    ("tree", '{stats={[1]="Grants 2 Passive Skill Points"}}', '{stats={[1]="Grants 3 Passive Skill Points"}}',
     "/stats/1", "semanticReview", "passivePoints"),
    ("tree", '{stats={[1]="15% increased chance to Shock"}}', '{stats={[1]="15% increased chance to Freeze"}}',
     "/stats/1", "meaningChange", None),
    ("tree", '{options={[1]={id=7, name="Strength", stats={[1]="+5 to Strength"}}}}',
     '{options={[1]={id=7, name="Strength", stats={[1]="+6 to Strength"}}}}',
     "/options/1/stats/1", "numericChange", None),
    ("tree", '{options={[1]={id=7, name="Strength", stats={[1]="+5 to Strength"}}}}',
     '{options={[1]={id=7, name="Strength", stats={[1]="+5 to Strength and Dexterity"}}}}',
     "/options/1/stats/1", "meaningChange", None),
    ("ModTest", '{"+(1-2) to Reach"}', '{"+(1-3) to Reach"}',
     "/$array/1", "semanticReview", "affixRange"),
    ("ModTest", '{tradeHashes={["a/b~c"]={"+(1-2) to Reach"}}}',
     '{tradeHashes={["a/b~c"]={"+(1-3) to Reach"}}}',
     "/tradeHashes/a~1b~0c/$array/1", "semanticReview", "affixRange"),
    ("questRewards", 'Stat="+2 to Reach"', 'Stat="+3  to Reach"',
     "/Stat", "semanticReview", "questReward"),
    ("questRewards", r'Options={"\n\t+2 to Reach"}', r'Options={"\n\t+3 to Reach"}',
     "/Options/$array/1", "semanticReview", "questReward"),
    ("questRewards", r'Options={[3]="\n\t+2 to Reach"}', r'Options={[3]="\n\t+3 to Reach"}',
     "/Options/3", "semanticReview", "questReward"),
    ("questRewards", r'Options={["3"]="\n\t+2 to Reach"}', r'Options={["3"]="\n\t+3 to Reach"}',
     "/Options/3", "meaningChange", None),
    ("questRewards", r'Stat="\n\t{0} grants +2 Reach"', r'Stat="\n\t{1} grants +3 Reach"',
     "/Stat", "meaningChange", None),
    ("tree", '{stats={"{0} grants +2 Reach"}}', '{stats={"{1} grants +3 Reach"}}',
     "/stats/$array/1", "numericChange", None),
    ("ModTest", '{"^1+(1-2) to Reach"}', '{"^2+(1-3) to Reach"}',
     "/$array/1", "meaningChange", None),
    ("ModTest", '{"^xAE1874+(1-2) to Reach"}', '{"^xAE1874+(1-3) to Reach"}',
     "/$array/1", "semanticReview", "affixRange"),
    ("gems", '{name="Power 1"}', '{name="Power 2"}', "/name", "meaningChange", None),
    ("ModTest", "{weightVal={8, 7}}", "{weightVal={7, 8}}",
     "/weightVal/$array/1", "numericChange", None),
    ("skills", "{levels={[2]={cost={Mana=2}}}}", "{levels={[2]={cost={Mana=3}}}}",
     "/levels/2/cost/Mana", "numericChange", None),
    ("misc", "{max_test=1}", "{max_test=2}", "/max_test", "numericChange", None),
])
def test_text_and_non_semantic_numeric_changes(tmp_path, kind, before, after, path, category, rule):
    file = "mods" if kind == "ModTest" else kind
    old, new = write_packs(tmp_path, file, wrap_value(kind, before), wrap_value(kind, after))
    item, = compare_folders(old, new)["kinds"][kind]["items"]
    assert item["classification"] == category
    assert path in item["changedFields"]
    if rule:
        assert item["semanticReview"] == [{"path": path, "rule": rule}]
    else:
        assert "semanticReview" not in item


def test_unique_range(tmp_path):
    old, new = write_packs(tmp_path, "uniques",
                           [{"name": "Lantern", "base": "Orb", "text": "\nLantern\n+(2-5) to Reach\n"}],
                           [{"name": "Lantern", "base": "Orb", "text": "\nLantern\n+(3-7) to Reach\n"}])
    assert compare_folders(old, new)["kinds"]["uniques"]["items"] == [{
        "key": ["Lantern", "Orb"], "classification": "semanticReview", "changedFields": [""],
        "semanticReview": [{"path": "", "rule": "uniqueRange"}],
    }]


@pytest.mark.parametrize("before,after", [
    ("{variant:1}+(2-5) to Reach", "{variant:2}+(3-7) to Reach"),
    ("^xAE1874+(2-5) to Reach", "^xAE1875+(3-7) to Reach"),
    ("Implicits: 2\n+2 to Reach", "Implicits: 3\n+3 to Reach"),
    ("+2 to Reach\n+3 to Speed", "+4 to Reach +5 to Speed"),
])
def test_unique_text_preserves_tokens_and_line_boundaries(tmp_path, before, after):
    old, new = write_packs(tmp_path, "uniques", *(
        [{"name": "Lantern", "base": "Orb", "text": text}] for text in (before, after)
    ))
    assert compare_folders(old, new)["kinds"]["uniques"]["items"] == [{
        "key": ["Lantern", "Orb"], "classification": "meaningChange", "changedFields": [""],
    }]


def test_mod_rune_part_ranges_are_scoped_to_mod_runes(tmp_path):
    def mods(amount):
        return {
            "ModRunes": lua('''{
                range={boot={"+(1-%d) to Reach", tradeHashes={hash={"+(1-%d) to Reach"}}}},
                order={boot={statOrder={}, statOrder={%d}}},
            }'''
                % (amount, amount, amount)),
            "ModOther": lua('{example={modTags={"tag%d"}}}' % amount),
        }

    old, new = write_packs(tmp_path, "mods", mods(2), mods(3))
    groups = compare_folders(old, new)["kinds"]
    assert groups["ModRunes"]["items"] == [{
        "key": "range", "classification": "semanticReview",
        "changedFields": ["/boot/$array/1", "/boot/tradeHashes/hash/$array/1"],
        "semanticReview": [{"path": path, "rule": "affixRange"} for path in (
            "/boot/$array/1", "/boot/tradeHashes/hash/$array/1",
        )],
    }, {
        "key": "order", "classification": "meaningChange", "changedFields": ["/boot/statOrder#2/$array/1"],
    }]
    assert groups["ModOther"]["items"] == [{
        "key": "example", "classification": "meaningChange", "changedFields": ["/modTags/$array/1"],
    }]


def test_stat_number_matches_tree_compiler(monkeypatch):
    monkeypatch.syspath_prepend(str(Path(__file__).resolve().parents[1] / "compiler"))
    from compile_tree_poe2 import _STAT_NUMBER as compiler_pattern

    assert _STAT_NUMBER.pattern == compiler_pattern.pattern


def test_semantic_rule_matches_redeclared_lua_field(tmp_path):
    old, new = write_packs(tmp_path, "gems", [entry("a", "{reqStr=1, reqStr=2}")],
                           [entry("a", "{reqStr=1, reqStr=3}")])
    item, = compare_folders(old, new)["kinds"]["gems"]["items"]
    assert item["classification"] == "semanticReview"
    assert item["semanticReview"] == [{"path": "/reqStr#2", "rule": "attributeRequirement"}]


def test_class_identity_background_and_ascendancy_membership(tmp_path):
    old, new = write_packs(tmp_path, "tree", lua('''{ nodes={}, classes={
        [1]={name="Scholar", integerId=1, background={x=1}, ascendancies={
            [1]={id="C", name="Caller"}, [2]={id="S", name="Scribe", background={x=3}},
        }},
        [2]={name="Scout", integerId=2, background={x=3}},
    } }'''), lua('''{ nodes={}, classes={
        [9]={name="Scholar", integerId=9, background={x=2}, ascendancies={
            [4]={id="S", name="Scribe", background={x=6}},
        }},
        [3]={name="Scout", integerId=2, background={x=4}, ascendancies={
            [2]={id="C", name="Caller"},
        }},
    } }'''))
    groups = compare_folders(old, new)["kinds"]
    assert groups["classes"]["items"] == [
        {"key": "Scholar", "classification": "meaningChange", "changedFields": ["/integerId"]},
        {"key": "Scout", "classification": "unchanged", "changedFields": []},
    ]
    assert groups["ascendancies"]["items"] == [
        {"key": "C", "classification": "meaningChange", "changedFields": ["/className"]},
        {"key": "S", "classification": "layoutChange", "changedFields": ["/background/x"]},
    ]


def test_quest_key_aligns_duplicate_from_the_end(tmp_path):
    winner = '{Act=2,Area="Valley",Info="Trial",Description="Winner"}'
    loser = '{Act=2,Area="Valley",Info="Trial",Description="Loser"}'
    after = winner.replace("Winner", "Changed")
    old, new = write_packs(tmp_path, "questRewards", lua("{" + loser + "," + winner + "}"),
                           lua("{" + after + "}"))
    assert compare_folders(old, new)["kinds"]["questRewards"]["items"] == [
        {"key": [2, "Valley", "Trial"], "occurrenceFromEnd": 2, "classification": "removed", "changedFields": []},
        {"key": [2, "Valley", "Trial"], "classification": "meaningChange", "changedFields": ["/Description"]},
    ]


def test_quest_rewards_can_mix_array_and_integer_keyed_rows(tmp_path):
    first = '{Act=1,Area="Plain",Info="First"}'
    second = '{Act=2,Area="Hill",Info="Second",questPoints=%s}'
    old, new = write_packs(tmp_path, "questRewards", *(
        lua("{" + first + ", [3]=" + second % points + "}") for points in (2, 4)
    ))
    assert compare_folders(old, new)["kinds"]["questRewards"]["items"] == [
        {"key": [1, "Plain", "First"], "classification": "unchanged", "changedFields": []},
        {"key": [2, "Hill", "Second"], "classification": "semanticReview",
         "changedFields": ["/questPoints"], "semanticReview": [{"path": "/questPoints", "rule": "questPoints"}]},
    ]


def test_translations_align_by_english_across_versioned_files(tmp_path):
    old, new = write_packs(tmp_path, "ko", {"files": {
        "old-a.csv": [["Reach", "거리 1"], ["Move 1", "이동 1"]],
        "old-b.csv": [["Reach", "범위 2"], ["Reach", "범위 4"]],
    }}, {"files": {"new.csv": [["Reach", "범위 6"], ["Move 2", "이동 2"]]}})
    group = compare_folders(old, new)["kinds"]["ko"]
    assert group["conflicts"] == {"old": 1, "new": 0}
    assert group["items"] == [
        {"key": "Reach", "classification": "numericChange", "changedFields": [""]},
        {"key": "Move 1", "classification": "removed", "changedFields": []},
        {"key": "Move 2", "classification": "added", "changedFields": []},
    ]


def test_translation_placeholders_are_not_masked(tmp_path):
    old, new = write_packs(tmp_path, "ko", {"files": {"text.csv": [["Reach", "{0} 거리 {1}"]]}},
                           {"files": {"text.csv": [["Reach", "{1} 거리 {0}"]]}})
    assert compare_folders(old, new)["kinds"]["ko"]["items"] == [
        {"key": "Reach", "classification": "meaningChange", "changedFields": [""]},
    ]


def test_missing_optional_files(tmp_path):
    old, new = tmp_path / "old", tmp_path / "new"
    old.mkdir()
    new.mkdir()
    write_pack(old, "questRewards", lua("{}"))
    write_pack(new, "ko", {"files": {}})
    report = compare_folders(old, new)
    assert report["missingFiles"] == [
        {"file": "questRewards.json", "presentIn": "old"}, {"file": "ko.json", "presentIn": "new"},
    ]
    assert report["sources"] == {"available": False}
    assert not {"adopted", "triage", "migrationInput"} & report.keys()


def test_sources_and_module_reopen(tmp_path):
    old, new = write_packs(tmp_path, "meta", {"sourceSha256": {
        "Modules/change.lua": "a", "Modules/removed.lua": "a", "Modules/same.lua": "b", "Data/a.lua": "a",
    }}, {"sourceSha256": {
        "Modules/change.lua": "b", "Modules/added.lua": "a", "Modules/same.lua": "b", "Data/a.lua": "b",
    }})
    report = compare_folders(old, new, packs=[])
    assert report["sources"] == {
        "available": True, "changed": ["Data/a.lua", "Modules/change.lua"],
        "added": ["Modules/added.lua"], "removed": ["Modules/removed.lua"], "unchangedCount": 1,
        "modules": {"changed": ["Modules/change.lua"], "added": ["Modules/added.lua"],
                    "removed": ["Modules/removed.lua"], "unchangedCount": 1},
        "reopen": {"P2": True},
    }
    assert report["triage"]["reopen"] == {
        "P2": {"modules": ["Modules/added.lua", "Modules/change.lua", "Modules/removed.lua"]},
    }


def test_candidate_components_and_legacy_rename_pairs(tmp_path):
    old, new = write_packs(tmp_path, "gems", [
        entry("pair-old", '{amount=2}'),
        entry("split-old", '{name="Arc I"}'),
        entry("merge-old1", '{gemFamily="merge"}'),
        entry("merge-old2", '{gemFamily="merge", flag=true}'),
        entry("many-old1", '{variantId="variant"}'),
        entry("many-old2", '{gemFamily="family"}'),
        entry("empty-old", '{gemFamily="", amount=1}'),
    ], [
        entry("pair-new", '{amount=3}'),
        entry("split-new1", '{name="Arc II"}'),
        entry("split-new2", '{name="Arc V"}'),
        entry("merge-new", '{gemFamily="merge", name="Merge"}'),
        entry("many-new1", '{variantId="variant", gemFamily="family"}'),
        entry("many-new2", '{gemFamily="family", flag=false}'),
        entry("empty-new", '{gemFamily="", name="Different"}'),
    ])
    report = compare_folders(old, new)
    assert report["candidates"] == [
        {"kind": "gems", "shape": "1:1", "removed": ["pair-old"], "added": ["pair-new"],
         "kept": [], "evidence": ["fingerprint"]},
        {"kind": "gems", "shape": "1:N", "removed": ["split-old"], "added": ["split-new1", "split-new2"],
         "kept": [], "evidence": ["nameStem"]},
        {"kind": "gems", "shape": "N:1", "removed": ["merge-old1", "merge-old2"], "added": ["merge-new"],
         "kept": [], "evidence": ["gemFamily"]},
        {"kind": "gems", "shape": "N:M", "removed": ["many-old1", "many-old2"], "added": ["many-new1", "many-new2"],
         "kept": [], "evidence": ["gemFamily", "variantId"]},
    ]
    assert report["kinds"]["gems"]["possibleRename"] == [
        {"removed": {"key": "pair-old"}, "added": {"key": "pair-new"}},
    ]


def test_kept_node_can_be_a_split_source(tmp_path):
    old, new = write_packs(tmp_path, "tree", lua('{nodes={[1]={name="Fork", stats={"Source"}}}}'),
                           lua('''{nodes={
                               [1]={name="Fork", stats={"Source"}},
                               [2]={name="Fork", stats={"Branch A"}},
                               [3]={name="Fork", stats={"Branch B"}},
                           }}'''))
    assert compare_folders(old, new)["candidates"] == [
        {"kind": "tree", "shape": "1:N", "removed": [], "added": [2, 3],
         "kept": [1], "evidence": ["name"]},
    ]


def test_split_shape_counts_the_kept_key_on_both_sides(tmp_path):
    old, new = write_packs(tmp_path, "tree", lua('{nodes={[1]={name="Fork", stats={"Source"}}}}'),
                           lua('{nodes={[1]={name="Fork", stats={"Source"}}, [2]={name="Fork", stats={"Branch"}}}}'))
    assert compare_folders(old, new)["candidates"] == [
        {"kind": "tree", "shape": "1:N", "removed": [], "added": [2], "kept": [1], "evidence": ["name"]},
    ]


def test_merge_into_kept_node_without_an_added_key(tmp_path):
    old, new = write_packs(tmp_path, "tree",
                           lua('{nodes={[1]={name="Join", stats={"First"}}, [2]={name="Join", stats={"Second"}}}}'),
                           lua('{nodes={[1]={name="Join", stats={"First"}}}}'))
    assert compare_folders(old, new)["candidates"] == [
        {"kind": "tree", "shape": "N:1", "removed": [2], "added": [], "kept": [1], "evidence": ["name"]},
    ]


def test_shape_counts_kept_key_in_a_linked_split_and_merge(tmp_path):
    old, new = write_packs(tmp_path, "tree",
                           lua('{nodes={[1]={name="Split", stats={"First"}}, [2]={name="Join", stats={"Second"}}}}'),
                           lua('{nodes={[1]={name="Join", stats={"First"}}, [3]={name="Split", stats={"Third"}}}}'))
    assert compare_folders(old, new)["candidates"] == [
        {"kind": "tree", "shape": "N:M", "removed": [2], "added": [3], "kept": [1], "evidence": ["name"]},
    ]


def test_tree_art_and_flavour_text_are_display_changes(tmp_path):
    old, new = write_packs(tmp_path, "tree",
                           tree('{ icon = "a.dds", flavourText = "Old words", stats = { "Adds one" } }'),
                           tree('{ icon = "b.dds", flavourText = "New words", stats = { "Adds one" } }'))
    item, = compare_folders(old, new)["kinds"]["tree"]["items"]
    assert item["classification"] == "layoutChange"
    assert item["changedFields"] == ["/icon", "/flavourText"]


def test_tree_option_layout_and_display_use_original_redeclared_keys(tmp_path):
    def node(amount):
        return tree('''{x=0, x=%d, options={
            [3]={x=0},
            [3]={group=%d, icon={layer=%d}, flavourText="description %d"},
        }}''' % ((amount,) * 4))

    old, new = write_packs(tmp_path, "tree", node(1), node(2))
    assert compare_folders(old, new)["kinds"]["tree"]["items"] == [{
        "key": 17, "classification": "layoutChange",
        "changedFields": ["/x#2", "/options/3#2/group", "/options/3#2/icon/layer", "/options/3#2/flavourText"],
    }]


@pytest.mark.parametrize("source,path", [
    ("{skill=10, skill=%d}", "/skill#2"),
    ("{unlockConstraint={choices={%d}}}", "/unlockConstraint/choices/$array/1"),
    ("{options={[3]={id=10}, [3]={id=%d}}}", "/options/3#2/id"),
    ("{options={{id=%d}}}", "/options/$array/1/id"),
])
def test_tree_references_preserve_numeric_identity(tmp_path, source, path):
    old, new = write_packs(tmp_path, "tree", tree(source % 1), tree(source % 2))
    write_pack(old, "gems", [entry("other", source % 1)])
    write_pack(new, "gems", [entry("other", source % 2)])
    kinds = compare_folders(old, new)["kinds"]
    assert kinds["tree"]["items"] == [{"key": 17, "classification": "meaningChange", "changedFields": [path]}]
    assert kinds["gems"]["items"] == [{"key": "other", "classification": "numericChange", "changedFields": [path]}]


def test_redeclared_additional_granted_effect_is_an_identity_field(tmp_path):
    source = "{additionalGrantedEffectId2=10, additionalGrantedEffectId2=%d}"
    old, new = write_packs(tmp_path, "gems", [entry("skill", source % 1)], [entry("skill", source % 2)])
    assert compare_folders(old, new)["kinds"]["gems"]["items"] == [{
        "key": "skill", "classification": "meaningChange", "changedFields": ["/additionalGrantedEffectId2#2"],
    }]


ATTRIBUTE_NODE ='{name="Attribute", stats={"+5 to any Attribute"}}'


def attribute_tree(*keys):
    return lua("{nodes={" + ", ".join(f"[{key}]={ATTRIBUTE_NODE}" for key in keys) + "}}")


def test_common_evidence_does_not_join_kept_holders(tmp_path):
    old, new = write_packs(tmp_path, "tree", attribute_tree(1, 2), attribute_tree(1, 2, 3))
    assert compare_folders(old, new)["candidates"] == []


def test_common_evidence_still_links_removed_holders(tmp_path):
    old, new = write_packs(tmp_path, "tree", attribute_tree(1, 2), attribute_tree(1, 3))
    assert compare_folders(old, new)["candidates"] == [
        {"kind": "tree", "shape": "1:1", "removed": [2], "added": [3], "kept": [],
         "evidence": ["fingerprint", "name"]},
    ]


def test_common_evidence_does_not_join_kept_destinations(tmp_path):
    old, new = write_packs(tmp_path, "tree", attribute_tree(1, 2, 3), attribute_tree(1, 2))
    assert compare_folders(old, new)["candidates"] == []


def test_earlier_duplicate_declarations_are_only_in_kind_details(tmp_path):
    winner = entry("same", '{name="Effective"}')
    before = [entry("same", '{name="Phantom"}'), entry("other", "{value=1}"), winner, entry("other", "{value=3}")]
    after = [entry("other", "{value=2}"), winner, entry("other", "{value=3}"),
             entry("new", '{name="Phantom", flag=true}')]
    old, new = write_packs(tmp_path, "gems", before, after)
    report = compare_folders(old, new, packs=[])
    assert report["candidates"] == []
    assert report["triage"]["reopen"] == {"P4b": {"gems": ["new"]}}
    assert report["triage"]["numericOnly"] == {}
    assert [(item["key"], item.get("occurrenceFromEnd"), item["classification"])
            for item in report["kinds"]["gems"]["items"]] == [
        ("same", 2, "removed"), ("other", 2, "numericChange"),
        ("same", None, "unchanged"), ("other", None, "unchanged"), ("new", None, "added"),
    ]


def test_empty_fingerprint_does_not_link_candidate_components(tmp_path):
    old, new = write_packs(tmp_path, "essences", lua("{old={}}"), lua("{new={}}"))
    report = compare_folders(old, new)
    assert report["candidates"] == []
    assert report["kinds"]["essences"]["possibleRename"] == [
        {"removed": {"key": "old"}, "added": {"key": "new"}},
    ]


def test_essence_name_is_candidate_evidence(tmp_path):
    old, new = write_packs(tmp_path, "essences", lua('{old={name="Mist", effect="First"}}'),
                           lua('{new={name="Mist", effect="Second"}}'))
    assert compare_folders(old, new)["candidates"] == [
        {"kind": "essences", "shape": "1:1", "removed": ["old"], "added": ["new"],
         "kept": [], "evidence": ["name"]},
    ]


def test_triage_cli_and_migration_input(tmp_path):
    old, new = write_packs(tmp_path, "gems", [
        entry("changed", '{name="Before", Tier=1}'), entry("removed", '{name="Discarded"}'),
    ], [entry("changed", '{name="After", Tier=2}')])
    write_pack(old, "tree", lua('{nodes={[17]={stats={"Grants 2 Passive Skill Points"}, x=10}, [20]={x=1}}}'))
    write_pack(new, "tree", lua('{nodes={[17]={stats={"Grants 3 Passive Skill Points"}, x=20}, [20]={x=2}}}'))
    write_pack(old, "skills", {"entries": [
        entry("effect", '{levels={[1]={cost=1}},statSets={[1]={stats={"dropped"}}}}'),
        entry("numeric", '{levels={[1]={cost=1}}}'),
    ]})
    write_pack(new, "skills", {"entries": [
        entry("effect", '{levels={[1]={cost=1}},statSets={[1]={stats={}}}}'),
        entry("numeric", '{levels={[1]={cost=2}}}'),
    ]})
    packs = tmp_path / "packs"
    packs.mkdir()
    write_pack(packs, "sample", {
        "nodes": [{"id": 17}, {"id": 20}],
        "gems": {
            "gem.Changed": {"source": {"file": "Data/Gems.lua", "key": "changed"},
                            "references": [{"grantedEffectId": "effect"}]},
            "gem.Removed": {"source": {"file": "Data/Gems.lua", "key": "removed"}},
        },
    })
    write_pack(tmp_path, "baseline", {"contentGeneration": 3, "entries": {
        "node": {"17": ["N", "fp"], "20": ["L", "fp"]},
        "gem": {"gem.Changed": ["A", "fp"], "gem.Removed": ["B", "fp"]},
    }})
    write_pack(tmp_path, "selection", {"keys": {}, "statSets": [], "effects": [
        {"contentId": "gem.Changed", "grantedEffectId": "effect", "statSet": 1, "key": "dropped"},
    ]})
    output, md = tmp_path / "out.json", tmp_path / "out.md"
    result = run_cli("diffraw.py", "--old", old, "--new", new, "--packs", packs,
                     "--baseline", tmp_path / "baseline.json", "--selection", tmp_path / "selection.json",
                     "--out", output, "--md", md)
    assert result.returncode == 0, result.stderr
    report = read_json(output)
    triage = report["triage"]
    assert triage["numericOnly"] == {"skills": ["numeric"], "tree": [20]}
    assert triage["reopen"] == {"P4b": {"gems": ["changed", "removed"], "skills": ["effect"]}, "P3": {"tree": [17]}}
    our_ids = triage["ourIds"]
    assert [item["key"] for item in our_ids["meaning"]] == ["changed", "effect"]
    assert our_ids["meaning"][0]["semanticReview"] == [{"path": "/Tier", "rule": "gemTier"}]
    assert [item["key"] for item in our_ids["removed"]] == ["removed"]
    assert [item["key"] for item in our_ids["semanticReview"]] == [17]
    assert our_ids["selection"] == report["adopted"]["selection"]
    assert our_ids["selection"][0]["selectedRemoved"] == ["dropped"]
    assert report["migrationInput"] == {
        "format": "data/migrations/README.md", "schemaVersion": 1, "fromGeneration": 3, "toGeneration": 4,
        "file": "data/migrations/gen3-to-gen4.json", "kinds": ["node", "gem"],
        "sourceIdCounts": {"node": 2, "gem": 2}, "needsDecision": {"node": ["17"], "gem": ["gem.Changed", "gem.Removed"]},
        "needsDecisionReasons": {
            "node": {"17": ["semanticReview"]},
            "gem": {"gem.Changed": ["meaning", "selection"], "gem.Removed": ["removed"]},
        },
        "keepCandidates": {"node": 1, "gem": 0},
    }
    markdown = md.read_text(encoding="utf-8")
    for heading in ("수치만 바뀐 것", "의미·그래프·행동이 바뀐 것", "우리 ID에 걸린 의미 변경", "콘텐츠 세대 대응표 입력"):
        assert heading in markdown
    assert "gemTier" in markdown and "passivePoints" in markdown


def test_new_required_keys_and_resolved_pending_references_reach_migration_and_markdown(tmp_path):
    old, new = write_packs(tmp_path, "skills", {"entries": [
        entry("effect", '{name="Before", statSets={{stats={"old"}}}, level=1, description="Old", details="Old"}'),
    ]}, {"entries": [
        entry("effect", '{name="After", statSets={{stats={"old", "requiredNew"}}}, level=2, '
                        'description="New", details="New"}'),
        entry("existingInNew", '{}'),
    ]})
    packs = [{"gems": {"gem.Example": {
        "references": [{"grantedEffectId": "effect"}, {"ref": "existingInNew"}, {"ref": "stillMissing"}],
        "effects": [{"source": {"file": "External/Effects.lua", "key": "ExternalKey"}}],
    }}}]
    selection = {"keys": {}, "statSets": [], "effects": []}
    baseline = {"contentGeneration": 1, "entries": {"gem": {"gem.Example": None}}}
    report = compare_folders(old, new, packs=packs, selection=selection, baseline=baseline)
    assert report["adopted"]["pendingReferences"] == [
        {"contentId": "gem.Example", "ref": "existingInNew", "inNew": True},
        {"contentId": "gem.Example", "ref": "stillMissing", "inNew": False},
    ]
    ids = report["triage"]["ourIds"]
    assert ids["newReferences"] == [report["adopted"]["pendingReferences"][0]]
    assert ids["selection"] == [{
        "contentIds": ["gem.Example"], "grantedEffectId": "effect", "statSet": 1,
        "addedKeys": ["requiredNew"], "removedKeys": [], "selectedRemoved": [],
    }]
    assert report["migrationInput"]["needsDecisionReasons"] == {
        "gem": {"gem.Example": ["meaning", "selection", "newReference"]},
    }
    markdown = diffraw.markdown(report)
    assert "External/Effects.lua" in markdown and "ExternalKey" in markdown
    assert "existingInNew" in markdown and "stillMissing" not in markdown
    assert "`/name`, `/statSets/$array/1/stats/$array/2`, `/level`" in markdown
    assert "`/description`" not in markdown and "`/details`" not in markdown


def test_packs_accept_multiple_paths_and_read_each_file_once(tmp_path, monkeypatch):
    old, new = write_packs(tmp_path, "gems", [], [])
    packs = tmp_path / "packs"
    packs.mkdir()
    write_pack(packs, "compiled", {"gems": {"gem.Example": {}}, "meta": {"sourceSha256": {
        "data/balance/table": "a", "data/packs/rules.json": "b", "data/poe2/input.json": "c",
    }}})
    write_pack(tmp_path, "rules", {"effects": {"rule.DoNotCount": {}, "limit.AlsoNotAnId": {}}})
    write_pack(tmp_path, "baseline", {"contentGeneration": 1, "entries": {"gem": {"gem.Example": None}}})
    loaded = []
    load_object = diffraw.load_object

    def record_load(path):
        loaded.append(path)
        return load_object(path)

    monkeypatch.setattr(diffraw, "load_object", record_load)
    output = tmp_path / "out.json"
    assert diffraw.main(list(map(str, [
        "--old", old, "--new", new, "--packs", packs, "--packs", packs / "compiled.json",
        "--packs", tmp_path / "rules.json", "--baseline", tmp_path / "baseline.json", "--out", output,
    ]))) == 0
    assert [path.name for path in loaded] == ["compiled.json", "rules.json", "baseline.json"]
    adopted = read_json(output)["adopted"]
    assert adopted["uncoveredInputs"] == ["data/balance/table"]
    assert adopted["baselineCheck"] == {
        "gem": {"packCount": 1, "baselineCount": 1, "onlyInBaseline": [], "onlyInPacks": []},
    }


@pytest.mark.parametrize("arg", ["--selection", "--baseline"])
def test_selection_and_baseline_cli_require_packs(tmp_path, arg):
    result = run_cli("diffraw.py", "--old", tmp_path, "--new", tmp_path, "--out", tmp_path / "out.json",
                     arg, tmp_path / "missing.json")
    assert result.returncode == 2
    assert "require --packs" in result.stderr


def test_incomplete_raw_and_malformed_json_are_cli_errors(tmp_path):
    old, new = write_packs(tmp_path, "gems", [], [])
    output = tmp_path / "out.json"
    (old / "gems.json").unlink()
    result = run_cli("diffraw.py", "--old", old, "--new", new, "--out", output)
    assert result.returncode == 1 and "diffraw: gems.json" in result.stderr
    (old / "gems.json").write_text("{", encoding="utf-8")
    result = run_cli("diffraw.py", "--old", old, "--new", new, "--out", output)
    assert result.returncode == 1 and result.stderr.startswith("diffraw: ")
    write_pack(old, "gems", [{}])
    result = run_cli("diffraw.py", "--old", old, "--new", new, "--out", output)
    assert result.returncode == 1 and result.stderr.startswith("diffraw: ")
    write_pack(old, "gems", [{"key": "a", "value": {"$table": {"fields": []}}}])
    result = run_cli("diffraw.py", "--old", old, "--new", old, "--out", output)
    assert result.returncode == 1 and result.stderr.startswith("diffraw: ")
    assert not output.exists()


if __name__ == "__main__":
    unittest.main()
