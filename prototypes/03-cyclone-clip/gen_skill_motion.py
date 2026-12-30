"""새 액티브 스킬의 캐릭터 동작을 만들어 HKX로 쓴다. 도약 강타(한손, 양손), 찢는 질주, 내장 적출의 연타, 바닥에 내던지기, 무기 치켜들기,
제자리 내려찍기, 크게 휘두르기다.

회오리바람과 같은 방식으로 쓴다. 서 있거나 걷고 달리는 클립을 OAR이 이 클립으로 바꾸고, DLL이 스킬의 진행에 맞춰 클립의 시간을 넘긴다
(plugin/src/runtime/SkillMotion.cpp). 엔진의 공격 상태에 들어가지 않으므로 타격 주석을 넣지 않는다. 피해는 스킬 코드가 준다.
위로 뛰고 앞으로 나가는 거리도 DLL이 몸을 옮겨 만든다. 클립은 제자리에서 취하는 자세만 담는다.

아래 표의 값은 모두 새로 정한 것이다. 길이 단위와 기준은 gen_cyclone_loop.py와 같다. 손은 어깨에서 잰 높이와 쪽(오른쪽 0도, 앞 90도, 왼쪽 180도),
발은 앞꿈치의 자리다. 골반, 가슴, 팔의 순서로 조금씩 늦게 움직이도록 시각을 어긋나게 적었다. 바닐라 클립에서는 손가락이 자루를 쥔 모양과
손에 대한 무기의 위치만 얻는다. 그 값이 결과에 들어가므로 만든 파일은 저장소에 넣지 않는다(out/은 .gitignore).
팔꿈치의 처짐과 날의 돌림은 적지 않는다. 손목과 팔뚝이 덜 꺾이면서 이웃한 프레임에서 이어지는 값을 찾아 쓴다.

사용:
  python gen_skill_motion.py --archive "<Data>/Skyrim - Animations.bsa" --motion-gen <motion_gen> --hkxc <hkxc.exe> --out out
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass, field
from pathlib import Path
import sys
import tempfile

import numpy as np

from gen_cyclone import Rig, quat_from_axes, unit
from gen_cyclone_loop import (ANIMATIONS, FORWARD, RIGHT, UP, bring_shoulder, direction, left_on_handle, reach_out,
                              share_roll, share_upper, solve, wrist_bend)
from gen_rain_release import convert, verify_transforms
from hkxanim import Animation, Skeleton, fit_to_skeleton, load_spline, qaxis, qbetween, qconj, qmul, qnorm, qrot, qslerp, world_pose

FPS = 30
MARK = "SkyrimPoE.SkillMotion"  # DLL이 이 주석이 있는 클립을 스킬의 진행에 맞춰 넘긴다
Keys = tuple[tuple[float, float], ...]

# 서 있는 자세. 한손 무기를 든 바닐라 대기 자세에서 잰 요약값이라 동작의 처음과 끝이 게임의 자세와 이어진다.
READY = dict(height=0.91, x=0, y=0, hip=-26, hip_lean=8, hip_side=0, chest=-49, lean=23, side=6, face=0, nod=6,
             r_up=-26, r_yaw=-48, r_reach=0.81, r_fwd=6, r_lift=4, blade_yaw=93, blade_pitch=28,
             l_up=-29, l_yaw=97, l_reach=0.86, l_fwd=4, l_lift=4, l_elbow=8, edge=0,
             rf_x=25, rf_y=-16, rf_z=0, rf_heel=2, rf_out=-38, lf_x=-10, lf_y=30, lf_z=0, lf_heel=2, lf_out=-4)
READY_SWORD = READY | dict(height=0.82, y=-3, hip=-60, hip_lean=9, chest=-80, lean=22, side=16, r_up=-17, r_yaw=-5, r_reach=0.60, r_fwd=14, l_fwd=32, l_lift=14, blade_yaw=104, blade_pitch=76,
                         rf_x=30, rf_y=-27, rf_out=-60, lf_x=-15, lf_y=33, l_elbow=20)
READY_HEAVY = READY_SWORD | dict(chest=-86, lean=26, side=17, r_up=-24, r_yaw=-34, r_reach=0.78, blade_yaw=-62, blade_pitch=30)


@dataclass(frozen=True)
class Motion:
    seconds: float                 # 클립의 길이. DLL이 진행에 맞춰 늘이고 줄인다
    keys: dict[str, Keys]
    ready: dict[str, float] = field(default_factory=lambda: READY)
    grip: tuple[str, int] = ("1hm_idle.hkx", 0)
    two_hands: bool = False
    loop: bool = False
    swings: tuple[tuple[float, float], ...] = ()  # 날이 나아가는 쪽을 봐야 하는 구간


def k(*pairs: float) -> Keys:
    return tuple(zip(pairs[::2], pairs[1::2]))


# 도약 강타: 웅크림(0~0.28), 도약(0.28~0.65), 내려찍음(0.65), 버팀과 일어섬. plugin/src/runtime/CrushRuntime.cpp의 시각과 같다.
LEAP = dict(
    height=k(0, .91, .15, .66, .22, .70, .30, 1.0, .44, .95, .57, .86, .65, .64, .70, .58, .80, .62, 1, .91),
    y=k(0, 0, .15, -4, .28, 8, .44, 6, .65, 0, .74, 2, 1, 0),
    hip=k(0, -26, .14, -40, .28, -26, .44, -38, .60, 4, .66, 16, .78, 12, 1, -26),
    hip_lean=k(0, 8, .15, 34, .28, 14, .42, -12, .56, 6, .66, 40, .72, 44, .84, 30, 1, 8),
    chest=k(0, -49, .15, -66, .29, -52, .45, -64, .57, -22, .67, 34, .76, 36, 1, -49),
    lean=k(0, 23, .16, 54, .29, 12, .44, -26, .55, -8, .66, 62, .73, 70, .85, 50, 1, 23),
    side=k(0, 6, .15, 4, .30, -8, .46, -16, .65, -20, .78, -14, 1, 6),
    face=k(0, 0, .3, 0, .65, 4, 1, 0), nod=k(0, 6, .15, -4, .44, 14, .60, 26, .72, 14, 1, 6),
    r_up=k(0, -26, .16, -34, .28, 2, .42, 40, .52, 45, .60, 34, .66, -14, .72, -34, .84, -34, 1, -26),
    r_yaw=k(0, -48, .16, -88, .28, -66, .42, -52, .52, 0, .59, 62, .66, 88, .74, 96, .86, 70, 1, -48),
    r_reach=k(0, .81, .16, .86, .30, .78, .44, .82, .56, .90, .66, .95, .74, .93, 1, .81),
    r_fwd=k(0, 6, .16, -8, .44, -10, .66, 28, .76, 26, 1, 6), r_lift=k(0, 4, .2, 6, .44, 34, .58, 34, .68, 10, 1, 4),
    blade_yaw=k(0, 93, .16, 100, .44, 92, .7, 90, 1, 93),
    blade_pitch=k(0, 28, .16, 104, .30, 138, .44, 148, .54, 126, .60, 86, .66, 8, .72, -7, .84, -6, 1, 28),
    l_up=k(0, -29, .15, -32, .28, 14, .44, 30, .58, 12, .67, -22, .76, -14, 1, -29),
    l_yaw=k(0, 97, .15, 210, .28, 128, .44, 112, .58, 132, .68, 206, .78, 190, 1, 97),
    l_reach=k(0, .86, .15, .88, .30, .86, .44, .90, .66, .82, 1, .86), l_lift=k(0, 4, .3, 14, .46, 22, .68, 6, 1, 4),
    l_elbow=k(0, 8, .3, 30, .5, 34, .7, 40, 1, 8),
    rf_x=k(0, 25, .28, 24, .44, 18, .62, 22, 1, 25), rf_y=k(0, -16, .24, -16, .34, -34, .46, -30, .60, -18, .66, -22, 1, -16),
    rf_z=k(0, 0, .24, 0, .34, 10, .46, 24, .56, 16, .645, 0, 1, 0), rf_heel=k(0, 2, .18, 14, .28, 58, .44, 52, .62, 22, .66, 30, .8, 26, 1, 2),
    lf_x=k(0, -10, .28, -12, .44, -14, .62, -16, 1, -10), lf_y=k(0, 30, .26, 28, .36, 24, .46, 34, .60, 34, .66, 34, 1, 30),
    lf_z=k(0, 0, .25, 0, .34, 14, .46, 34, .57, 20, .645, 0, 1, 0), lf_heel=k(0, 2, .20, 8, .27, 44, .44, 26, .6, -6, .66, 0, 1, 2))
LEAP_HEAVY = LEAP | dict(
    height=k(0, .82, .15, .64, .22, .68, .30, 1.0, .44, .95, .57, .86, .65, .64, .70, .58, .80, .62, 1, .82),
    hip=k(0, -60, .14, -58, .28, -34, .44, -30, .60, -4, .66, 8, .80, -4, 1, -60),
    chest=k(0, -86, .15, -80, .29, -50, .45, -38, .57, -14, .67, 14, .78, 8, 1, -86),
    side=k(0, 17, .15, 10, .30, -2, .46, -6, .65, -8, .78, -4, 1, 17),
    r_up=k(0, -24, .16, -38.413, .28, 16.947, .42, 42, .52, 46, .6, 32, .66, -12, .72, -26, .84, -26, 1, -24),
    r_yaw=k(0, -34, .16, -34, .28, 10, .42, 66, .52, 90, .6, 100, .66, 106, .74, 110, .86, 70, 1, -34),
    r_reach=k(0, .78, .16, .893, .3, .671, .44, .86, .56, .88, .66, .9, .74, .84, 1, .78),
    r_fwd=k(0, 8, .16, 6, .44, 8, .66, 22, .76, 22, 1, 8), l_fwd=k(0, 24, .44, 30, .7, 30, 1, 24), l_lift=k(0, 14, .44, 34, .58, 30, .7, 12, 1, 14),
    blade_yaw=k(0, -62, .16, -87.523, .3, -42.06, .44, -90, .54, -90, .7, -90, .84, -90, 1, -62),
    blade_pitch=k(0, 30, .16, 37.416, .3, 22.315, .42, 28, .52, 44, .6, 96, .66, 172, .72, 186, .84, 184, 1, 30),
    rf_x=k(0, 30, .24, 28, .30, 23, .44, 20, .62, 24, 1, 30), rf_y=k(0, -27, .22, -26, .34, -36, .46, -30, .60, -20, .66, -25, 1, -27),
    rf_z=k(0, 0, .24, 0, .34, 10, .46, 24, .56, 16, .645, 0, 1, 0), rf_out=k(0, -60, .4, -20, .62, -30, 1, -60),
    lf_x=k(0, -15, .28, -14, .44, -14, .62, -16, 1, -15), lf_y=k(0, 33, .26, 30, .36, 24, .46, 34, .60, 34, .66, 34, 1, 33))
# 찢는 질주: 첫 장면부터 몸을 던진 자세다. 스치며 오른쪽 뒤에서 왼쪽으로 벤다.
REND = dict(
    height=k(0, .70, .12, .64, .34, .66, .60, .72, 1, .91), y=k(0, 10, .14, 12, .45, 8, 1, 0),
    hip=k(0, -46, .10, -40, .26, 0, .38, 20, .60, 18, 1, -26), hip_lean=k(0, 26, .16, 32, .5, 26, 1, 8),
    chest=k(0, -76, .10, -78, .22, -40, .36, 38, .48, 50, .66, 40, 1, -49), lean=k(0, 46, .16, 54, .36, 48, .62, 38, 1, 23), side=k(0, 12, .2, 4, .4, -14, .64, -10, 1, 6),
    face=k(0, 0, .4, 6, 1, 0), nod=k(0, 14, .3, 16, 1, 6),
    r_up=k(0, -16, .12, -14, .24, -10, .36, 2, .46, 10, .64, 4, 1, -26), r_yaw=k(0, -96, .12, -92, .22, -20, .30, 60, .38, 128, .48, 166, .64, 160, .82, 90, 1, -48),
    r_reach=k(0, .90, .14, .92, .28, .97, .40, .86, .50, .70, .66, .70, 1, .81), r_fwd=k(0, -14, .14, -10, .32, 26, .5, 24, 1, 6), r_lift=k(0, 8, .4, 12, 1, 4),
    blade_yaw=k(0, -128, .12, -122, .22, -58, .30, 28, .38, 112, .48, 184, .64, 190, .82, 130, 1, 93), blade_pitch=k(0, -8, .14, -8, .32, 0, .48, 14, .66, 18, 1, 28),
    l_up=k(0, 2, .14, 0, .34, -16, .5, -22, .66, -22, 1, -29), l_yaw=k(0, 118, .14, 122, .34, 178, .5, 214, .66, 200, 1, 97), l_reach=k(0, .84, .4, .90, 1, .86), l_elbow=k(0, 24, .5, 36, 1, 8),
    rf_x=k(0, 20, .6, 20, 1, 25), rf_y=k(0, -46, .30, -39, .56, -34, .70, -26, 1, -16), rf_z=k(0, 4, .3, 1, .5, 0, .60, 4, .74, 0, 1, 0), rf_heel=k(0, 58, .3, 50, .56, 40, .76, 8, 1, 2),
    lf_x=k(0, -12, 1, -10), lf_y=k(0, 48, .7, 46, .80, 38, .92, 30, 1, 30), lf_z=k(0, 0, .70, 0, .80, 3, .92, 0, 1, 0), lf_heel=k(0, 0, .72, 0, .82, 14, .94, 2, 1, 2))
REND_TWO = REND | dict(
    chest=k(0, -84, .10, -84, .22, -44, .36, 30, .48, 40, .66, 26, 1, -80), hip=k(0, -56, .10, -52, .26, -6, .38, 14, .60, 8, 1, -60),
    r_up=k(0, -20, .12, -18, .24, -16, .36, -12, .46, -6, .64, -6, 1, -17), r_yaw=k(0, -20, .12, -14, .22, 30, .30, 76, .38, 112, .48, 134, .64, 128, .82, 70, 1, -5),
    r_reach=k(0, .7, .14, .72, .28, .78, .4, .66, .5, .62, .66, .6, 1, .6), r_fwd=k(0, 6, .14, 8, .32, 26, .5, 20, 1, 14),
    blade_yaw=k(0, -112, .12, -106, .22, -40, .30, 24, .38, 84, .48, 150, .64, 160, .82, 134, 1, 104), blade_pitch=k(0, -4, .14, -6, .32, 6, .4, 22, .48, 36, .66, 44, .84, 62, 1, 76),
    l_fwd=k(0, 30, .4, 14, 1, 32), l_lift=k(0, 12, .4, 10, 1, 14))
# 연타: 네 번 벤다. 한 번마다 4분의 1이고 처음 3분의 1에서 벤다. 내려긋기, 되받아 올려긋기, 가로 베기, 내려찍기.
FLURRY = dict(
    height=k(0, .80, .06, .76, .20, .82, .31, .77, .45, .82, .56, .75, .70, .84, .81, .72, .93, .79, 1, .80),
    hip=k(0, -24, .07, 14, .18, 18, .32, -18, .43, -30, .57, 16, .70, -10, .82, 12, 1, -24), hip_lean=k(0, 14, .08, 22, .25, 16, .33, 14, .5, 18, .58, 22, .72, 6, .82, 28, 1, 14),
    chest=k(0, -56, .03, -30, .08, 44, .16, 54, .26, 44, .33, -40, .41, -62, .50, -58, .58, 44, .66, 40, .74, -30, .83, 24, .90, 10, 1, -56),
    lean=k(0, 26, .08, 40, .22, 30, .33, 22, .48, 30, .58, 42, .73, 6, .83, 52, .92, 42, 1, 26), side=k(0, 4, .08, -14, .25, 6, .34, 12, .5, 4, .58, -12, .75, -8, .83, -14, 1, 4),
    nod=k(0, 8, .5, 10, .75, 18, 1, 8),
    r_up=k(0, 22, .04, 18, .085, -8, .13, -26, .22, -24, .27, -16, .33, 12, .40, 24, .48, 4, .54, 0, .59, 0, .66, 6, .73, 40, .78, 38, .83, -6, .88, -28, .94, -4, 1, 22),
    r_yaw=k(0, -52, .04, 10, .085, 92, .13, 150, .22, 170, .27, 150, .33, 60, .40, -40, .48, -72, .54, -10, .59, 88, .66, 156, .73, 74, .78, 78, .83, 90, .88, 96, .94, -10, 1, -52),
    r_reach=k(0, .78, .085, .95, .15, .82, .24, .70, .33, .94, .42, .82, .50, .84, .585, .96, .67, .70, .75, .74, .83, .95, .91, .80, 1, .78),
    r_fwd=k(0, -6, .08, 24, .22, 24, .33, 10, .46, -8, .58, 26, .74, 4, .83, 26, 1, -6), r_lift=k(0, 22, .10, 6, .24, 6, .38, 24, .54, 10, .73, 34, .85, 8, 1, 22),
    blade_yaw=k(0, -160, .04, -60, .085, 70, .13, 160, .22, 206, .27, 190, .33, 70, .40, -50, .48, -110, .54, -30, .59, 80, .66, 178, .73, 236, .78, 290, .83, 440, .88, 448, .94, 330, 1, 200),
    blade_pitch=k(0, 36, .05, 30, .085, 0, .14, -30, .22, -20, .28, -6, .33, 14, .41, 34, .50, 6, .59, 0, .67, 14, .73, 40, .78, 74, .83, 4, .88, -22, .94, 20, 1, 36),
    l_up=k(0, -14, .1, -20, .33, -10, .5, -16, .75, 6, .85, -20, 1, -14), l_yaw=k(0, 116, .09, 196, .22, 204, .34, 120, .46, 104, .60, 190, .74, 126, .85, 200, 1, 116), l_reach=k(0, .74, .3, .80, .6, .74, 1, .74),
    l_elbow=k(0, 20, .5, 26, 1, 20),
    rf_y=k(0, -20, .25, -20, .30, -14, .36, -10, .72, -14, .80, -22, 1, -20), rf_z=k(0, 0, .25, 0, .30, 4, .36, 0, .74, 0, .79, 5, .84, 0, 1, 0), rf_heel=k(0, 24, .2, 26, .36, 6, .58, 24, .72, 20, .84, 32, 1, 24),
    lf_y=k(0, 32, .03, 36, .07, 38, .5, 36, .54, 40, .58, 40, .9, 34, 1, 32), lf_z=k(0, 0, .03, 4, .07, 0, .50, 0, .54, 4, .58, 0, 1, 0), lf_heel=k(0, 2, .5, 4, 1, 2))
FLURRY_TWO = FLURRY | dict(
    chest=k(0, -50, .03, -30, .08, 16, .16, 14, .26, 6, .33, -26, .41, -52, .50, -52, .58, 26, .66, 26, .74, -20, .83, 10, .90, 2, 1, -50),
    r_up=k(0, 16, .04, 12, .085, -8, .13, -20, .22, -18, .27, -12, .33, 4.37, .4, 1.238, .48, 6.104, .54, -16.859, .59, -11.446, .66, -8, .73, 14, .78, 16, .83, -8, .88, -26, .94, -6, 1, 16),
    r_yaw=k(0, 20, .04, 50, .085, 94, .13, 122, .22, 130, .27, 122, .33, 84.523, .4, 25.589, .48, 9.367, .54, 44.856, .59, 107.978, .66, 134, .73, 92, .78, 94, .83, 100, .88, 104, .94, 60, 1, 20),
    r_reach=k(0, .6, .085, .8, .15, .72, .24, .64, .33, .679, .42, .718, .5, .563, .585, .825, .67, .64, .75, .68, .83, .84, .91, .7, 1, .6),
    r_fwd=k(0, 8, .08, 24, .22, 20, .33, 16, .46, 8, .58, 26, .74, 10, .83, 24, 1, 8),
    blade_yaw=k(0, -180, .04, -70, .085, 66, .13, 136, .22, 164, .27, 154, .33, 96, .37, 44, .41, -10, .48, -70, .54, -20, .59, 60, .66, 132, .73, 224, .78, 300, .83, 440, .88, 448, .94, 330, 1, 180),
    l_fwd=k(0, 30, .15, 10, .4, 12.663, .62, 30.305, .8, 26, 1, 30), l_lift=k(0, 24, .15, 8, .4, 19.561, .62, 10.319, .75, 30, .9, 10, 1, 24),
    blade_pitch=k(0, 36, .05, 30, .085, 0, .14, -24, .22, -14, .28, 6, .33, 30, .41, 46, .5, 10, .55, 6, .6, 14, .67, 26, .73, 42, .78, 60, .83, 4, .88, -22, .94, 20, 1, 36))
# 내던지기: 왼손을 들었다가 발밑으로 뿌리며 몸을 낮춘다.
THROW = dict(
    height=k(0, .91, .20, .93, .42, .66, .56, .64, .72, .72, 1, .91), hip=k(0, -26, .20, -4, .42, -36, .6, -36, 1, -26), hip_lean=k(0, 8, .20, 0, .42, 30, .58, 32, 1, 8),
    chest=k(0, -49, .22, 2, .43, -70, .6, -68, 1, -49), lean=k(0, 23, .22, 2, .43, 56, .58, 58, .75, 42, 1, 23), side=k(0, 6, .22, 10, .45, 0, 1, 6), nod=k(0, 6, .22, 4, .45, 24, .7, 10, 1, 6),
    l_up=k(0, -29, .12, 0, .24, 38, .32, 30, .43, -26, .52, -38, .66, -34, 1, -29), l_yaw=k(0, 97, .12, 170, .24, 196, .33, 128, .43, 84, .54, 66, .7, 84, 1, 97),
    l_reach=k(0, .86, .14, .60, .26, .74, .43, .96, .56, .92, 1, .86), l_lift=k(0, 4, .24, 30, .45, 6, 1, 4), l_fwd=k(0, 4, .22, -8, .44, 26, .6, 22, 1, 4), l_elbow=k(0, 8, .24, 40, .45, 10, 1, 8),
    r_up=k(0, -26, .24, -22, .45, -14, .6, -16, 1, -26), r_yaw=k(0, -48, .24, -30, .45, -78, .6, -80, 1, -48), r_reach=k(0, .81, .45, .84, 1, .81), blade_yaw=k(0, 93, .24, 84, .45, 40, .62, 40, 1, 93), blade_pitch=k(0, 28, .45, 4, .6, 4, 1, 28),
    rf_heel=k(0, 2, .42, 26, .6, 26, 1, 2), lf_heel=k(0, 2, 1, 2))
# 치켜들기: 몸을 낮췄다가 무기를 하늘로 뻗고 잠시 버틴다.
RAISE = dict(
    height=k(0, .91, .18, .80, .40, .94, .66, .935, 1, .91), hip=k(0, -26, .18, -38, .40, -12, .68, -14, 1, -26), hip_lean=k(0, 8, .18, 20, .40, -3, .68, -2, 1, 8),
    chest=k(0, -49, .19, -62, .42, -24, .70, -26, 1, -49), lean=k(0, 23, .19, 42, .42, -10, .70, -8, 1, 23), side=k(0, 6, .2, 10, .42, -10, .7, -9, 1, 6), nod=k(0, 6, .18, 14, .42, -24, .70, -22, 1, 6),
    r_up=k(0, -26, .20, -30, .32, 6, .43, 42, .52, 46, .72, 44, .86, 6, 1, -26), r_yaw=k(0, -48, .20, -30, .32, 26, .43, 40, .72, 42, .86, 0, 1, -48), r_reach=k(0, .81, .20, .74, .43, .96, .72, .95, 1, .81),
    r_lift=k(0, 4, .20, 0, .44, 34, .72, 32, 1, 4), blade_yaw=k(0, 93, .5, 92, 1, 93), blade_pitch=k(0, 28, .20, 14, .32, 48, .43, 84, .52, 88, .72, 86, .86, 56, 1, 28),
    l_up=k(0, -29, .22, -24, .44, -20, .72, -21, 1, -29), l_yaw=k(0, 97, .22, 74, .44, 192, .72, 188, 1, 97), l_reach=k(0, .86, .22, .72, .44, .88, .72, .88, 1, .86), l_elbow=k(0, 8, .44, 30, .72, 28, 1, 8),
    rf_heel=k(0, 2, .18, 14, .42, 14, .72, 14, 1, 2), lf_heel=k(0, 2, .42, 6, .72, 6, 1, 2))
RAISE_TWO = RAISE | dict(
    r_up=k(0, -17, .20, -22, .32, 8, .43, 22, .52, 25, .72, 24, .86, 2, 1, -17), r_yaw=k(0, -5, .20, 6, .32, 60, .43, 88, .72, 88, .86, 50, 1, -5), r_reach=k(0, .60, .20, .58, .43, .68, .72, .67, 1, .60),
    r_fwd=k(0, 14, .43, 10, .72, 10, 1, 14), blade_yaw=k(0, 104, .5, 92, 1, 104), blade_pitch=k(0, 76, .20, 60, .32, 78, .43, 98, .72, 98, 1, 76),
    height=k(0, .82, .18, .76, .40, .92, .66, .915, 1, .82), hip=k(0, -60, .18, -58, .40, -30, .68, -32, 1, -60), chest=k(0, -80, .19, -78, .42, -30, .70, -32, 1, -80),
    l_fwd=k(0, 32, .43, 26, .72, 26, 1, 32), l_lift=k(0, 14, .43, 36, .72, 34, 1, 14))

RAISE_HEAVY = RAISE_TWO | dict(
    r_up=k(0, -24, .20, -26, .32, 4, .43, 20, .52, 24, .72, 23, .86, 0, 1, -24), r_yaw=k(0, -34, .20, -14, .32, 44, .43, 80, .72, 80, .86, 30, 1, -34), r_reach=k(0, .78, .20, .72, .43, .72, .72, .71, 1, .78),
    r_fwd=k(0, 8, .43, 10, .72, 10, 1, 8), blade_yaw=k(0, -62, .32, -84, .5, -88, .72, -88, 1, -62), blade_pitch=k(0, 30, .20, 40, .32, 66, .43, 82, .72, 82, 1, 30),
    chest=k(0, -86, .19, -82, .42, -30, .70, -32, 1, -86), l_fwd=k(0, 24, .43, 26, .72, 26, 1, 24))
# 내려찍기: 뒤로 젖히며 머리 위로 들고, 왼발을 내디디며 온몸으로 내리친다. 0.65에 땅을 친다(도약 강타와 같은 시각). 팔은 도약 강타의 것을 쓴다.
STEP = dict(
    rf_x=k(0, 25, 1, 25), rf_y=k(0, -16, 1, -16), rf_z=k(0, 0, 1, 0), rf_heel=k(0, 2, .32, 4, .50, 30, .66, 52, .82, 44, 1, 2),
    lf_x=k(0, -10, 1, -10), lf_y=k(0, 30, .36, 30, .56, 46, .84, 46, .96, 30, 1, 30), lf_z=k(0, 0, .36, 0, .46, 6, .56, 0, .84, 0, .90, 4, .96, 0, 1, 0), lf_heel=k(0, 2, .36, 4, .46, 12, .56, -4, .62, 0, .84, 4, .90, 14, 1, 2))
SLAM = LEAP | STEP | dict(
    height=k(0, .91, .15, .85, .34, .92, .46, .92, .57, .82, .65, .67, .71, .62, .82, .66, 1, .91), y=k(0, 0, .16, -4, .34, -3, .50, 4, .65, 15, .72, 16, .84, 12, 1, 0),
    hip=k(0, -26, .16, -36, .40, -34, .52, -4, .62, 14, .78, 12, 1, -26), hip_lean=k(0, 8, .15, 20, .38, -4, .54, 14, .65, 36, .72, 40, .84, 30, 1, 8))
SLAM_HEAVY = LEAP_HEAVY | STEP | dict(
    height=k(0, .82, .15, .78, .34, .87, .46, .87, .57, .79, .65, .67, .71, .62, .82, .66, 1, .82), y=k(0, -3, .16, -5, .34, -4, .50, 1, .65, 10, .72, 11, .84, 8, 1, -3),
    hip=k(0, -60, .16, -54, .40, -32, .54, -8, .64, 8, .80, -4, 1, -60), hip_lean=k(0, 9, .15, 20, .38, -4, .54, 14, .65, 36, .72, 40, .84, 30, 1, 9),
    rf_x=k(0, 30, 1, 30), rf_y=k(0, -27, 1, -27), rf_out=k(0, -60, .36, -56, .62, -36, .82, -36, 1, -60), lf_x=k(0, -15, 1, -15), lf_y=k(0, 33, .36, 33, .56, 46, .84, 46, .96, 33, 1, 33),
    r_up=k(0, -24, .16, -38.413, .28, 16.947, .42, 42, .52, 46, .6, 32, .66, -12, .72, -26, .84, -26, .93, -12, 1, -24))
SLAM_TWO = SLAM_HEAVY | dict(
    chest=k(0, -80, .19, -78, .34, -40, .48, -30, .57, -16, .67, 14, .78, 8, 1, -80), side=k(0, 16, .15, 10, .30, -2, .46, -6, .65, -8, .78, -4, 1, 16),
    r_up=k(0, -17, .16, -20, .28, 4, .42, 22, .52, 22, .60, 12, .66, -12, .72, -26, .84, -26, 1, -17), r_yaw=k(0, -5, .16, 6, .28, 60, .42, 88, .52, 88, .60, 94, .66, 102, .74, 106, .86, 70, 1, -5),
    r_reach=k(0, .60, .16, .58, .28, .62, .42, .67, .54, .67, .60, .80, .66, .88, .74, .84, 1, .60), r_fwd=k(0, 14, .42, 10, .54, 10, .66, 22, .76, 22, 1, 14),
    l_fwd=k(0, 32, .42, 26, .7, 30, 1, 32), l_lift=k(0, 14, .42, 36, .54, 36, .68, 12, 1, 14),
    blade_yaw=k(0, 104, .42, 92, .7, 90, 1, 104), blade_pitch=k(0, 76, .16, 66, .30, 80, .42, 108, .52, 108, .60, 66, .66, 8, .72, -6, .84, -4, 1, 76))
# 휘두르기: 오른쪽 뒤로 크게 감았다가 허리부터 풀며 위에서 왼쪽 아래로 후려친다. 0.62에 앞을 지난다.
SWING = STEP | dict(
    height=k(0, .91, .20, .87, .42, .89, .54, .80, .66, .73, .78, .75, 1, .91), y=k(0, 0, .30, -7, .46, -3, .64, 13, .80, 11, 1, 0),
    hip=k(0, -26, .26, -52, .42, -56, .52, -12, .62, 20, .78, 20, 1, -26), hip_lean=k(0, 8, .30, 2, .44, 4, .64, 26, .78, 24, 1, 8),
    chest=k(0, -49, .28, -90, .44, -98, .54, -36, .63, 44, .76, 56, .88, 20, 1, -49), lean=k(0, 23, .30, 6, .44, 8, .64, 46, .76, 44, 1, 23), side=k(0, 6, .36, 14, .50, 6, .64, -14, .80, -8, 1, 6),
    face=k(0, 0, 1, 0), nod=k(0, 6, .36, 0, .64, 14, 1, 6),
    r_up=k(0, -26, .18, -16, .32, 10, .44, 24, .54, 20, .62, -4, .70, -24, .80, -26, 1, -26), r_yaw=k(0, -48, .20, -74, .36, -90, .46, -84, .54, -10, .62, 86, .70, 146, .80, 156, .90, 60, 1, -48),
    r_reach=k(0, .81, .30, .84, .46, .80, .62, .95, .70, .84, .80, .72, 1, .81), r_fwd=k(0, 6, .30, -10, .46, -12, .62, 24, .80, 24, 1, 6), r_lift=k(0, 4, .36, 20, .50, 20, .64, 6, 1, 4),
    blade_yaw=k(0, 93, .16, 40, .30, -50, .44, -128, .53, -62, .62, 70, .70, 156, .80, 190, .90, 150, 1, 93), blade_pitch=k(0, 28, .20, 46, .36, 46, .46, 38, .54, 24, .62, 0, .70, -26, .80, -18, 1, 28),
    l_up=k(0, -29, .36, -6, .50, -8, .64, -22, 1, -29), l_yaw=k(0, 97, .36, 104, .50, 132, .64, 194, .80, 198, 1, 97), l_reach=k(0, .86, .40, .84, 1, .86), l_elbow=k(0, 8, .50, 24, .80, 30, 1, 8))
SWING_HEAVY = SWING | dict(
    height=k(0, .82, .20, .80, .42, .86, .54, .79, .66, .73, .78, .74, 1, .82), hip=k(0, -60, .26, -64, .42, -62, .52, -20, .62, 10, .78, 8, 1, -60),
    chest=k(0, -86, .28, -98, .44, -100, .54, -46, .63, 22, .76, 28, .88, -10, 1, -86), side=k(0, 17, .36, 14, .50, 6, .64, -10, .80, -4, 1, 17), lean=k(0, 26, .30, 12, .44, 12, .64, 44, .76, 42, 1, 26),
    r_up=k(0, -24, .18, -14, .32, 4, .44, 14, .54, 8, .62, -10, .70, -22, .80, -22, 1, -24), r_yaw=k(0, -34, .20, -24, .36, -4, .46, 6, .54, 48, .62, 94, .70, 124, .80, 126, .90, 50, 1, -34),
    r_reach=k(0, .78, .30, .72, .46, .62, .62, .70, .70, .66, .80, .66, 1, .78), r_fwd=k(0, 8, .30, 4, .46, 4, .62, 24, .80, 20, 1, 8), l_fwd=k(0, 24, .44, 32, .62, 16, .80, 12, 1, 24), l_lift=k(0, 14, .44, 24, .66, 8, 1, 14),
    blade_yaw=k(0, -62, .20, -84, .36, -112, .46, -116, .54, -50, .62, 56, .70, 128, .78, 150, .88, 70, 1, -62), blade_pitch=k(0, 30, .20, 34, .36, 34, .46, 30, .54, 18, .62, 0, .70, -22, .78, -20, .88, 14, 1, 30),
    rf_x=k(0, 30, 1, 30), rf_y=k(0, -27, 1, -27), rf_out=k(0, -60, .42, -60, .62, -36, .82, -36, 1, -60), lf_x=k(0, -15, 1, -15), lf_y=k(0, 33, .36, 33, .56, 46, .84, 46, .96, 33, 1, 33))

SWORD, HEAVY, DUAL = ("2hm_idle.hkx", 0), ("2hw_idle.hkx", 0), ("dw1hm1hmidle.hkx", 0)
LEAP_CUT, REND_CUT, SWING_CUT, FLURRY_CUT = ((.56, .70),), ((.20, .44),), ((.50, .72),), ((.03, .13), (.28, .38), (.53, .63), (.78, .87))
MOTIONS = {
    "leap_one": Motion(1.0, LEAP, swings=LEAP_CUT),
    "leap_dual": Motion(1.0, LEAP, grip=DUAL, swings=LEAP_CUT),
    "leap_heavy": Motion(1.0, LEAP_HEAVY, ready=READY_HEAVY, grip=HEAVY, two_hands=True, swings=LEAP_CUT),
    "rend_one": Motion(0.7, REND, swings=REND_CUT),
    "rend_dual": Motion(0.7, REND, grip=DUAL, swings=REND_CUT),
    "rend_two": Motion(0.7, REND_TWO, ready=READY_SWORD, grip=SWORD, two_hands=True, swings=REND_CUT),
    "flurry_one": Motion(1.2, FLURRY, loop=True, swings=FLURRY_CUT),
    "flurry_dual": Motion(1.2, FLURRY, grip=DUAL, loop=True, swings=FLURRY_CUT),
    "flurry_two": Motion(1.2, FLURRY_TWO, ready=READY_SWORD, grip=SWORD, two_hands=True, loop=True, swings=FLURRY_CUT),
    "throw_one": Motion(0.7, THROW),
    "throw_dual": Motion(0.7, THROW, grip=DUAL),
    "raise_one": Motion(1.0, RAISE),
    "raise_dual": Motion(1.0, RAISE, grip=DUAL),
    "raise_two": Motion(1.0, RAISE_TWO, ready=READY_SWORD, grip=SWORD, two_hands=True),
    "raise_heavy": Motion(1.0, RAISE_HEAVY, ready=READY_HEAVY, grip=HEAVY, two_hands=True),
    "slam_one": Motion(1.0, SLAM, swings=LEAP_CUT),
    "slam_dual": Motion(1.0, SLAM, grip=DUAL, swings=LEAP_CUT),
    "slam_two": Motion(1.0, SLAM_TWO, ready=READY_SWORD, grip=SWORD, two_hands=True, swings=LEAP_CUT),
    "slam_heavy": Motion(1.0, SLAM_HEAVY, ready=READY_HEAVY, grip=HEAVY, two_hands=True, swings=LEAP_CUT),
    "swing_one": Motion(1.0, SWING, swings=SWING_CUT),
    "swing_dual": Motion(1.0, SWING, grip=DUAL, swings=SWING_CUT),
    "swing_heavy": Motion(1.0, SWING_HEAVY, ready=READY_HEAVY, grip=HEAVY, two_hands=True, swings=SWING_CUT),
}

KNEE_SHARE, NECK_SHARE = 0.55, 0.6
WRIST, ROLL, UPPER = 74.0, 112.0, 125.0  # gen_cyclone_loop.py의 한계와 같은 근거. 위팔은 바닐라 쌍수 공격이 146도까지 쓴다
LEG_REACH = 0.972
ELBOWS = np.arange(-60.0, 121.0, 15.0)
ROLLS = np.arange(0.0, 360.0, 15.0)  # 고른 뒤 polish가 1도까지 다듬는다


def curve(keys: Keys, loop: bool):
    """이웃한 키 사이에서 넘치지 않는 3차 곡선. 멈춘 자리에서는 기울기가 0이라 자세가 출렁이지 않는다."""
    t, v = (np.array(c, float) for c in zip(*keys))
    turns = 360.0 * round((v[-1] - v[0]) / 360.0) if loop else 0.0
    if len(t) == 1:
        return lambda p: float(v[0])
    h, d = np.diff(t), np.diff(v) / np.diff(t)
    m = np.zeros(len(t))
    for i in range(1, len(t) - 1):
        if d[i - 1] * d[i] > 0:
            a, b = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]
            m[i] = (a + b) / (a / d[i - 1] + b / d[i])
    if loop and abs(v[-1] - v[0] - turns) < 1e-9 and d[-1] * d[0] > 0:
        m[0] = m[-1] = 2 * d[0] * d[-1] / (d[0] + d[-1])

    def at(p: float) -> float:
        i = int(np.clip(np.searchsorted(t, p, side="right") - 1, 0, len(h) - 1))
        u = np.clip((p - t[i]) / h[i], 0, 1)
        return float((2 * u**3 - 3 * u**2 + 1) * v[i] + (u**3 - 2 * u**2 + u) * h[i] * m[i] + (3 * u**2 - 2 * u**3) * v[i + 1] + (u**3 - u**2) * h[i] * m[i + 1])
    return at


def lean(angle: float) -> np.ndarray:
    return qaxis(-RIGHT, np.radians(angle))


def body(sk: Skeleton, right_grip, left_grip, c: dict[str, float]) -> tuple[Rig, dict]:
    """팔을 뺀 온몸."""
    rig = Rig(sk, sk.ref_t, sk.ref_q)
    fingers = {side: [i for i, name in enumerate(sk.names) if f"{side} Finger" in name] for side in "LR"}
    nodes = [sk.index[n] for n in ("Weapon", "Shield", "AnimObjectL", "AnimObjectR")]
    for held, (t, q) in ((fingers["R"] + nodes, right_grip), (fingers["L"], left_grip)):
        rig.lt[held], rig.lq[held] = t[held], q[held]
    rest, rest_q = rig.world()
    pelvis, report = sk.idx("Pelvis"), {}
    rig.lt[sk.idx("COM")] += (c["x"], c["y"], rest[pelvis][2] * (c["height"] - 1))
    for bone in (pelvis, sk.idx("Spine")):  # 척추는 골반의 형제라 함께 돌린다
        rig.rotate_world(bone, qmul(lean(c["hip_lean"] - 4), qmul(qaxis(UP, np.radians(c["hip"])), qaxis(FORWARD, np.radians(c["hip_side"])))))
    for side, s in (("R", "rf"), ("L", "lf")):
        thigh, calf, ankle, toe = (sk.idx(f"{side} {n}") for n in ("Thigh", "Calf", "Foot", "Toe0"))
        ahead = rest[toe] - rest[ankle]
        facing = qaxis(UP, np.radians(c[f"{s}_out"]) - np.arctan2(-ahead[0], ahead[1]))
        toes = qrot(facing, [ahead[0], ahead[1], 0.0])
        turned = qmul(qaxis(np.cross(UP, toes), np.radians(c[f"{s}_heel"])), qmul(facing, rest_q[ankle]))
        spot = np.array([c[f"{s}_x"], c[f"{s}_y"], rest[toe][2] + c[f"{s}_z"]])
        target = spot - qrot(turned, sk.ref_t[toe])
        hip = rig.world()[0][thigh]
        longest = LEG_REACH * (np.linalg.norm(sk.ref_t[calf]) + np.linalg.norm(sk.ref_t[ankle]))
        far = np.linalg.norm(target - hip)
        report[f"{side} short"] = max(0.0, far - longest)
        if far > longest:  # 닿지 않으면 발을 고관절 쪽으로 당긴다. 땅에 디딘 발이면 아래 검사가 알린다
            target = hip + (target - hip) * longest / far
        knee = qrot(qaxis(UP, np.radians(c["hip"] * (1 - KNEE_SHARE) + c[f"{s}_out"] * KNEE_SHARE)), FORWARD)
        solve(rig, (thigh, calf, ankle), target, knee, 1.0)
        rig.set_world_rotation(ankle, turned)
        bent = 0.0 if c[f"{s}_z"] > 2 else 1.0
        rig.set_world_rotation(toe, qmul(qaxis(np.cross(UP, toes), np.radians((1 - bent) * 0.6 * c[f"{s}_heel"])), qmul(facing, rest_q[toe])))
        report[f"{side} planted"] = c[f"{s}_z"] < 0.5
    twist, trunk = c["chest"] - c["hip"], qrot(qmul(rig.world()[1][pelvis], qconj(rest_q[pelvis])), UP)
    for name, share in (("Spine", 0.2), ("Spine1", 0.4), ("Spine2", 0.4)):
        rig.rotate_world(sk.idx(name), qaxis(trunk, np.radians(twist * share)))
    for name, bend in (("Spine", 0.4), ("Spine1", 0.32), ("Spine2", 0.28)):
        rig.rotate_world(sk.idx(name), lean((c["lean"] - c["hip_lean"] + 4) * bend))
        rig.rotate_world(sk.idx(name), qaxis(FORWARD, np.radians(c["side"] * bend)))
    head, neck, chest = (sk.idx(n) for n in ("Head", "Neck", "Spine2"))
    trunk = qmul(rig.world()[1][chest], qconj(rest_q[chest]))
    face = qmul(qaxis(UP, np.radians(c["face"])), lean(c["nod"]))
    rig.set_world_rotation(neck, qmul(qslerp(trunk, face, NECK_SHARE), rest_q[neck]))
    rig.set_world_rotation(head, qmul(face, rest_q[head]))
    return rig, report


class Arm(Skeleton):
    """한쪽 팔만 떼어 낸 뼈대. 자세를 고르는 동안 온몸을 다시 셈하지 않게 한다."""

    def __init__(self, sk: Skeleton, side: str):
        names = ["Clavicle", "UpperArm", "UpperarmTwist1", "UpperarmTwist2", "Forearm", "ForearmTwist1", "ForearmTwist2", "Hand", "Finger20"]
        self.bones = [sk.idx(f"{side} {n}") for n in names]
        self.names = [sk.names[b] for b in self.bones]
        self.parents = [-1] + [self.bones.index(sk.parents[b]) for b in self.bones[1:]]
        self.ref_t, self.ref_q, self.ref_s = sk.ref_t[self.bones], sk.ref_q[self.bones], sk.ref_s[self.bones]
        self.index = {n: i for i, n in enumerate(self.names)}
        self.places = {n: self.index[sk.names[sk.idx(n)]] for n in (f"{side} {x}" for x in names)}

    def idx(self, short: str) -> int:
        return self.places[short]

    def of(self, rig: Rig) -> Rig:
        points, turned = rig.world()
        arm = Rig(self, rig.lt[self.bones], rig.lq[self.bones])
        arm.lt[0], arm.lq[0] = points[self.bones[0]], turned[self.bones[0]]
        return arm


class People:
    """사람이 만든 공격 동작의 관절 회전 모음(motion_gen의 naturalness.py가 쓰는 자료). 가장 가까운 것과 몇 도 떨어졌는지 잰다."""

    def __init__(self, path: Path):
        data = np.load(path)
        self.samples = {}
        for joint in ("R UpperArm", "L UpperArm", "R Hand", "L Hand"):
            q = data[joint.replace(" ", "_")].astype(np.float32)
            _, kept = np.unique(np.round(q * 24).astype(np.int8), axis=0, return_index=True)  # 3도 안에서 겹치는 것은 하나만 둔다
            self.samples[joint] = q[kept]

    def off(self, joint: str, q: np.ndarray) -> float:
        return float(np.degrees(2 * np.arccos(min(1.0, np.abs(self.samples[joint] @ q.astype(np.float32)).max()))))

    def cost(self, joint: str, q: np.ndarray) -> float:
        off = self.off(joint, q)
        return (off / 16) ** 2 + 8 * max(0.0, (off - 28) / 10) ** 2


def twist_of(q: np.ndarray, rest: np.ndarray) -> np.ndarray:
    rel = np.array([qmul(x, qconj(rest)) for x in np.atleast_2d(q)])
    roll = np.degrees(2 * np.arctan2(rel[:, 2], rel[:, 3]))
    return (roll + 180) % 360 - 180


def smoothest(costs: np.ndarray, moves: np.ndarray, loop: bool, rolls: np.ndarray | None = None) -> list[int]:
    """프레임마다의 값과 이웃 프레임 사이의 값을 더해 가장 싼 길을 찾는다.
    rolls는 그 자세에서 팔뚝이 비틀린 각도다. 180도를 넘어 반대쪽으로 도는 길을 막는다."""
    def path(first: int | None) -> tuple[float, list[int]]:
        total = costs[0].copy()
        if first is not None:
            total = np.full_like(total, np.inf)
            total[first] = costs[0][first]
        back = []
        for frame in range(1, len(costs)):
            reach = total[:, None] + moves
            if rolls is not None:
                reach = reach + ((rolls[frame][None, :] - rolls[frame - 1][:, None]) / 30) ** 2
            back.append(np.argmin(reach, axis=0))
            total = reach[back[-1], np.arange(len(total))] + costs[frame]
        last = int(np.argmin(total)) if first is None else first
        out = [last]
        for b in reversed(back):
            out.append(int(b[out[-1]]))
        return float(total[last]), out[::-1]
    # 고리는 처음과 끝이 같은 자세여야 하므로, 첫 프레임에서 편한 자세마다 한 바퀴를 재어 가장 싼 것을 쓴다
    starts = np.argsort(costs[0])[:10] if loop else [None]
    return min(path(None if start is None else int(start)) for start in starts)[1]


def hand_target(rig: Rig, side: str, row: dict[str, float]) -> np.ndarray:
    """표에 적은 손의 자리."""
    sk, s = rig.sk, side.lower()
    upper, fore, hand = (sk.idx(f"{side} {n}") for n in ("UpperArm", "Forearm", "Hand"))
    length = np.linalg.norm(sk.ref_t[fore]) + np.linalg.norm(sk.ref_t[hand])
    reach = min(row[f"{s}_reach"], 0.975)
    pitch = np.degrees(np.arcsin(np.clip(row[f"{s}_up"] / (reach * length), -0.999, 0.999)))
    return rig.world()[0][upper] + reach * length * direction(row[f"{s}_yaw"], pitch)


def both_reach(sk: Skeleton, rigs, targets: np.ndarray, blades: np.ndarray, grip, loop: bool) -> tuple[np.ndarray, np.ndarray, float]:
    """왼손이 자루에 닿을 만큼 두 손을 함께 왼 어깨 쪽으로 당긴다. 당기는 거리는 이웃 프레임과 이어지게 고른다.
    당긴 오른손의 자리, 왼 어깨의 자리, 오른손에서 왼손까지 자루를 따라 잰 거리를 준다."""
    points, turned = world_pose(sk.parents, *grip)
    weapon, left, right = sk.index["Weapon"], sk.idx("L Hand"), sk.idx("R Hand")
    handle = qrot(turned[weapon], FORWARD)
    along = float(np.dot(points[left] - points[right], handle))
    upper, fore = sk.idx("L UpperArm"), sk.idx("L Forearm")
    most = 0.83 * (np.linalg.norm(sk.ref_t[fore]) + np.linalg.norm(sk.ref_t[left]))
    shoulders = np.array([rig.world()[0][upper] for rig in rigs])
    moved = np.zeros_like(targets)
    for _ in range(30):
        gap = shoulders - (targets + moved + blades * along)
        far = np.linalg.norm(gap, axis=1, keepdims=True)
        moved += gap / far * np.maximum(0.0, far - most)
        ring = np.concatenate([moved[-4:-1], moved, moved[1:4]]) if loop else np.pad(moved, ((3, 3), (0, 0)), mode="edge")
        soft = np.stack([np.convolve(ring[:, i], np.array([1, 3, 6, 7, 6, 3, 1]) / 27, "valid") for i in range(3)], axis=1)
        moved = soft
    gap = shoulders - (targets + moved + blades * along)
    far = np.linalg.norm(gap, axis=1, keepdims=True)
    moved = moved + gap / far * np.maximum(0.0, far - most / 0.83 * 0.88)
    return targets + moved, shoulders, along


def right_cost(people: People, rig: Rig, hold: np.ndarray, tried: dict, target: np.ndarray, elbow: float, blade: np.ndarray, flat: np.ndarray, path: np.ndarray | None) -> tuple[float, float]:
    """오른팔이 이 자세에서 얼마나 불편한지. 베는 동안에는 넓은 면으로 공기를 미는 만큼을 더한다.
    hold는 손에 대한 무기의 회전, tried는 이 프레임에서 이미 셈한 팔꿈치다. 값과 팔뚝이 비틀린 각도를 준다."""
    sk = rig.sk
    key = round(float(elbow), 3)
    if key not in tried:
        trial = Rig(sk, rig.lt, rig.lq)
        reach_out(trial, "R", target, elbow)
        up = share_upper(trial, "R")
        points, turned = trial.world()
        fore, hand = sk.idx("R Forearm"), sk.idx("R Hand")
        ease = float(excess(up, 90, UPPER)) + people.cost("R UpperArm", trial.lq[sk.idx("R UpperArm")])
        tried[key] = ease, unit(points[hand] - points[fore]), qconj(turned[fore])
    ease, along, fore_back = tried[key]
    world = qmul(quat_from_axes(np.cross(blade, flat), blade, flat), qconj(hold))
    local = qmul(fore_back, world)
    roll = twist_of(local, sk.ref_q[sk.idx("R Hand")])[0]
    wrist = np.degrees(np.arccos(np.clip(np.dot(qrot(world, unit(sk.ref_t[sk.idx("R Finger20")])), along), -1, 1)))
    cost = excess(wrist, 45, WRIST) + excess(roll, 70, ROLL) + ease + ((elbow - 25) / 90) ** 2
    if path is not None:
        across = path - blade * np.dot(path, blade)
        cost += 14 * (np.dot(across, flat) / max(1e-6, np.linalg.norm(across))) ** 2
    return float(cost), float(roll)


def polish(picks: np.ndarray, cost, scale: np.ndarray, loop: bool) -> None:
    """프레임마다 고른 값을 조금씩 옮겨, 불편함과 이웃 프레임에서의 꺾임을 함께 줄인다."""
    n = len(picks)

    def rough(f: int, pick) -> float:
        total = 0.0
        for c in (f - 1, f, f + 1):
            a, b = c - 1, c + 1
            if loop:
                a, m, b = a % (n - 1), c % (n - 1), b % (n - 1)
            elif a < 0 or b >= n:
                continue
            else:
                m = c
            va, vm, vb = (pick if i == f % (n - 1 if loop else n) else picks[i] for i in (a, m, b))
            bend = (va + vb) / 2 - vm
            bend = (bend + 180) % 360 - 180
            total += float(np.sum((bend / scale) ** 2)) * 5
        return total
    last = n - 1 if loop else n
    now = [cost(f, picks[f]) for f in range(last)]
    for step in (16.0, 8.0, 8.0, 4.0, 4.0, 2.0, 2.0, 1.0):
        for f in range(last):
            for axis in range(picks.shape[1]):
                for move in (-step, step):
                    trial = picks[f].copy()
                    trial[axis] += move
                    value = cost(f, trial)
                    if value + rough(f, trial) < now[f] + rough(f, picks[f]) - 1e-9:
                        picks[f], now[f] = trial, value
    if loop:
        picks[-1] = picks[0]


def excess(value, free: float, limit: float):
    """편한 범위를 넘으면 커지고 한계를 넘으면 급히 커지는 값."""
    value = np.abs(value)
    return (value / free) ** 2 + 60 * np.maximum(0, (value - limit) / 10) ** 2


def bake(sk: Skeleton, people: People, vanilla: dict[str, Animation], motion: Motion) -> tuple[Animation, dict]:
    right_grip = (vanilla[motion.grip[0]].t[motion.grip[1]], vanilla[motion.grip[0]].q[motion.grip[1]])
    frames = round(motion.seconds * FPS * 1.5) + 1  # 빠르게 휘두르는 동안에도 칼끝의 길이 모나지 않게 촘촘히 적는다
    phases = np.linspace(0, 1, frames)
    ready = motion.ready
    curves = {name: curve(motion.keys.get(name, ((0.0, value),)), motion.loop) for name, value in ready.items()}
    rows = [{name: at(p) for name, at in curves.items()} for p in phases]
    rigs, reports = zip(*(body(sk, right_grip, right_grip, row) for row in rows))
    weapon = sk.index["Weapon"]
    # 오른팔: 팔꿈치와 날의 돌림을 함께 고른다. 날의 기준면은 앞 프레임에서 이어받아 무기가 수직을 지날 때도 뒤집히지 않는다.
    blades = np.array([direction(row["blade_yaw"], row["blade_pitch"]) for row in rows])
    sides = [unit(np.cross(blades[0], UP if abs(blades[0][2]) < 0.9 else RIGHT))]
    for before, now in zip(blades, blades[1:]):
        carried = qrot(qbetween(before, now), sides[-1])
        sides.append(unit(carried - now * np.dot(carried, now)))
    sides = np.array(sides)
    if motion.loop:
        gap = np.arctan2(np.dot(np.cross(sides[-1], sides[0]), blades[0]), np.dot(sides[-1], sides[0]))
        sides = np.array([qrot(qaxis(blade, gap * p), side) for blade, side, p in zip(blades, sides, phases)])
    targets, costs = [], []
    for rig, row in zip(rigs, rows):
        bring_shoulder(rig, "R", row["r_fwd"], row["r_lift"])
        targets.append(hand_target(rig, "R", row))
    if motion.two_hands:
        for rig, row in zip(rigs, rows):
            bring_shoulder(rig, "L", row["l_fwd"], row["l_lift"])
        targets, shoulders, along = both_reach(sk, rigs, np.array(targets), blades, right_grip, motion.loop)
    arms, tried = [Arm(sk, "R").of(rig) for rig in rigs], [{} for _ in rigs]
    hold = rigs[0].lq[weapon]
    path = np.gradient(np.array(targets) + blades * 70, axis=0)
    cutting = [any(a <= p <= b for a, b in motion.swings) for p in phases]
    for f in range(frames):
        costs.append(np.array([[right_cost(people, arms[f], hold, tried[f], targets[f], e, blades[f], qrot(qaxis(blades[f], np.radians(r)), sides[f]),
                                           path[f] if cutting[f] else None) for r in ROLLS] for e in ELBOWS]).reshape(-1, 2))
    e, r = (g.ravel() for g in np.meshgrid(ELBOWS, ROLLS, indexing="ij"))
    turn = np.abs((r[:, None] - r[None, :] + 180) % 360 - 180)
    costs = np.array(costs)
    route = smoothest(costs[..., 0], (turn / 25) ** 2 + ((e[:, None] - e[None, :]) / 18) ** 2, motion.loop, costs[..., 1])
    # 고른 길을 다듬는다. 손목이 편하도록 날이 적은 방향에서 조금 벗어나는 것도 허락한다.
    picks = np.stack([e[route], np.degrees(np.unwrap(np.radians(r[route]))), np.zeros(frames), np.zeros(frames)], axis=1)

    def aimed(f: int, pick) -> tuple[np.ndarray, np.ndarray]:
        flat = sides[f]
        up = np.cross(blades[f], flat)
        tilt = qmul(qaxis(flat, np.radians(pick[2])), qaxis(up, np.radians(pick[3])))
        blade = qrot(tilt, blades[f])
        return blade, qrot(qaxis(blade, np.radians(pick[1])), qrot(tilt, flat))

    left_length = sum(np.linalg.norm(sk.ref_t[sk.idx(f"L {n}")]) for n in ("Forearm", "Hand"))

    def bent(f: int, pick) -> float:
        blade, flat = aimed(f, pick)
        cost = right_cost(people, arms[f], hold, tried[f], targets[f], pick[0], blade, flat, path[f] if cutting[f] else None)[0]
        if motion.two_hands:  # 왼손은 손잡이를 가로로 쥐므로, 팔이 자루와 나란해질수록 왼 손목이 꺾인다
            reach = targets[f] + blade * along - shoulders[f]
            far = np.linalg.norm(reach) / left_length
            cost += float(excess(np.degrees(np.arcsin(min(1.0, abs(np.dot(unit(reach), blade))))), 40, 62))
            cost += 60 * (max(0.0, far - 0.93) ** 2 + max(0.0, 0.42 - far) ** 2) / 0.03 ** 2
        return cost + (pick[2] ** 2 + pick[3] ** 2) / (9.0 if cutting[f] else 16.0) ** 2
    polish(picks, bent, np.array([14.0, 14.0, 9.0, 9.0]), motion.loop)
    worst: dict[str, float] = {}

    when: dict[str, float] = {}

    def note(name: str, value: float) -> None:
        if abs(value) > abs(worst.get(name, 0.0)):
            worst[name], when[name] = value, phases[f]

    left_picks = None
    if not motion.two_hands:
        goals = []
        for rig, row in zip(rigs, rows):
            bring_shoulder(rig, "L", row["l_fwd"], row["l_lift"])
            goals.append(hand_target(rig, "L", row))

        arms = [Arm(sk, "L").of(rig) for rig in rigs]

        def left_cost(f: int, pick) -> float:
            trial = Rig(arms[f].sk, arms[f].lt, arms[f].lq)
            reach_out(trial, "L", goals[f], pick[0])
            return (float(excess(np.array(share_upper(trial, "L")), 80, UPPER)) + people.cost("L UpperArm", trial.lq[trial.sk.idx("L UpperArm")])
                    + ((pick[0] + rows[f]["l_elbow"]) / 60) ** 2)
        table = np.array([[left_cost(f, (x,)) for x in -ELBOWS] for f in range(frames)])
        left_picks = -ELBOWS[smoothest(table, ((ELBOWS[:, None] - ELBOWS[None, :]) / 18) ** 2, motion.loop)][:, None].astype(float)
        polish(left_picks, left_cost, np.array([14.0]), motion.loop)
    for f, rig in enumerate(rigs):
        reach_out(rig, "R", targets[f], picks[f][0])
        note("R upper", share_upper(rig, "R"))
        blade, flat = aimed(f, picks[f])
        rig.set_world_rotation(sk.idx("R Hand"), qmul(quat_from_axes(np.cross(blade, flat), blade, flat), qconj(rig.lq[weapon])))
        note("R roll", share_roll(rig, "R")); note("R wrist", wrist_bend(rig, "R"))
        note("blade off", float(np.hypot(picks[f][2], picks[f][3])))
        if left_picks is not None:
            reach_out(rig, "L", goals[f], left_picks[f][0])
            note("L upper", share_upper(rig, "L"))
            rig.set_world_rotation(sk.idx("L Hand"), qmul(rig.world()[1][sk.idx("L Forearm")], sk.ref_q[sk.idx("L Hand")]))
            share_roll(rig, "L")
    if motion.two_hands:
        arms, held = [Arm(sk, "L").of(rig) for rig in rigs], [{} for _ in rigs]

        def grip_cost(f: int, pick) -> tuple[float, float]:
            spin = round(float(pick[1]), 3)
            if spin not in held[f]:
                held[f][spin] = left_on_handle(rigs[f], right_grip, spin, 0.0)
            goal, turned = held[f][spin]
            trial = Rig(arms[f].sk, arms[f].lt, arms[f].lq)
            points, _ = trial.world()
            upper, fore, hand = (trial.sk.idx(f"L {n}") for n in ("UpperArm", "Forearm", "Hand"))
            length = np.linalg.norm(trial.sk.ref_t[fore]) + np.linalg.norm(trial.sk.ref_t[hand])
            far = np.linalg.norm(goal - points[upper]) / length
            if not 0.3 < far < 0.984:
                return 1e4 * max(far, 1.0), 0.0
            reach_out(trial, "L", goal, pick[0])
            up = share_upper(trial, "L")
            trial.set_world_rotation(hand, turned)
            roll = share_roll(trial, "L")
            return float(excess(wrist_bend(trial, "L"), 45, WRIST) + excess(roll, 70, ROLL)
                         + excess(up, 90, UPPER) + people.cost("L UpperArm", trial.lq[upper]) + ((pick[0] + 25) / 90) ** 2 + 40 * max(0.0, far - 0.93)), roll
        spins = np.arange(-60.0, 181.0, 15.0)
        e2, s2 = (g.ravel() for g in np.meshgrid(-ELBOWS, spins, indexing="ij"))
        table = np.array([[grip_cost(f, pick) for pick in zip(e2, s2)] for f in range(frames)])
        table, rolls = table[..., 0], table[..., 1]
        if table.min(axis=1).max() > 9e3:
            raise ValueError("왼손이 자루에 닿지 않습니다: " + ", ".join(f"{phases[f]:.2f}({c / 1e4:.2f})" for f, c in enumerate(table.min(axis=1)) if c > 9e3))
        route = smoothest(table, ((s2[:, None] - s2[None, :]) / 18) ** 2 + ((e2[:, None] - e2[None, :]) / 18) ** 2, motion.loop, rolls)
        grips = np.stack([e2[route], s2[route]], axis=1).astype(float)
        polish(grips, lambda f, pick: grip_cost(f, pick)[0], np.array([14.0, 14.0]), motion.loop)
        for f, rig in enumerate(rigs):
            goal, turned = left_on_handle(rig, right_grip, grips[f][1], 0.0)
            reach_out(rig, "L", goal, grips[f][0])
            note("L upper", share_upper(rig, "L"))
            rig.set_world_rotation(sk.idx("L Hand"), turned)
            note("L roll", share_roll(rig, "L")); note("L wrist", wrist_bend(rig, "L"))
    rotations = np.array([rig.lq for rig in rigs])
    for frame in range(1, frames):
        flips = np.sum(rotations[frame] * rotations[frame - 1], axis=1) < 0
        rotations[frame, flips] *= -1
    scales = np.broadcast_to(sk.ref_s, (frames, len(sk.names), 3))
    clip = Animation(np.array([rig.lt for rig in rigs]), rotations, scales, motion.seconds, sk.names, [(0.0, MARK)])
    problems = []
    for name, limit in (("wrist", WRIST), ("roll", ROLL), ("upper", UPPER)):
        for key, value in worst.items():
            if key.endswith(name) and abs(value) > limit + 4:
                problems.append(f"{key} {value:.0f}도({when[key]:.2f})")
    for side in "RL":
        slip = max((rep[f"{side} short"] for rep in reports if rep[f"{side} planted"]), default=0.0)
        worst[f"{side} short"] = slip
        if slip > 1.5:
            at = [f"{phases[f]:.2f}" for f, rep in enumerate(reports) if rep[f"{side} planted"] and rep[f"{side} short"] > 1.5]
            problems.append(f"{side} 다리가 {slip:.1f} 모자람({', '.join(at[:8])})")
    for joint in people.samples:
        worst[f"{joint} off"] = max(people.off(joint, q[sk.idx(joint)]) for q in clip.q)
    points = np.array([world_pose(sk.parents, t, q)[0] for t, q in zip(clip.t, clip.q)])
    low = min(points[:, sk.idx(f"{s} Toe0"), 2].min() for s in "RL") - world_pose(sk.parents, sk.ref_t, sk.ref_q)[0][sk.idx("R Toe0")][2]
    worst["toe low"] = float(low)
    if low < -1.0:
        problems.append(f"발끝이 땅을 {-low:.1f}만큼 뚫음")
    quick = np.linalg.norm(np.diff(points, n=2, axis=0), axis=2)[:, [sk.idx(n) for n in ("Head", "Pelvis", "Spine2")]].max()
    worst["trunk jerk"] = float(quick)
    if motion.loop and np.abs(points[0] - points[-1]).max() > 2.0:
        problems.append(f"고리가 {np.abs(points[0] - points[-1]).max():.1f}만큼 벌어짐")
    return clip, worst, problems


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("archive", "motion-gen", "hkxc", "out"):
        parser.add_argument(f"--{name}", required=True, type=Path)
    parser.add_argument("--only", nargs="*", choices=MOTIONS)
    parser.add_argument("--draft", action="store_true", help="한계를 넘어도 멈추지 않고 그대로 쓴다")
    args = parser.parse_args()
    sys.path.append(str(args.motion_gen))
    from bsa_read import Bsa

    archive = Bsa(args.archive)
    sk = Skeleton(args.motion_gen / "data/skeleton.xml")
    people = People(args.motion_gen / "data/joint_db.npz")
    args.out.mkdir(parents=True, exist_ok=True)
    failed = False
    with tempfile.TemporaryDirectory(dir=args.out) as scratch:
        source, source_xml, binary, decoded = (Path(scratch) / f for f in ("a.hkx", "a.xml", "b.hkx", "b.xml"))
        vanilla = {}
        for name in args.only or MOTIONS:
            motion = MOTIONS[name]
            if motion.grip[0] not in vanilla:
                source.write_bytes(archive.read(f"{ANIMATIONS}/{motion.grip[0]}"))
                convert(args.hkxc, source, source_xml, "xml")
                vanilla[motion.grip[0]] = fit_to_skeleton(load_spline(str(source_xml)), sk)
            clip, worst, problems = bake(sk, people, vanilla, motion)
            print(f"{name}: {clip.nframes}장, " + ", ".join(f"{key} {value:.1f}" for key, value in worst.items()), flush=True)
            if problems:
                failed = True
                print(f"  {name} 확인 필요: " + "; ".join(problems), flush=True)
                if not args.draft:
                    continue
            xml = args.out / f"skill_{name}.xml"
            clip.save_xml(xml)
            convert(args.hkxc, xml, binary, "amd64")
            convert(args.hkxc, binary, decoded, "xml")
            verify_transforms(clip, decoded)
            if MARK not in decoded.read_text(encoding="utf-8"):
                raise ValueError("진행을 따라가게 하는 주석이 사라졌습니다.")
            binary.replace(xml.with_suffix(".hkx"))
    if failed and not args.draft:
        raise SystemExit(2)


if __name__ == "__main__":
    main()
