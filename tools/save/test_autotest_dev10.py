"""Exercise the AutoTest marker using WhatIf or a private test directory."""

from pathlib import Path
import re
import shutil
import subprocess

import pytest


AUTOTEST = Path(__file__).resolve().parents[1] / "autotest.ps1"


@pytest.fixture(scope="module")
def dry_run():
    pwsh = shutil.which("pwsh")
    if pwsh is None:
        pytest.skip("PowerShell 7 is unavailable")

    def run(*args):
        return subprocess.run(
            [pwsh, "-NoLogo", "-NoProfile", "-NonInteractive", "-File", str(AUTOTEST),
             "-Action", "arm", "-WhatIf", *args],
            capture_output=True, encoding="utf-8", timeout=30,
        )

    return run


@pytest.mark.parametrize(("out", "timeout_args", "expected_seconds"), [
    ("dev10_7", (), 1800),
    ("dev10_123456789012.ESS", ("-TimeoutSec", "7200"), 7200),
])
def test_dev10_emits_single_use_marker_without_input(dry_run, out, timeout_args, expected_seconds):
    result = dry_run("-Only", "dev10", "-OutSave", out, *timeout_args)
    assert result.returncode == 0, result.stderr
    marker = dict(line.split("=", 1) for line in result.stdout.splitlines()
                  if re.fullmatch(r"[a-z_]+=.*", line))
    assert marker == {
        "temp_save": "SkyrimPoE_autotest",
        "out_save": Path(out).stem,
        "only": "dev10",
        "quit": "true",
        "consume_marker": "true",
        "timeout_sec": str(expected_seconds),
    }


@pytest.mark.parametrize(("arguments", "diagnostic"), [
    ((), "-OutSave"),
    (("-OutSave", "dev10_"), "-OutSave"),
    (("-OutSave", "dev10_1234567890123"), "-OutSave"),
    (("-OutSave", "DEV10_1"), "-OutSave"),
    (("-OutSave", "dev10_١"), "-OutSave"),
    (("-OutSave", r"sub\dev10_1.ess"), "-OutSave"),
    (("-OutSave", "dev10_1", "-Save", "Baseline"), "-Save"),
    (("-OutSave", "dev10_1", "-Save", ""), "-Save"),
    (("-OutSave", "dev10_1", "-PreserveSaves", "Baseline"), "-PreserveSaves"),
    (("-OutSave", "dev10_1", "-Quit:$false"), "-Quit"),
    (("-OutSave", "dev10_1", "-Only", "newgame"), "Only"),
    (("-OutSave", "dev10_1", "-TimeoutSec", "29"), "TimeoutSec"),
])
def test_dev10_rejects_invalid_arguments(dry_run, arguments, diagnostic):
    result = dry_run("-Only", "dev10", *arguments)
    assert result.returncode != 0, result.stdout
    assert diagnostic in result.stderr
    assert "consume_marker=" not in result.stdout


def test_existing_newgame_keeps_dll_timeout(dry_run):
    result = dry_run("-Only", "newgame", "-OutSave", "ExistingNewGame.ess")
    assert result.returncode == 0, result.stderr
    assert "out_save=ExistingNewGame" in result.stdout.splitlines()
    assert "timeout_sec=" not in result.stdout


def test_combined_modes_are_rejected(dry_run):
    result = dry_run("-Only", "dev10,newgame", "-OutSave", "dev10_1")
    assert result.returncode != 0, result.stdout
    assert "Only" in result.stderr
    assert "consume_marker=" not in result.stdout


def test_dev10_never_overwrites_an_armed_marker(tmp_path):
    pwsh = shutil.which("pwsh")
    if pwsh is None:
        pytest.skip("PowerShell 7 is unavailable")
    # Redirect only the documents folder in a throwaway copy. Never arm the user's SKSE.
    source = AUTOTEST.read_text(encoding="utf-8-sig")
    documents = '[Environment]::GetFolderPath("MyDocuments")'
    assert source.count(documents) == 1
    script = tmp_path / "autotest.ps1"
    script.write_text(source.replace(documents, "$PSScriptRoot"), encoding="utf-8")
    cmd = [pwsh, "-NoLogo", "-NoProfile", "-NonInteractive", "-File", str(script),
           "-Action", "arm", "-Only", "dev10", "-OutSave"]
    subprocess.run([*cmd, "dev10_7"], capture_output=True, check=True, timeout=30)
    marker, = tmp_path.rglob("SkyrimPoE.autotest")
    before = marker.read_bytes()
    assert b"out_save=dev10_7" in before.splitlines()
    assert not any(line.startswith(b"save=") for line in before.splitlines())
    assert subprocess.run([*cmd, "dev10_8"], capture_output=True, timeout=30).returncode != 0
    assert marker.read_bytes() == before
