"""Adopted content and stat selection tests with synthetic raw Lua tables."""

import unittest

from adopted import build_adopted, migration_input, stat_sets
from luadata import parse


def lua(source):
    return parse("return " + source)[0].value


def source(file, key):
    return {"source": {"file": file, "key": key}}


def item(key, classification, **fields):
    return {"key": key, "classification": classification, "changedFields": [], **fields}


class AdoptedTests(unittest.TestCase):
    def test_source_links_follow_the_nearest_id_and_resolve_dependencies(self):
        empty = lua("{}")
        old = {
            "classes": [("Mage", empty)], "ascendancies": [("Sage", empty)],
            "tree": [(17, empty)], "gems": [("GemA", empty)], "skills": [("Main", empty), ("Extra", empty)],
            "bases": [("Wand", empty)], "ModItem": [("ModA", empty)],
            "uniques": [(["Relic", "Wand"], "")], "essences": [("EssenceA", empty)],
        }
        mage = {"contentId": "cls.Mage", **source("TreeData/t/tree.lua", "Mage")}
        mage["ascendancies"] = [{"id": "asc.Sage", **source("TreeData/t/tree.lua", "Sage")}]
        gem = {
            **source("Data/Gems.lua", "GemA"),
            "effects": [source("Data/Skills/active.lua", "Main")],
            "references": [{"grantedEffectId": "Extra"}, {"grantedEffectId": "NoSkill"}, {"ref": "Missing"}],
        }
        compiled = {
            "meta": {"sourceSha256": {
                "manifest.xml": "a", "Data/Gems.lua": "b", "ggpk/ko/classes": "c", "data/local.json": "d",
            }},
            "classes": [mage], "nodes": [{"id": 17}],
            "gems": {"gem.A": gem},
            "items": {
                "base.Wand": source("Data/Bases/wands.lua", "Wand"),
                "affix.A": source("Data/ModItem.lua", "ModA"),
                "affix.B": source("Data/ModCharm.lua", "MissingMod"),
                "unique.Relic": source("Data/Uniques/wands.lua", ["Relic", "Wand"]),
                "essence.A": source("Data/Essences.lua", "EssenceA"),
            },
        }
        baseline = {"entries": {
            "node": {"17": None, "18": None}, "gem": {"gem.A": None},
            "cls": {"cls.Mage": None}, "asc": {"asc.Sage": None},
            "base": {"base.Wand": None}, "affix": {"affix.A": None},
            "unique": {"unique.Relic": None}, "essence": {"essence.A": None},
        }}
        kinds = {
            "ascendancies": {"items": [item("Sage", "meaningChange")]},
            "skills": {"items": [item("Extra", "meaningChange")]},
            "uniques": {"items": [item(["Relic", "Wand"], "removed")]},
        }
        report = build_adopted(
            old, old, kinds, [], [compiled, {"gems": {"gem.A": gem}}], None, baseline,
            {"manifest.xml", "Data/Gems.lua"},
        )
        self.assertEqual(report["resolved"], {
            "gems": 1, "skills": 2, "tree": 1, "classes": 1, "ascendancies": 1,
            "bases": 1, "ModItem": 1, "uniques": 1, "essences": 1,
        })
        self.assertEqual(report["unresolved"], [
            {"kind": "ModCharm", "key": "MissingMod", "contentIds": ["affix.B"]},
            {"kind": "skills", "key": "NoSkill", "contentIds": ["gem.A"]},
        ])
        self.assertEqual(report["pendingReferences"], [
            {"contentId": "gem.A", "ref": "Missing", "inNew": False},
        ])
        self.assertEqual([row["contentIds"] for row in report["items"]],
                         [["asc.Sage"], ["gem.A"], ["unique.Relic"]])
        self.assertEqual(report["uncoveredInputs"], ["data/local.json", "ggpk/ko/classes"])
        self.assertEqual(report["baselineCheck"]["node"], {
            "packCount": 1, "baselineCount": 2, "onlyInBaseline": ["18"], "onlyInPacks": [],
        })
        self.assertEqual(report["baselineCheck"]["affix"], {
            "packCount": 2, "baselineCount": 1, "onlyInBaseline": [], "onlyInPacks": ["affix.B"],
        })
        self.assertNotIn("manifest", report["baselineCheck"])

    def test_borrowed_is_listed_with_name_and_source_key_matches(self):
        gem = {
            "name": "Gale Loop", "borrowedFrom": "older",
            **source("Data/Gems.lua", "ExactGem"),
            "effects": [source("data/packs/gen0/core.json", "BorrowedEffect")],
        }
        fallback = {"name": "Gale Loop", "borrowedFrom": "older"}
        old = {"skills": [("OldEffect", lua("{}"))]}
        new = {"gems": [
            ("SameName", lua('{ name = "Gale Loop" }')),
            ("ExactGem", lua('{ name = "Alternate name" }')),
            ("Metadata/Items/Gems/SkillGemGaleLoop", lua('{ name = "Alternate name" }')),
            ("Unrelated", lua('{ name = "Other" }')),
        ]}
        gem["effects"].append(source("Data/Skills/old.lua", "OldEffect"))
        kinds = {"skills": {"items": [item("OldEffect", "removed")]}}
        compiled = {"gems": {"gem.GaleLoop": gem, "gem.Fallback": fallback}}
        report = build_adopted(old, new, kinds, [], [compiled, compiled], None, None, set())
        self.assertEqual(report["borrowed"], [{
            "contentId": "gem.Fallback", "borrowedFrom": "older",
            "newSourceCandidates": ["Metadata/Items/Gems/SkillGemGaleLoop", "SameName"],
        }, {
            "contentId": "gem.GaleLoop", "borrowedFrom": "older",
            "newSourceCandidates": ["ExactGem", "SameName"],
        }])
        self.assertEqual(report["unmappedSources"], [{
            "contentId": "gem.GaleLoop", "file": "data/packs/gen0/core.json", "key": "BorrowedEffect",
        }])
        self.assertEqual(report["unresolved"], [])
        self.assertEqual(report["items"], [])

    def test_stat_sets_read_true_flags_and_both_numbered_table_forms(self):
        skill = lua("""{statSets={
            {stats={"arrayStat", [3]="indexedStat", ignored="notAStat"},
             baseFlags={spell=true, attack=false, overwritten=true, overwritten=false},
             constantStats={{"arrayConstant", 3}, [2]={[1]="indexedConstant", [2]=4}}},
            [3]={stats={[1]="otherSet"}},
        }}""")
        self.assertEqual(stat_sets(skill), {
            1: {"arrayStat", "indexedStat", "spell", "arrayConstant", "indexedConstant"},
            3: {"otherSet"},
        })

    def test_selection_compares_array_and_constant_keys_and_set_removals(self):
        old = {"skills": [("Shared", lua("""{
            statSets = {
                { stats = { "stable", "lostSelected", "lost" }, constantStats = { {"fixed", 3}, {"old", 2} } },
                [2] = { stats = { "goneWithSet" } },
                [4] = {},
            },
        }"""))]}
        new = {"skills": [("Shared", lua("""{
            statSets = {
                { stats = { "stable", "defaultNew" }, constantStats = { {"fixed", 4}, {"knownNew", 1} } },
                [3] = {},
                [4] = {},
            },
        }"""))]}
        compiled = {"gems": {
            "sup.B": source("Data/Skills/support.lua", "Shared"),
            "gem.A": {"references": [{"grantedEffectId": "Shared"}]},
        }}
        selection = {
            "keys": {"knownNew": {}},
            "effects": [
                {"contentId": "gem.A", "grantedEffectId": "Shared", "statSet": 1, "key": "lostSelected"},
                {"contentId": "gem.Other", "grantedEffectId": "Shared", "statSet": 1, "key": "lost"},
                {"contentId": "gem.A", "ref": "Absent"},
            ],
            "statSets": [{"contentId": "sup.B", "grantedEffectId": "Shared", "statSet": 2}],
        }
        kinds = {"skills": {"items": [item("Shared", "meaningChange")]}}
        report = build_adopted(old, new, kinds, [], [compiled], selection, None, set())
        owners = {"contentIds": ["gem.A", "sup.B"], "grantedEffectId": "Shared"}
        self.assertEqual(report["selection"], [
            {**owners, "statSet": 1, "addedKeys": ["defaultNew"], "addedKeysWithRule": ["knownNew"],
             "removedKeys": ["lost", "lostSelected", "old"], "selectedRemoved": ["lostSelected"]},
            {**owners, "statSet": 2, "addedKeys": [], "removedKeys": ["goneWithSet"], "selectedRemoved": [2],
             "statSetRemoved": True},
            {**owners, "statSet": 3, "addedKeys": [], "removedKeys": [], "selectedRemoved": [],
             "statSetAdded": True},
        ])
        self.assertEqual(report["resolved"], {"skills": 1})
        self.assertEqual(report["items"], [
            {"kind": "skills", "contentIds": ["gem.A", "sup.B"], **item("Shared", "meaningChange")},
        ])

    def test_adopted_candidates_and_changes_follow_effective_raw_keys(self):
        empty = lua("{}")
        old = {"tree": [(17, empty), (17, empty), (29, empty)], "gems": [
            ("GradeI", lua('{name = "Thin Air I", gemFamily = "Wind"}')),
        ]}
        new = {"tree": [(17, empty), (29, empty), (31, empty), (37, empty)], "gems": [
            *old["gems"],
            ("GradeII", lua('{name = "Thin Air II", gemFamily = "Wind"}')),
            ("SameName", lua('{name = "Thin Air III", gemFamily = "Other"}')),
        ]}
        compiled = {
            "nodes": [{"id": 17}, {"id": 29}],
            "gems": {"sup.Wind": source("Data/Gems.lua", "GradeI")},
        }
        review = [{"path": "/reqInt", "rule": "attributeRequirement"}]
        kinds = {
            "tree": {"items": [
                item(17, "removed", occurrenceFromEnd=2), item(17, "unchanged"),
                item(29, "unchanged"), item(31, "added"), item(37, "added"),
            ]},
            "classes": {"items": [item("NewClass", "added")]},
            "ascendancies": {"items": [item("NewAscendancy", "added")]},
            "gems": {"items": [
                item("GradeI", "semanticReview", semanticReview=review),
                item("GradeII", "added"), item("SameName", "added"),
            ]},
        }
        duplicate_only = {"kind": "tree", "removed": [17], "added": [31], "kept": [],
                          "shape": "1:1", "evidence": ["fingerprint"]}
        kept = {"kind": "tree", "removed": [], "added": [37], "kept": [29],
                "shape": "1:N", "evidence": ["name"]}
        report = build_adopted(old, new, kinds, [duplicate_only, kept], [compiled], None, None, set())
        self.assertEqual(report["items"], [
            {"kind": "gems", "contentIds": ["sup.Wind"], **item("GradeI", "semanticReview", semanticReview=review)},
        ])
        self.assertEqual(report["candidates"], [
            kept,
            {"kind": "ascendancies", "added": ["NewAscendancy"], "shape": "new"},
            {"kind": "classes", "added": ["NewClass"], "shape": "new"},
            {"kind": "gems", "added": ["GradeII"], "shape": "new"},
            {"kind": "tree", "added": [31], "shape": "new"},
        ])

    def test_migration_input_uses_exact_source_baseline_ids(self):
        baseline = {"contentGeneration": 5, "entries": {
            "node": {"17": None, "29": None},
            "gem": {"gem.A": None, "gem.B": None},
            "sup": {"sup.C": None},
        }}
        affected = {
            "meaning": [{"contentIds": ["node.17", "gem.A"]}],
            "semanticReview": [{"contentIds": ["gem.A"]}],
            "removed": [{"contentIds": ["gem.A", "gem.NotInBaseline"]}],
            "selection": [{"contentIds": ["sup.C"]}],
            "newReferences": [{"contentId": "gem.A", "ref": "Extra", "inNew": True}],
        }
        adopted = {
            "borrowed": [{"contentId": "gem.B"}],
            "unresolved": [{"contentIds": ["gem.A"]}, {"contentIds": ["gem.A", "gem.NotInBaseline"]}],
            "baselineCheck": {"node": {"onlyInBaseline": ["29"]}},
        }
        self.assertEqual(migration_input(baseline, affected, adopted), {
            "format": "data/migrations/README.md", "schemaVersion": 1, "fromGeneration": 5, "toGeneration": 6,
            "file": "data/migrations/gen5-to-gen6.json", "kinds": ["node", "gem", "sup"],
            "sourceIdCounts": {"node": 2, "gem": 2, "sup": 1},
            "needsDecision": {"node": ["17", "29"], "gem": ["gem.A", "gem.B"], "sup": ["sup.C"]},
            "needsDecisionReasons": {
                "node": {"17": ["meaning"], "29": ["missingFromPacks"]},
                "gem": {"gem.A": ["meaning", "semanticReview", "removed", "unresolved", "newReference"],
                        "gem.B": ["borrowed"]},
                "sup": {"sup.C": ["selection"]},
            },
            "keepCandidates": {"node": 0, "gem": 0, "sup": 0},
        })

    def test_misc_and_quest_reward_sources_resolve(self):
        quest_key = [1, "Vale", "Trial"]
        raw = {"misc": [("Limits", lua("{}"))], "questRewards": [(quest_key, lua("{}"))]}
        compiled = {
            "node.1": source("Data/Misc.lua", "Limits"),
            "node.2": source("Data/QuestRewards.lua", quest_key),
        }
        report = build_adopted(raw, raw, {}, [], [compiled], None, None, set())
        self.assertEqual(report["resolved"], {"misc": 1, "questRewards": 1})
        self.assertEqual(report["unmappedSources"], [])


if __name__ == "__main__":
    unittest.main()
