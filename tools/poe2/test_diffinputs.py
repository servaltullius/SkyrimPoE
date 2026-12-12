"""Exercise the external-input comparison with independent snapshot roots."""

import hashlib
import json
from pathlib import Path, PurePosixPath, PureWindowsPath
import shlex
import shutil
import subprocess

import pytest

from diffinputs import REBUILD, compare_inputs, main, markdown, table_diff


BALANCE = "tables/data/balance/"
ITEMS_TABLE = BALANCE + "baseitemtypes.datc64.json"
KOREAN_TABLE = BALANCE + "korean/baseitemtypes.datc64.json"
RULES_TABLE = BALANCE + "keywordpopups.datc64.json"
DESCRIPTION = "Data/StatDescriptions/example.lua"
MODULE = "Modules/CalcTools.lua"


def put(root, path, data):
    file = root / path
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_bytes(data if isinstance(data, bytes) else json.dumps(data, ensure_ascii=False).encode("utf-8"))
    return hashlib.sha256(file.read_bytes()).hexdigest()


def seal_game(root, *, missing=()):
    files = {path.relative_to(root).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
             for path in root.rglob("*.datc64.json")}
    if (csd := root / "stat_descriptions.csd").is_file():
        files[csd.name] = hashlib.sha256(csd.read_bytes()).hexdigest()
    dat_files = {}
    for path in files:
        if path.endswith(".datc64.json"):
            virtual = path.removeprefix("tables/").removesuffix(".json")
            raw = root / "dat" / virtual
            dat_files[virtual] = (hashlib.sha256(raw.read_bytes()).hexdigest() if raw.is_file()
                                  else put(root, "dat/" + virtual, virtual.encode("utf-8")))
    put(root, "extract-manifest.json", {"format": 2, "tag": f"poe2_production/tags/{root.parent.name}",
                                      "files": files, "missingFiles": list(missing),
                                      "datFiles": dat_files, "schemaErrors": {}})


@pytest.fixture
def snapshots(tmp_path):
    old = {kind: tmp_path / "old" / kind for kind in ("pob", "game", "raw")}
    new = {kind: tmp_path / "new" / kind for kind in old}
    put(old["raw"], "meta.json", {"sourceSha256": {"Data/covered.lua": "already covered"}})
    items = {
        "game/baseitemtypes.datc64.json": put(old["game"], ITEMS_TABLE, [
            {"Id": "Used", "Name": "Spear", "Level": 1}, {"Id": "Spare", "Name": "Other"},
        ]),
        "game/korean/baseitemtypes.datc64.json": put(old["game"], KOREAN_TABLE, [
            {"Id": "Used", "Name": "창"}, {"Id": "Spare", "Name": "기타"},
        ]),
        "game/stat_descriptions.csd": put(old["game"], "stat_descriptions.csd",
                                          'description\r\r\n\t1 stat_client\r\r\n\t1\r\r\n\t\t# "before"\r\r\n'
                                          .encode("utf-16")),
    }
    gems = {
        DESCRIPTION: put(old["pob"], DESCRIPTION, b'return {\n{stats={"stat_lua"}, text="before"}\n}\n'),
        MODULE: put(old["pob"], MODULE, b"local x = 1\nreturn x\n"),
        "Data/covered.lua": "already covered",
        "data/poe2/gem-effects.json": "internal",
    }
    rules = {
        "data/balance/keywordpopups.datc64.json": put(old["game"], RULES_TABLE, [{"Id": "Key"}]),
        "Modules/Build.lua": put(old["pob"], "Modules/Build.lua", b"return true\n"),
    }
    tree = {"ggpk/en/keywordpopups.datc64.json": rules["data/balance/keywordpopups.datc64.json"]}
    packs = tmp_path / "packs"
    for name, builder, sources in (
        ("items", "compile_items_poe2", items), ("gems", "compile_gems_poe2", gems),
        ("rules", "build_rules", rules), ("tree", "compile_tree_poe2", tree),
    ):
        pack = {"meta": {"extractorVersion": builder + "/1", "sourceSha256": sources}}
        if name == "items":
            pack["bases"] = [{"id": "base.Spear", "nameEn": "Spear", "nameKo": "창"}]
        put(packs, name + ".json", pack)
    for kind in old:
        shutil.copytree(old[kind], new[kind])
    seal_game(new["game"])
    return old, new, packs


def test_compares_changed_missing_and_mismatched_inputs(snapshots):
    old, new, packs = snapshots
    put(new["game"], ITEMS_TABLE, [{"Id": "Used", "Name": "Spear", "Level": 2}, {"Id": "Spare", "Name": "Other"}])
    put(new["game"], KOREAN_TABLE, [{"Id": "Spare", "Name": "다른 이름"}, {"Id": "Used", "Name": "긴 창"}])
    (new["game"] / RULES_TABLE).unlink()
    put(new["game"], "stat_descriptions.csd",
        'description\r\r\n\t1 stat_client\r\r\n\t1\r\r\n\t\t# "after"\r\r\n'.encode("utf-16"))
    (new["game"] / "dat/data/balance/keywordpopups.datc64").unlink()
    seal_game(new["game"], missing=[RULES_TABLE])
    put(new["pob"], DESCRIPTION, b'return {\n{stats={"stat_lua"}, text="after"}\n}\n')
    put(new["pob"], MODULE, b"local x = 2\nreturn x\n")
    put(old["pob"], "Modules/Build.lua", b"return false\n")

    report = compare_inputs([packs, packs / "items.json"], old, new)
    assert report["total"] == 8
    assert report["counts"] == {"unchanged": 0, "changed": 5, "missing": 0, "absentInGgpk": 2,
                                "baselineMismatch": 1, "unresolved": 0}
    items = {row["path"]: row for row in report["items"]}
    table = items["game/baseitemtypes.datc64.json"]
    assert table["classification"] == "changed"
    assert table["rows"] == {"key": "Id", "added": 0, "removed": 0, "changed": 1,
                             "exampleKeys": {"added": [], "removed": [], "changed": ["Used"]}}
    assert len(table["packs"]) == 1
    assert table["packs"][0]["rebuildCommands"][0].startswith("python -I tools/compiler/compile_items_poe2.py")
    korean = items["game/korean/baseitemtypes.datc64.json"]
    assert korean["rows"]["changed"] == 2
    assert korean["rows"]["usedKoreanNameChanges"] == [
        {"key": "Used", "field": "Name", "old": "창", "new": "긴 창", "pack": (packs / "items.json").as_posix()},
    ]
    for alias in ("data/balance/keywordpopups.datc64.json", "ggpk/en/keywordpopups.datc64.json"):
        assert items[alias]["classification"] == "absentInGgpk"
        assert items[alias]["absentSides"] == ["new"]
        assert items[alias]["relativePath"] == RULES_TABLE
    for path, stat_id in (("game/stat_descriptions.csd", "stat_client"), (DESCRIPTION, "stat_lua")):
        assert items[path]["classification"] == "changed"
        assert items[path]["lines"] == {"added": 1, "removed": 1,
                                        "statDescriptions": {"count": 1, "exampleIds": [stat_id]}}
    assert items[MODULE]["classification"] == "changed"
    assert items[MODULE]["lines"] == {"added": 1, "removed": 1}
    mismatch = items["Modules/Build.lua"]
    assert mismatch["classification"] == "baselineMismatch"
    assert mismatch["oldSha256"] != mismatch["packs"][0]["expectedSha256"]
    assert "newSha256" not in mismatch


def test_report_cli_game_only_and_rows_without_keys(snapshots, tmp_path):
    old, new, packs = snapshots
    digest = put(old["game"], BALANCE + "table.datc64.json", [{"Value": 1}, {"Value": 2}])
    put(new["game"], BALANCE + "table.datc64.json", [{"Value": 3}])
    seal_game(new["game"])
    put(packs, "other.json", {"meta": {"sourceSha256": {"game/table.datc64.json": digest, "unknown/file": digest}}})
    assert compare_inputs([packs], old, new)["counts"]["unresolved"] == 1
    out, md = tmp_path / "report.json", tmp_path / "report.md"
    assert main(["--old-raw", str(old["raw"]), "--old-game", str(old["game"]), "--new-game", str(new["game"]),
                 "--game-only", "--packs", str(packs), "--out", str(out), "--md", str(md)]) == 0
    report = json.loads(out.read_bytes())
    assert report["total"] == 6
    assert report["counts"]["unchanged"] == 5
    changed = next(row for row in report["items"] if row["classification"] == "changed")
    assert changed["rows"] == {"key": "ordinal", "keyReason": "no consumer key defined for this table",
                               "added": 0, "removed": 1, "changed": 1,
                                "exampleKeys": {"added": [], "removed": [2], "changed": [1]}}
    assert "원천 팩 밖 입력 비교" in md.read_text(encoding="utf-8")


def test_cli_rejects_new_game_without_manifest(snapshots, tmp_path, capsys):
    old, new, packs = snapshots
    (new["game"] / "extract-manifest.json").unlink()
    output = tmp_path / "report.json"
    with pytest.raises(SystemExit) as exc:
        main(["--old-raw", str(old["raw"]), "--old-game", str(old["game"]), "--new-game", str(new["game"]),
              "--game-only", "--packs", str(packs), "--out", str(output)])
    assert exc.value.code == 1
    assert "extract-manifest.json" in capsys.readouterr().err
    assert not output.exists()


@pytest.mark.parametrize("side", ["old", "new"])
@pytest.mark.parametrize("path", [ITEMS_TABLE, "dat/data/balance/baseitemtypes.datc64"])
@pytest.mark.parametrize("fault", ["extracted file missing", "SHA-256 mismatch"])
def test_rejects_missing_or_corrupt_manifest_payload(snapshots, side, path, fault):
    old, new, packs = snapshots
    seal_game(old["game"])
    root = old if side == "old" else new
    file = root["game"] / path
    if fault == "extracted file missing":
        file.unlink()
    else:
        file.write_bytes(b"[]")
    with pytest.raises(ValueError, match=fault):
        compare_inputs([packs], old, new, game_only=True)


def test_rejects_manifest_with_unlisted_input(snapshots):
    old, new, packs = snapshots
    manifest = new["game"] / "extract-manifest.json"
    contents = json.loads(manifest.read_bytes())
    del contents["files"][RULES_TABLE]
    put(new["game"], manifest.name, contents)
    with pytest.raises(ValueError, match="unlisted in manifest"):
        compare_inputs([packs], old, new, game_only=True)


@pytest.mark.parametrize("side", ["old", "new"])
def test_rejects_unversioned_manifest(snapshots, side):
    old, new, packs = snapshots
    game = (old if side == "old" else new)["game"]
    seal_game(game)
    manifest = game / "extract-manifest.json"
    contents = json.loads(manifest.read_bytes())
    del contents["format"]
    put(game, manifest.name, contents)
    with pytest.raises(ValueError, match="format.*2"):
        compare_inputs([packs], old, new, game_only=True)


@pytest.mark.parametrize("coverage", ["missing", "partial"])
def test_requires_complete_dat_hashes_in_new_manifest(snapshots, coverage):
    old, new, packs = snapshots
    manifest = new["game"] / "extract-manifest.json"
    contents = json.loads(manifest.read_bytes())
    if coverage == "missing":
        del contents["datFiles"]
    else:
        del contents["datFiles"]["data/balance/baseitemtypes.datc64"]
    put(new["game"], manifest.name, contents)
    with pytest.raises(ValueError, match="datFiles"):
        compare_inputs([packs], old, new, game_only=True)


def test_missing_manifest_entry_must_not_have_a_file(snapshots):
    old, new, packs = snapshots
    manifest = new["game"] / "extract-manifest.json"
    contents = json.loads(manifest.read_bytes())
    del contents["files"][ITEMS_TABLE]
    del contents["datFiles"]["data/balance/baseitemtypes.datc64"]
    contents["missingFiles"].append(ITEMS_TABLE)
    put(new["game"], manifest.name, contents)
    with pytest.raises(ValueError, match="missingFiles.*baseitemtypes"):
        compare_inputs([packs], old, new, game_only=True)


@pytest.mark.parametrize("missing_side", ["old", "new"])
def test_baseline_mismatch_takes_precedence_over_ggpk_absence(snapshots, missing_side):
    old, new, packs = snapshots
    game = (old if missing_side == "old" else new)["game"]
    (game / ITEMS_TABLE).unlink()
    seal_game(game, missing=[ITEMS_TABLE])
    if missing_side == "new":
        put(old["game"], ITEMS_TABLE, [{"Id": "wrong baseline"}])
    report = compare_inputs([packs], old, new, game_only=True)
    changed = next(item for item in report["items"] if item["relativePath"] == ITEMS_TABLE)
    assert changed["classification"] == "baselineMismatch"


@pytest.mark.parametrize("side", ["old", "new"])
@pytest.mark.parametrize("json_changed", [False, True])
def test_logged_schema_error_flags_table(snapshots, side, json_changed):
    old, new, packs = snapshots
    if json_changed:
        put(new["game"], ITEMS_TABLE, [{"Id": "Used", "Name": "Spear", "Level": 2}])
    seal_game(old["game"])
    seal_game(new["game"])
    game = (old if side == "old" else new)["game"]
    manifest = game / "extract-manifest.json"
    contents = json.loads(manifest.read_bytes())
    error = 'Error applying schema for "BaseItemTypes" Column, bytes left: 1'
    contents["schemaErrors"] = {"baseitemtypes": [error]}
    put(game, manifest.name, contents)

    report = compare_inputs([packs], old, new, game_only=True)

    items = {item["relativePath"]: item for item in report["items"]}
    item = items[ITEMS_TABLE]
    assert item["classification"] == "changed"
    assert item["schemaSuspect"] is True
    assert item["schemaErrors"] == {side: [error]}
    assert items[RULES_TABLE]["classification"] == "unchanged"
    assert error in markdown(report)


def test_rejects_same_game_tag_at_different_roots(snapshots, tmp_path, capsys):
    old, new, packs = snapshots
    seal_game(old["game"])
    shutil.copyfile(old["game"] / "extract-manifest.json", new["game"] / "extract-manifest.json")
    out = tmp_path / "report.json"
    with pytest.raises(SystemExit) as failure:
        main(["--old-raw", str(old["raw"]), "--old-game", str(old["game"]), "--new-game", str(new["game"]),
              "--game-only", "--packs", str(packs), "--out", str(out)])
    assert failure.value.code == 1
    assert "same game tag" in capsys.readouterr().err
    assert not out.exists()
    report = compare_inputs([packs], old, old, game_only=True)
    assert report["counts"]["unchanged"] == report["total"]


def test_day_one_readme_extract_command_uses_verified_tag():
    readme = Path(__file__).with_name("README.md").read_text(encoding="utf-8")
    command, = (line for line in readme.splitlines() if line.strip().startswith("python -I tools/poe2/extract_ggpk.py"))
    assert "--tag $tag10" in command


def test_raw_dat_change_with_identical_json_flags_schema(snapshots):
    old, new, packs = snapshots
    seal_game(old["game"])
    put(new["game"], "dat/data/balance/baseitemtypes.datc64", b"one column changed")
    seal_game(new["game"])
    report = compare_inputs([packs], old, new, game_only=True)
    items = {row["relativePath"]: row for row in report["items"]}
    changed = items[ITEMS_TABLE]
    assert changed["classification"] == "changed"
    assert changed["oldSha256"] == changed["newSha256"]
    assert changed["oldDatSha256"] != changed["newDatSha256"]
    assert changed["comparisonBasis"] == "jsonAndDat"
    assert changed["schemaSuspect"] is True
    assert items[KOREAN_TABLE]["classification"] == "unchanged"
    assert items[KOREAN_TABLE]["oldDatSha256"] == items[KOREAN_TABLE]["newDatSha256"]
    assert "DAT 스키마 갱신 필요" in markdown(report)


def test_legacy_game_snapshot_uses_json_only(snapshots):
    old, new, packs = snapshots
    report = compare_inputs([packs], old, new, game_only=True)
    item = next(row for row in report["items"] if row["relativePath"] == ITEMS_TABLE)
    assert item["classification"] == "unchanged"
    assert item["comparisonBasis"] == "jsonOnly"
    assert item["oldDatSha256"] is None
    assert "JSON만 비교한 게임 표" in markdown(report)


def test_korean_variant_names_are_linked_by_source_id(tmp_path):
    path = PurePosixPath(BALANCE + "korean/passiveskills.datc64.json")
    old_row = {"Id": "druid_class_start22", "Name": "생명력 재생", "PassiveSkillGraphId": 57726}
    new_row = {**old_row, "Name": "새 이름"}
    pack = {"meta": {"sourceSha256": {}}, "nodes": [{"id": 1143, "variants": {
        "druid": {"sourceId": 57726, "nameKo": old_row["Name"]},
    }}]}
    old, new = (json.dumps([row]).encode() for row in (old_row, new_row))
    rows = table_diff(old, new, path, {"tree": pack}, tmp_path)
    assert rows["usedKoreanNameChanges"] == [
        {"key": old_row["Id"], "field": "Name", "old": old_row["Name"], "new": new_row["Name"], "pack": "tree"}
    ]


def test_pob_new_files_include_higher_priority_stat_description(snapshots):
    old, new, packs = snapshots
    priority = "Data/StatDescriptions/Specific_Skill_Stat_Descriptions/example.lua"
    nested = "Data/StatDescriptions/AnotherFolder/new.lua"
    for name in (priority, nested, "Modules/New.lua", "Other/untracked.lua"):
        put(new["pob"], name, b"return {}")
    report = compare_inputs([packs], old, new)
    assert report["newFiles"] == [
        {"path": nested},
        {"path": priority, "shadows": DESCRIPTION},
        {"path": "Modules/New.lua"},
    ]
    assert f"`{DESCRIPTION}`보다 우선" in markdown(report)
    assert compare_inputs([packs], old, new, game_only=True)["newFiles"] == []


def test_pob_shadows_match_paths_without_case(snapshots):
    old, new, packs = snapshots
    priority = "Data/StatDescriptions/Specific_Skill_Stat_Descriptions/EXAMPLE.LUA"
    put(new["pob"], priority, b"return {}")
    assert compare_inputs([packs], old, new)["newFiles"] == [{"path": priority, "shadows": DESCRIPTION}]


def test_selected_affixes_compare_all_slots_by_id_and_ignore_new_unrelated_columns(tmp_path):
    old = [{"Id": "A", "Stat8": {"Id": "old"}, "Stat8Value": [1, 3]},
           {"Id": "B"}, {"Id": "C", "Level": 5}, {"Id": "Spare"}]
    new = [{"Id": "Spare", "Level": 9}, {"Id": "C", "Level": 5, "IsUnscalable": False},
           {"Id": "A", "Stat8": {"Id": "new"}, "Stat8Value": [1, 4], "SpawnWeight_Values": [2]}]
    packs = {"items": {"affixes": [{"id": "affix." + key} for key in ("C", "B", "A")]}}
    path = PurePosixPath(BALANCE + "mods.datc64.json")
    diff = table_diff(json.dumps(old).encode(), json.dumps(new).encode(), path, packs, tmp_path)
    assert diff["usedAffixChanges"] == [
        {"id": "affix.A", "fields": ["SpawnWeight_Values", "Stat8", "Stat8Value"]},
        {"id": "affix.B", "absent": ["new"]},
    ]
    # Invalid row keys should not decide which duplicate is the real affix.
    new.append({"Id": "A"})
    diff = table_diff(json.dumps(old).encode(), json.dumps(new).encode(), path, packs, tmp_path)
    assert "usedAffixChanges" not in diff and diff["key"] == "ordinal"


def test_words_use_wordlist_and_hash_as_key(tmp_path):
    words = [{"Wordlist": {"Id": group}, "HASH32": code, "Text": text}
             for group, code, text in (("ITEM_PREFIX", 12, "Old"), ("ITEM_SUFFIX", 34, "End"))]
    added = {**words[0], "Wordlist": {"Id": "ITEM_SUFFIX"}}
    old, new = (json.dumps(rows).encode() for rows in (words, [added, *words]))
    diff = table_diff(old, new, PurePosixPath(BALANCE + "words.datc64.json"), {}, tmp_path)
    assert (diff["key"], diff["added"], diff["removed"], diff["changed"]) == ("Wordlist.Id, HASH32", 1, 0, 0)
    assert diff["exampleKeys"]["added"] == [("ITEM_SUFFIX", 12)]


@pytest.mark.parametrize("change_last", [False, True])
def test_duplicate_korean_words_use_last_translation(tmp_path, change_last):
    words = [{"Wordlist": {"Id": "ITEM_PREFIX"}, "HASH32": code, "Text": en, "Text2": ko}
             for code, en, ko in ((12, "Dire", "지독한"), (34, "Cinder", "재투성이"))]
    pack = {"names": {"rarePrefixes": [{"textEn": row["Text"], "textKo": row["Text2"]} for row in words]}}
    new_words = [words[1], *words]
    if change_last:
        new_words[-1] = {**words[1], "Text2": "새 번역"}
    old, new = (json.dumps(rows).encode() for rows in (words, new_words))
    path = PurePosixPath(BALANCE + "korean/words.datc64.json")

    diff = table_diff(old, new, path, {"items": pack}, tmp_path)

    assert diff["key"] == "ordinal"
    expected = [{"key": ("ITEM_PREFIX", 34), "field": "Text2", "old": "재투성이", "new": "새 번역", "pack": "items"}]
    assert diff["usedKoreanNameChanges"] == (expected if change_last else [])


def test_invalid_consumer_keys_fall_back_for_the_whole_table(tmp_path):
    old = b'[{"Id":"first","Number":1},{"Id":"first","Number":2},{"Number":3}]'
    new = b'[{"Id":"first","Number":2},{"Id":"first","Number":1},{"Number":3}]'
    diff = table_diff(old, new, PurePosixPath(ITEMS_TABLE), {}, tmp_path)
    assert (diff["key"], diff["changed"]) == ("ordinal", 2)
    assert diff["keyReason"] == "Id (old: 1 missing, 1 duplicate; new: 1 missing, 1 duplicate)"


def test_row_value_comparison_distinguishes_json_boolean_number(tmp_path):
    old = b'[{"Id":"first","Flags":[{"IsCorrupted":false}]}]'
    new = b'[{"Flags":[{"IsCorrupted":0}],"Id":"first"}]'
    diff = table_diff(old, new, PurePosixPath(ITEMS_TABLE), {}, tmp_path)
    assert diff["changed"] == 1


def test_rebuild_commands_match_builder_input_layouts(monkeypatch):
    import assemble_core
    import build_rules

    repo = Path(__file__).resolve().parents[2]
    monkeypatch.syspath_prepend(str(repo / "tools/compiler"))
    import compile_gems_poe2 as gems
    import compile_items_poe2 as items
    import compile_tree_poe2 as tree

    game = Path(PureWindowsPath(tree.DEFAULT_GAME).as_posix())
    pob = Path(PureWindowsPath(tree.DEFAULT_POB).as_posix())
    raw = items.DEFAULT_RAW
    tests = Path("G:/skyrim-build/SkyrimPoE/build/release-msvc-14.44.35207/skyrimpoe_tests.exe")
    substitutions = {"<new game>": game, "<new PoB>": pob, "<new raw>": raw, "<skyrimpoe_tests.exe>": tests}
    layouts = {
        "tools/compiler/compile_gems_poe2.py": {
            "--raw": (raw, ("meta.json", "gems.json", "skills.json")),
            "--pob": (gems.DEFAULT_POB, ("manifest.xml", gems.GEMS_FILE, "Modules/CalcTools.lua", "Modules/Common.lua")),
        },
        "tools/poe2/assemble_core.py": {},
        "tools/compiler/compile_items_poe2.py": {
            "--raw": (raw, ("meta.json", "bases.json", "mods.json")),
            "--pob": (items.DEFAULT_POB, ("manifest.xml",)),
            "--game-tables": (items.DEFAULT_GAME_TABLES, (items.game_path("baseitemtypes"), items.game_path("mods"))),
            "--stat-descriptions": (items.DEFAULT_STAT_DESCRIPTIONS, ("",)),
        },
        "tools/compiler/rebuild_tree_poe2.py": {
            "--pob": (pob, ("manifest.xml", tree.TREE_FILE)),
            "--game": (game, ("stat_descriptions.csd", RULES_TABLE, BALANCE + "korean/passiveskills.datc64.json")),
            "--tests": (tests, ("",)),
        },
        "tools/poe2/build_rules.py": {
            "--pob": (pob, ("manifest.xml", build_rules.PERFORM, build_rules.BUILD)),
            "--game-tables": (game / "tables", (build_rules.KEYWORDS, build_rules.MODS)),
        },
    }
    seen = set()
    for template in (cmd for commands in REBUILD.values() for cmd in commands):
        for placeholder, path in substitutions.items():
            template = template.replace(placeholder, path.as_posix())
        python, *argv = shlex.split(template)
        assert python == "python"
        if argv[0] == "-I":
            argv.pop(0)
        script, *argv = argv
        assert (repo / script).is_file()
        seen.add(script)
        arguments = dict(zip(argv[::2], argv[1::2], strict=True))
        assert arguments.keys() == layouts[script].keys()
        for option, (root, files) in layouts[script].items():
            actual = Path(arguments[option])
            assert actual == root
            for file in files:
                expected = root / file
                # The local 0.5 installation is optional on CI and other machines.
                if root.exists():
                    assert (actual / file).is_file(), expected
    assert seen == layouts.keys()
    for file in (assemble_core.GEMS, assemble_core.DEFENSE, assemble_core.CONSTANTS):
        assert (repo / file).is_file()


@pytest.mark.parametrize("command", [cmd for commands in REBUILD.values() for cmd in commands],
                         ids=lambda command: next(arg for arg in shlex.split(command) if arg.endswith(".py")))
def test_rebuild_command_help_runs_from_repo_root(command):
    repo = Path(__file__).resolve().parents[2]
    run = subprocess.run([*shlex.split(command), "--help"], cwd=repo, capture_output=True,
                         encoding="utf-8", errors="replace")
    assert run.returncode == 0, run.stderr
    assert "usage:" in run.stdout


@pytest.mark.parametrize("logical", ["raw/../outside.json", "raw/.. /outside.json", "/root.json",
                                     "C:/root.json", r"\\server\share\root.json", r"raw\..\outside.json"])
def test_rejects_unsafe_logical_paths(snapshots, logical):
    old, new, packs = snapshots
    put(packs, "unsafe.json", {"meta": {"sourceSha256": {logical: "a" * 64}}})
    with pytest.raises(ValueError, match="unsafe logical input path"):
        compare_inputs([packs], old, new, game_only=True)
