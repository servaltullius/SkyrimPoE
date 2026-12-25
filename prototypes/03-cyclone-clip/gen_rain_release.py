"""Author standing and sneaking bow/crossbow releases for the 1.0-dev rain skills.

The vanilla archive is used for the rig and clip contract (paths, duration, and
annotations) only. All animated transforms are computed from the rig rest pose.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

import numpy as np

from gen_cyclone import Rig, quat_from_axes, unit
from hkxanim import Animation, Skeleton, qaxis, qbetween, qconj, qmul, qrot


CHARACTER = "meshes/actors/character"
CLIPS = (
    "bow_release.hkx",
    "sneakbow_release.hkx",
    "dlc01/crossbow_release.hkx",
    "dlc01/crossbow_releasedwarven.hkx",
    "dlc01/sneakcrossbow_release.hkx",
    "dlc01/sneakcrossbow_releasedwarven.hkx",
)
UP = (0, 0, 1)
RIGHT = (1, 0, 0)

# Seconds from release. Each key gives pitch, lift, backward recoil, and the
# reload hand's offset (crossbow) or the draw hand's follow-through (bow).
BOW_KEYS = (
    (-0.067, 27, 0, 0, 0),
    (0, 34, 2, 0, 0),
    (0.100, 44, 4, 3, 12),
    (0.233, 29, 1, 1, 15),
    (0.467, 4, -10, 0, 4),
    (0.767, -16, -14, 0, 0),
)
CROSSBOW_KEYS = (
    (-0.133, 14, 0, 0, 0),
    (0, 26, 1, 0, 0),
    (0.067, 36, 3, 7, 0),
    (0.200, 18, 1, 1, 0),
    (0.400, -15, -10, 0, 0),
    (0.767, -28, -13, 0, 14),
    (1.167, -32, -13, 1, 19),
    (1.533, -23, -11, 0, 9),
    (1.900, -17, -10, 0, 0),
    (2.700, -14, -9, 0, 0),
)


def role_params(xml):
    root = ET.fromstring(xml)
    objects = root.findall("./hksection/hkobject")
    animation = next(obj for obj in objects if obj.get("class") in {
        "hkaSplineCompressedAnimation", "hkaInterleavedUncompressedAnimation"})
    binding = next(obj for obj in objects if obj.get("class") == "hkaAnimationBinding")
    return animation, binding


def param(node, name):
    return node.find(f"./hkparam[@name='{name}']")


def contract(xml):
    animation, binding = role_params(xml)
    duration = float(param(animation, "duration").text)
    tracks = int(param(animation, "numberOfTransformTracks").text)
    if param(binding, "originalSkeletonName").text != "NPC Root [Root]":
        raise ValueError("Unexpected release skeleton")
    if (param(binding, "transformTrackToBoneIndices").text or "").strip():
        raise ValueError("Unexpected partial transform binding")
    if param(animation, "extractedMotion").text != "null":
        raise ValueError("Unexpected extracted motion")
    annotations = [
        (float(param(note, "time").text), param(note, "text").text)
        for track in param(animation, "annotationTracks")
        for note in param(track, "annotations")
    ]
    [release] = [time for time, name in annotations if name == "arrowRelease"]
    return duration, tracks, tuple(annotations), release


def sample(keys, time):
    # Ease between the authored poses and keep the endpoint pose outside the curve.
    for (start, *a), (end, *b) in zip(keys, keys[1:]):
        if time <= end:
            x = np.clip((time - start) / (end - start), 0, 1)
            return np.array(a) + x * x * (3 - 2 * x) * (np.array(b) - a)
    return keys[-1][1:]


def solve_limb(rig, bones, target, pole):
    upper, lower, end = bones
    positions, _ = rig.world()
    shoulder, elbow, hand = positions[[upper, lower, end]]
    a, b = np.linalg.norm(elbow - shoulder), np.linalg.norm(hand - elbow)
    delta = target - shoulder
    reach = np.linalg.norm(delta)
    if not abs(a - b) < reach < a + b:
        raise ValueError(f"{rig.sk.names[end]} cannot reach {target} ({reach:.2f}/{a+b:.2f})")
    forward = unit(delta)
    bend = unit(pole - forward * np.dot(pole, forward))
    along = (a*a + reach*reach - b*b) / (2*reach)
    joint = shoulder + along * forward + np.sqrt(a*a - along*along) * bend
    rig.rotate_world(upper, qbetween(elbow - shoulder, joint - shoulder))
    positions, _ = rig.world()
    rig.rotate_world(lower, qbetween(positions[end] - joint, target - joint))


def turn(rig, name, axis, degrees):
    rig.rotate_world(rig.sk.idx(name), qaxis(axis, np.radians(degrees)))


def arm(rig, side, target, pole, roll):
    sk = rig.sk
    bones = tuple(sk.idx(f"{side} {name}") for name in ("UpperArm", "Forearm", "Hand"))
    solve_limb(rig, bones, target, pole)
    points, rotations = rig.world()
    forearm, hand = bones[1:]
    along = unit(points[hand] - points[forearm])
    # The middle-finger metacarpal gives the hand's local longitudinal axis.
    finger = sk.idx(f"{side} Finger20")
    hand_axis = unit(sk.ref_t[finger])
    align = qbetween(qrot(rotations[hand], hand_axis), along)
    twist = qaxis(along, np.radians(roll))
    rig.set_world_rotation(hand, qmul(twist, qmul(align, rotations[hand])))
    for digit in range(1, 5):
        for joint, curl in ((0, 31), (1, 46), (2, 26)):
            bone = sk.idx(f"{side} Finger{digit}{joint}")
            axis = (0, 0, 1 if side == "L" else -1)
            rig.lq[bone] = qmul(rig.lq[bone], qaxis(axis, np.radians(curl)))
    return hand


def pose(sk, time, crossbow, sneak, release, attach):
    relative = time - release
    pitch, lift, kick, hand_motion = sample(CROSSBOW_KEYS if crossbow else BOW_KEYS, relative)
    rig = Rig(sk, sk.ref_t, sk.ref_q)
    initial_points, initial_rotations = rig.world()
    lower = 18 if sneak else 4
    rig.lt[sk.idx("COM")] += (0, -1.0 - 0.35*kick, -lower)
    turn(rig, "Pelvis", UP, -10 if crossbow else -20)
    for side, offset in (("L", (-1, 9, 0)), ("R", (2, -3, 0))):
        bones = tuple(sk.idx(f"{side} {name}") for name in ("Thigh", "Calf", "Foot"))
        solve_limb(rig, bones, initial_points[bones[-1]] + offset, np.array([0, 1, 0]))
        rig.set_world_rotation(bones[-1], initial_rotations[bones[-1]])

    turn(rig, "Spine1", UP, -12 if crossbow else -34 + hand_motion * 0.7)
    turn(rig, "Spine2", RIGHT, -0.2 * pitch - (12 if sneak else 0))
    turn(rig, "Head", UP, 10 if crossbow else 24 - hand_motion * 0.5)
    turn(rig, "Head", RIGHT, pitch * 0.48)
    carry = qaxis(RIGHT, np.radians(pitch))
    anchor = np.array([0.0, 6.0 - kick, 97.0 + lift - lower])
    if crossbow:
        # Keep the trigger hand on the stock. The loading hand leaves the
        # fore-end around arrowAttach, then returns before the idle transition.
        reload = hand_motion * np.clip((time - attach + 0.13) / 0.23, 0, 1)
        left = anchor + qrot(carry, np.array([0.0, 18.0 - 0.65 * reload, 2.0]))
        right = anchor + qrot(carry, np.array([9.0, 7.0, 0.0]))
        arm(rig, "L", left, np.array([-1, 0, -1]), 14)
        weapon_hand = arm(rig, "R", right, np.array([1, -0.4, -1]), 4)
        weapon = sk.index["Weapon"]
    else:
        left = anchor + qrot(carry, np.array([-8.0, 31.0 + min(lift, 0), 1.0]))
        right = anchor + qrot(carry, np.array([-4.0 + hand_motion * 0.35, 3.0 - hand_motion, 2.0]))
        right[2] += max(0, 8 + lift)
        arm(rig, "R", right, np.array([1, -0.7, 0.6]), -10)
        weapon_hand = arm(rig, "L", left, np.array([-0.4, 0, -1]), 8)
        weapon = sk.index["Shield"]
    # Align the attachment to the authored shot pitch while the grip stays at
    # the hand. The asset's longitudinal axis is +Y.
    points, rotations = rig.world()
    forward = qrot(carry, (0, 1, 0))
    vertical = qrot(carry, UP)
    rig.set_world_rotation(weapon, quat_from_axes(RIGHT, forward, vertical))
    grip_forward = unit(points[weapon_hand] - points[sk.parents[weapon_hand]])
    grip = points[weapon_hand] + 4.5 * grip_forward
    rig.lt[weapon] = qrot(qconj(rotations[weapon_hand]), grip - points[weapon_hand])
    return rig.lt, rig.lq


def bake(sk, clip, duration, labels, release):
    crossbow = "crossbow" in clip
    sneak = Path(clip).stem.startswith("sneak")
    attach = next((t for t, label in labels if label == "arrowAttach"), 0)
    frames = round(duration * 30) + 1
    translations, rotations = zip(*(pose(sk, time, crossbow, sneak, release, attach)
                                   for time in np.linspace(0, duration, frames)))
    rotations = np.array(rotations)
    rotations /= np.linalg.norm(rotations, axis=2, keepdims=True)
    for frame in range(1, frames):
        flips = np.sum(rotations[frame] * rotations[frame - 1], axis=1) < 0
        rotations[frame, flips] *= -1
    scales = np.broadcast_to(sk.ref_s, (frames, len(sk.names), 3))
    return Animation(np.array(translations), rotations, scales, duration, sk.names, list(labels))


def convert(hkxc, source, target, fmt):
    subprocess.run([str(hkxc), "convert", "-i", str(source), "-o", str(target), "-v", fmt],
                   check=True)


def verify_transforms(expected, decoded_xml):
    actual = Animation.load_interleaved(decoded_xml)
    for field in ("t", "q", "s"):
        want, got = getattr(expected, field), getattr(actual, field)
        # HKX stores single precision, so distances round by up to one part in 2^24.
        np.testing.assert_allclose(got, want, rtol=2**-23, atol=2e-6)
    if not np.isfinite(actual.t).all() or not np.isfinite(actual.q).all():
        raise ValueError("Invalid rendered transforms")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for opt in ("archive", "motion-gen", "hkxc", "out"):
        parser.add_argument(f"--{opt}", required=True, type=Path)
    args = parser.parse_args()
    sys.path.append(str(args.motion_gen))
    from bsa_read import Bsa

    archive = Bsa(args.archive)
    sk = Skeleton(args.motion_gen / "data/skeleton.xml")
    graph = archive.read(f"{CHARACTER}/behaviors/1hm_behavior.hkx").lower()
    args.out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out) as scratch:
        tmp = Path(scratch)
        source = tmp / "vanilla.hkx"
        source_xml = tmp / "vanilla.xml"
        authored = tmp / "authored.xml"
        binary = tmp / "authored.hkx"
        decoded = tmp / "roundtrip.xml"
        for clip in CLIPS:
            path = f"animations/{clip}"
            marker = path.replace("/", chr(92)).encode() + b"\x00"
            if marker not in graph:
                raise ValueError(f"Missing behavior graph path: {path}")
            source.write_bytes(archive.read(f"{CHARACTER}/{path}"))
            convert(args.hkxc, source, source_xml, "xml")
            metadata = contract(source_xml.read_text(encoding="ascii"))
            duration, tracks, labels, release = metadata
            if tracks != len(sk.names):
                raise ValueError(f"Incompatible skeleton at {clip}: {tracks} transform tracks")
            animation = bake(sk, clip, duration, labels, release)
            animation.save_xml(authored)
            convert(args.hkxc, authored, binary, "amd64")
            convert(args.hkxc, binary, decoded, "xml")
            if contract(decoded.read_text(encoding="ascii")) != metadata:
                raise ValueError(f"Round-trip contract mismatch: {clip}")
            verify_transforms(animation, decoded)
            print(f"{clip}: {animation.nframes} frames, {duration:.6f}s, release {release:.6f}s")
            target = args.out / "clips" / clip
            target.parent.mkdir(parents=True, exist_ok=True)
            binary.replace(target)


if __name__ == "__main__":
    main()
