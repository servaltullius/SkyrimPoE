"""시험 프로필을 복사해 새 회차용 MO2 프로필을 만든다(결정 503).

기본은 미리보기이며 아무것도 쓰지 않는다. --apply를 주면 새 프로필 폴더 하나만 만든다.
원본 프로필, 모드 폴더, ModOrganizer.ini는 바꾸지 않고, 이미 있는 프로필은 덮어쓰지 않는다.
"""
import argparse
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import zlib

MOD_ESP = "skyrimpoe.esp"
MANIFEST = "SKSE/Plugins/SkyrimPoE/manifest.json"
MOD_DLL = "skyrimpoe.dll"
REQUIRED_DLLS = {"magelight.dll": "Magelight UI", "openanimationreplacer.dll": "Open Animation Replacer"}
REJECTED_PLUGINS = {"calamityaffixes.esp": "Calamity(결정 38·444)", "skyrimpoe_mapprobe.esp": "지도 시험 ESP"}
# MO2가 프로필에 두는 파일만 옮긴다. 저장, 백업 사본, 보고서는 옮기지 않는다.
PROFILE_FILES = (
    "modlist.txt", "plugins.txt", "loadorder.txt", "lockedorder.txt", "archives.txt", "settings.ini", "initweaks.ini",
    "plugingroups.txt", "pluginnotes.txt", "pluginignoredrecords.txt",
    "skyrim.ini", "skyrimprefs.ini", "skyrimcustom.ini",
)
REQUIRED_FILES = ("modlist.txt", "plugins.txt", "loadorder.txt", "settings.ini")
OFFICIAL = ("skyrim.esm", "update.esm", "dawnguard.esm", "hearthfires.esm", "dragonborn.esm", "_resourcepack.esl")
PLUGIN_SUFFIXES = (".esp", ".esm", ".esl")
MAX_FULL_PLUGINS = 254
LIGHT_FLAG = 0x200
COMPRESSED_FLAG = 0x40000


def root_files(folder, suffixes):
    """폴더 바로 아래에서 확장자가 맞는 파일. 이름은 소문자로 맞춘다."""
    if not folder.is_dir():
        return {}
    with os.scandir(folder) as entries:
        return {e.name.lower(): Path(e.path) for e in entries if e.name.lower().endswith(suffixes)}


def read_header(path):
    """플러그인 첫 레코드의 (라이트 여부, 마스터 목록)."""
    with open(path, "rb") as handle:
        tag, size, flags = struct.unpack("<4sII", handle.read(12))
        if tag != b"TES4":
            raise ValueError(f"플러그인 머리글이 아닙니다: {path}")
        handle.seek(24)
        body = handle.read(size)
    if flags & COMPRESSED_FLAG:
        body = zlib.decompress(body[4:])
    masters, pos, extended = [], 0, None
    while pos + 6 <= len(body):
        field, length = struct.unpack_from("<4sH", body, pos)
        pos += 6
        if field == b"XXXX":
            extended = struct.unpack_from("<I", body, pos)[0]
            pos += length
            continue
        length, extended = (extended if extended is not None else length), None
        if field == b"MAST":
            masters.append(body[pos:pos + length].rstrip(b"\0").decode("cp1252", "replace").lower())
        pos += length
    return path.name.lower().endswith(".esl") or bool(flags & LIGHT_FLAG), masters


def game_folder(mo2_root):
    text = (mo2_root / "ModOrganizer.ini").read_text(encoding="utf-8-sig")
    match = re.search(r"^gamePath=(?:@ByteArray\((.*)\)|(.*))$", text, re.M)
    if not match:
        raise ValueError("ModOrganizer.ini에 gamePath가 없습니다")
    return Path((match.group(1) or match.group(2)).strip().replace("\\\\", "/"))


def implicit_plugins(game):
    """plugins.txt에 없어도 게임이 읽는 공식·CC 플러그인. 파일은 Data가 아니라 모드 폴더에 있을 수도 있다."""
    ccc = game / "Skyrim.ccc"
    lines = ccc.read_text(encoding="utf-8-sig").splitlines() if ccc.is_file() else []
    return [*OFFICIAL, *(line.strip().lower() for line in lines if line.strip())]


def drop_lines(raw, names, prefix=b""):
    """이름이 names에 든 줄만 뺀다. 다른 줄의 바이트와 줄 끝은 그대로 둔다."""
    keep = []
    for line in raw.splitlines(keepends=True):
        name = line.strip().removeprefix(prefix).decode("utf-8", "replace").lower()
        if name not in names:
            keep.append(line)
    return b"".join(keep)


def build_plan(mo2_root, source, off, build_id):
    """새 프로필에 쓸 파일 내용과 점검 결과. 디스크에는 쓰지 않는다."""
    source_dir = mo2_root / "profiles" / source
    present = {path.name.lower(): path for path in source_dir.iterdir() if path.is_file()} if source_dir.is_dir() else {}
    missing = [name for name in REQUIRED_FILES if name not in present]
    if missing:
        raise ValueError(f"원본 프로필에 필요한 파일이 없습니다: {source} ({', '.join(missing)})")
    files = {present[name].name: present[name].read_bytes() for name in PROFILE_FILES if name in present}
    names = {name.lower(): name for name in files}
    problems, notes = [], []

    off_left = {name.lower(): name for name in off}
    lines, enabled, disabled = [], [], []
    for line in files[names["modlist.txt"]].splitlines(keepends=True):
        name = line[1:].strip().decode("utf-8")
        if name.lower() in off_left and line[:1] in b"+-":
            if line[:1] == b"+":
                disabled.append(name)
                line = b"-" + line[1:]
            else:
                notes.append(f"이미 꺼져 있음: {name}")
            del off_left[name.lower()]
        elif line[:1] == b"+":
            enabled.append(name)
        lines.append(line)
    files[names["modlist.txt"]] = b"".join(lines)
    problems += [f"끌 모드가 목록에 없습니다: {name}" for name in off_left.values()]

    mods = mo2_root / "mods"
    problems += [f"켜 둔 모드의 폴더가 없습니다: {name}" for name in enabled if not (mods / name).is_dir()]
    # modlist.txt는 위가 우선순위가 높다. 낮은 쪽부터 덮어 실제로 쓰이는 파일을 남긴다.
    game = game_folder(mo2_root)
    index, dlls, poe = root_files(game / "Data", PLUGIN_SUFFIXES), {}, []
    for name in reversed(enabled):
        found = root_files(mods / name, PLUGIN_SUFFIXES)
        if MOD_ESP in found:
            poe.append(name)
        index.update(found)
        dlls.update(dict.fromkeys(root_files(mods / name / "SKSE/Plugins", (".dll",)), name))
    index.update(root_files(mo2_root / "overwrite", PLUGIN_SUFFIXES))
    dlls.update(dict.fromkeys(root_files(mo2_root / "overwrite/SKSE/Plugins", (".dll",)), "overwrite"))
    dropped = {plugin for name in disabled for plugin in root_files(mods / name, PLUGIN_SUFFIXES)} - index.keys()
    archives = {bsa for name in disabled for bsa in root_files(mods / name, (".bsa",))}
    archives -= {bsa for name in enabled for bsa in root_files(mods / name, (".bsa",))} if archives else set()
    for name, prefix, gone in (("plugins.txt", b"*", dropped), ("loadorder.txt", b"", dropped),
                               ("archives.txt", b"", archives)):
        if name in names:
            files[names[name]] = drop_lines(files[names[name]], gone, prefix)

    checked = [line[1:].strip().decode("utf-8", "replace").lower()
               for line in files[names["plugins.txt"]].splitlines() if line.startswith(b"*")]
    implicit = [name for name in implicit_plugins(game) if name in index]
    active = list(dict.fromkeys(implicit + checked))
    full = 0
    for name in active:
        if name not in index:
            problems.append(f"켜 둔 플러그인의 파일이 없습니다: {name}")
            continue
        light, masters = read_header(index[name])
        full += not light
        problems += [f"{name}의 마스터 {master}가 없거나 꺼져 있습니다" for master in masters if master not in active]
        if name in REJECTED_PLUGINS:
            problems.append(f"함께 쓰지 않는 플러그인이 켜져 있습니다: {name}, {REJECTED_PLUGINS[name]}")
    if full > MAX_FULL_PLUGINS:
        problems.append(f"일반 플러그인이 {full}개로 한도 {MAX_FULL_PLUGINS}개를 넘습니다")
    problems += [f"{label}가 켜져 있지 않습니다({dll})" for dll, label in REQUIRED_DLLS.items() if dll not in dlls]

    if len(poe) != 1:
        problems.append(f"켜 둔 SkyrimPoE는 한 벌이어야 합니다: {', '.join(poe) or '없음'}")
    else:
        manifest = mods / poe[0] / MANIFEST
        found = json.loads(manifest.read_text(encoding="utf-8")).get("buildId") if manifest.is_file() else None
        if found != build_id:
            problems.append(f"{poe[0]}의 빌드 ID가 {found}입니다. 설치하려는 빌드는 {build_id}입니다")
        if dlls.get(MOD_DLL) != poe[0]:
            problems.append(f"SkyrimPoE.dll을 {poe[0]}에서 읽지 않습니다. 실제로 쓰이는 곳: {dlls.get(MOD_DLL, '없음')}")
        if MOD_ESP not in active:
            problems.append("plugins.txt에서 SkyrimPoE.esp가 꺼져 있습니다")
    if not re.search(rb"^LocalSaves=true\s*$", files[names["settings.ini"]], re.M | re.I):
        problems.append("프로필 전용 저장(LocalSaves)이 꺼져 있어 다른 프로필과 저장이 섞입니다")
    return {"files": files, "disabled": disabled, "dropped": sorted(dropped), "enabled": len(enabled),
            "active": len(active), "full": full, "problems": problems, "notes": notes}


def running_programs():
    output = subprocess.run(["tasklist", "/fo", "csv", "/nh"], capture_output=True, check=True).stdout.lower()
    return [name for name in ("SkyrimSE.exe", "ModOrganizer.exe") if f'"{name.lower()}"'.encode() in output]


def write_profile(target, files):
    """임시 폴더에 모두 쓴 뒤 이름을 바꾼다. 도중에 실패하면 반쪽 프로필이 목록에 남지 않는다."""
    staging = target.with_name(target.name + ".partial")
    staging.mkdir()
    try:
        for name, data in files.items():
            (staging / name).write_bytes(data)
        (staging / "saves").mkdir()
        staging.rename(target)
    except OSError:
        for name in files:
            (staging / name).unlink(missing_ok=True)
        if (staging / "saves").is_dir():
            (staging / "saves").rmdir()
        staging.rmdir()
        raise


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mo2-root", type=Path, required=True)
    parser.add_argument("--source", required=True, help="복사할 프로필 이름")
    parser.add_argument("--name", required=True, help="새 프로필 이름")
    parser.add_argument("--off", action="append", default=[], help="새 프로필에서 끌 모드 폴더 이름. 여러 번 쓸 수 있다")
    parser.add_argument("--build-id", required=True, help="설치한 개발판의 빌드 ID")
    parser.add_argument("--apply", action="store_true", help="실제로 새 프로필을 만든다")
    args = parser.parse_args(argv)
    if not re.fullmatch(r"[^<>:\"/\\|?*]*[^<>:\"/\\|?*. ]", args.name):
        parser.error("새 프로필 이름에 쓸 수 없는 문자가 있습니다")

    target = args.mo2_root / "profiles" / args.name
    try:
        plan = build_plan(args.mo2_root, args.source, args.off, args.build_id)
    except (OSError, ValueError, struct.error, zlib.error) as error:
        print(f"실패: {error}", file=sys.stderr)
        return 1
    if target.exists():
        plan["problems"].append(f"같은 이름의 프로필이 이미 있습니다: {args.name}")
    print(f"켤 모드 {plan['enabled']}개, 활성 플러그인 {plan['active']}개, 일반 플러그인 {plan['full']}/{MAX_FULL_PLUGINS}개")
    for label, rows in (("끄는 모드", plan["disabled"]), ("빠지는 플러그인", plan["dropped"]), ("참고", plan["notes"]),
                        ("문제", plan["problems"])):
        for row in rows:
            print(f"{label}: {row}")
    if plan["problems"]:
        print("문제를 해결한 뒤 다시 실행하세요. 만든 것은 없습니다.", file=sys.stderr)
        return 1
    if not args.apply:
        print("미리보기입니다. 만든 것은 없습니다.")
        return 0
    if running := running_programs():
        print(f"먼저 종료하세요: {', '.join(running)}. 만든 것은 없습니다.", file=sys.stderr)
        return 1
    try:
        write_profile(target, plan["files"])
    except OSError as error:
        print(f"프로필을 만들지 못했습니다: {error}", file=sys.stderr)
        return 1
    print(f"새 프로필을 만들었습니다: {target}")
    return 0


if __name__ == "__main__":
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")
    sys.exit(main())
