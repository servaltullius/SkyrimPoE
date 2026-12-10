"""Exercise extract output safety and manifest handling without a GGPK."""

import hashlib
import json
import os
from pathlib import Path
from subprocess import CompletedProcess

import pytest

import extract_ggpk as ggpk


def test_rejects_nonempty_output_before_reading_ggpk(tmp_path):
    out = tmp_path / "existing"
    out.mkdir()
    sentinel = out / "keep"
    sentinel.write_bytes(b"original")
    with pytest.raises(ValueError, match="new or empty directory"):
        ggpk.extract_ggpk(tool=tmp_path / "no-exe", ggpk=tmp_path / "client/Content.ggpk",
                         schema=tmp_path / "no-schema", out=out, pack_paths=[], old_raw=tmp_path)
    assert list(out.iterdir()) == [sentinel]
    assert sentinel.read_bytes() == b"original"


@pytest.mark.parametrize("forbidden", ["baseline", "baseline/new", "default-client/new", "other-client/new"])
def test_rejects_protected_empty_and_absent_paths(tmp_path, monkeypatch, forbidden):
    monkeypatch.setattr(ggpk, "BASELINE_GAME", tmp_path / "baseline")
    monkeypatch.setattr(ggpk, "DEFAULT_CLIENT", tmp_path / "default-client")
    ggpk.BASELINE_GAME.mkdir()
    out = tmp_path / forbidden
    with pytest.raises(ValueError, match="protected output path"):
        ggpk.validate_output(out, tmp_path / "other-client/Content.ggpk")
    assert list(ggpk.BASELINE_GAME.iterdir()) == []
    assert not (tmp_path / "default-client").exists()
    assert not (tmp_path / "other-client").exists()


@pytest.mark.parametrize("marker", ["extract-manifest.json", "dat-manifest.json"])
def test_rejects_output_inside_existing_snapshot(tmp_path, marker):
    snapshot = tmp_path / "snapshot"
    snapshot.mkdir()
    (snapshot / marker).write_text("{}", encoding="utf-8")
    out = snapshot / "new" / "deeper"
    with pytest.raises(ValueError, match="protected output path"):
        ggpk.validate_output(out, tmp_path / "client/Content.ggpk")
    assert not out.parent.exists()


@pytest.mark.skipif(os.name != "nt", reason="Windows path syntax")
@pytest.mark.parametrize("protected", ["baseline", "default-client", "archive-dir"])
def test_rejects_extended_protected_paths(tmp_path, monkeypatch, protected):
    baseline, client, archive_dir = (tmp_path / name for name in ("baseline", "default-client", "archive-dir"))
    for directory in (baseline, client, archive_dir):
        directory.mkdir()
    monkeypatch.setattr(ggpk, "BASELINE_GAME", baseline)
    monkeypatch.setattr(ggpk, "DEFAULT_CLIENT", client)
    out = Path("\\\\?\\" + str(tmp_path / protected.upper() / "new/deeper"))
    with pytest.raises(ValueError, match="protected output path"):
        ggpk.validate_output(out, archive_dir / "Content.ggpk")


def test_normalizes_extended_unc_prefix():
    assert ggpk.without_extended_prefix(r"\\?\UNC\server\share\new") == r"\\server\share\new"


@pytest.mark.skipif(os.name != "nt", reason="Windows junctions")
def test_rejects_extended_junction_with_missing_descendants(tmp_path, monkeypatch):
    from _winapi import CreateJunction

    protected, alias = tmp_path / "protected", tmp_path / "alias"
    protected.mkdir()
    monkeypatch.setattr(ggpk, "BASELINE_GAME", protected)
    CreateJunction(str(protected), str(alias))
    try:
        out = Path("\\\\?\\" + str(alias / "new/deeper"))
        with pytest.raises(ValueError, match="protected output path"):
            ggpk.validate_output(out, tmp_path / "client/Content.ggpk")
    finally:
        alias.rmdir()


@pytest.fixture
def extraction(tmp_path):
    raw, out, client = (tmp_path / name for name in ("raw", "out", "client"))
    for directory in (raw, out, client):
        directory.mkdir()
    (raw / "meta.json").write_text('{"sourceSha256":{}}', encoding="utf-8")
    tool, schema, archive, pack = (tmp_path / "tool.exe", tmp_path / "schema.json",
                                   client / "Content.ggpk", tmp_path / "pack.json")
    for file in (tool, schema, archive):
        file.write_bytes(b"fixture")
    pack.write_text(json.dumps({"meta": {"sourceSha256": {
        path: "a" * 64 for path in ("game/example.datc64.json", "ggpk/en/example.datc64.json",
                                   "ggpk/ko/example.datc64.json", "ggpk/stat_descriptions.csd")
    }}}), encoding="utf-8")
    (client / "logs").mkdir()
    (client / "logs/LatestClient.txt").write_bytes(
        b"unrelated line\npoe2_production/tags/0.5.5g\npoe2_production/tags/0.5.5h extra text\n")
    return dict(tool=tool, ggpk=archive, schema=schema, out=out, pack_paths=[pack], old_raw=raw)


def mock_tool(monkeypatch, out, *, virtual_table="data/balance/example.datc64",
              csd=ggpk.CSD_VIRTUAL_PATH, dump_output=""):
    def run(args, **kwargs):
        assert kwargs["cwd"] == out
        assert kwargs["check"]
        command = args[5]
        if command == "list":
            return CompletedProcess(args, 0, stdout=f"{virtual_table}\n{csd}\n")
        if command == "dump-tables":
            assert args[6:10] == ["--mode", "json", "--schema", str(out.parent / "schema.json")]
            assert args[11:] == [virtual_table.lower()]
            table = Path(args[10]) / f"{virtual_table.lower()}.json"
            table.parent.mkdir(parents=True)
            table.write_bytes(b"[]")
            return CompletedProcess(args, 0, stdout=dump_output)
        assert args[5] == "cat"
        assert args[6] in (virtual_table.lower(), csd.lower())
        kwargs["stdout"].write(b"description" if args[6] == csd.lower() else b"\x01\x00\xff")
        return CompletedProcess(args, 0)

    monkeypatch.setattr(ggpk.subprocess, "run", run)


def test_records_missing_game_files_and_deduplicates_aliases(extraction, monkeypatch):
    out = extraction["out"]
    virtual_table = "data/balance/example.datc64"
    mock_tool(monkeypatch, out)
    manifest = ggpk.extract_ggpk(**extraction)
    assert json.loads((out / "extract-manifest.json").read_bytes()) == manifest
    assert manifest["format"] == 2
    assert manifest["schemaErrors"] == {}
    assert manifest["tag"] == "poe2_production/tags/0.5.5h"
    assert manifest["ggpk"]["sizeBytes"] == extraction["ggpk"].stat().st_size
    assert manifest["schema"]["sha256"] == manifest["tool"]["sha256"] == hashlib.sha256(b"fixture").hexdigest()
    assert manifest["files"] == {
        f"tables/{virtual_table}.json": hashlib.sha256(b"[]").hexdigest(),
        "stat_descriptions.csd": hashlib.sha256(b"description").hexdigest(),
    }
    assert manifest["missingFiles"] == ["tables/data/balance/korean/example.datc64.json"]
    assert (out / "dat" / virtual_table).read_bytes() == b"\x01\x00\xff"
    assert manifest["datFiles"] == {virtual_table: hashlib.sha256(b"\x01\x00\xff").hexdigest()}


def test_zero_exit_with_table_error_leaves_no_manifest(extraction, monkeypatch):
    out = extraction["out"]
    mock_tool(monkeypatch, out, dump_output='[ERROR poe_data_tools] Failed to extract file '
                                           '"data/balance/example.datc64": Failed to serialize json')
    with pytest.raises(ValueError, match="Failed to extract file"):
        ggpk.extract_ggpk(**extraction)
    assert (out / "tables/data/balance/example.datc64.json").is_file()
    assert not (out / "extract-manifest.json").exists()


def test_records_schema_errors_by_table_and_keeps_extracting(extraction, monkeypatch):
    out = extraction["out"]
    error = '[ERROR poe_data_tools::dat::parser] Error applying schema for "Example" Column, bytes left: 1'
    other = error.replace('"Example"', '"ReferenceTable"')
    mock_tool(monkeypatch, out, dump_output=f"{error}\n{other}\n{error}\n")

    manifest = ggpk.extract_ggpk(**extraction)

    assert manifest["schemaErrors"] == {"example": [error, error], "referencetable": [other]}
    assert json.loads((out / "extract-manifest.json").read_bytes()) == manifest
    assert (out / "tables/data/balance/example.datc64.json").read_bytes() == b"[]"


def test_uses_lowercase_requests_for_mixed_case_listing(extraction, monkeypatch):
    out = extraction["out"]
    mock_tool(monkeypatch, out, virtual_table="data/Balance/Example.DATC64",
              csd="data/StatDescriptions/Stat_Descriptions.csd")
    manifest = ggpk.extract_ggpk(**extraction)
    assert set(manifest["files"]) == {"tables/data/balance/example.datc64.json", "stat_descriptions.csd"}
    assert set(manifest["datFiles"]) == {"data/balance/example.datc64"}
    assert (out / "tables/data/balance/example.datc64.json").read_bytes() == b"[]"
    assert (out / "stat_descriptions.csd").read_bytes() == b"description"
