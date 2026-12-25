import hashlib
import json

import pytest

import prepare_choice_trial as trial
from client_version import CLIENT_VERSION


PAGE = b'<body><script src="tree-data.js"></script></body>'
RUNNER = b"window.poeTestChoices = stage => {};"
BASE = "a" * 16


def sample():
    return {"tree": {"meta": {
        "schema": "skyrimpoe.treePreview", "schemaVersion": 2, "game": "poe2",
        "contentGeneration": 1, "gameVersion": "1.0-preview", "gameDataVersion": CLIENT_VERSION,
        "pobVersion": "0.25.0", "nodeCount": 5002,
    }, "nodes": [{"id": i, "nameKo": "지맥"} for i in range(1, 5003)]}}


def test_panel_and_cpp_consume_the_same_utf8_bytes_and_digest():
    source = sample()
    key, files = trial.make_files(source, PAGE, RUNNER, BASE)
    assert set(files) == {"index-choices.html", "tree-choices.js", "test-choice-ingame.js"}
    script = files["tree-choices.js"]
    assert script.startswith(b"window.POE_TREE = ")
    raw, marker = script[len(b"window.POE_TREE = "):].rsplit(b';\nwindow.POE_TREE.meta.buildId = "', 1)
    assert marker == key.encode() + b'";\n'
    assert json.loads(raw) == source["tree"]
    assert "지맥".encode() in raw and b'"buildId"' not in raw
    page = files["index-choices.html"]
    assert page.count(b'tree-choices.js') == page.count(b'test-choice-ingame.js') == 1
    assert b'tree-data.js' not in page
    assert files["test-choice-ingame.js"] == RUNNER
    assert key == hashlib.sha256(BASE.encode() + b"\n" + raw + b"\n" + page + b"\n" + RUNNER).hexdigest()[:16]
    for args in [(source, PAGE, RUNNER, "b" * 16), (source, PAGE, RUNNER + b" ", BASE),
                 (source, b"\n" + PAGE, RUNNER, BASE)]:
        assert trial.make_files(*args)[0] != key
    source["tree"]["nodes"][0]["id"] = 91000
    assert trial.make_files(source, PAGE, RUNNER, BASE)[0] != key


def test_rejects_stamped_invalid_or_reused_inputs():
    source = sample()
    for args in [(source, PAGE, RUNNER, "A" * 16), (source, PAGE, b"\n", BASE),
                 (source, PAGE * 2, RUNNER, BASE), (source, PAGE + b"tree-choices.js", RUNNER, BASE),
                 (source, PAGE + b"test-choice-ingame.js", RUNNER, BASE), (source, b"", RUNNER, BASE)]:
        with pytest.raises(ValueError):
            trial.make_files(*args)
    for field, value in (("buildId", BASE), ("gameVersion", "0.5"), ("schemaVersion", 1), ("nodeCount", 4986)):
        data = sample()
        data["tree"]["meta"][field] = value
        with pytest.raises(ValueError, match="tree"):
            trial.make_files(data, PAGE, RUNNER, BASE)


@pytest.mark.parametrize("change", ["source", "runner", "manifest", "package", "none"])
def test_prepare_checks_snapshot_before_creating_any_files(tmp_path, monkeypatch, change):
    package = tmp_path / "package"
    panel = package / trial.stamp.UI_DIR / "index.html"
    panel.parent.mkdir(parents=True)
    panel.write_bytes(PAGE)
    src, runner, manifest = tmp_path / "input.json", tmp_path / "runner.js", package / trial.stamp.MANIFEST
    manifest.parent.mkdir(parents=True, exist_ok=True)
    manifest.write_bytes(b"test")
    src.write_text(json.dumps(sample()), encoding="utf-8")
    runner.write_bytes(RUNNER)
    tests = tmp_path / "tests"
    tests.touch()
    target = tmp_path / "out"
    monkeypatch.setattr(trial, "SOURCE", src)
    monkeypatch.setattr(trial, "RUNNER", runner)
    meta = {"game": "poe2", "contentGeneration": 1, "gameVersion": "0.5", "buildId": BASE}
    index = {f"{trial.stamp.UI_DIR}/index.html": {"sha256": hashlib.sha256(PAGE).hexdigest()}}
    monkeypatch.setattr(trial.stamp, "read_manifest", lambda p: (meta, index, p.read_bytes()))
    monkeypatch.setattr(trial.stamp, "verify", lambda p: [] if panel.read_bytes() == PAGE else ["mismatch"])

    def verify(cmd, check):
        assert cmd == [tests.resolve(), "--check-choice-tree", src.resolve()] and check
        if change != "none":
            {"source": src, "runner": runner, "manifest": manifest, "package": panel}[change].write_bytes(b"changed")

    monkeypatch.setattr(trial.subprocess, "run", verify)
    if change != "none":
        with pytest.raises(ValueError, match="changed"):
            trial.prepare(package, tests, target)
        assert not target.exists()
        return
    expected, files = trial.make_files(sample(), PAGE, RUNNER, BASE)
    assert trial.prepare(package, tests, target) == expected
    assert {p.name: p.read_bytes() for p in (target / trial.stamp.UI_DIR).iterdir()} == files
    for invalid in (target, package / "new", trial.ROOT / "temp-test"):
        with pytest.raises(ValueError, match="new staging"):
            trial.prepare(package, tests, invalid)
