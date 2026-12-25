"""새 회차용 프로필 복사: 원본을 건드리지 않고, 설치 조건이 어긋나면 만들지 않는다."""
import json
from pathlib import Path
import struct
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import play_profile

BUILD = "0123456789abcdef"
SOURCE = "Test"


def plugin(path, masters=(), light=False):
    body = b"HEDR" + struct.pack("<H", 12) + bytes(12)
    for master in masters:
        name = master.encode() + b"\0"
        body += b"MAST" + struct.pack("<H", len(name)) + name + b"DATA" + struct.pack("<H", 8) + bytes(8)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(struct.pack("<4sII", b"TES4", len(body), 0x200 if light else 0) + bytes(12) + body)


@pytest.fixture
def mo2(tmp_path):
    root = tmp_path / "MO2"
    game = tmp_path / "Game"
    plugin(game / "Data/Skyrim.esm")
    (game / "Skyrim.ccc").write_bytes(b"ccOne.esm\r\nccAbsent.esl\r\n")
    mods = root / "mods"
    plugin(mods / "PoE/SkyrimPoE.esp", ["Skyrim.esm"], light=True)
    plugin(mods / "PoE/SkyrimPoE_Maps.esp", ["Skyrim.esm"])
    manifest = mods / "PoE" / play_profile.MANIFEST
    manifest.parent.mkdir(parents=True)
    manifest.write_text(json.dumps({"buildId": BUILD}), encoding="utf-8")
    for name, dll in (("PoE", "SkyrimPoE.dll"), ("Magelight", "Magelight.dll"), ("OAR", "OpenAnimationReplacer.dll")):
        (mods / name / "SKSE/Plugins").mkdir(parents=True, exist_ok=True)
        (mods / name / "SKSE/Plugins" / dll).write_bytes(b"")
    plugin(mods / "시험 던전/SkyrimPoE_MapProbe.esp", ["Skyrim.esm"])
    (mods / "시험 던전/Probe.bsa").write_bytes(b"")
    plugin(mods / "Other/Other.esp", ["Skyrim.esm"])
    plugin(mods / "Creation Club/ccOne.esm", ["Skyrim.esm"])
    (root / "ModOrganizer.ini").write_text(
        "[General]\ngamePath=@ByteArray(" + str(game).replace("\\", "\\\\") + ")\n", encoding="utf-8")
    profile = root / "profiles" / SOURCE
    (profile / "saves").mkdir(parents=True)
    (profile / "saves/Save1.ess").write_bytes(b"save")
    (profile / "modlist.txt").write_bytes(
        "# MO2\r\n+시험 던전\r\n+PoE\r\n+Magelight\r\n+OAR\r\n+Other\r\n+Creation Club\r\n-Old\r\n-Group_separator\r\n".encode())
    (profile / "plugins.txt").write_bytes(
        b"# MO2\r\n*Other.esp\r\n*SkyrimPoE.esp\r\n*SkyrimPoE_MapProbe.esp\r\n*SkyrimPoE_Maps.esp\r\n")
    (profile / "loadorder.txt").write_bytes(
        b"Skyrim.esm\r\nOther.esp\r\nSkyrimPoE.esp\r\nSkyrimPoE_MapProbe.esp\r\nSkyrimPoE_Maps.esp\r\n")
    (profile / "archives.txt").write_bytes(b"Skyrim - Misc.bsa\r\nProbe.bsa\r\n")
    (profile / "settings.ini").write_bytes(b"[General]\r\nLocalSaves=true\r\n")
    (profile / "modlist.txt.bak").write_bytes(b"old")
    return root


def snapshot(root):
    return {str(p.relative_to(root)): p.read_bytes() if p.is_file() else None for p in root.rglob("*")}


def run(root, *extra, off=("시험 던전",), name="Play", build=BUILD):
    return play_profile.main(["--mo2-root", str(root), "--source", SOURCE, "--name", name, "--build-id", build,
                              *(arg for mod in off for arg in ("--off", mod)), *extra])


def edit(root, name, old, new):
    path = root / "profiles" / SOURCE / name
    data = path.read_bytes()
    assert old in data
    path.write_bytes(data.replace(old, new))


def add_dll(folder):
    path = folder / "SKSE/Plugins/SkyrimPoE.dll"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"")


def test_preview_writes_nothing(mo2, capsys):
    before = snapshot(mo2)
    assert run(mo2) == 0
    assert snapshot(mo2) == before
    output = capsys.readouterr().out
    assert "끄는 모드: 시험 던전" in output and "빠지는 플러그인: skyrimpoe_mapprobe.esp" in output
    # Skyrim.esm, Other, Maps와 모드 폴더에 있는 CC 하나. plugins.txt에 없는 CC도 자리를 쓴다.
    assert "활성 플러그인 5개, 일반 플러그인 4/254개" in output


def test_apply_copies_only_the_profile_without_saves_and_test_mods(mo2, monkeypatch):
    monkeypatch.setattr(play_profile, "running_programs", lambda: [])
    before = snapshot(mo2)
    assert run(mo2, "--apply") == 0
    after = snapshot(mo2)
    assert {key: after[key] for key in before} == before
    target = mo2 / "profiles/Play"
    assert sorted(p.name for p in target.iterdir()) == [
        "archives.txt", "loadorder.txt", "modlist.txt", "plugins.txt", "saves", "settings.ini"]
    assert not list((target / "saves").iterdir())
    source = mo2 / "profiles" / SOURCE
    assert (target / "modlist.txt").read_bytes() == (source / "modlist.txt").read_bytes().replace(
        "+시험 던전".encode(), "-시험 던전".encode())
    for name, line in (("plugins.txt", b"*SkyrimPoE_MapProbe.esp\r\n"), ("loadorder.txt", b"SkyrimPoE_MapProbe.esp\r\n"),
                       ("archives.txt", b"Probe.bsa\r\n")):
        assert (target / name).read_bytes() == (source / name).read_bytes().replace(line, b"")


def test_apply_never_overwrites_a_profile(mo2, monkeypatch, capsys):
    monkeypatch.setattr(play_profile, "running_programs", lambda: [])
    assert run(mo2, "--apply") == 0
    before = snapshot(mo2)
    assert run(mo2, "--apply") == 1
    assert snapshot(mo2) == before and "이미 있습니다" in capsys.readouterr().out


def test_apply_waits_for_mo2_and_the_game_to_close(mo2, monkeypatch, capsys):
    monkeypatch.setattr(play_profile, "running_programs", lambda: ["ModOrganizer.exe"])
    before = snapshot(mo2)
    assert run(mo2, "--apply") == 1
    assert snapshot(mo2) == before and "ModOrganizer.exe" in capsys.readouterr().err


def test_a_failed_write_leaves_no_partial_profile(mo2, monkeypatch, capsys):
    monkeypatch.setattr(play_profile, "running_programs", lambda: [])
    before = snapshot(mo2)

    def fail(self, target):
        raise OSError("disk")
    monkeypatch.setattr(Path, "rename", fail)
    assert run(mo2, "--apply") == 1
    assert snapshot(mo2) == before and "만들지 못했습니다" in capsys.readouterr().err


@pytest.mark.parametrize("change, message", [
    (lambda root: edit(root, "modlist.txt", b"+Magelight\r\n", b"-Magelight\r\n"), "Magelight UI가 켜져 있지 않습니다"),
    (lambda root: edit(root, "modlist.txt", b"+Other\r\n", b"+Other\r\n+Gone\r\n"), "폴더가 없습니다: Gone"),
    (lambda root: edit(root, "plugins.txt", b"*Other.esp", b"*Lost.esp"), "파일이 없습니다: lost.esp"),
    (lambda root: edit(root, "plugins.txt", b"*SkyrimPoE.esp", b"SkyrimPoE.esp"), "SkyrimPoE.esp가 꺼져 있습니다"),
    (lambda root: edit(root, "settings.ini", b"true", b"false"), "LocalSaves"),
    (lambda root: plugin(root / "mods/Other/Other.esp", ["SkyrimPoE_MapProbe.esp"]),
     "other.esp의 마스터 skyrimpoe_mapprobe.esp가 없거나 꺼져 있습니다"),
    (lambda root: plugin(root / "mods/Other/Other.esp", ["Never Installed.esm"]),
     "other.esp의 마스터 never installed.esm가 없거나 꺼져 있습니다"),
    (lambda root: (plugin(root / "mods/Other/Base.esp", ["Skyrim.esm"]), plugin(root / "mods/Other/Other.esp", ["Base.esp"])),
     "other.esp의 마스터 base.esp가 없거나 꺼져 있습니다"),
    (lambda root: (root / "mods/PoE/SKSE/Plugins/SkyrimPoE.dll").unlink(), "실제로 쓰이는 곳: 없음"),
    (lambda root: add_dll(root / "mods/시험 던전") or edit(root, "modlist.txt", b"+PoE\r\n", b"+Old\r\n+PoE\r\n") or
     add_dll(root / "mods/Old"), "실제로 쓰이는 곳: Old"),
    (lambda root: add_dll(root / "overwrite"), "실제로 쓰이는 곳: overwrite"),
    (lambda root: plugin(root / "mods/Other/SkyrimPoE.esp", light=True), "한 벌이어야 합니다"),
])
def test_unsafe_sources_are_refused(mo2, capsys, change, message):
    change(mo2)
    before = snapshot(mo2)
    assert run(mo2, "--apply") == 1
    assert snapshot(mo2) == before and message in capsys.readouterr().out


def test_wrong_build_unknown_mod_and_left_on_test_plugin_are_refused(mo2, capsys):
    assert run(mo2, build="fedcba9876543210") == 1
    assert f"빌드 ID가 {BUILD}입니다" in capsys.readouterr().out
    assert run(mo2, off=("시험 던전", "없는 모드")) == 1
    assert "끌 모드가 목록에 없습니다: 없는 모드" in capsys.readouterr().out
    assert run(mo2, off=()) == 1
    assert "함께 쓰지 않는 플러그인이 켜져 있습니다: skyrimpoe_mapprobe.esp" in capsys.readouterr().out


def test_full_plugin_limit(mo2, monkeypatch, capsys):
    monkeypatch.setattr(play_profile, "MAX_FULL_PLUGINS", 3)
    assert run(mo2) == 1
    assert "한도 3개를 넘습니다" in capsys.readouterr().out
