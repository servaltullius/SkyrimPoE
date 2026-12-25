"""SkyrimPoE 패키징용 회오리바람 OAR 폴더 생성 스크립트.

추적 파일 assets/oar의 mod-config.json, submod-config.json(양손검, 왼손에 방패 등을 든 한손), one-hand-config.json(왼손이 빈 한손),
dual-config.json(쌍수), heavy-config.json(양손 도끼와 망치)과
prototypes/03-cyclone-clip/out/의 자세 클립(gen_cyclone_loop.py가 만든다)을 묶어
<package_dir>/meshes/actors/character/animations/OpenAnimationReplacer/SkyrimPoE/ 를 구성한다.
"""
from __future__ import annotations

import argparse
import json
import re
import shutil
import sys
from pathlib import Path

# 자세 클립의 첫 뼈에 적힌 주석. DLL은 이 주석이 있는 클립만 몸이 돈 각도에 맞춰 넘긴다(plugin/src/runtime/CycloneClip.cpp).
TURN_MARK = b"SkyrimPoE.CycloneTurn"

LOCOMOTION_SUFFIXES = [
    "idle",
    "runforward", "runforwardleft", "runforwardright",
    "runleft", "runright",
    "runbackward", "runbackwardleft", "runbackwardright",
    "runstrafeleft", "runstraferight",
    "walkforward", "walkforwardleft", "walkforwardright",
    "walkleft", "walkright",
    "walkbackward", "walkbackwardleft", "walkbackwardright",
    "turnleft60", "turnleft180", "turnright60", "turnright180",
]
ONE_HAND_CLIPS = [f"1hm_{suffix}.hkx" for suffix in LOCOMOTION_SUFFIXES]
TWO_HAND_CLIPS = [f"2hm_{suffix}.hkx" for suffix in LOCOMOTION_SUFFIXES]
# 바닐라의 도끼와 망치는 양손검의 이동 클립을 쓰면서 팔만 armblend 클립으로 덮는다. 몸통과 다리도 제 자세가 나오게 이동 클립까지 바꾼다.
HEAVY_CLIPS = [*TWO_HAND_CLIPS, "2hw_idle.hkx", "2hw_runarmblend.hkx", "2hw_walkarmblend.hkx"]
# 나아가는 쪽이 캐릭터의 앞에서 왼쪽으로 돌아간 각도. 쪽마다 다리가 다르다(gen_cyclone_loop.py의 Travel).
HEADINGS = {
    "forward": 0, "forwardleft": 45, "left": 90, "strafeleft": 90, "backwardleft": 135,
    "backward": 180, "backwardright": 225, "right": 270, "straferight": 270, "forwardright": 315,
}
# 하위 모드 폴더: (조건 파일, {자세: 바꿀 클립}). 쌍수는 서 있을 때만 전용 클립을 쓰고 이동은 한손 클립을 쓴다.
# 한손은 왼손이 비면 두 손으로 자루를 쥐고, 방패나 횃불, 주문을 들면 왼팔을 벌린다.
SUBMODS = {
    "Cyclone Channeling": ("submod-config.json", {
        "one_hand_apart": ONE_HAND_CLIPS, "greatsword": TWO_HAND_CLIPS}),
    "Cyclone Channeling One Hand": ("one-hand-config.json", {"one_hand": ONE_HAND_CLIPS}),
    "Cyclone Channeling Dual": ("dual-config.json", {"dual": [*ONE_HAND_CLIPS, "dw1hm1hmidle.hkx"]}),
    "Cyclone Channeling Heavy": ("heavy-config.json", {"heavy": HEAVY_CLIPS}),
}


def source_clip(pose: str, clip: str) -> str:
    """바닐라 클립 하나를 바꿀 자세 클립의 이름."""
    gait = re.fullmatch(r"\w+_(run|walk)(\w+)\.hkx", clip)
    return f"cyclone_{pose}_{gait[1]}{HEADINGS[gait[2]]}.hkx" if gait and gait[2] in HEADINGS else f"cyclone_{pose}.hkx"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package-dir", type=Path, required=True)
    parser.add_argument(
        "--require-clip",
        action="store_true",
        help="자세 클립이 없을 때 경고 후 건너뛰지 않고 오류로 종료",
    )
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    oar_src = repo_root / "assets" / "oar"
    clip_dir = repo_root / "prototypes" / "03-cyclone-clip" / "out"

    # JSON 문법 및 OAR 필수 필드 검증
    json.loads((oar_src / "mod-config.json").read_text(encoding="utf-8"))
    for config, _ in SUBMODS.values():
        data = json.loads((oar_src / config).read_text(encoding="utf-8"))
        if not isinstance(data.get("conditions"), list) or not isinstance(data.get("priority"), int):
            raise ValueError(f"assets/oar/{config}의 conditions/priority 형식이 올바르지 않습니다.")

    # 새로 클론한 저장소에는 바닐라에서 얻는 값이 든 클립이 없다. 그때는 조건만 묶는다.
    sources = sorted({source_clip(pose, clip) for _, poses in SUBMODS.values() for pose, clips in poses.items() for clip in clips})
    missing = [name for name in sources if not (clip_dir / name).is_file()]
    if missing:
        msg = (f"자세 클립이 없습니다: {', '.join(missing)} ({clip_dir})\n"
               "만드는 법: prototypes/03-cyclone-clip/README.md의 gen_cyclone_loop.py")
        if args.require_clip:
            raise FileNotFoundError(msg)
        print(f"[WARN] {msg}", file=sys.stderr)
    else:
        old = [name for name in sources if TURN_MARK not in (clip_dir / name).read_bytes()]
        if old:
            raise ValueError(f"예전에 만든 자세 클립이라 발놀림이 회전을 따라가지 않습니다: {', '.join(old)}\n"
                             "gen_cyclone_loop.py로 다시 만드세요(prototypes/03-cyclone-clip/README.md).")

    oar_root = (
        args.package_dir
        / "meshes"
        / "actors"
        / "character"
        / "animations"
        / "OpenAnimationReplacer"
        / "SkyrimPoE"
    )
    # 잔존 파일(.hkx/user.json 등) 누적을 막기 위해 SkyrimPoE OAR 폴더를 안전 확인 후 초기화한다.
    if oar_root.exists():
        if oar_root.name != "SkyrimPoE" or oar_root.parent.name != "OpenAnimationReplacer":
            raise ValueError(f"예상과 다른 OAR 출력 경로입니다: {oar_root}")
        shutil.rmtree(oar_root)
    oar_root.mkdir(parents=True)
    shutil.copyfile(oar_src / "mod-config.json", oar_root / "config.json")
    for name, (config, clips) in SUBMODS.items():
        folder = oar_root / name
        folder.mkdir()
        shutil.copyfile(oar_src / config, folder / "config.json")
        if missing:
            continue
        for pose, targets in clips.items():
            for target in targets:
                shutil.copyfile(clip_dir / source_clip(pose, target), folder / target)
        print(f"OAR packaged: {sum(map(len, clips.values()))} clips -> {folder}")


if __name__ == "__main__":
    main()
