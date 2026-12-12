"""Exercise the isolated CLI on scratch packs and the installed PoB fixtures."""

import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parent))

from extract import InputFiles, base_entries, misc_entries, skills, translations
from luadata import field


REPO = Path(__file__).resolve().parents[2]
SCRATCH = REPO / "build"
TOOLS = REPO / "tools" / "poe2"
POB = Path("G:/poe/PathOfBuilding-PoE2-0.23.1")
POB_1_0 = Path("G:/poe/PathOfBuilding-PoE2-0.25.0")
SKELETAL_SNIPER = "Metadata/Items/Gems/SkillGemSkeletalSniper"


def run_cli(script: str, *args):
    return subprocess.run(
        [sys.executable, "-I", "-B", str(TOOLS / script), *map(str, args)], cwd=REPO,
        text=True, encoding="utf-8", errors="replace", capture_output=True, timeout=120,
    )


def read_json(path: Path):
    return json.loads(path.read_text(encoding="utf-8"))


class ScratchTest(unittest.TestCase):
    def setUp(self):
        SCRATCH.mkdir(exist_ok=True)
        directory = tempfile.TemporaryDirectory(prefix="poe2-test-", dir=SCRATCH)
        self.addCleanup(directory.cleanup)
        self.scratch = Path(directory.name)

    def cli(self, script, *args):
        result = run_cli(script, *args)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result


class ExtractionTests(ScratchTest):
    def test_skill_loader_exports_entries_and_preserves_nested_functions(self):
        directory = self.scratch / "Data/Skills"
        directory.mkdir(parents=True)
        (directory / "SkillAssets.lua").write_text("return { assets = {} }", encoding="utf-8")
        (directory / "act_int.lua").write_text(
            'return function(skills, mod, flag, skill)\n'
            'skills["SparkPlayer"] = { name = "Spark", hook = function() return "end" end,\n'
            '    mods = { mod("x"), flag("y"), skill("z") } }\nend', encoding="utf-8")
        result = skills(InputFiles(self.scratch))
        self.assertEqual(list(result["fileReturns"]), ["Data/Skills/SkillAssets.lua"])
        row, = result["entries"]
        self.assertEqual(row["key"], "SparkPlayer")
        self.assertEqual(field(row["value"], "hook"), {"$function": 'function() return "end" end', "line": 2})
        self.assertEqual([arg["$call"] for arg in field(row["value"], "mods")["$table"]["array"]],
                         ["mod", "flag", "skill"])

    def test_unsupported_skill_loaders_cannot_silently_become_file_returns(self):
        path = self.scratch / "Data/Skills/act_int.lua"
        path.parent.mkdir(parents=True)
        for source in ("return function(skills) end", "return function(skills, mod, skill, flag) end",
                       "return function(skills, mod, flag, skill) other['A'] = {} end",
                       "return function(skills, mod, flag, skill) setup() end", "return {}"):
            with self.subTest(source=source):
                path.write_text(source, encoding="utf-8")
                with self.assertRaisesRegex(ValueError, r"Data/Skills/act_int\.lua:"):
                    skills(InputFiles(self.scratch))

    def test_skill_assets_must_return_a_table(self):
        path = self.scratch / "Data/Skills/SkillAssets.lua"
        path.parent.mkdir(parents=True)
        path.write_text("return function() end", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, r"Data/Skills/SkillAssets\.lua: expected a returned table"):
            skills(InputFiles(self.scratch))

    def test_base_loader_preserves_keys_fields_and_load_order(self):
        bases = self.scratch / "Data/Bases"
        bases.mkdir(parents=True)
        (bases / "legacy.lua").write_text(
            'local itemBases = ...\nitemBases["Band"] = { type = "Ring" }', encoding="utf-8")
        (bases / "wrapped.lua").write_text(
            '-- return function (other)\nreturn function (itemBases)\n'
            'itemBases["Band"] = { type = "Ring", hidden = true };\n'
            'itemBases["Metadata/Items/Rings/A"] = { name = "Band", tags = { ring = true } }\n'
            'itemBases["Metadata/Items/Rings/B"] = { name = "Band", implicit = [[end]] }\n'
            'end; -- trailer', encoding="utf-8")
        (bases / "unused.lua").write_text(
            'return function(itemBases) itemBases["Band"] = {} end', encoding="utf-8")
        entries = base_entries(InputFiles(self.scratch), 'local itemTypes = { "legacy", "wrapped" }')
        self.assertEqual([(entry["key"], entry["loaded"], entry["overrides"]) for entry in entries], [
            ("Band", True, False), ("Band", True, True),
            ("Metadata/Items/Rings/A", True, False), ("Metadata/Items/Rings/B", True, False),
            ("Band", False, False),
        ])
        self.assertEqual(entries[2]["file"], "Data/Bases/wrapped.lua")
        self.assertEqual([field(entry["value"], "name") for entry in entries], [None, None, "Band", "Band", None])
        self.assertTrue(field(field(entries[2]["value"], "tags"), "ring"))
        self.assertEqual(field(entries[3]["value"], "implicit"), "end")

    def test_returned_base_loader_rejects_other_syntax(self):
        path = self.scratch / "Data/Bases/ring.lua"
        path.parent.mkdir(parents=True)
        for source in (
            'return function(other) itemBases["A"] = {} end',
            'return function(itemBases, other) itemBases["A"] = {} end',
            'return function(itemBases) local x = 0 end',
            'return function(itemBases) other["A"] = {} end',
            'return function(itemBases) itemBases[key] = {} end',
            'return function(itemBases) itemBases["A"].tag = {} end',
            'return function(itemBases) itemBases["A"] = factory() end',
            'return function(itemBases) itemBases["A"] = {} action() end',
            'return function(itemBases) itemBases["A"] = {}',
            'return function(itemBases) end; itemBases["A"] = {}',
        ):
            with self.subTest(source=source):
                path.write_text("-- header\n" + source, encoding="utf-8")
                with self.assertRaisesRegex(ValueError, r"Data/Bases/ring\.lua:2:"):
                    base_entries(InputFiles(self.scratch), 'local itemTypes = { "ring" }')

    def test_misc_accepts_argument_and_returned_table_exports(self):
        path = self.scratch / "Data/Misc.lua"
        path.parent.mkdir(parents=True)
        for source in ("local data = ...\ndata.a = 1", "local data = {}\ndata.a = 1\nreturn data"):
            path.write_text(source, encoding="utf-8")
            self.assertEqual(misc_entries(InputFiles(self.scratch)), [
                {"file": "Data/Misc.lua", "key": "a", "value": 1},
            ])
        for source in ("local data = {}\ndata.a = 1", "local data = { a = 1 }\nreturn data",
                       "local data = {}\nreturn other", "local data = {}\nlocal data = {}\nreturn data",
                       "local data = {}\nother.a = 1\nreturn data", "local data = ...\nreturn data"):
            with self.subTest(source=source):
                path.write_text(source, encoding="utf-8")
                with self.assertRaisesRegex(ValueError, r"Data/Misc\.lua:"):
                    misc_entries(InputFiles(self.scratch))

    @unittest.skipUnless(POB_1_0.is_dir(), "PoB 0.25.0 fixture is unavailable")
    def test_actual_poe2_1_0_pack_preserves_metadata_keys_and_skill_links(self):
        raw = self.scratch / "raw"
        summary = self.scratch / "summary.json"
        self.cli("extract.py", "--pob", POB_1_0, "--tree-version", "1_0", "--game-version", "1.0",
                 "--out", raw, "--summary", summary, "--allow-out-anywhere")
        info = read_json(summary)
        self.assertEqual(info["meta"]["pobVersion"], "0.25.0")
        skill_pack = read_json(raw / "skills.json")
        self.assertEqual(list(skill_pack["fileReturns"]), ["Data/Skills/SkillAssets.lua"])
        self.assertEqual(len(skill_pack["entries"]), 1444)
        definitions = {row["key"]: row["file"] for row in skill_pack["entries"]}
        self.assertEqual(len(definitions), 1441)
        gems = {row["key"]: row["value"] for row in read_json(raw / "gems.json")}
        for name in ("Spark", "Arc", "Fireball"):
            effect_id = field(gems[f"Metadata/Items/Gems/SkillGem{name}"], "grantedEffectId")
            self.assertEqual(effect_id, f"{name}Player")
            self.assertEqual(definitions[effect_id], "Data/Skills/act_int.lua")
        self.assertEqual(info["bases"]["overrides"], 0)
        self.assertEqual(info["bases"]["effectiveKeys"], 1819)
        entries = read_json(raw / "bases.json")
        self.assertEqual(len(entries), 1832)
        self.assertTrue(all(row["key"].startswith("Metadata/") and field(row["value"], "name")
                            for row in entries))
        names = {row["key"]: field(row["value"], "name") for row in entries}
        self.assertEqual(names["Metadata/Items/Amulets/FourAmulet1"], "Crimson Amulet")
        misc = {row["key"]: row["value"] for row in read_json(raw / "misc.json")}
        self.assertEqual(misc["inevitableCritDamageBonusPerReroll"], -30)

    def test_public_directory_is_refused_by_default(self):
        outside = self.scratch / "bad-output"
        result = run_cli("extract.py", "--pob", self.scratch / "missing", "--tree-version", "0_5",
                         "--out", outside)
        self.assertEqual(result.returncode, 2, result.stderr)
        self.assertIn("data/poe2/raw/", result.stderr)
        self.assertFalse(outside.exists())

    def test_csv_keeps_non_strict_pairs_and_reports_physical_lines(self):
        input_dir = self.scratch / "pob"
        input_dir.mkdir()
        translation_dir = self.scratch / "ko"
        translation_dir.mkdir()
        translation_file = translation_dir / "POE2 sample.csv"
        translation_file.write_bytes(
            '\ufeff"English","한글"\r\n"multiple\r\nlines","여러 줄"\r\n'
            '"plain"x,"기본"\r\n"one"\r\n\r\n"many","fields","here"\r\n'.encode("utf-8")
        )
        (translation_dir / "PoE1.csv").write_bytes(b"\xff")
        files = InputFiles(input_dir)
        pack = translations(files, translation_dir)
        self.assertEqual(pack["files"], {translation_file.name: [
            ["English", "한글"], ["multiple\r\nlines", "여러 줄"], ["plainx", "기본"],
        ]})
        self.assertEqual(pack["parseWarnings"], [
            {"file": translation_file.name, "line": 4, "reason": "strictCsvError"},
            {"file": translation_file.name, "line": 5, "reason": "columnCount", "columns": 1},
            {"file": translation_file.name, "line": 6, "reason": "columnCount", "columns": 0},
            {"file": translation_file.name, "line": 7, "reason": "columnCount", "columns": 3},
        ])
        self.assertEqual(files.sha256, {
            "../ko/POE2 sample.csv": hashlib.sha256(translation_file.read_bytes()).hexdigest(),
        })

    @unittest.skipUnless(POB.is_dir(), "PoB 0.23.1 fixture is unavailable")
    def test_actual_pack_counts_hashes_and_byte_determinism(self):
        for name in ("first", "second"):
            # 결정 35·458: 외부 번역 묶음은 읽지 않는다. --ko는 위의 가짜 CSV 시험이 맡는다.
            args = ["--pob", POB, "--tree-version", "0_5", "--out", self.scratch / name,
                    "--summary", self.scratch / f"{name}.json", "--allow-out-anywhere"]
            self.cli("extract.py", *args)

        first = self.scratch / "first"
        second = self.scratch / "second"
        filenames = {
            "meta.json", "gems.json", "skills.json", "tree.json", "bases.json", "mods.json",
            "essences.json", "questRewards.json", "misc.json", "uniques.json",
        }
        for directory in (first, second):
            self.assertEqual({path.name for path in directory.iterdir()}, filenames)
        for filename in sorted(filenames):
            with self.subTest(filename=filename):
                self.assertEqual((first / filename).read_bytes(), (second / filename).read_bytes())
        self.assertEqual((self.scratch / "first.json").read_bytes(), (self.scratch / "second.json").read_bytes())

        summary = read_json(self.scratch / "first.json")
        self.assertEqual(summary["gems"], {
            "declarations": 967, "effectiveKeys": 966, "duplicateKeys": [SKELETAL_SNIPER],
            "tierPositive": {"active": 234, "support": 450,
                             "supportNameRanks": {"I": 111, "II": 117, "III": 32, "IV": 1, "none": 189}},
            "tierZero": {"active": 165, "support": 117},
        })
        self.assertEqual(summary["tree"], {"topLevelNodes": 4912})
        self.assertEqual(summary["bases"], {
            "declarations": 1833, "runeforgedDeclarations": 778, "hiddenDeclarations": 283,
            "runeforgedAndHiddenDeclarations": 255, "normalDeclarations": 1027,
            "loadedDeclarations": 1820, "overrides": 65, "effectiveKeys": 1755,
            "effectiveNonHiddenKeys": 1504, "effectiveNormalKeys": 999,
            "unloadedFiles": ["Data/Bases/traptool.lua"],
        })
        self.assertEqual(summary["mods"], {
            "byFile": {"ModItem": 2550, "ModCharm": 51, "ModFlask": 78, "ModJewel": 377,
                       "ModCorrupted": 127, "ModItemExclusive": 5495, "ModVeiled": 388,
                       "ModIncursionLimb": 12, "ModRunes": 287},
            "modItemTypes": {"Prefix": 1395, "Suffix": 1155},
            "modItemWeightValues": [0, 1],
            "modRunesTypes": {"Rune": 213, "Idol": 35, "SoulCore": 34, "AbyssalEye": 4, "CongealedMist": 1},
        })
        self.assertEqual(summary["uniques"], {"blocks": 435, "distinctNames": 433})
        self.assertEqual(summary["monsterLifeTable"], {"length": 100, "65": 6555, "80": 31065})
        definitions = {
            "SkillAssets": 0, "act_dex": 64, "act_int": 154, "act_str": 143, "minion": 53,
            "other": 174, "spectre": 260, "sup_dex": 162, "sup_int": 206, "sup_str": 223,
        }
        functions = {
            "SkillAssets": 0, "act_dex": 2, "act_int": 5, "act_str": 4, "minion": 1,
            "other": 2, "spectre": 0, "sup_dex": 0, "sup_int": 1, "sup_str": 0,
        }
        self.assertEqual(summary["skills"], {
            "definitionsByFile": {f"Data/Skills/{key}.lua": count for key, count in definitions.items()},
            "functionsByFile": {f"Data/Skills/{key}.lua": count for key, count in functions.items()},
        })
        self.assertEqual(summary["ko"], {"pairs": 0, "parseWarnings": 0})

        self.assert_public_meta(summary["meta"], read_json(first / "meta.json"))
        public_text = (self.scratch / "first.json").read_text(encoding="utf-8")
        for prohibited in ("increased", "function(", "Bloodstone Amulet", '"The Anvil"'):
            self.assertNotIn(prohibited, public_text)

    def assert_public_meta(self, meta, raw_meta):
        self.assertEqual(meta, raw_meta)
        self.assertEqual({key: value for key, value in meta.items()
                          if key not in ("sourceSha256", "pobManifestSha1")}, {
            "schema": "skyrimpoe.poe2raw", "schemaVersion": 1, "game": "poe2",
            "gameVersion": "0.5", "pobVersion": "0.23.1", "treeVersion": "0_5", "extractorVersion": "1",
        })
        expected_files = {"manifest.xml", "TreeData/0_5/tree.lua"}
        expected_files.update(f"Modules/{name}.lua"
                              for name in ("Data", "CalcDefence", "CalcOffence", "CalcPerform", "CalcSetup"))
        expected_files.update(path.relative_to(POB).as_posix()
                              for dir_name in ("Bases", "Skills", "Uniques")
                              for path in (POB / "Data" / dir_name).rglob("*.lua"))
        expected_files.update(f"Data/{name}.lua" for name in (
            "Gems", "Essence", "QuestRewards", "Misc", "ModItem", "ModCharm", "ModFlask", "ModJewel",
            "ModCorrupted", "ModItemExclusive", "ModVeiled", "ModIncursionLimb", "ModRunes",
        ))
        self.assertEqual(set(meta["sourceSha256"]), expected_files)
        for filename, sha256 in meta["sourceSha256"].items():
            self.assertEqual(sha256, hashlib.sha256((POB / filename).read_bytes()).hexdigest(), filename)
        manifest = ET.parse(POB / "manifest.xml")
        expected_sha1 = {record.get("name"): record.get("sha1") for record in manifest.findall("File")
                         if record.get("name") in expected_files and record.get("sha1") is not None}
        self.assertEqual(meta["pobManifestSha1"], expected_sha1)

    @unittest.skipUnless(POB.is_dir(), "PoB 0.23.1 fixture is unavailable")
    def test_actual_tree_diff_identifies_reused_node_10079(self):
        old = self.scratch / "old"
        new = self.scratch / "new"
        for game_version, tree_version, directory in [("0.4", "0_4", old), ("0.5", "0_5", new)]:
            self.cli("extract.py", "--pob", POB, "--tree-version", tree_version,
                     "--game-version", game_version, "--out", directory, "--allow-out-anywhere", "--only", "tree")
            self.assertEqual({path.name for path in directory.iterdir()}, {"meta.json", "tree.json"})
        output = self.scratch / "diff.json"
        markdown = self.scratch / "diff.md"
        self.cli("diffraw.py", "--old", old, "--new", new, "--out", output, "--md", markdown)
        items = read_json(output)["kinds"]["tree"]["items"]
        node = next(item for item in items if item["key"] == 10079)
        self.assertEqual(node["classification"], "meaningChange")
        self.assertIn("/name", node["changedFields"])
        self.assertIn("meaningChange", markdown.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
