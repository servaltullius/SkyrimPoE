"""구운 동작의 폼을 잰다. 기준은 같은 방법으로 잰 바닐라 공격 동작이다.

- 디딘 발이 디딘 동안 미끄러진 거리. 바닐라는 가운데값 6유닛, 열에 아홉이 20유닛 안이다.
- 한 장(1/30초) 사이에 관절의 빠르기가 바뀐 값. 바닐라의 가장 큰 값은 초당 2,360도다. 되풀이하는 클립은 끝과 처음 사이도 잰다.
- 관절이 사람이 만든 동작에 없는 각도로 꺾인 정도. 표본에 없는 바닐라 동작에서 온 자세는 27도까지 나온다.
"""
from __future__ import annotations

import numpy as np

from hkxanim import Animation, Skeleton, world_pose

SLIDE, SNAP, STRANGE = 25.0, 2600.0, 30.0
JOINTS = ("Pelvis", "Spine", "Spine1", "Spine2", "Neck", "Head") + tuple(
    f"{side} {part}" for side in "RL" for part in ("Clavicle", "UpperArm", "Forearm", "Hand", "Thigh", "Calf", "Foot"))


def piece(clip: Animation, first: int, last: int) -> Animation:
    """first번째 장부터 last번째 장까지"""
    part = slice(first, last + 1)
    return Animation(clip.t[part], clip.q[part], clip.s[part], clip.duration * (last - first) / (clip.nframes - 1), clip.track_names)


def slides(sk: Skeleton, clip: Animation, carried: tuple[float, float] | None) -> float:
    dt = clip.duration / (clip.nframes - 1)
    where = np.array([world_pose(sk.parents, t, q)[0] for t, q in zip(clip.t, clip.q)])
    free = np.zeros(clip.nframes, bool)
    if carried:
        a, b = (round(x * (clip.nframes - 1)) for x in carried)
        free[a:b + 1] = True
    worst = 0.0
    for side in "RL":
        toe = where[:, sk.idx(f"{side} Toe0")]
        down = (toe[:, 2] < np.percentile(toe[:, 2], 5) + 2.5) & ~free
        edges = np.flatnonzero(np.diff(np.concatenate([[False], down, [False]]).astype(int)))
        for a, b in zip(edges[::2], edges[1::2]):
            if (b - 1 - a) * dt > 0.12:
                worst = max(worst, float(np.linalg.norm(toe[a:b, :2] - toe[a, :2], axis=1).max()))
    return worst


def snaps(sk: Skeleton, clip: Animation, loop: bool) -> tuple[float, str]:
    dt, worst = clip.duration / (clip.nframes - 1), (0.0, "")
    for shift in (0.0, 1 / 3, 2 / 3):
        at = np.arange(shift / 30, clip.duration + 1e-6, 1 / 30) / dt
        i = np.minimum(at.astype(int), clip.nframes - 2)
        w = (at - i)[:, None]
        for name in JOINTS:
            q = clip.q[:, sk.idx(name)]
            far = q[i + 1] * np.sign(np.sum(q[i] * q[i + 1], axis=1, keepdims=True))
            mixed = q[i] * (1 - w) + far * w
            mixed /= np.linalg.norm(mixed, axis=1, keepdims=True)
            if loop:
                mixed = np.concatenate([mixed, mixed[1:3]]) if shift == 0 else mixed
            speed = np.degrees(2 * np.arccos(np.clip(np.abs(np.sum(mixed[1:] * mixed[:-1], axis=1)), 0, 1))) * 30
            worst = max(worst, (float(np.abs(np.diff(speed)).max()), name))
    return worst


def strange(sk: Skeleton, clip: Animation) -> tuple[float, str]:
    from naturalness import JOINTS as KNOWN, Judge

    judge = Judge(sk)
    rows = [judge.distances(q) for q in clip.q]
    return max((row[name], name) for row in rows for name in KNOWN)


def faults(sk: Skeleton, clip: Animation, loop: bool, carried: tuple[float, float] | None) -> list[str]:
    slide, (snap, joint), (odd, bent) = slides(sk, clip, carried), snaps(sk, clip, loop), strange(sk, clip)
    return [text for bad, text in (
        (slide > SLIDE, f"디딘 발이 {slide:.0f}유닛 미끄러집니다"),
        (snap > SNAP, f"{joint}의 빠르기가 한 장 사이에 초당 {snap:.0f}도 바뀝니다"),
        (odd > STRANGE, f"{bent}이 사람 동작에 없는 각도로 {odd:.0f}도 꺾입니다")) if bad]
