"""Pytest: the skill motion folders for Open Animation Replacer."""
import json
from pathlib import Path
import re
import sys

import pytest

sys.path.insert(0, str(Path(__file__).parent))
import skill_motions
from test_oar import ASSETS, met

HEADER = Path(__file__).parents[2] / "plugin/src/core/SkillMotion.h"


def value(config):
    return next(c for c in config["conditions"] if c["condition"] == "CompareValues")["Value B"]["value"]


def winner(motion, clip, right, left):
    ranked = [(config["priority"], grip) for (name, grip) in skill_motions.MOTIONS
              if clip in skill_motions.GRIPS[grip][2] and value(config := skill_motions.config(name, grip)) == skill_motions.NUMBERS[motion]
              and all(met(c, right, left) for c in config["conditions"])]
    return max(ranked)[1] if ranked else None


def test_priorities_are_unique_and_above_the_other_submods():
    others = [config["priority"] for path in ASSETS.glob("*.json") if "priority" in (config := json.loads(path.read_text(encoding="utf-8")))]
    ours = [skill_motions.config(*key)["priority"] for key in skill_motions.MOTIONS]
    assert len(set(ours)) == len(ours) and min(ours) > max(others)


def test_the_dll_lets_go_as_early_as_oar_needs_to_blend():
    """A shorter lead would freeze the last pose; a shorter blend snaps to an idle that is not the vanilla one."""
    lead = float(re.search(r"kFadeSec = ([\d.]+)", HEADER.read_text(encoding="utf-8"))[1])
    assert {skill_motions.config(*pair)["blendTimeOnInterrupt"] for pair in skill_motions.MOTIONS} == {lead}


def test_numbers_match_the_dll():
    names = re.search(r"enum class SkillMotion[^{]*\{([^}]*)\}", HEADER.read_text(encoding="utf-8"))[1].split(",")
    assert {name.strip().lower(): index for index, name in enumerate(names) if index > 1} == skill_motions.NUMBERS


@pytest.mark.parametrize("motion,clip,right,left,grip", [
    ("leap", "1hm_idle.hkx", 4, 11, "one"), ("leap", "1hm_runforward.hkx", 4, 4, "dual"), ("leap", "2hw_idle.hkx", 10, 0, "heavy"),
    ("leap", "2hm_runforward.hkx", 10, 0, "heavy"), ("rend", "1hm_idle.hkx", 1, 0, "one"), ("rend", "2hm_idle.hkx", 5, 0, "two"),
    ("flurry", "dw1hm1hmidle.hkx", 1, 1, "dual"), ("flurry", "2hm_runleft.hkx", 5, 0, "two"),
    ("throw", "1hm_idle.hkx", 2, 0, "one"), ("throw", "dw1hm1hmidle.hkx", 2, 2, "dual"), ("raise", "2hm_idle.hkx", 5, 0, "two"),
    ("raise", "2hw_idle.hkx", 10, 0, "heavy"), ("swing", "1hm_idle.hkx", 1, 11, "one"), ("swing", "2hm_idle.hkx", 5, 0, "two"),
    ("swing", "dw1hm1hmidle.hkx", 1, 1, "dual"),
    ("rise", "2hm_idle.hkx", 5, 0, "two"), ("stabs", "dw1hm1hmidle.hkx", 2, 2, "dual"), ("smash", "2hw_idle.hkx", 10, 0, "heavy"),
    ("cry", "2hm_idle.hkx", 5, 0, "two"), ("gird", "1hm_runforward.hkx", 1, 11, "one"), ("twin", "1hm_idle.hkx", 1, 1, "dual"),
    ("sunder", "1hm_idle.hkx", 4, 11, "one"), ("sunder", "2hw_idle.hkx", 10, 0, "heavy"),
    ("drum", "shd_blockidle.hkx", 4, 11, "shield"),
    # The shield is struck only while it is up, and a guard without a shield has no such pose.
    ("drum", "1hm_idle.hkx", 4, 11, None), ("drum", "shd_blockidle.hkx", 4, 0, None), ("smash", "shd_blockidle.hkx", 4, 11, None),
    # A bow has none of these clips. The leap has no greatsword pose, and the double cut needs two swords.
    ("throw", "1hm_idle.hkx", 7, 0, None), ("leap", "2hm_idle.hkx", 5, 0, None), ("twin", "1hm_idle.hkx", 1, 0, None),
])
def test_each_weapon_gets_its_motion(motion, clip, right, left, grip):
    assert winner(motion, clip, right, left) == grip


def test_a_missing_or_unmarked_clip_stops_the_build(tmp_path):
    clips = tmp_path / "clips"
    clips.mkdir()
    for motion, grip in skill_motions.MOTIONS:
        (clips / f"skill_{motion}_{grip}.hkx").write_bytes(skill_motions.MARK + f" {motion} {grip}".encode())
    good = tmp_path / "good"
    good.mkdir()
    skill_motions.install(good, clips)
    assert (good / "Skill Motion Leap Dual/dw1hm1hmidle.hkx").read_bytes().endswith(b"leap dual")
    assert len(list(good.glob("*/config.json"))) == len(skill_motions.MOTIONS)
    (clips / "skill_rend_two.hkx").write_bytes(b"no mark")
    with pytest.raises(ValueError, match="skill_rend_two"):
        (tmp_path / "bad").mkdir()
        skill_motions.install(tmp_path / "bad", clips)
