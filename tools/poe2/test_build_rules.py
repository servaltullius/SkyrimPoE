"""Test numeric extraction, provenance, and failure on source wording changes."""
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_rules import CONFIG, DATA, KEYWORDS, MISC, MODS, ROOT, SETUP, RulesSource, keyword_sentences


PROVENANCE_PATH = ROOT / "data/poe2/rules-provenance.json"
GAME_TABLES = Path("G:/poe/ggpk/out-0.5.5h/tables")
KEYWORD_TABLE = GAME_TABLES / KEYWORDS
POB = Path("G:/poe/PathOfBuilding-PoE2-0.23.1")


@pytest.fixture
def fixture_source(tmp_path):
    (tmp_path / "manifest.xml").write_text(
        '<Manifest><Version number="0.23.1"/><File name="Data/Misc.lua" sha1="abcd"/></Manifest>',
        encoding="utf-8",
    )
    data = tmp_path / MISC
    data.parent.mkdir()
    data.write_text('data.constants = {\n\t["Test"] = 750.5,\n}\n', encoding="utf-8")
    formula = tmp_path / DATA
    formula.parent.mkdir()
    formula.write_text("other_expression = 0\nlocal chance = value * 0.12 + 50\n", encoding="utf-8")
    keywords = tmp_path / KEYWORDS
    keywords.parent.mkdir(parents=True)
    keywords.write_text(
        json.dumps([{"Id": "Test", "Definition": "Before.\r\n  Exact café [Tag|text].   After."}], indent=2),
        encoding="utf-8",
    )
    return RulesSource(tmp_path, tmp_path)


def test_lua_values_and_formula_coefficients_are_parsed(fixture_source):
    source = fixture_source
    assert source.assignments(MISC, "section", {"rate": "Test"}) == {"rate": 750.5}
    assert source.formula("section", DATA, "local chance = value * {} + {}", ("scale", "offset")) == {
        "scale": 0.12, "offset": 50
    }
    assert source.provenance["section.scale"] == {
        "grade": "pob", "references": [{"file": DATA, "line": 2}]
    }
    assert list(source.meta()["pobManifestSha1"]) == [MISC]
    assert set(source.meta()["sourceSha256"]) == {"manifest.xml", MISC, DATA, KEYWORDS}


def test_source_formula_and_exact_sentence_fail_on_drift(fixture_source):
    source = fixture_source
    sentence = "Exact café [Tag|text]."
    digest = hashlib.sha256(b"Exact caf\xc3\xa9 [Tag|text].").hexdigest()
    ref = {"file": KEYWORDS, "line": 4, "id": "Test"}
    assert source.keyword_sentence("Test", digest) == (sentence, ref)
    assert source.excerpts["Test", sentence] == {**ref, "sentenceSha256": digest}
    with pytest.raises(ValueError, match=r":4: Test: source wording changed"):
        source.keyword_sentence("Test", hashlib.sha256(b"Different wording.").hexdigest())
    source.keywords["Test"] = f"Before. A prefix before {sentence} After."
    with pytest.raises(ValueError, match="source wording changed"):
        source.keyword_sentence("Test", digest)
    source.keywords["Test"] = "Before. Exact café [Tag|text], unless something changes. After."
    with pytest.raises(ValueError, match="source wording changed"):
        source.keyword_sentence("Test", digest)
    source.keywords["Test"] = f"{sentence}\r\n{sentence}"
    with pytest.raises(ValueError, match="source wording changed: .*found 2"):
        source.keyword_sentence("Test", digest)
    with pytest.raises(ValueError, match="Missing: missing keyword row"):
        source.keyword_sentence("Missing", digest)
    with pytest.raises(ValueError, match="expected one row matching"):
        source.formula("section", DATA, "local chance = value / {} + {}", ("scale", "offset"))


def test_committed_rules_cite_each_value_and_level_table():
    rules = json.loads((ROOT / "data/packs/rules.json").read_bytes())
    evidence = json.loads(PROVENANCE_PATH.read_bytes())
    assert '"excerpt"' not in json.dumps(rules)
    assert evidence["gameDataVersion"] == rules["supplementalGameData"]["version"]
    excerpts = evidence["excerpts"]
    assert len(excerpts) == 18
    for entry in excerpts:
        assert set(entry) == {"file", "line", "id", "sentenceSha256"}
        assert entry["file"] == KEYWORDS
        assert type(entry["line"]) is int and entry["line"] > 0
        assert isinstance(entry["id"], str) and entry["id"]
        assert re.fullmatch(r"[0-9a-f]{64}", entry["sentenceSha256"])
    assert len({(entry["line"], entry["id"], entry["sentenceSha256"]) for entry in excerpts}) == len(excerpts)
    provenance = rules["provenance"]
    for group, keys in rules.items():
        if group in {"meta", "rulesSource", "supplementalGameData", "project", "provenance"}:
            continue
        for name in keys:
            origin = provenance[f"{group}.{name}"]
            assert origin["grade"] in {"pob", "gameData", "official"}
            for ref in origin["references"] + origin.get("pobReferences", []):
                assert ref["file"] in rules["meta"]["sourceSha256"]
            if origin.get("pobDiffers"):
                assert origin["pobReferences"]
    assert all(len(table) == 100 for table in rules["levelTables"].values())
    assert rules["armour"]["physicalReductionCapPercent"] == 90
    assert provenance["armour.physicalReductionCapPercent"]["references"] == [
        {"file": MISC, "line": 149}, {"file": DATA, "line": 240}
    ]
    assert "Data/SkillStatMap.lua" in rules["meta"]["sourceSha256"]
    assert "skillStatMap" not in rules
    assert rules["poison"]["baseMaxStacks"] == 1
    assert provenance["poison.baseMaxStacks"]["references"] == [{"file": SETUP, "line": 55}]
    assert rules["poise"]["uniqueThresholdMorePercent"] == 500
    assert rules["poise"]["mapBossThresholdMorePercent"] == 213
    assert rules["poise"]["fullBuildupPercent"] == 100
    assert provenance["poise.fullBuildupPercent"]["grade"] == "gameData"
    assert provenance["poise.uniqueThresholdMorePercent"]["references"][0] == {"file": CONFIG, "line": 2006}
    assert provenance["poise.mapBossThresholdMorePercent"]["references"][0] == {"file": CONFIG, "line": 2007}
    assert rules["levelTables"]["mapLevelLifeMult"] == [1] * 100


@pytest.fixture(scope="module")
def local_keyword_lines():
    if not KEYWORD_TABLE.is_file():
        pytest.skip("PoE2 0.5.5h keyword table is unavailable")
    return KEYWORD_TABLE.read_text(encoding="utf-8-sig").splitlines()


@pytest.mark.parametrize("entry", json.loads(PROVENANCE_PATH.read_bytes())["excerpts"], ids=lambda entry: entry["id"])
def test_committed_keyword_hash_matches_local_table(entry, local_keyword_lines):
    line_index = entry["line"] - 1
    definition_line = local_keyword_lines[line_index].strip()
    assert definition_line.startswith('"Definition": ')
    id_line = next(line.strip() for line in reversed(local_keyword_lines[:line_index])
                   if line.lstrip().startswith('"Id": '))
    assert id_line == f'"Id": "{entry["id"]}",'
    definition = json.loads(definition_line.removeprefix('"Definition": ').removesuffix(","))
    digests = [hashlib.sha256(sentence.encode("utf-8")).hexdigest() for sentence in keyword_sentences(definition)]
    assert digests.count(entry["sentenceSha256"]) == 1


def test_cli_rejects_changed_slow_sentence(tmp_path, local_keyword_lines):
    if not (POB / "manifest.xml").is_file() or not (GAME_TABLES / MODS).is_file():
        pytest.skip("PoB 0.23.1 or the PoE2 0.5.5h mods table is unavailable")
    excerpts = json.loads(PROVENANCE_PATH.read_bytes())["excerpts"]
    entry = next(item for item in excerpts if item["id"] == "Slow")
    definition_line = local_keyword_lines[entry["line"] - 1].strip()
    definition = json.loads(definition_line.removeprefix('"Definition": ').removesuffix(","))
    sentence, = (sentence for sentence in keyword_sentences(definition)
                 if hashlib.sha256(sentence.encode("utf-8")).hexdigest() == entry["sentenceSha256"])
    original = sentence.encode("utf-8")
    changed = re.sub(rb"^\d+", lambda match: str(int(match[0]) + 1).encode("ascii"), original)
    raw = KEYWORD_TABLE.read_bytes()
    assert changed != original and raw.count(original) == 1
    tables = tmp_path / "tables"
    keywords = tables / KEYWORDS
    keywords.parent.mkdir(parents=True)
    keywords.write_bytes(raw.replace(original, changed, 1))
    shutil.copyfile(GAME_TABLES / MODS, tables / MODS)

    rules = tmp_path / "rules.json"
    provenance = tmp_path / "rules-provenance.json"
    result = subprocess.run(
        [sys.executable, "-I", str(Path(__file__).with_name("build_rules.py")),
         "--pob", str(POB), "--game-tables", str(tables), "--out", str(rules),
         "--provenance-out", str(provenance)],
        capture_output=True, text=True, encoding="utf-8", timeout=30,
    )
    assert result.returncode == 1, result.stderr
    assert f"{KEYWORDS}:{entry['line']}: Slow: source wording changed" in result.stderr
    assert entry["sentenceSha256"] in result.stderr
    assert not rules.exists() and not provenance.exists()
