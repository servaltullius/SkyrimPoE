"""Pytest: the Cyclone pose folders for Open Animation Replacer."""
import json
from pathlib import Path
import sys

import pytest

sys.path.insert(0, str(Path(__file__).parents[1]))
import package_oar

ASSETS = Path(__file__).parents[2] / "assets/oar"
CLIPS = Path(__file__).parents[2] / "prototypes/03-cyclone-clip/out"


def met(condition, right, left):
    """Evaluate the conditions these configs use, for the player during Cyclone."""
    kind = condition["condition"]
    if kind in ("OR", "AND"):
        assert "conditions" not in condition, "nested conditions need a capital C"
        result = (any if kind == "OR" else all)(met(c, right, left) for c in condition["Conditions"])
    elif kind == "IsEquippedType":
        result = condition["Type"]["value"] == (left if condition["Left hand"] else right)
    else:
        assert kind in ("IsActorBase", "CompareValues"), kind
        result = True
    return result != condition.get("negated", False)


def winner(clip, right, left):
    """The pose shown for one vanilla clip: the highest priority whose conditions pass and whose folder replaces the clip."""
    ranked = []
    for config, poses in package_oar.SUBMODS.values():
        data = json.loads((ASSETS / config).read_text(encoding="utf-8"))
        if all(met(c, right, left) for c in data["conditions"]):
            ranked += [(data["priority"], pose) for pose, clips in poses.items() if clip in clips]
    return max(ranked)[1] if ranked else None


def test_priorities_differ():
    # Every submod this project ships, the bow releases included: OAR has no tiebreak for equal priorities.
    configs = [json.loads(path.read_text(encoding="utf-8")) for path in ASSETS.glob("*.json")]
    priorities = [config["priority"] for config in configs if "priority" in config]
    assert len(priorities) == 6
    assert len(set(priorities)) == len(priorities)


# IsEquippedType: sword 1, dagger 2, war axe 3, mace 4, greatsword 5, battleaxe 6, staff 8, warhammer 10, shield 11, spells 12-16, torch 18
@pytest.mark.parametrize("clip,right,left,pose", [
    ("1hm_runforward.hkx", 1, 0, "one_hand"), ("1hm_idle.hkx", 4, 0, "one_hand"),
    # A left hand that holds something cannot take the hilt.
    ("1hm_idle.hkx", 4, 11, "one_hand_apart"), ("1hm_runforward.hkx", 1, 14, "one_hand_apart"), ("1hm_idle.hkx", 2, 18, "one_hand_apart"),
    ("1hm_idle.hkx", 1, 8, "one_hand_apart"),
    ("1hm_runforward.hkx", 1, 2, "dual"), ("dw1hm1hmidle.hkx", 3, 1, "dual"), ("dw1hm1hmidle.hkx", 1, 8, None),
    ("2hm_runforward.hkx", 5, 0, "greatsword"), ("2hm_idle.hkx", 5, 0, "greatsword"),
    # Axes and hammers walk on the greatsword clips in vanilla, with their own arms laid over them.
    ("2hm_runforward.hkx", 6, 0, "heavy"), ("2hm_walkleft.hkx", 10, 0, "heavy"),
    ("2hw_idle.hkx", 6, 0, "heavy"), ("2hw_runarmblend.hkx", 10, 0, "heavy"), ("2hw_walkarmblend.hkx", 6, 0, "heavy"),
])
def test_each_weapon_gets_its_pose(clip, right, left, pose):
    assert winner(clip, right, left) == pose


@pytest.mark.parametrize("clip,source", [
    ("1hm_idle.hkx", "cyclone_dual.hkx"), ("1hm_turnleft60.hkx", "cyclone_dual.hkx"), ("2hw_runarmblend.hkx", "cyclone_dual.hkx"),
    ("1hm_runforward.hkx", "cyclone_dual_run0.hkx"), ("1hm_walkbackwardleft.hkx", "cyclone_dual_walk135.hkx"),
    ("1hm_runstraferight.hkx", "cyclone_dual_run270.hkx"),
])
def test_moving_clips_take_the_legs_for_their_direction(clip, source):
    assert package_oar.source_clip("dual", clip) == source


def sources():
    return {package_oar.source_clip(pose, clip) for _, poses in package_oar.SUBMODS.values() for pose, clips in poses.items() for clip in clips}


def test_packaging_writes_every_clip(tmp_path, monkeypatch):
    if not all((CLIPS / name).is_file() for name in sources()):
        pytest.skip("Generate the pose clips first (prototypes/03-cyclone-clip/README.md)")
    monkeypatch.setattr(sys, "argv", ["package_oar.py", "--package-dir", str(tmp_path), "--require-clip"])
    package_oar.main()
    root = tmp_path / "meshes/actors/character/animations/OpenAnimationReplacer/SkyrimPoE"
    for name, (_, poses) in package_oar.SUBMODS.items():
        written = {p.name: p.read_bytes() for p in (root / name).rglob("*.hkx")}
        assert written.keys() == {clip for clips in poses.values() for clip in clips}
        for pose, clips in poses.items():
            assert all(written[clip] == (CLIPS / package_oar.source_clip(pose, clip)).read_bytes() for clip in clips)


def test_the_dll_looks_for_the_mark_the_clips_carry():
    source = (Path(__file__).parents[2] / "plugin/src/runtime/CycloneClip.cpp").read_text(encoding="utf-8")
    assert f'"{package_oar.TURN_MARK.decode()}"sv' in source


def test_a_clip_without_the_mark_is_refused(tmp_path, monkeypatch):
    # Such a clip runs at its own speed, so the feet slide under the turning body.
    root = tmp_path / "repo"
    (root / "tools").mkdir(parents=True)
    clips = root / "prototypes/03-cyclone-clip/out"
    clips.mkdir(parents=True)
    (root / "assets/oar").mkdir(parents=True)
    for config in ASSETS.glob("*.json"):
        (root / "assets/oar" / config.name).write_bytes(config.read_bytes())
    for name in sources():
        (clips / name).write_bytes(b"" if name == "cyclone_heavy_run90.hkx" else package_oar.TURN_MARK)
    monkeypatch.setattr(package_oar, "__file__", str(root / "tools/package_oar.py"))
    monkeypatch.setattr(sys, "argv", ["package_oar.py", "--package-dir", str(tmp_path / "package")])
    with pytest.raises(ValueError, match="cyclone_heavy_run90.hkx"):
        package_oar.main()
