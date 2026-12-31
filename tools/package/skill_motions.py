"""새 스킬의 캐릭터 동작을 개발판의 OAR 폴더에 넣는다(결정 581).

동작 클립은 prototypes/03-cyclone-clip/gen_skill_motion.py가 만든다. 바닐라에서 얻는 값이 들어가 저장소에는 없다.
DLL이 스킬을 쓰는 동안 액터값 Variable09(76)에 동작 번호를 적고, OAR이 그 번호와 무기로 클립을 고른다
(plugin/src/core/SkillMotion.h의 SkillMotion과 번호가 같다). 1은 회오리바람이 쓴다.
"""
import json
from pathlib import Path
import shutil
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import package_oar

MARK = b"SkyrimPoE.SkillMotion"  # DLL은 이 주석이 있는 클립만 스킬의 진행에 맞춰 넘긴다(plugin/src/runtime/CycloneClip.cpp)
MOTION_VALUE = 76
NUMBERS = {"leap": 2, "rend": 3, "flurry": 4, "throw": 5, "raise": 6, "swing": 7, "rise": 8, "stabs": 9,
           "drum": 10, "smash": 11, "hurl": 12, "cry": 13, "hop": 14, "twirl": 15, "twin": 16, "gird": 17,
           "sunder": 18, "evis": 19}
# 뛰지 않고 걷는 동안과 제자리에서 도는 동안에는 동작이 보이지 않는다. 클립마다 0.2MB라 드문 자세까지 넣지 않는다.
SUFFIXES = [suffix for suffix in package_oar.LOCOMOTION_SUFFIXES if suffix == "idle" or suffix.startswith("run")]
ONE = [f"1hm_{suffix}.hkx" for suffix in SUFFIXES]
TWO = [f"2hm_{suffix}.hkx" for suffix in SUFFIXES]
ONE_HANDED, GREATSWORD, HEAVY, SHIELD = (1, 2, 3, 4), (5,), (6, 10), 11  # IsEquippedType: 검, 단검, 도끼, 철퇴 / 양손검 / 전투 도끼, 전투 망치 / 방패
# 쥐는 법: (오른손 무기, 왼손 무기, 바꿀 클립). 뒤에 있는 것이 이긴다. 쌍수는 한손의 조건도 채우므로 한손보다 뒤에 둔다.
GRIPS = {
    "one": (ONE_HANDED, (), ONE),
    "dual": (ONE_HANDED, ONE_HANDED, [*ONE, "dw1hm1hmidle.hkx"]),
    "two": (GREATSWORD, (), TWO),
    "heavy": (HEAVY, (), [*TWO, "2hw_idle.hkx", "2hw_runarmblend.hkx"]),
    "shield": (ONE_HANDED, (SHIELD,), ["shd_blockidle.hkx"]),  # 방어하는 중에 하는 동작
}
MOTIONS = [(motion, grip) for motion, grips in (("leap", ("one", "dual", "heavy")), ("rend", ("one", "dual", "two")),
           ("flurry", ("one", "dual", "two")), ("throw", ("one", "dual")), ("raise", ("one", "dual", "two", "heavy")),
           ("swing", ("one", "dual", "two")), ("rise", ("one", "dual", "two")),
           ("stabs", ("one", "dual")), ("drum", ("shield",)), ("smash", ("one", "dual", "heavy")), ("hurl", ("one", "dual", "heavy")),
           ("cry", ("one", "dual", "two", "heavy")), ("hop", ("one", "dual")), ("twirl", ("one", "dual")), ("twin", ("dual",)),
           ("gird", ("one", "dual", "two")), ("sunder", ("one", "dual", "heavy")), ("evis", ("one", "dual", "two"))) for grip in grips]
FADE_SECONDS = 0.25  # MotionClock::kFadeSec과 같아야 한다. 동작이 끝난 뒤 평소 자세로 돌아가는 시간이다
FIRST_PRIORITY = 2000000020  # assets/oar는 2000000015까지 쓴다


def condition(kind, **values):
    return {"condition": kind, "requiredVersion": "1.0.0.0", **values}


def holds(types, left):
    found = [condition("IsEquippedType", Type={"value": float(kind)}, **{"Left hand": left}) for kind in types]
    return found[0] if len(found) == 1 else condition("OR", Conditions=found)


def config(motion, grip):
    right, left, _ = GRIPS[grip]
    return {
        "name": f"Skill Motion {motion.title()} {grip.title()}",
        "description": f"Plays the {motion} pose while the player uses a skill that has it.",
        "priority": FIRST_PRIORITY + MOTIONS.index((motion, grip)),
        "interruptible": True,
        "hasCustomBlendTimeOnInterrupt": True,
        "blendTimeOnInterrupt": FADE_SECONDS,
        "conditions": [
            condition("IsActorBase", **{"Actor base": {"pluginName": "Skyrim.esm", "formID": "7"}}),
            holds(right, False),
            *([holds(left, True)] if left else []),
            condition("CompareValues", **{"Value A": {"actorValue": MOTION_VALUE, "actorValueType": "Value"}, "Comparison": "==",
                                          "Value B": {"value": float(NUMBERS[motion])}}),
        ],
    }


def install(oar, clips=Path(__file__).resolve().parents[2] / "prototypes/03-cyclone-clip/out"):
    """Write one submod per motion and grip into the package's SkyrimPoE animation root."""
    for motion, grip in MOTIONS:
        source = clips / f"skill_{motion}_{grip}.hkx"
        if not source.is_file() or MARK not in source.read_bytes():
            raise ValueError(f"Missing or unmarked skill motion: {source.name}. Run gen_skill_motion.py")
        data = config(motion, grip)
        folder = oar / data["name"]
        folder.mkdir()
        (folder / "config.json").write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8", newline="\n")
        for name in GRIPS[grip][2]:
            shutil.copyfile(source, folder / name)
