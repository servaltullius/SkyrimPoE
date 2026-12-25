"""회오리바람 채널링 자세 네 벌(한손, 쌍수, 양손검, 도끼·망치)을 만들어 HKX로 쓴다. 자세마다 서 있을 때와 여덟 쪽으로 걷고 달릴 때의 다리가 다르다.

몸 전체를 돌리는 것은 DLL이 하고(CycloneRuntime), 클립은 한 바퀴를 도는 동안의 자세와 발놀림만 담는다.
이동 클립 여러 벌이 섞여도 끊기지 않도록 클립 안에는 큰 회전을 넣지 않는다.
DLL은 몸이 돈 각도에 맞춰 클립을 넘긴다. 그래서 클립의 위상은 시간이 아니라 몸이 돈 각도이고,
0이면 캐릭터의 앞을 보며 위에서 볼 때 시계 반대 방향으로 돈다. 공격 속도가 달라도 한 바퀴에 두 발을 한 번씩 딛는다.

자세의 근거는 둘이다(docs/검토/2026-12-22-원작-연출-대조.md의 #cyclone-motion). 원작 모션 데이터는 쓰지 않는다. 원작의 손과 무기가
지나는 길을 한 바퀴에 여덟 순간의 요약값으로 재고, 그 값을 목표로 스카이림 뼈대의 관절 한계 안에서 아래 값을 새로 구했다.
  PoE2 회오리바람 동작에서 잰 특징
  - 동작 하나가 정확히 한 바퀴이고, 그동안 두 발을 한 번씩 옮긴다. 도는 쪽으로 기운다.
  - 나아가면서 돈다. 디딘 발은 땅에 붙어 있고 몸이 한 바퀴에 77~103만큼 앞서 간다. 그래서 두 발이 벌어졌다가 모이기를 되풀이한다.
  - 한손은 두 팔을 나란히 뻗어 손을 어깨 높이에 두고 내내 휩쓴다.
  - 쌍수는 두 칼을 번갈아 뻗고 접는다. 손이 어깨보다 20쯤 낮은 데서 25쯤 높은 데까지 오르내린다.
  - 양손검과 망치는 한 바퀴에 한 번 무기를 머리 위로 넘긴다.
  - 그래서 한손 말고는 무기가 몸보다 빨리 돌아, 몸이 한 바퀴 돌 때 몸 둘레를 한 번 더 돈다.
  - 머리 위로 넘기는 동안 손이 뒤집히므로 날도 한 바퀴 돈다. 무기가 빠를 때는 날이 나아가는 쪽을 보고, 느릴 때 면이 돌아간다.
  바닐라 클립에서 잰 한계
  - 두 손 공격의 손목은 오른쪽 83도, 왼쪽 74도까지 꺾인다. 여기서는 70도를 넘기지 않는다.
  - 무기를 휘두르는 동안 왼손은 자루를 따라 미끄러지고 자루 둘레로 150도 넘게 고쳐 쥔다.
  - 팔을 뻗을 때 어깨가 함께 앞으로 나온다.
  - 위팔이 제 축으로 비틀리면 어깨 쪽 보조 뼈가 그만큼 되돌아, 어깨의 살은 비틀리지 않는다.

바닐라 클립에서는 손가락이 손잡이를 쥔 모양과 손에 대한 무기의 위치만 얻는다. 그 자세의 뼈 회전이
결과에 들어가므로 만든 파일은 저장소에 넣지 않는다(out/은 .gitignore).

사용:
  python gen_cyclone_loop.py --archive "<Data>/Skyrim - Animations.bsa" --motion-gen <motion_gen> --hkxc <hkxc.exe> --out out
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass, replace
from pathlib import Path
import sys
import tempfile

import numpy as np

from gen_cyclone import Rig, quat_from_axes, unit
from gen_rain_release import convert, verify_transforms
from hkxanim import (Animation, Skeleton, fit_to_skeleton, load_spline, qaxis, qconj, qmul, qnorm, qrot,
                     qslerp, world_pose)

FPS = 30
FRAMES = 36  # 한 바퀴. 한 프레임에 10도 돈다. 무기가 몸보다 빨리 도는 순간이 있어 성기면 칼끝이 모난 길을 간다
UP = np.array([0.0, 0.0, 1.0])
RIGHT = np.array([1.0, 0.0, 0.0])
FORWARD = np.array([0.0, 1.0, 0.0])
ANIMATIONS = "meshes/actors/character/animations"
TURN_MARK = "SkyrimPoE.CycloneTurn"  # DLL이 이 주석이 있는 클립을 몸이 돈 각도에 맞춰 넘긴다(plugin/src/runtime/CycloneClip.cpp)

# 한 바퀴를 고르게 나눈 여덟 순간의 값. 하나만 적으면 내내 같다. 각도는 위에서 볼 때 몸의 오른쪽이 0도, 앞이 90도, 왼쪽이 180도다.
Curve = float | tuple[float, ...]


def at(curve: Curve, phase: float) -> float:
    """여덟 순간을 부드럽게 잇는다. 끝이 처음보다 한 바퀴쯤 앞서 있으면 무기가 몸 둘레를 한 번 더 도는 것이다."""
    if not isinstance(curve, tuple):
        return float(curve)
    n = len(curve)
    turns = 360.0 * round((curve[-1] - curve[0]) * n / (n - 1) / 360.0)
    x = phase % 1.0 * n
    values = np.array(curve) - turns * np.arange(n) / n
    # 주기 3차 스플라인. 이웃한 순간에서 속도와 가속이 이어진다.
    neighbors = np.roll(np.eye(n), 1, 1) + np.roll(np.eye(n), -1, 1)
    bend = np.linalg.solve(4 * np.eye(n) + neighbors, 6 * (np.roll(values, 1) - 2 * values + np.roll(values, -1)))
    i, u = int(x) % n, x - int(x)
    j, v = (i + 1) % n, 1 - u
    return float(v * values[i] + u * values[j] + ((v**3 - v) * bend[i] + (u**3 - u) * bend[j]) / 6 + turns * (phase % 1.0))


@dataclass(frozen=True)
class Arm:
    up: Curve                # 손이 어깨 관절보다 높은 거리
    yaw: Curve               # 어깨에서 손이 있는 쪽
    reach: Curve             # 팔 길이에 대한 비율
    elbow: Curve = 0.0       # 팔꿈치가 처진 자리에서 어깨와 손을 잇는 축 둘레로 돈 각도
    blade_yaw: Curve | None = None     # 없으면 빈손(또는 방패)
    blade_pitch: Curve = 0.0
    roll: Curve = 0.0        # 무기의 넓적한 면이 수평에서 기운 각도. 무기가 빠를 때 날이 앞을 보고, 느릴 때 손목이 편한 쪽으로 돌린다
    shoulder: tuple[Curve, Curve] = (0.0, 0.0)  # 어깨가 앞으로, 위로 나온 각도


@dataclass(frozen=True)
class Foot:
    """나아가면서 도는 동안의 한 발. 디딘 앞꿈치는 땅의 한 점에 붙어 있고, 몸이 나아간 만큼 뒤로 밀려난다."""
    lands: float             # 땅에 닿는 순간
    stays: float             # 디딘 동안의 몫
    spot: tuple[float, float]  # 디딤의 가운데 자리. 골반에서 나아가는 쪽의 오른쪽과 앞으로 잰다
    around: float            # 든 발이 몸을 돌아 오른쪽으로 벌어지는 거리
    toes: Curve              # 발끝이 골반에 대해 돌아간 각도. 양수면 왼쪽


@dataclass(frozen=True)
class Stride:
    length: float            # 한 바퀴 도는 동안 나아가는 거리
    right: Foot
    left: Foot
    sway: tuple[float, float]  # 골반이 나아가는 쪽의 오른쪽으로 치우치는 거리와 그 순간


@dataclass(frozen=True)
class Travel:
    """클립 하나의 이동. 팔과 몸통은 어느 쪽으로 가든 같아서 이동 클립이 섞여도 무기의 길이 흔들리지 않는다."""
    heading: float = 0.0     # 나아가는 쪽이 캐릭터의 앞에서 왼쪽으로 돌아간 각도
    pace: float = 0.0        # 0이면 서 있을 때, 1이면 앞으로 달릴 때의 보폭
    drop: float = 0.0        # 골반을 더 낮추는 거리


@dataclass(frozen=True)
class Design:
    base: tuple[str, int]    # 무기를 쥔 손 모양을 얻을 바닐라 클립과 프레임
    hips: Curve              # 골반이 돌아간 각도. 가슴은 고르게 돌고 그 아래에서 골반이 앞서거니 뒤서거니 한다
    chest: Curve             # 가슴이 돌아간 각도. 음수면 오른쪽
    face: Curve
    right: Arm
    left: Arm | None         # 없으면 왼손도 같은 손잡이를 쥔다
    height: Curve            # 골반 높이. 서 있을 때에 대한 비율
    # 제자리에서 돌 때도 나아가듯 넓게 딛는다. 발목, 무릎, 앞꿈치가 벌어진 거리를 원작에 맞췄다. 그 대신 디딘 앞꿈치가 한 바퀴에 17~37 미끄러진다.
    stand: Stride
    run: Stride
    into: tuple[float, float]  # 몸이 어디를 보든 나아가는 쪽으로 기운 각도. 골반과 가슴
    lean_side: float         # 몸을 따라 도는 기울기. 양수면 오른손 무기 쪽
    left_shoulder: tuple[Curve, Curve] = (10.0, 5.0)  # 왼손도 쥐는 자세에서 왼 어깨가 나온 각도
    left_elbow: Curve = 0.0
    left_spin: Curve = 0.0   # 왼손이 바닐라에서 쥐던 자리에서 자루 둘레로 돈 각도. 바닐라의 두 손 공격도 150도까지 고쳐 쥔다
    left_slide: Curve = 0.0  # 거기서 날 쪽으로 옮긴 거리
    left_base: tuple[str, int] | None = None  # 왼손도 쥐는 자세에서 왼손의 모양과 쥔 자리를 얻을 클립과 프레임. 없으면 base
    # 자루를 손안에서 반 바퀴 돌려 쥔다. 전투 도끼는 거의 모두 한쪽에만 날이 있어, 그대로 쥐면 이 자세에서는 등이 앞선다. 자루가 둥글어 쥔 손은 그대로다.
    turned_haft: bool = False
    aside: tuple[Foot, Foot] | None = None  # 뒤와 오른쪽으로 갈 때의 오른발과 왼발. 골반이 크게 틀어지는 자세는 앞으로 가는 발로는 다리가 닿지 않는다


DESIGNS = {
    "one_hand": Design(
        base=("1hm_idle.hkx", 0),
        hips=(-5, -8, -5, -1, 3, 7, 7, 2),
        chest=-48,
        face=4,
        right=Arm(up=(-10, -8, -10, -7, -5, -3, -8, -10),
                  yaw=(35, 36, 37, 38, 36, 36, 36, 36),
                  reach=0.96,
                  elbow=(-4, -2, -3, 0, 2, -1, -7, -7),
                  blade_yaw=(-11, -11, -11, -12, -12, -11, -11, -10),
                  blade_pitch=(4, 3, 3, 5, 5, 6, 6, 6),
                  roll=(2, 0, 1, 5, 5, 1, -4, -3),
                  shoulder=((23, 22, 22, 23, 23, 23, 24, 24), (35, 36, 37, 36, 34, 35, 35, 34))),
        left=None,
        height=(0.92, 0.93, 0.94, 0.95, 0.96, 0.95, 0.93, 0.92),
        into=(5.0, 5.0),
        lean_side=7.0,
        left_shoulder=((31, 30, 30, 31, 31, 31, 31, 31), (27, 27, 26, 26, 27, 26, 25, 25)),
        left_elbow=(58, 66, 62, 56, 66, 74, 62, 50),
        left_spin=(107, 107, 108, 108, 107, 108, 109, 108),
        left_slide=0,
        left_base=("2hm_attackpowerright.hkx", 16),
        stand=Stride(length=32, sway=(3, 0.42),
                     right=Foot(lands=0.24, stays=0.51, spot=(9, -7), around=5, toes=(-60, -60, -49, -5, -7, -40, -59, -60)),
                     left=Foot(lands=0.69, stays=0.66, spot=(-8, -5), around=32, toes=(42, 36, 27, 6, -3, 9, 7, 14))),
        run=Stride(length=100, sway=(3, 0.42),
                   right=Foot(lands=0.33, stays=0.36, spot=(4, -8), around=10, toes=-47),
                   left=Foot(lands=0.75, stays=0.61, spot=(-4, -5), around=20, toes=20))),
    "dual": Design(
        base=("dw1hm1hmidle.hkx", 0),
        hips=(2, -20, -38, -37, -2, 25, 43, 25),
        chest=(65, 62, 65, 62, 62, 70, 80, 74),
        face=(30, 40, 65, 85, 95, 85, 65, 40),
        right=Arm(up=(-1, -14, -19, -2, 17, 25, 19, 3),
                  yaw=(111, 120, 124, 101, 75, 71, 90, 119),
                  reach=(0.95, 0.86, 0.74, 0.57, 0.66, 0.73, 0.79, 0.94),
                  elbow=(-99, -78, -59, -58, -41, -12, 11, -51),
                  blade_yaw=(143, 227, 207, 224, 219, 212, 315, 496),
                  blade_pitch=(-6, 10, 26, 22, 3, -4, 22, 24),
                  roll=(-167, -175, -171, -180, -249, -326, -336, -413),
                  shoulder=((3, 1, -7, -8, 2, 10, 2, 2), (30, 28, 13, 17, 19, 19, 18, 27))),
        left=Arm(up=(21, 21, 10, 4, -10, -3, 6, 16),
                 yaw=(192, 179, 206, 256, 264, 265, 257, 225),
                 reach=(0.61, 0.67, 0.75, 0.93, 0.95, 0.78, 0.56, 0.56),
                 elbow=(39, 74, 81, 68, 63, -8, 4, 6),
                 blade_yaw=(-6, 44, 107, 187, 251, 338, 391, 378),
                 blade_pitch=(-15, 4, 4, 21, 27, 22, 20, 7),
                 roll=(37, 15, -2, 8, -131, -193, -241, -291),
                 shoulder=((7, 8, 4, 8, 12, -6, -13, -3), (34, 40, 41, 40, 40, 36, 33, 26))),
        height=(0.94, 0.95, 0.96, 0.95, 0.94, 0.92, 0.92, 0.93),
        into=(3.0, 15.0),
        lean_side=5.0,
        stand=Stride(length=50, sway=(3, 0.2),
                     right=Foot(lands=0.22, stays=0.51, spot=(0, 0), around=6, toes=(-12, 2, 37, 16, -20, -37, -27, -18)),
                     left=Foot(lands=0.64, stays=0.66, spot=(-7, 2), around=20, toes=(13, 23, 49, 51, 36, 25, 16, 20))),
        run=Stride(length=100, sway=(3, 0.2),
                   right=Foot(lands=0.32, stays=0.36, spot=(-4, 1), around=14, toes=(-38, -26, -14, -12, -26, -33, -38, -38)),
                   left=Foot(lands=0.7, stays=0.58, spot=(-5, 2), around=18, toes=(9, 30, 60, 60, 60, 60, 16, 3))),
        aside=(Foot(lands=0.32, stays=0.36, spot=(-3, 1), around=12, toes=(-13, -23, -32, -34, -23, -17, -13, -13)),
               Foot(lands=0.79, stays=0.45, spot=(-3, 0), around=14, toes=(-5, -1, 4, 4, 4, 4, -4, -7)))),
    "greatsword": Design(
        base=("2hm_attackpowerright.hkx", 16),
        hips=(20, 3, -14, -26, -28, -8, 21, 32),
        chest=(-24, -19, -18, -20, -24, -28, -29, -32),
        face=(20, -12, -35, -40, -28, -3, 20, 32),
        right=Arm(up=(3, -2, -6, 0, 10, 16, 25, 11),
                  yaw=(58, 67, 92, 77, 92, 109, 107, 70),
                  reach=(0.54, 0.88, 0.97, 0.97, 0.97, 0.96, 0.86, 0.59),
                  elbow=(3, 5, -18, -125, -110, -95, -53, -46),
                  blade_yaw=(-80, -3, 67, 103, 147, 179, 266, 305),
                  blade_pitch=(18, 10, 15, 18, 8, 4, 9, 2),
                  roll=(33, -3, -12, -146, -187, -177, -188, -225),
                  shoulder=((-5, 0, 42, 10, 17, 30, 34, 20), (35, 40, 42, 40, 24, 33, 29, 16))),
        left=None,
        height=(0.92, 0.93, 0.95, 0.95, 0.95, 0.95, 0.93, 0.92),
        into=(3.0, 13.0),
        lean_side=6.0,
        left_shoulder=((20, 13, -8, 43, 41, 24, 29, 22), (25, 24, 34, 19, 15, 26, 24, 16)),
        left_elbow=(77, 73, 60, 20, -3, -10, 34, 73),
        left_spin=(114, 101, 71, 113, 99, 54, 57, 93),
        left_slide=(0, 0, 3, 3, 2, 3, 2, 0),
        stand=Stride(length=50, sway=(4.5, 0.4),
                     right=Foot(lands=0.37, stays=0.47, spot=(3, -3), around=9, toes=(-60, -54, -45, -39, -31, -44, -60, -60)),
                     left=Foot(lands=0.82, stays=0.55, spot=(-3, 3), around=23, toes=(-12, -10, 10, 33, 53, 56, 38, 11))),
        run=Stride(length=100, sway=(4.5, 0.4),
                   right=Foot(lands=0.38, stays=0.36, spot=(2, -2), around=10, toes=-60),
                   left=Foot(lands=0.84, stays=0.5, spot=(-1, 2), around=22, toes=(-36, -43, -21, 9, 46, 50, 35, 1)))),
    "heavy": Design(
        base=("2hw_attackpowerforward.hkx", 1),
        hips=(23, 0, -20, -27, -20, -5, 16, 34),
        chest=(-6, -12, -41, -72, -70, -63, -48, -19),
        face=(7, -25, -55, -75, -80, -50, 5, 25),
        turned_haft=True,
        right=Arm(up=(-3, -6, -1, 21, 33, 27, 19, 7),
                  yaw=(86, 89, 62, 52, 30, 24, 42, 67),
                  reach=(0.6, 0.93, 0.95, 0.95, 0.95, 0.78, 0.57, 0.49),
                  elbow=(11, -10, -123, -58, -30, -5, -34, -27),
                  blade_yaw=(-66, 48, 98, 168, 203, 225, 258, 308),
                  blade_pitch=(1, 18, 13, 11, -6, -14, -8, 3),
                  roll=(19, -7, -147, -185, -217, -211, -190, -212),
                  shoulder=((3, 38, 14, 9, 15, 22, 16, 21), (24, 42, 42, 41, 42, 41, 32, 14))),
        left=None,
        height=(0.83, 0.88, 0.93, 0.95, 0.91, 0.86, 0.82, 0.8),
        into=(12.0, 22.0),
        lean_side=9.0,
        left_shoulder=((27, 6, 36, 20, 16, 20, 22, 29), (32, 28, 33, 34, 35, 20, -3, 14)),
        left_elbow=(94, 50, 0, 9, 45, 51, 69, 71),
        left_spin=(70, 55, 80, 51, 40, 43, 38, 51),
        left_slide=(15, 18, 18, 16, 14, 15, 10, 13),
        stand=Stride(length=54, sway=(5, 0.47),
                     right=Foot(lands=0.30, stays=0.66, spot=(12, -5), around=-13, toes=(-60, -60, -60, -36, 7, -18, -35, -53)),
                     left=Foot(lands=0.74, stays=0.57, spot=(-22, 5), around=46, toes=(-3, -8, -16, -20, 9, 39, 32, 25))),
        run=Stride(length=110, sway=(5, 0.47),
                   right=Foot(lands=0.36, stays=0.56, spot=(-2, -6), around=7, toes=(-60, -60, -60, -36, -9, -27, -56, -60)),
                   left=Foot(lands=0.77, stays=0.51, spot=(-14, 5), around=26, toes=(8, -7, 7, 24, 33, 33, 30, 19))),
        aside=(Foot(lands=0.34, stays=0.6, spot=(-2, -4), around=9, toes=(-42, -42, -42, -38, -35, -37, -41, -42)),
               Foot(lands=0.86, stays=0.36, spot=(-10, 2), around=20, toes=(-22, -28, -22, -16, -12, -12, -13, -18)))),
}
# 왼손에 방패, 횃불, 주문을 들면 자루를 쥘 수 없다. 같은 높이에서 칼 반대쪽으로 벌려 방패가 칼과 팔에 닿지 않게 한다.
DESIGNS["one_hand_apart"] = replace(DESIGNS["one_hand"], left=Arm(up=-6, yaw=105, reach=0.9, elbow=30, shoulder=(25, 28)), left_base=None)

STEP_LIFT = 6.0
LANDING, PUSH_OFF = 5.0, 30.0  # 디딘 발이 땅에 닿는 순간과 떠나는 순간에 뒤꿈치가 들린 각도
KNEE_SHARE = 0.6             # 발끝이 골반에서 돌아간 각도 가운데 무릎이 따라가는 몫
FACE_DOWN = 6.0              # 얼굴을 숙이는 각도
NECK_SHARE = 0.65            # 가슴에서 얼굴까지의 회전 가운데 목이 맡는 몫. 나머지는 머리가 돈다


def direction(yaw: float, pitch: float) -> np.ndarray:
    y, p = np.radians(yaw), np.radians(pitch)
    return np.array([np.cos(y) * np.cos(p), np.sin(y) * np.cos(p), np.sin(p)])


def solve(rig: Rig, bones, target, pole, hinge: float) -> float:
    """두 마디를 목표에 닿게 한다. 스카이림 뼈대에서 마디의 길이 방향은 로컬 +Z이고,
    굽는 축은 팔꿈치가 로컬 -X, 무릎이 +X다(바닐라 클립에서 잰 값)."""
    upper, lower, end = bones
    points, _ = rig.world()
    root = points[upper]
    a, b = np.linalg.norm(points[lower] - root), np.linalg.norm(points[end] - points[lower])
    delta = np.asarray(target, float) - root
    reach = np.linalg.norm(delta)
    if not abs(a - b) < reach < 0.985 * (a + b):
        raise ValueError(f"{rig.sk.names[end]}이(가) 닿지 않습니다({reach:.1f}/{a + b:.1f})")
    along = delta / reach
    pole = np.asarray(pole, float)
    bend = unit(pole - along * np.dot(pole, along))
    x = (a * a + reach * reach - b * b) / (2 * reach)
    joint = root + along * x + bend * np.sqrt(a * a - x * x)
    for bone, start, stop in ((upper, root, joint), (lower, joint, np.asarray(target, float))):
        z = unit(stop - start)
        normal = unit(np.cross(joint - root, target - joint)) * hinge
        rig.set_world_rotation(bone, quat_from_axes(normal, np.cross(z, normal), z))
    return float(reach / (a + b))


def share_roll(rig: Rig, side: str) -> float:
    """손의 비틀림을 팔뚝의 비틀림 뼈에 나눈다. 바닐라에서 잰 비율은 1과 0.5다."""
    sk = rig.sk
    hand = sk.idx(f"{side} Hand")
    z = np.array([0.0, 0.0, 1.0])
    # 비틀림 = 팔뚝 기준 손 회전에서 길이 축 성분만 남긴 것.
    rel = qmul(rig.lq[hand], qconj(sk.ref_q[hand]))
    roll = 2 * np.arctan2(rel[2], rel[3])
    roll = (roll + np.pi) % (2 * np.pi) - np.pi
    for name, part in (("ForearmTwist1", 1.0), ("ForearmTwist2", 0.5)):
        bone = sk.idx(f"{side} {name}")
        rig.lq[bone] = qnorm(qmul(qaxis(z, roll * part), sk.ref_q[bone]))
    return float(np.degrees(roll))


def share_upper(rig: Rig, side: str) -> float:
    """위팔이 제 길이 축으로 비틀린 만큼을 보조 뼈 둘이 되돌려 어깨 살이 통째로 비틀리지 않게 한다.
    바닐라 공격에서 첫 뼈는 전부 되돌리고, 그 자식인 둘째 뼈는 절반을 다시 준다. 어깨 살은 0, 위팔 가운데는 절반을 따라간다."""
    sk = rig.sk
    upper = sk.idx(f"{side} UpperArm")
    rel = qmul(qconj(sk.ref_q[upper]), rig.lq[upper])
    twist = 2 * np.arctan2(rel[2], rel[3])
    twist = (twist + np.pi) % (2 * np.pi) - np.pi
    first, second = (sk.idx(f"{side} UpperarmTwist{i}") for i in (1, 2))
    rig.lq[first] = qnorm(qmul(qaxis(UP, -twist), sk.ref_q[first]))
    rig.lq[second] = qnorm(qmul(sk.ref_q[second], qaxis(RIGHT, twist / 2)))  # 이 두 뼈의 길이 방향은 로컬 +X다
    return float(np.degrees(twist))


def wrist_bend(rig: Rig, side: str) -> float:
    """손가락 뿌리 방향과 팔뚝 방향이 벌어진 각도."""
    sk = rig.sk
    hand = sk.idx(f"{side} Hand")
    points, rotations = rig.world()
    fingers = qrot(rotations[hand], unit(sk.ref_t[sk.idx(f"{side} Finger20")]))
    along = unit(points[hand] - points[sk.idx(f"{side} Forearm")])
    return float(np.degrees(np.arccos(np.clip(np.dot(fingers, along), -1, 1))))


def hold(rig: Rig, side: str, node: int, blade: np.ndarray, roll: float) -> tuple[float, float]:
    """무기의 날 방향(로컬 +Y)을 blade로 맞추고, 넓적한 면은 위를 보다가 roll만큼 돌린다."""
    hand = rig.sk.idx(f"{side} Hand")
    flat = qrot(qaxis(blade, np.radians(roll)), unit(UP - blade * np.dot(UP, blade)))
    rig.set_world_rotation(hand, qmul(quat_from_axes(np.cross(blade, flat), blade, flat), qconj(rig.lq[node])))
    return share_roll(rig, side), wrist_bend(rig, side)


def between(stand: Curve, run: Curve, pace: float) -> Curve:
    a, b = (np.broadcast_to(c, 8) if isinstance(stand, tuple) or isinstance(run, tuple) else np.array([c]) for c in (stand, run))
    mixed = tuple(((1 - pace) * a + pace * b).tolist())
    return mixed if len(mixed) > 1 else mixed[0]


def stride_for(design: Design, travel: Travel) -> Stride:
    """서 있을 때와 달릴 때 사이의 걸음."""
    pace = travel.pace

    def mix(a: float, b: float) -> float:
        return (1 - pace) * a + pace * b

    def foot(a: Foot, b: Foot) -> Foot:
        return Foot(mix(a.lands, b.lands), mix(a.stays, b.stays), (mix(a.spot[0], b.spot[0]), mix(a.spot[1], b.spot[1])),
                    mix(a.around, b.around), between(a.toes, b.toes, pace))

    stand, run = design.stand, design.run
    if design.aside and 135 <= travel.heading <= 270:
        stand, run = (replace(gait, right=design.aside[0], left=design.aside[1]) for gait in (stand, run))
    return Stride(mix(stand.length, run.length), foot(stand.right, run.right), foot(stand.left, run.left),
                  (mix(stand.sway[0], run.sway[0]), mix(stand.sway[1], run.sway[1])))


def step_on(foot: Foot, length: float, moved: float) -> tuple[np.ndarray, float, float]:
    """앞꿈치의 자리(나아가는 쪽 기준), 든 정도, 뒤꿈치가 들린 각도."""
    t, (side, front) = (moved - foot.lands) % 1.0, foot.spot
    ahead, behind = front + length * foot.stays / 2, front - length * foot.stays / 2
    if t < foot.stays:
        done = t / foot.stays
        # 몸이 앞서 나가면 뒤꿈치부터 떨어진다.
        return np.array([side, ahead - length * t, 0.0]), 0.0, LANDING + (PUSH_OFF - LANDING) * done ** 3
    u = (t - foot.stays) / (1 - foot.stays)
    # 땅을 떠날 때와 닿을 때의 속도가 땅의 속도와 같아야 발이 튀지 않는다.
    drift = -length * (1 - foot.stays)
    y = (2 * u**3 - 3 * u**2 + 1) * behind + (u**3 - 2 * u**2 + u) * drift + (3 * u**2 - 2 * u**3) * ahead + (u**3 - u**2) * drift
    lift = np.sin(np.pi * u) ** 2
    return np.array([side + foot.around * lift, y, 0.0]), lift, PUSH_OFF + (LANDING - PUSH_OFF) * u * u * (3 - 2 * u)


def body(sk: Skeleton, grip: tuple[np.ndarray, np.ndarray], left_grip: tuple[np.ndarray, np.ndarray], design: Design,
         phase: float, travel: Travel) -> tuple[Rig, dict]:
    """팔을 뺀 온몸. 발, 골반, 가슴, 얼굴이다."""
    rig = Rig(sk, sk.ref_t, sk.ref_q)
    # 손가락과 무기 자리만 바닐라 클립에서 가져온다.
    fingers = {side: [i for i, name in enumerate(sk.names) if f"{side} Finger" in name] for side in "LR"}
    nodes = [sk.index[n] for n in ("Weapon", "Shield", "AnimObjectL", "AnimObjectR")]
    for held, (t, q) in ((fingers["R"] + nodes, grip), (fingers["L"], left_grip)):
        rig.lt[held], rig.lq[held] = t[held], q[held]
    rest, rest_q = rig.world()
    pelvis = sk.idx("Pelvis")
    # 나아가는 쪽. 몸이 돈 만큼 거꾸로 돌면 세상에서는 늘 같은 쪽이다.
    along = np.array([np.sin(2 * np.pi * phase), np.cos(2 * np.pi * phase), 0.0])
    report = {}

    def lean(angle: float):
        return qaxis(np.cross(UP, along), np.radians(angle))

    moved = phase - travel.heading / 360  # 나아가는 쪽을 보는 순간이 0이다
    unturn = qaxis(UP, -2 * np.pi * moved)
    stride = stride_for(design, travel)
    sway, when = stride.sway
    rig.lt[sk.idx("COM")] += qrot(unturn, RIGHT * sway * np.cos(2 * np.pi * (moved - when)))
    rig.lt[sk.idx("COM")][2] += rest[pelvis][2] * (at(design.height, phase) - 1) - travel.drop
    hips = at(design.hips, phase)
    # 이 뼈대에서 척추는 골반의 자식이 아니라 형제다. 함께 돌리지 않으면 가슴이 골반과 반대로 돈다.
    for bone in (pelvis, sk.idx("Spine")):
        rig.rotate_world(bone, qmul(lean(design.into[0]), qmul(qaxis(UP, np.radians(hips)), qaxis(RIGHT, np.radians(-4)))))

    # 발: 디딘 발은 앞꿈치로 돌며 몸의 회전을 거슬러 남고, 든 발은 앞질러 다음 자리로 간다.
    for side, foot in (("R", stride.right), ("L", stride.left)):
        ankle, toe = sk.idx(f"{side} Foot"), sk.idx(f"{side} Toe0")
        ball, lift, heel = step_on(foot, stride.length, moved)
        out = at(foot.toes, moved)
        ahead = rest[toe] - rest[ankle]
        facing = qaxis(UP, np.radians(hips + out) - np.arctan2(-ahead[0], ahead[1]))
        toes = qrot(facing, [ahead[0], ahead[1], 0.0])
        turned = qmul(qaxis(np.cross(UP, toes), np.radians(heel)), qmul(facing, rest_q[ankle]))
        at_ankle = qrot(unturn, ball) - qrot(turned, sk.ref_t[toe])
        at_ankle[2] = rest[toe][2] - qrot(turned, sk.ref_t[toe])[2] + lift * STEP_LIFT
        knee = qrot(qaxis(UP, np.radians(hips + out * KNEE_SHARE)), FORWARD)
        report[f"{side} leg"] = solve(rig, tuple(sk.idx(f"{side} {n}") for n in ("Thigh", "Calf", "Foot")), at_ankle, knee, 1.0)
        rig.set_world_rotation(ankle, turned)
        rig.set_world_rotation(toe, qmul(qaxis(np.cross(UP, toes), np.radians(18 * lift)), qmul(facing, rest_q[toe])))
        report[f"{side} toe height"] = float(rig.world()[0][toe][2] - rest[toe][2])

    # 몸통: 골반에서 가슴까지 비틀림과 기울기를 세 마디에 나눈다. 비틀림은 기운 골반의 축을 따라 준다.
    twist, trunk = at(design.chest, phase) - hips, qrot(qmul(rig.world()[1][pelvis], qconj(rest_q[pelvis])), UP)
    for name, share in (("Spine", 0.2), ("Spine1", 0.4), ("Spine2", 0.4)):
        rig.rotate_world(sk.idx(name), qaxis(trunk, np.radians(twist * share)))
    # 기울기는 다 비튼 뒤에 준다. 번갈아 주면 뒤 마디의 비틀림이 앞 마디에 준 기울기까지 돌려 버린다.
    for name, bend in (("Spine", 0.45), ("Spine1", 0.3), ("Spine2", 0.25)):
        rig.rotate_world(sk.idx(name), qaxis(RIGHT, np.radians(4 * bend)))  # 골반이 뒤로 기운 만큼 허리에서 세운다
        rig.rotate_world(sk.idx(name), lean((design.into[1] - design.into[0]) * bend))
        rig.rotate_world(sk.idx(name), qaxis(FORWARD, np.radians(design.lean_side * bend)))
    # 목: 가슴에서 얼굴까지의 회전을 목과 머리에 나눠, 목만 앞으로 빠지지 않게 한다.
    head, neck, chest = (sk.idx(n) for n in ("Head", "Neck", "Spine2"))
    trunk = qmul(rig.world()[1][chest], qconj(rest_q[chest]))
    face = qmul(qaxis(UP, np.radians(at(design.face, phase))), qaxis(RIGHT, np.radians(-FACE_DOWN)))
    rig.set_world_rotation(neck, qmul(qslerp(trunk, face, NECK_SHARE), rest_q[neck]))
    rig.set_world_rotation(head, qmul(face, rest_q[head]))
    report["pelvis"] = float(rig.world()[0][pelvis][2] / rest[pelvis][2])
    return rig, report


def bring_shoulder(rig: Rig, side: str, forward: float, up: float) -> None:
    sk = rig.sk
    chest, turn = sk.idx("Spine2"), 1.0 if side == "R" else -1.0
    frame = qmul(rig.world()[1][chest], qconj(world_pose(sk.parents, sk.ref_t, sk.ref_q)[1][chest]))
    for axis, angle in ((UP, forward * turn), (FORWARD, -up * turn)):
        rig.rotate_world(sk.idx(f"{side} Clavicle"), qaxis(qrot(frame, axis), np.radians(angle)))


def reach_out(rig: Rig, side: str, target: np.ndarray, elbow: float) -> float:
    """손을 target에 두고, 팔꿈치는 처진 자리에서 elbow만큼 돌린다."""
    bones = tuple(rig.sk.idx(f"{side} {n}") for n in ("UpperArm", "Forearm", "Hand"))
    along = unit(target - rig.world()[0][bones[0]])
    return solve(rig, bones, target, qrot(qaxis(along, np.radians(elbow)), -UP), -1.0)


def left_on_handle(rig: Rig, grip: tuple[np.ndarray, np.ndarray], spin: float, slide: float) -> tuple[np.ndarray, np.ndarray]:
    """왼손은 바닐라에서 쥐던 모양 그대로 자루를 감싼 채 자루 둘레로 돌고 자루를 따라 옮긴다. 자루가 둥글어 쥔 모양은 그대로다."""
    weapon, left = rig.sk.index["Weapon"], rig.sk.idx("L Hand")
    base_p, base_w = world_pose(rig.sk.parents, *grip)
    points, rotations = rig.world()
    handle = qrot(rotations[weapon], FORWARD)
    around = qmul(qaxis(handle, np.radians(spin)), qmul(rotations[weapon], qconj(base_w[weapon])))
    return points[weapon] + qrot(around, base_p[left] - base_p[weapon]) + slide * handle, qmul(around, base_w[left])


def pose(sk: Skeleton, grip: tuple[np.ndarray, np.ndarray], left_grip: tuple[np.ndarray, np.ndarray], design: Design, phase: float,
         travel: Travel):
    rig, report = body(sk, grip, left_grip, design, phase, travel)
    for side, arm in (("R", design.right), ("L", design.left)):
        if arm is None:
            bring_shoulder(rig, "L", *(at(c, phase) for c in design.left_shoulder))
            target, turn = left_on_handle(rig, left_grip, at(design.left_spin, phase), at(design.left_slide, phase))
            report["L arm"] = reach_out(rig, "L", target, at(design.left_elbow, phase))
            report["L upper"] = share_upper(rig, "L")
            rig.set_world_rotation(sk.idx("L Hand"), turn)
            report["L roll"], report["L wrist"] = share_roll(rig, "L"), wrist_bend(rig, "L")
            continue
        bring_shoulder(rig, side, *(at(c, phase) for c in arm.shoulder))
        upper, fore, hand = (sk.idx(f"{side} {n}") for n in ("UpperArm", "Forearm", "Hand"))
        length = np.linalg.norm(sk.ref_t[fore]) + np.linalg.norm(sk.ref_t[hand])
        reach, up = at(arm.reach, phase), at(arm.up, phase)
        target = rig.world()[0][upper] + reach * length * direction(at(arm.yaw, phase), np.degrees(np.arcsin(up / (reach * length))))
        report[f"{side} arm"] = reach_out(rig, side, target, at(arm.elbow, phase))
        report[f"{side} upper"] = share_upper(rig, side)
        if arm.blade_yaw is None:
            # 빈손은 팔뚝을 따라 편다. 엄지가 위로 오게 비틀림은 두지 않는다.
            rig.set_world_rotation(hand, qmul(rig.world()[1][fore], sk.ref_q[hand]))
            report[f"{side} roll"], report[f"{side} wrist"] = share_roll(rig, side), 0.0
            continue
        node = sk.index["Weapon" if side == "R" else "Shield"]
        blade = direction(at(arm.blade_yaw, phase), at(arm.blade_pitch, phase))
        report[f"{side} roll"], report[f"{side} wrist"] = hold(rig, side, node, blade, at(arm.roll, phase))
    if design.turned_haft:
        weapon = sk.index["Weapon"]
        rig.lq[weapon] = qnorm(qmul(rig.lq[weapon], qaxis(FORWARD, np.pi)))
    return rig.lt, rig.lq, report


def grip_wrap(sk: Skeleton, translations, rotations) -> float:
    """왼손 손가락이 무기 자루를 감싼 각도. 손가락 뿌리에서 끝까지 자루 둘레로 돈 만큼이다."""
    points, world = world_pose(sk.parents, translations, rotations)
    weapon = sk.index["Weapon"]
    along = qrot(world[weapon], np.array([0.0, 1.0, 0.0]))

    def around(name: str) -> np.ndarray:
        offset = points[sk.idx(name)] - points[weapon]
        return offset - along * np.dot(offset, along)

    turned = 0.0
    for finger in "1234":
        joints = [around(f"L Finger{finger}{joint}") for joint in "012"]
        for a, b in zip(joints, joints[1:]):
            turned += np.degrees(np.arctan2(np.dot(np.cross(a, b), along), np.dot(a, b)))
    return abs(turned) / 4


# 넘으면 관절이 꺾여 보이는 한계. 바닐라의 근접 공격 클립은 팔뚝의 비틀림을 110도, 손목을 오른쪽 83도와 왼쪽 74도까지 쓴다.
# 위팔의 비틀림은 바닐라의 두 손 공격과 쌍수 공격 넷 가운데 셋이 102도 안에 있고, 가장 큰 것은 146도다.
LIMITS = {"wrist": 70.0, "roll": 110.0, "upper": 110.0}
# 바닐라가 두 손으로 자루를 쥔 프레임은 85~120도다. 공격 도중 왼손을 고쳐 쥐는 프레임은 43~49도이고, 거기서 손 모양을 얻으면 자루가 손을 뚫는다.
LEAST_WRAP = 80.0
# 바닐라가 왼손으로 쥐는 가장 뒤쪽 자리. 무기 노드에서 자루 끝 쪽으로 잰 거리다. 더 가면 무기에 따라 자루를 벗어나 허공을 쥔다.
# 한손 무기의 자루는 11(도끼)~14(흑단 검)에서 끝난다.
HANDLE_END = {"1hm": 12.5, "2hm": 13.0, "2hw": 32.0}
# 디딘 앞꿈치가 몸에 대해 움직인 거리가 이웃한 프레임 사이에 달라지는 한계. 넘으면 발이 튀어 보인다.
FOOT_JERK = 6.0
LONGEST_LEG, MOST_DROP = 0.965, 6.0  # 고관절에서 발목까지의 거리가 다리 길이에서 차지하는 몫의 한계와, 그 안에 들게 골반을 낮추는 한계
# 무기가 날에서 30도 안쪽으로 베고 지나가는 길의 몫. 이보다 적으면 넓은 면으로 공기를 미는 것처럼 보인다. 원작은 한손이 1.0, 나머지가 0.39~0.53이다.
LEAST_EDGE = 0.6
BLADE_LENGTH = (70.0, 100.0)  # 손잡이에서 칼끝까지, 한손과 양손. CycloneShow.h의 BladeLength와 같다


def edge_share(origins: np.ndarray, turns: np.ndarray, length: float) -> float:
    """몸의 회전까지 더해 무기가 지나는 길 가운데 날(노드의 X축)이 나아가는 쪽에서 30도 안에 있는 몫."""
    points = origins + np.array([qrot(q, FORWARD) for q in turns]) * length * 0.8
    turn = 2 * np.pi / len(points)
    path = (np.roll(points, -1, axis=0) - np.roll(points, 1, axis=0)) / 2 + turn * np.cross(UP, points)
    along, across = (np.array([np.dot(v, qrot(q, axis)) for v, q in zip(path, turns)]) for axis in (RIGHT, UP))
    speed = np.linalg.norm(path, axis=1)
    return float(speed[np.abs(across) < np.tan(np.radians(30)) * np.abs(along)].sum() / speed.sum())


def bend_knees(sk: Skeleton, grip: tuple[np.ndarray, np.ndarray], left_grip: tuple[np.ndarray, np.ndarray], design: Design, travel: Travel) -> Travel:
    """옆과 뒤로 갈 때는 골반이 돌아간 쪽과 딛는 쪽이 어긋나 다리가 모자랄 수 있다. 무릎이 펴지지 않을 만큼 골반을 낮춘다."""
    for drop in np.arange(0.0, MOST_DROP + 0.5, 0.5):
        lower = replace(travel, drop=float(drop))
        try:
            reports = [body(sk, grip, left_grip, design, f / FRAMES, lower)[1] for f in range(FRAMES)]
        except ValueError:
            continue
        if max(r[f"{s} leg"] for r in reports for s in "LR") <= LONGEST_LEG:
            return lower
    raise ValueError(f"골반을 {MOST_DROP:.0f} 낮춰도 다리가 닿지 않습니다.")


def bake(sk: Skeleton, vanilla: dict[str, Animation], design: Design, travel: Travel) -> tuple[Animation, dict]:
    left_base = design.left_base or design.base
    grip, left_grip = ((vanilla[clip].t[frame], vanilla[clip].q[frame]) for clip, frame in (design.base, left_base))
    travel = bend_knees(sk, grip, left_grip, design, travel)
    translations, rotations, reports = zip(*(pose(sk, grip, left_grip, design, f / FRAMES, travel) for f in range(FRAMES + 1)))
    rotations = np.array(rotations)
    for frame in range(1, len(rotations)):
        flips = np.sum(rotations[frame] * rotations[frame - 1], axis=1) < 0
        rotations[frame, flips] *= -1
    scales = np.broadcast_to(sk.ref_s, (FRAMES + 1, len(sk.names), 3))
    worst = {k: max((r[k] for r in reports), key=abs) for k in reports[0]} | {"drop": travel.drop}
    for key, value in worst.items():
        limit = LIMITS.get(key.split()[-1])
        if limit and abs(value) > limit:
            raise ValueError(f"{key} {value:.0f}도가 한계 {limit:.0f}도를 넘습니다.")
    low = min(r[f"{s} toe height"] for r in reports for s in "LR")
    if low < -0.6:
        raise ValueError(f"발끝이 땅을 {-low:.1f}만큼 뚫습니다.")
    if design.left is None:
        worst["grip"] = grip_wrap(sk, *left_grip)
        if worst["grip"] < LEAST_WRAP:
            raise ValueError(f"{left_base[0]} {left_base[1]}프레임의 왼손은 자루를 {worst['grip']:.0f}도만 감쌉니다.")
        weapon, down = sk.index["Weapon"], []
        for t, q in zip(translations, rotations):
            points, world = world_pose(sk.parents, t, q)
            down.append(np.dot(points[sk.idx("L Hand")] - points[weapon], qrot(world[weapon], -FORWARD)))
        worst["L hand down handle"] = float(max(down))
        if worst["L hand down handle"] > HANDLE_END[design.base[0][:3]]:
            raise ValueError(f"왼손이 자루를 벗어납니다({worst['L hand down handle']:.1f}).")
    clip = Animation(np.array(translations), rotations, scales, FRAMES / FPS, sk.names, [(0.0, TURN_MARK)])
    points = np.array([world_pose(sk.parents, t, q)[0] for t, q in zip(clip.t, clip.q)])
    if np.abs(points[0] - points[-1]).max() > 1e-6:
        raise ValueError("첫 프레임과 마지막 프레임이 이어지지 않습니다.")
    for side, node in (("R", "Weapon"), ("L", "Shield"))[:2 if design.left and design.left.blade_yaw is not None else 1]:
        weapon = sk.index[node]
        length = BLADE_LENGTH[design.base[0].startswith("2h")]
        turns = np.array([world_pose(sk.parents, clip.t[f], clip.q[f])[1][weapon] for f in range(FRAMES)])
        tips = points[:FRAMES, weapon] + np.array([qrot(q, FORWARD) for q in turns]) * length
        worst[f"{side} edge"] = edge_share(points[:FRAMES, weapon], turns, length)
        if worst[f"{side} edge"] < LEAST_EDGE:
            raise ValueError(f"{side} 무기가 길의 {worst[f'{side} edge']:.2f}만 날로 벱니다.")
        # 한 주기의 평균. plugin/src/core/CycloneShow.h의 BladeTipsOf에 옮긴다.
        worst[f"{side} tip angle"] = float(np.degrees(np.angle(np.exp(1j * np.arctan2(tips[:, 1], tips[:, 0])).mean())))
        worst[f"{side} tip up"] = float(tips[:, 2].mean())
        worst[f"{side} tip reach"] = float(np.hypot(tips[:, 0], tips[:, 1]).mean())
    stride = stride_for(design, travel)
    for side, foot in (("R", stride.right), ("L", stride.left)):
        start = foot.lands + travel.heading / 360
        frames = np.arange(np.ceil(start * FRAMES), np.floor((start + foot.stays) * FRAMES) + 1).astype(int) % FRAMES
        jerk = np.linalg.norm(np.diff(points[frames, sk.idx(f"{side} Toe0")], n=2, axis=0), axis=1).max()
        if jerk > FOOT_JERK:
            raise ValueError(f"{side} 디딘 발이 한 프레임에 {jerk:.1f}만큼 튑니다.")
    return clip, worst


# 앞으로 달리는 속도 290에 견줘 뒤로는 170, 걷기는 125로 간다. 보폭이 그 몫만큼 되는 자리다.
RUN_PACES = {0: 1.0, 45: 1.0, 90: 1.0, 135: 0.7, 180: 0.4, 225: 0.7, 270: 1.0, 315: 1.0}
WALK_PACE = 0.2
# 클립 이름의 끝과 그 이동. tools/package_oar.py의 source_clip이 이 이름을 찾는다.
TRAVELS = {"": Travel()} | {f"_run{h}": Travel(h, pace) for h, pace in RUN_PACES.items()} | {f"_walk{h}": Travel(h, WALK_PACE) for h in RUN_PACES}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("archive", "motion-gen", "hkxc", "out"):
        parser.add_argument(f"--{name}", required=True, type=Path)
    args = parser.parse_args()
    sys.path.append(str(args.motion_gen))
    from bsa_read import Bsa

    archive = Bsa(args.archive)
    sk = Skeleton(args.motion_gen / "data/skeleton.xml")
    args.out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out) as scratch:
        tmp = Path(scratch)
        for name, design in DESIGNS.items():
            source, source_xml, binary, decoded = (tmp / f for f in ("a.hkx", "a.xml", "b.hkx", "b.xml"))
            vanilla = {}
            for clip_name in {base[0] for base in (design.base, design.left_base) if base}:
                source.write_bytes(archive.read(f"{ANIMATIONS}/{clip_name}"))
                convert(args.hkxc, source, source_xml, "xml")
                vanilla[clip_name] = fit_to_skeleton(load_spline(str(source_xml)), sk)
            for suffix, travel in TRAVELS.items():
                try:
                    clip, worst = bake(sk, vanilla, design, travel)
                except ValueError as error:
                    raise ValueError(f"{name}{suffix}: {error}") from error
                xml = args.out / f"cyclone_{name}{suffix}.xml"
                clip.save_xml(xml)
                convert(args.hkxc, xml, binary, "amd64")
                convert(args.hkxc, binary, decoded, "xml")
                verify_transforms(clip, decoded)
                if TURN_MARK not in decoded.read_text(encoding="utf-8"):
                    raise ValueError("회전을 따라가게 하는 주석이 사라졌습니다.")
                binary.replace(xml.with_suffix(".hkx"))
                print(f"{name}{suffix}: " + ", ".join(f"{k} {v:.2f}" if abs(v) < 2 else f"{k} {v:.0f}" for k, v in worst.items()), flush=True)


if __name__ == "__main__":
    main()
