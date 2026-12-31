"""스킬을 쓰는 동안의 캐릭터 동작을 만들어 HKX로 쓴다.

회오리바람과 같은 방식으로 쓴다. 서 있거나 걷고 달리는 클립을 OAR이 이 클립으로 바꾸고, DLL이 스킬의 진행에 맞춰 클립의 시간을 넘긴다
(plugin/src/runtime/SkillMotion.cpp). 엔진의 공격 상태에 들어가지 않으므로 타격 주석을 넣지 않는다. 피해는 스킬 코드가 준다.
위로 뛰고 앞으로 나가는 거리도 DLL이 몸을 옮겨 만든다. 클립은 제자리에서 취하는 자세만 담는다.

바탕은 스카이림의 전투 동작이다. 사람이 온몸으로 한 동작에서 스킬에 맞는 구간을 골라 빠르기를 바꾸고 이어 붙인다. 각도를 손으로 적은 표로
만들었더니 준비와 휘두르기가 끊겨 보였다. 아래 표에는 어느 동작의 어느 구간을 언제 보일지만 적는다. 결과에 원본의 값이 그대로 들어가므로
만든 파일은 저장소에 넣지 않는다(out/은 .gitignore).

사용:
  python gen_skill_motion.py --archive "<Data>/Skyrim - Animations.bsa" --motion-gen <motion_gen> --hkxc <hkxc.exe> --out out
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path
import sys
import tempfile

import numpy as np

from gen_cyclone_loop import ANIMATIONS, FORWARD
from gen_rain_release import convert, verify_transforms
from hkxanim import Animation, Skeleton, fit_to_skeleton, load_spline, qbetween, qconj, qmul, qnorm, qrot, world_pose
from motion_form import faults, piece

FPS = 45  # 빠르게 휘두르는 동안에도 칼끝의 길이 모나지 않게 촘촘히 적는다
MARK = "SkyrimPoE.SkillMotion"  # DLL이 이 주석이 있는 클립을 스킬의 진행에 맞춰 넘긴다
Keys = tuple[tuple[float, float], ...]


@dataclass(frozen=True)
class Beat:
    """바탕 동작 하나의 한 구간. keys는 (만들 클립의 자리, 바탕 동작의 자리)이고 둘 다 전체 길이를 1로 본다."""
    clip: str
    keys: Keys
    flip: bool = False           # 왼손으로 한 동작을 오른손으로 뒤집는다
    arms: "Beat | None" = None   # 상체를 다른 동작에서 가져온다


@dataclass(frozen=True)
class Motion:
    seconds: float               # 클립의 길이. DLL이 진행에 맞춰 늘이고 줄인다
    grip: str
    beats: tuple[Beat, ...]
    loop: bool = False
    carried: tuple[float, float] | None = None  # DLL이 몸을 옮기는 동안. 이때는 발을 붙들지 않는다
    braced: tuple[str, float, float] | None = None  # 체중을 실은 발. (쪽, 디딘 때, 떼는 때) 동안 디딘 자리에 둔다
    stances: bool = False        # 이어지지 않는 자세 넷이다(stances)
    reload: tuple[float, float, float] | None = None  # 연타 사이에 골반을 뒤로 실었다가 다시 민다. (시작, 끝, 유닛)


def beat(clip: str, *pairs: float, **more) -> Beat:
    return Beat(clip, tuple(zip(pairs[::2], pairs[1::2])), **more)


def cuts(*rows, contact: float = 0.36, lap: float = 0.24) -> tuple[Beat, ...]:
    """네 번 이어지는 연타. 한 번이 클립의 4분의 1이다. 줄마다 (동작, 준비, 닿는 때, 끝)이고 앞뒤 것과 lap만큼 겹쳐 섞는다."""
    found = []
    for i in range(-1, len(rows) + 1):  # 끝에서 처음으로 이어지도록 한 번씩 더 둔다
        clip, ready, hit, end, *flip = rows[i % len(rows)]
        found.append(beat(clip, *(x for at, source in ((-lap, ready), (contact, hit), (1.0 + lap, end)) for x in ((i + at) / len(rows), source)), flip=bool(flip)))
    return tuple(found)


STANCE = 18  # 자세 하나를 적는 장 수. 처음과 끝의 한 장에는 이웃 자세가 섞이므로 DLL이 건너뛴다(MotionClock의 kStanceEdge)



def stances(grip: str, *rows) -> Motion:
    """순간이동하며 베는 연타. 옮겨 설 때마다 날이 적의 앞을 지나는 순간으로 나타나, 사람이 휘두르는 빠르기로 지나가고 늦춰진다.

    줄마다 (동작, 닿기 0.04초 앞, 닿는 때, 닿은 뒤 0.045초)다. 다리와 몸통까지 한 동작에서 가져온다. 준비부터 휘두르면 몸이 크게 왕복해 어느 것도
    읽히지 않고, 다 벤 자세로 멈춰 있으면 허공을 치는 것처럼 보인다. 날이 적을 지나쳐 멀리 가기 전에 늦춘다.
    """
    found = []
    for i, (clip, came, hit, still) in enumerate(rows):
        at = [(i + x) / len(rows) for x in (-0.045, 1 / STANCE, 0.36, 0.62, 1 - 1 / STANCE, 1.045)]
        found.append(Beat(clip, tuple(zip(at, (came, came, hit, hit + (still - hit) * 0.7, still, still)))))
    return Motion(len(rows) * STANCE / FPS, grip, tuple(found), stances=True)


GRIPS = {"one": "1hm_idle", "dual": "dw1hm1hmidle", "two": "2hm_idle", "heavy": "2hw_idle", "shield": "shd_blockidle"}

MOTIONS = {
    # 도약 강타: 달려 뛰어오르며 머리 위로 들었다가 내려찍고, 무릎을 굽혀 버틴 뒤 일어선다.
    "leap_one": Motion(1.4, "one", (beat("1hm_attackpowerforwardsprint", 0, .04, .28, .17, .56, .39, .65, .50, .72, .53, .86, .60), beat("1hm_attackpower", .66, .56, 1, 1)), carried=(.24, .60), braced=("R", .60, .68)),
    "leap_dual": Motion(1.4, "dual", (beat("1hm_attackpowerforwardsprint", 0, .04, .28, .17, .56, .39, .65, .50, .72, .53, .86, .60), beat("1hm_attackpower", .66, .56, 1, 1)), carried=(.24, .60), braced=("R", .60, .68)),
    "leap_heavy": Motion(1.4, "heavy", (beat("2hw_attackpowerforwardsprint", 0, .06, .28, .23, .56, .42, .65, .49, .72, .54, .86, .61), beat("2hw_attackpower", .66, .52, 1, 1)), carried=(.24, .60), braced=("R", .60, .68)),
    # 온힘으로 내려치기: 발을 디디며 머리 위로 들었다가 온몸을 접으며 내려친다.
    "smash_one": Motion(1.3, "one", (beat("1hm_attackpower", 0, .05, .65, .50, 1, 1),)),
    "smash_dual": Motion(1.3, "dual", (beat("dw1hm1hmidle", 0, 0, .20, .1), beat("paired_1hmkillmovedualwielda", .02, .42, .50, .68, .65, .765, .76, .81, .86, .86), beat("dw1hm1hmidle", .74, .5, 1, .7))),
    "smash_heavy": Motion(1.5, "heavy", (beat("2hw_attackpower", 0, .05, .65, .475, 1, 1),)),
    # 산산조각: 크게 디디며 내려찍고, 그 힘에 끌려 왼쪽으로 한 바퀴 돌아 낮게 내려선다. 도는 발놀림은 몸이 스스로 도는 쌍수 강공격의 것이다.
    # 팔은 내려찍은 뒤의 낮은 자리에 둔다. 쌍수 강공격의 팔까지 쓰면 두 번째로 휘둘러 헛치는 것처럼 보인다.
    "sunder_one": Motion(1.4, "one", (beat("1hm_attackpower", 0, .16, .18, .36, .31, .52, .46, .58), beat("dw1hm1hm_specialattackpower", .33, .27, .74, .67, .94, .80, arms=beat("1hm_attackpower", .33, .53, .72, .72, .94, .92)), beat("1hm_idle", .80, .1, 1, .2))),
    "sunder_dual": Motion(1.4, "dual", (beat("1hm_attackpower", 0, .16, .18, .36, .31, .52, .46, .58), beat("dw1hm1hm_specialattackpower", .33, .27, .74, .67, .94, .80, arms=beat("1hm_attackpower", .33, .53, .72, .72, .94, .92)), beat("dw1hm1hmidle", .80, .1, 1, .2))),
    "sunder_heavy": Motion(1.4, "heavy", (beat("2hw_attackpower", 0, .22, .18, .40, .31, .50, .46, .54), beat("dw1hm1hm_specialattackpower", .33, .27, .74, .67, .94, .80, arms=beat("2hw_attackpower", .33, .49, .72, .82, .94, .95)), beat("2hw_idle", .80, .1, 1, .2))),
    # 망치 던지기: 양손은 몸을 돌려 옆으로, 한손은 머리 위로 던진다. 놓는 때는 .42다.
    "hurl_one": Motion(1.2, "one", (beat("1hm_attackpower", 0, .08, .42, .48, .62, .56, 1, 1),)),
    "hurl_dual": Motion(1.2, "dual", (beat("1hm_attackpower", 0, .08, .42, .48, .62, .56, 1, 1),)),
    "hurl_heavy": Motion(1.6, "heavy", (beat("2hw_attackright", 0, .08, .42, .42, 1, 1),)),
    # 찢는 질주: 낮게 웅크려 날을 뒤로 당겼다가 튀어 나가며 벤다. 몸은 .34에서 나가고 날은 .50에서 닿는다.
    "rend_one": Motion(1.0, "one", (beat("1hm_sneakattackpowerforward", 0, .08, .34, .30, .50, .455, .64, .56, .90, .80), beat("1hm_idle", .72, .1, 1, .2)), carried=(.33, .52)),
    "rend_dual": Motion(1.0, "dual", (beat("1hm_sneakattackpowerforward", 0, .08, .34, .30, .50, .455, .64, .56, .90, .80), beat("dw1hm1hmidle", .72, .1, 1, .2)), carried=(.33, .52)),
    "rend_two": Motion(1.1, "two", (beat("2hm_attackpowerforwardsprint", 0, .07, .34, .20, .50, .485, .64, .56, 1, .90),), carried=(.33, .52)),
    # 한 번 크게 베기: 피 묻은 칼날
    "swing_one": Motion(1.1, "one", (beat("1hm_attackright", 0, .10, .40, .36, 1, 1),)),
    "swing_dual": Motion(1.2, "dual", (beat("dw1hm1hm_powerattack", 0, .14, .40, .43, 1, 1),)),
    "swing_two": Motion(1.4, "two", (beat("2hm_attackright", 0, .16, .40, .415, 1, 1),)),
    # 연타: 가로 베기, 되받아 베기, 내려찍기, 올려 베기. 한 번이 4분의 1이다.
    "flurry_one": Motion(1.6, "one", cuts(("1hm_attackright", .24, .36, .48), ("1hm_attackleft", .29, .41, .53), ("1hm_attackpower", .37, .49, .58), ("1hm_sneakattackpowerright", .27, .39, .52)), loop=True),
    "flurry_dual": Motion(1.6, "dual", cuts(("dw1hm1hm_attackright", .235, .344, .46), ("dw1hm1hm_powerattack", .31, .43, .54), ("dw_attackpowerstab", .37, .51, .66), ("paired_1hmkillmovedualwielda", .69, .765, .82)), loop=True),
    "flurry_two": Motion(1.6, "two", cuts(("2hm_attackright", .31, .415, .52), ("2hm_attackleft", .29, .385, .50), ("2hm_attackpower", .34, .44, .52), ("2hm_attackpower3slashcombo", .55, .65, .74)), loop=True),
    # 내장 적출: 내려 베기, 되받아 베기, 낮게 가로 베기, 되받아 베기. 날이 적의 앞을 지나는 순간만 쓴다.
    "evis_one": stances("one", ("1hm_attackpowerfwd", .4850, .5250, .5554), ("1hm_attackpowerright", .5021, .5536, .5926), ("1hm_sneakattackpowerleft", .3644, .4094, .4435), ("1hm_sneakattackleft", .3586, .4148, .4574)),
    "evis_dual": stances("dual", ("dw1hm1hm_specialattackpower", .3968, .4295, .4543), ("dw1hm1hm_powerattack", .4072, .4472, .4776), ("dw_attackpowerknifeslashcombo", .3904, .4161, .4356), ("dwrunleft_attackright", .3007, .3481, .3840)),
    "evis_two": stances("two", ("2hm_attackpowerforward", .4100, .4357, .4552), ("2hm_attackpowerright", .5332, .5589, .5784), ("2hm_attackpowerleft", .4207, .4464, .4659), ("2hm_runrightattackleft", .3804, .4104, .4332)),
    # 단검 연타: 깊이 디디며 찌르고 긋는다.
    "stabs_one": Motion(1.6, "one", cuts(("dw_attackpowerstab", .37, .51, .66, True), ("dw1hm1hm_attackright", .235, .344, .46, True), ("dw_attackpowerstab", .37, .51, .66, True), ("sneak_1hmattacklefthand", .30, .42, .54, True)), loop=True, reload=(.38, .57, 4.0)),
    "stabs_dual": Motion(1.6, "dual", cuts(("dw_attackpowerstab", .37, .51, .66), ("dw1hm1hm_powerattack", .31, .43, .54), ("paired_1hmkillmovedualwielda", .16, .26, .36), ("dw1hm1hm_attackright", .235, .344, .46)), loop=True),
    # 올려 베기: 낮게 감았다가 아래에서 위로 벤다.
    "rise_one": Motion(1.0, "one", (beat("1hm_sneakattackpowerright", 0, .18, .40, .40, .60, .52, .86, .72), beat("1hm_idle", .70, .1, 1, .2))),
    "rise_dual": Motion(1.0, "dual", (beat("1hm_sneakattackpowerright", 0, .18, .40, .40, .60, .52, .86, .72), beat("dw1hm1hmidle", .70, .1, 1, .2))),
    "rise_two": Motion(1.2, "two", (beat("paired_2hmkillmoveunderswingleg", 0, .05, .22, .12, .40, .20, .47, .31, .60, .43, .90, .50), beat("2hm_idle", .72, .1, 1, .2))),
    # 검투사의 기량: 한 바퀴 돌며 두 번 벤다.
    "twin_dual": Motion(1.2, "dual", (beat("dw1hm1hm_specialattackpower", 0, .28, .30, .44, .62, .65, 1, 1),)),
    # 칼날 선회: 돌면서 칼을 흩뿌린다.
    "twirl_one": Motion(0.9, "one", (beat("1hm_attackpowerright", 0, .08, .10, .20, .70, .66, .94, .78), beat("1hm_idle", .72, .1, 1, .2)), carried=(0, .75)),
    "twirl_dual": Motion(0.9, "dual", (beat("dw_attackpowerright", 0, .06, .10, .16, .80, .80, 1, 1),), carried=(0, .75)),
    # 던지기: 품에서 바깥으로 뿌린다.
    "throw_one": Motion(0.9, "one", (beat("1hm_attackleft", 0, .22, .25, .41, 1, 1),)),
    "throw_dual": Motion(0.9, "dual", (beat("dw1hm1hm_powerattack", 0, .26, .25, .43, 1, 1),)),
    # 뛰며 뿌리기
    "hop_one": Motion(0.9, "one", (beat("paired_1hmkillmoved", 0, .05, .30, .235, .58, .37, .82, .48), beat("1hm_idle", .66, .1, 1, .2)), carried=(0, .34)),
    "hop_dual": Motion(0.9, "dual", (beat("paired_1hmkillmoved", 0, .05, .30, .235, .58, .37, .82, .48, arms=beat("dw1hm1hm_powerattack", 0, .20, .30, .435, .82, .60)), beat("dw1hm1hmidle", .66, .1, 1, .2)), carried=(0, .34)),
    # 치켜들기: 아래에서 쓸어 올린 무기를 하늘로 세우고 잠깐 버틴다. 양손 무기도 한 손으로 치켜든다.
    "raise_one": Motion(1.2, "one", (beat("1hm_idle", 0, 0, .20, .1), beat("1hm_sneakattackpowerright", 0, .30, .32, .50, .76, .62), beat("1hm_idle", .58, .1, 1, .2))),
    "raise_dual": Motion(1.2, "dual", (beat("dw1hm1hmidle", 0, 0, .20, .1), beat("paired_1hmkillmovedualwielda", 0, .40, .36, .60, .76, .65), beat("dw1hm1hmidle", .58, .5, 1, .7))),
    "raise_two": Motion(1.2, "two", (beat("2hm_idle", 0, 0, .20, .1), beat("1hm_sneakattackpowerright", 0, .30, .32, .50, .76, .62), beat("2hm_idle", .58, .1, 1, .2))),
    "raise_heavy": Motion(1.2, "heavy", (beat("2hw_idle", 0, 0, .20, .1), beat("1hm_sneakattackpowerright", 0, .30, .32, .50, .76, .62), beat("2hw_idle", .58, .1, 1, .2))),
    # 함성: 앞으로 디디며 무기와 주먹을 들고 외친다.
    "cry_one": Motion(1.4, "one", (beat("1hm_idle", 0, 0, .20, .05), beat("1hm_attackpower", .04, 0, .20, .05, .34, .115, .52, .145, .82, .15), beat("1hm_idle", .54, .1, 1, .2))),
    "cry_dual": Motion(1.4, "dual", (beat("dw1hm1hmidle", 0, 0, .20, .05), beat("1hm_attackpower", .04, 0, .20, .05, .34, .115, .52, .145, .82, .15), beat("dw1hm1hmidle", .54, .1, 1, .2))),
    "cry_two": Motion(1.4, "two", (beat("2hm_idle", 0, 0, .20, .05), beat("2hm_attackpower", .04, .08, .20, .135, .34, .20, .52, .245, .82, .25), beat("2hm_idle", .54, .1, 1, .2))),
    "cry_heavy": Motion(1.4, "heavy", (beat("2hw_idle", 0, 0, .20, .05), beat("2hw_attackpower", .04, .10, .20, .155, .34, .225, .52, .27, .82, .275), beat("2hw_idle", .54, .1, 1, .2))),
    # 날 벼리기: 무기를 품으로 당겼다가 바깥으로 뿌린다.
    "gird_one": Motion(1.1, "one", (beat("1hm_attackleft", 0, .02, .36, .30, .46, .335, .60, .45, 1, 1),)),
    "gird_dual": Motion(1.1, "dual", (beat("dw1hm1hm_powerattack", 0, .02, .36, .31, .46, .36, .60, .46, 1, 1),)),
    "gird_two": Motion(1.3, "two", (beat("2hm_idle", 0, 0, .28, .1), beat("2hm_attackleft", .02, .20, .36, .29, .46, .32, .60, .43, 1, 1))),
    # 방패 두드리기: 방어 자세에서 무기를 머리 옆까지 들었다가 방패를 친다. .42에서 다 들고 있다.
    "drum_shield": Motion(0.8, "shield", (beat("combatidleshieldhit", 0, .36, .42, .50, .60, .60, 1, .78),)),
}
UPPER = ("Spine", "Spine1", "Spine2", "Neck", "Head", "Clavicle", "UpperArm", "Forearm", "Hand", "Finger", "Pauldron", "Weapon", "Shield", "UpperarmTwist")
LIMBS = [(f"{s} {a}", f"{s} {b}", f"{s} {c}") for s in "RL" for a, b, c in (("Thigh", "Calf", "Foot"), ("UpperArm", "Forearm", "Hand"))]


def curve(keys: Keys):
    """이웃한 키 사이에서 넘치지 않는 3차 곡선. 바탕 동작의 빠르기가 구간이 바뀌는 자리에서 갑자기 변하지 않는다."""
    t, v = (np.array(c, float) for c in zip(*keys))
    h, d = np.diff(t), np.diff(v) / np.diff(t)
    m = np.concatenate([d[:1], np.zeros(max(0, len(t) - 2)), d[-1:]])
    for i in range(1, len(t) - 1):
        if d[i - 1] * d[i] > 0:
            a, b = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]
            m[i] = (a + b) / (a / d[i - 1] + b / d[i])

    def at(p: float) -> float:
        i = int(np.clip(np.searchsorted(t, p, side="right") - 1, 0, len(h) - 1))
        u = np.clip((p - t[i]) / h[i], 0, 1)
        return float((2 * u**3 - 3 * u**2 + 1) * v[i] + (u**3 - 2 * u**2 + u) * h[i] * m[i] + (3 * u**2 - 2 * u**3) * v[i + 1] + (u**3 - u**2) * h[i] * m[i + 1])
    return at


def mix(a: np.ndarray, b: np.ndarray, w) -> np.ndarray:
    """뼈마다 가까운 쪽으로 도는 구면 보간"""
    d = np.sum(a * b, axis=-1, keepdims=True)
    b, d = np.where(d < 0, -b, b), np.minimum(np.abs(d), 1.0)
    angle = np.arccos(d)
    small = angle < 1e-4
    s = np.where(small, 1.0, np.sin(angle))
    q = np.where(small, (1 - w) * a + w * b, (np.sin((1 - w) * angle) * a + np.sin(w * angle) * b) / s)
    return q / np.linalg.norm(q, axis=-1, keepdims=True)


class Take:
    """스켈레톤 전체에 맞춘 바탕 동작"""

    def __init__(self, sk: Skeleton, clip: Animation):
        self.sk, self.t, self.q = sk, clip.t.copy(), clip.q.copy()
        for f in range(1, len(self.q)):
            self.q[f, np.sum(self.q[f] * self.q[f - 1], axis=1) < 0] *= -1

    def at(self, phase: float) -> tuple[np.ndarray, np.ndarray]:
        x = np.clip(phase, 0, 1) * (len(self.t) - 1)
        i = min(int(x), len(self.t) - 2) if len(self.t) > 1 else 0
        j, w = min(i + 1, len(self.t) - 1), x - i
        return self.t[i] * (1 - w) + self.t[j] * w, mix(self.q[i], self.q[j], w)


class Library:
    def __init__(self, sk: Skeleton, read):
        self.sk, self.read, self.takes = sk, read, {}

    def take(self, name: str, flip: bool = False) -> Take:
        if (name, flip) not in self.takes:
            self.takes[name, flip] = mirrored(self.sk, self.take(name), self.take(GRIPS["one"])) if flip else self.load(name)
        return self.takes[name, flip]

    def load(self, name: str) -> Take:
        clip = self.read(name)
        if name.startswith("paired_"):  # 둘이 함께 하는 동작이다. 때리는 쪽의 뼈만 이름으로 고르고, 상대에게 다가간 거리는 뺀다
            keep = [i for i, bone in enumerate(clip.track_names) if bone in self.sk.index]
            clip = replace_tracks(clip, keep, [self.sk.index[clip.track_names[i]] for i in keep])
        clip = fit_to_skeleton(clip, self.sk)
        if name.startswith("paired_"):
            root, com = self.sk.idx("Root"), self.sk.idx("COM")
            clip.t[:, root], clip.q[:, root] = self.sk.ref_t[root], self.sk.ref_q[root]
            clip.t = np.where(np.isfinite(clip.t), clip.t, self.sk.ref_t)  # 쓰지 않는 소품 뼈의 자리가 비어 있다
            rest = self.take(GRIPS["one"]).t[0, com]
            wide = 15
            padded = np.pad(clip.t[:, com, :2], ((wide, wide), (0, 0)), mode="edge")
            drift = np.array([padded[f:f + 2 * wide + 1].mean(axis=0) for f in range(clip.nframes)])
            clip.t[:, com, :2] += rest[:2] - drift
        return Take(self.sk, clip)


def replace_tracks(clip: Animation, keep: list[int], bones: list[int]) -> Animation:
    found = Animation(clip.t[:, keep], clip.q[:, keep], clip.s[:, keep], clip.duration, [clip.track_names[i] for i in keep], clip.annotations)
    found.track_to_bone = bones
    return found


def partner(name: str) -> str:
    """반대쪽 뼈의 이름"""
    for left, right in ((" L ", " R "), (" R ", " L ")):
        if left in name:
            return name.replace(left, right).replace(f"[{left[1]}", f"[{right[1]}")
    return name.translate(str.maketrans("LR", "RL")) if name.startswith(("SkirtL", "SkirtR")) else name


def mirrored(sk: Skeleton, take: Take, grip: Take) -> Take:
    """좌우를 바꾼다. 기준 자세에서 얼마나 돌았는지를 거울에 비춘다. 무기를 쥔 손가락과 무기의 자리는 오른손으로 쥔 동작에서 가져온다."""
    side = np.array([1.0, -1.0, -1.0, 1.0])
    other = [sk.index[partner(name)] for name in sk.names]
    _, rest = world_pose(sk.parents, sk.ref_t, sk.ref_q)
    weapon, shield, com = sk.index["Weapon"], sk.index["Shield"], sk.idx("COM")
    fixed = [i for i, name in enumerate(sk.names) if "Finger" in name or name in ("Weapon", "Shield")]
    out = Take.__new__(Take)
    out.sk, out.t, out.q = sk, np.tile(sk.ref_t, (len(take.t), 1, 1)), np.zeros_like(take.q)
    out.t[:, com] = take.t[:, com] * [-1, 1, 1]
    for f in range(len(take.t)):
        _, world = world_pose(sk.parents, take.t[f], take.q[f])
        turned = np.array([qmul(qmul(world[o], qconj(rest[o])) * side, rest[i]) for i, o in enumerate(other)])
        blade = qrot(world[shield], FORWARD) * [-1, 1, 1]
        for i, p in enumerate(sk.parents):
            out.q[f, i] = turned[i] if p < 0 else qnorm(qmul(qconj(turned[p]), turned[i]))
        out.t[f, fixed], out.q[f, fixed] = grip.t[0, fixed], grip.q[0, fixed]
        # 두 손은 무기를 쥔 각도가 조금 다르다. 날이 거울 속과 같은 곳을 보도록 손목을 돌린다.
        hand = sk.parents[weapon]
        held = qrot(qmul(turned[hand], out.q[f, weapon]), FORWARD)
        fore = turned[sk.parents[hand]]
        out.q[f, hand] = qnorm(qmul(qconj(fore), qmul(qbetween(held, blade), turned[hand])))
        if f:
            out.q[f, np.sum(out.q[f] * out.q[f - 1], axis=1) < 0] *= -1
    return out


def bend_to(sk: Skeleton, t: np.ndarray, q: np.ndarray, limb: tuple[str, str, str], goal: np.ndarray, turned: np.ndarray, hinge: np.ndarray | None = None) -> None:
    """팔이나 다리의 끝을 goal에 두고 turned로 돌린다. 굽히는 면은 그대로 두므로 원래 자세에서 가장 적게 바뀐다.

    곧게 편 팔다리에는 굽히는 면이 없다. 아랫마디가 도는 축인 hinge를 주면 그 축으로 굽히고, 없으면 그대로 둔다.
    """
    a, b, c = (sk.idx(name) for name in limb)
    p, w = world_pose(sk.parents, t, q)
    upper, lower = np.linalg.norm(p[b] - p[a]), np.linalg.norm(p[c] - p[b])
    far = np.clip(np.linalg.norm(goal - p[a]), abs(upper - lower) + 0.5, (upper + lower) * 0.995)
    now = np.linalg.norm(p[c] - p[a])
    side = np.cross(p[b] - p[a], p[c] - p[b])
    if hinge is not None and np.linalg.norm(side) < 0.002 * upper * lower:
        side = qrot(w[b], hinge)
    if np.linalg.norm(side) < 1e-6 or far < 1e-6:
        return
    side /= np.linalg.norm(side)

    def corner(d: float) -> float:
        return np.arccos(np.clip((upper**2 + lower**2 - d**2) / (2 * upper * lower), -1, 1))
    turn = corner(now) - corner(far)
    s = np.sin(turn / 2)
    fold = np.array([*(side * s), np.cos(turn / 2)])
    end = p[b] + qrot(fold, p[c] - p[b])
    swing = qbetween(end - p[a], goal - p[a])
    wa = qmul(swing, w[a])
    wb = qmul(swing, qmul(fold, w[b]))
    q[a] = qnorm(qmul(qconj(w[sk.parents[a]]), wa))
    q[b] = qnorm(qmul(qconj(wa), wb))
    q[c] = qnorm(qmul(qconj(wb), turned))


def footing(path: np.ndarray, down: np.ndarray, dt: float, pinned: bool) -> list[tuple[int, int, np.ndarray]]:
    """발끝이 지나간 자리에서 어디에 언제까지 디딜지 고른다. (처음 장, 마지막 장, 자리)의 목록을 돌려준다.

    한자리에 둔 동안의 어긋남과 걸음의 수를 함께 줄인다. 공중에 있는 동안 옮기는 걸음은 값이 없고, 바닥에서 끌던 것을 걸음으로 바꾸는 데는 값이 든다.
    """
    n, step, dragged = len(path), 500.0, 8.0
    quick, slow = max(2, round(0.13 / dt)), round(0.28 / dt)
    weight = np.ones(n)
    if pinned:  # 처음과 끝은 평소 자세와 이어지는 자리다
        weight[[0, -1]] = 20.0
    run = lambda v: np.concatenate([np.zeros((1, *np.shape(v)[1:])), np.cumsum(v, axis=0)])
    w, wx, wxx = run(weight), run(weight[:, None] * path), run(weight * np.sum(path**2, axis=1))
    air, ground = run((~down).astype(float)), run(down.astype(float))

    def hold(a: int, b: int) -> float:  # a와 b를 넣은 구간
        if air[b + 1] - air[a] > 0:
            return np.inf
        mass, total = w[b + 1] - w[a], wx[b + 1] - wx[a]
        return float(wxx[b + 1] - wxx[a] - total @ total / mass)

    # best[i]는 i에서 디딤이 끝날 때까지의 가장 작은 값, come[i]는 그 디딤이 시작한 장과 그 앞의 디딤이 끝난 장이다.
    best, come = np.full(n, np.inf), [(0, -1)] * n
    begin, since = np.full(n, np.inf), [-1] * n
    for b in range(n):
        if not down[b]:
            continue
        begin[b] = 0.0 if ground[b] == 0 else np.inf  # 처음 디디기 전에는 떠 있다
        for a in range(b - quick + 1):
            if best[a] < np.inf:
                lifted = air[b] - air[a + 1]
                if b - a > slow and lifted < 0.6 * (b - a - 1):  # 바닥에 있던 발을 오래 들고 있으면 원래 보폭이 사라진다
                    continue
                cost = best[a] + dragged * (ground[b] - ground[a + 1]) + (0.0 if lifted >= quick - 1 else step)
                if cost < begin[b]:
                    begin[b], since[b] = cost, a
        for a in range(b, -1, -1):
            if not down[a]:
                break
            cost = begin[a] + hold(a, b)
            if cost < best[b]:
                best[b], come[b] = cost, (a, since[a])
    if not down.any():
        return []
    last = int(np.flatnonzero(down)[-1])
    found = []
    while last >= 0:
        first, before = come[last]
        found.append((first, last, (wx[last + 1] - wx[first]) / (w[last + 1] - w[first])))
        last = before
    return found[::-1]


def stepped(path: np.ndarray, down: np.ndarray, holds: list[tuple[int, int, np.ndarray]]) -> np.ndarray:
    """디딘 동안은 한자리에 두고, 옮길 때는 들어서 옮긴 발끝의 길"""
    out = path.copy()
    for a, b, at in holds:
        out[a:b + 1, :2] = at
    for (_, a, here), (b, _, there) in zip(holds, holds[1:]):
        u = np.linspace(0, 1, b - a + 1)[:, None]
        share = u * u * (3 - 2 * u)
        walked = path[a:b + 1, :2] + (here - path[a, :2]) * (1 - share) + (there - path[b, :2]) * share
        straight = here * (1 - share) + there * share
        lifted = np.mean(~down[a:b + 1])
        out[a:b + 1, :2] = straight + (walked - straight) * min(1.0, 2 * lifted)
        need = np.clip(0.12 * np.linalg.norm(there - here) + 2, 2, 9) - (path[a:b + 1, 2].max() - path[[a, b], 2].min())
        out[a:b + 1, 2] += max(0.0, need) * 4 * u[:, 0] * (1 - u[:, 0])
    return out


def settle_feet(sk: Skeleton, ts: np.ndarray, qs: np.ndarray, motion: Motion) -> None:
    """디딘 발이 바닥에서 끌리지 않게 한다. 나아가며 하던 동작을 제자리로 옮기거나 두 동작을 섞으면 발이 바닥을 쓸고 지나간다."""
    frames, dt = len(ts), motion.seconds / (len(ts) - 1)
    world = [world_pose(sk.parents, t, q) for t, q in zip(ts, qs)]
    where = np.array([p for p, _ in world])
    spans = [(0, frames - 1)]
    if motion.carried:
        a, b = (round(x * (frames - 1)) for x in motion.carried)
        spans = [(x, y) for x, y in ((0, a), (b, frames - 1)) if y - x > 0.2 / dt]
    goals = {}
    for side in "RL":
        toe = where[:, sk.idx(f"{side} Toe0")]
        down = toe[:, 2] < np.percentile(toe[:, 2], 5) + 2.5
        if motion.braced and motion.braced[0] == side:
            a, b = (round(x * (frames - 1)) for x in motion.braced[1:])
            toe = toe.copy()
            toe[a:b + 1], down[a:b + 1] = [*toe[a, :2], toe[a:b + 1, 2].min()], True
        goal = toe.copy()
        for a, b in spans:
            if motion.loop:  # 끝에서 처음으로 이어지는 걸음도 고르게 세 번 잇대어 가운데 것을 쓴다
                around = np.concatenate([np.arange(frames - 1)] * 3 + [[0]])
                goal = stepped(toe[around], down[around], footing(toe[around, :2], down[around], dt, False))[frames - 1:2 * frames - 1]
            else:
                goal[a:b + 1] = stepped(toe[a:b + 1], down[a:b + 1], footing(toe[a:b + 1, :2], down[a:b + 1], dt, True))
        goals[side] = goal
    # 다리가 닿지 않으면 골반을 낮춘다. 끝까지 편 다리는 한 장에 꺾여 보인다.
    com, sink = sk.idx("COM"), np.zeros(frames)
    ankles = {}
    for side, goal in goals.items():
        hip, knee, foot, toe = (where[:, sk.idx(f"{side} {part}")] for part in ("Thigh", "Calf", "Foot", "Toe0"))
        ankles[side] = foot + goal - toe
        reach = 0.985 * (np.linalg.norm(knee - hip, axis=1) + np.linalg.norm(foot - knee, axis=1))
        reach = np.maximum(reach, np.linalg.norm(foot - hip, axis=1))  # 바탕 동작이 이미 편 만큼은 둔다
        flat = np.linalg.norm((ankles[side] - hip)[:, :2], axis=1)
        sink = np.maximum(sink, (hip - ankles[side])[:, 2] - np.sqrt(np.maximum(0.0, reach**2 - flat**2)))
    wide = max(1, round(0.12 / dt))
    pad = "wrap" if motion.loop else "edge"
    eased = np.array([np.pad(sink, wide, mode=pad)[f:f + 2 * wide + 1].max() for f in range(frames)])
    window = np.hanning(2 * wide + 3)[1:-1]
    eased = np.convolve(np.pad(eased, wide, mode=pad), window / window.sum(), mode="valid")
    for f in range(frames):
        ts[f, com, 2] -= np.clip(eased[f], 0, 14)
        for side in "RL":
            limb = tuple(f"{side} {part}" for part in ("Thigh", "Calf", "Foot"))
            bend_to(sk, ts[f], qs[f], limb, ankles[side][f], world[f][1][sk.idx(limb[2])])


def shift_back(sk: Skeleton, ts: np.ndarray, qs: np.ndarray, span: tuple[float, float, float]) -> None:
    """발은 디딘 자리에 두고 골반만 뒤로 실었다가 앞으로 되돌린다. 팔만 움직이는 연타에 다음 찌르기를 미는 힘을 준다."""
    start, stop, amount = span
    com = sk.idx("COM")
    for f, phase in enumerate(np.linspace(0, 1, len(ts))):
        if not start < phase < stop:
            continue
        where, turned = world_pose(sk.parents, ts[f], qs[f])
        ts[f, com, 1] -= amount * np.sin(np.pi * (phase - start) / (stop - start)) ** 2
        for side in "RL":
            limb = tuple(f"{side} {part}" for part in ("Thigh", "Calf", "Foot"))
            bend_to(sk, ts[f], qs[f], limb, where[sk.idx(limb[2])], turned[sk.idx(limb[2])])


def plant_feet(sk: Skeleton, ts: np.ndarray, qs: np.ndarray) -> None:
    """0.1초 남짓 보이는 자세에서 바닥에 닿은 발을 닿은 뒤로 움직이지 않게 한다. 새로 디딜 틈은 없으므로 걸음을 만들지 않는다."""
    world = [world_pose(sk.parents, t, q) for t, q in zip(ts, qs)]
    where = np.array([p for p, _ in world])
    for side in "RL":
        foot, toe = (where[:, sk.idx(f"{side} {part}")] for part in ("Foot", "Toe0"))
        down = np.flatnonzero(toe[:, 2] < np.percentile(toe[:, 2], 5) + 2.5)
        first = down[0] if down[-1] - down[0] + 1 == len(down) else 0  # 내려오는 발은 닿을 때까지 그 길을 따라 디딜 자리로 온다
        spot = toe[first:, :2].mean(axis=0)
        near = np.minimum(1.0, np.arange(len(ts)) / max(1, first))[:, None]
        goal = foot.copy()
        goal[:, :2] += np.where(np.arange(len(ts))[:, None] < first, (spot - toe[first, :2]) * near * near * (3 - 2 * near), spot - toe[:, :2])
        limb = tuple(f"{side} {part}" for part in ("Thigh", "Calf", "Foot"))
        for f in range(len(ts)):
            bend_to(sk, ts[f], qs[f], limb, goal[f], world[f][1][sk.idx(limb[2])], hinge=np.array([1.0, 0.0, 0.0]))


def compose(sk: Skeleton, library: Library, motion: Motion) -> Animation:
    frames = round(motion.seconds * FPS) + 1
    phases = np.linspace(0, 1, frames)
    grip = library.take(GRIPS[motion.grip])
    upper = [i for i, name in enumerate(sk.names) if any(f" {part}" in name or name == part for part in UPPER)]
    left = [i for i, name in enumerate(sk.names) if name == "Shield" or " L Finger" in name]
    right = [i for i, name in enumerate(sk.names) if name == "Weapon" or " R Finger" in name]
    fits = {"one": None, "shield": None, "dual": (("dw", "paired_1hmkillmovedual"), left), "two": (("2hm", "paired_2hm"), right), "heavy": (("2hw",), right)}
    grasped = fits[motion.grip][0] if motion.grip in ("two", "heavy") else None  # 두 손으로 쥔 동작의 이름
    weapon = sk.index["Weapon"]

    def shown(part: Beat, p: float):
        t, q = library.take(part.clip, part.flip).at(curve(part.keys)(p))
        if part.arms:
            other_t, other_q = library.take(part.arms.clip, part.arms.flip).at(curve(part.arms.keys)(p))
            t[upper], q[upper] = other_t[upper], other_q[upper]
        held = fits[motion.grip]
        if held and not (part.arms or part).clip.startswith(held[0]):  # 다른 무기를 든 동작이면 쥔 모양만 이 무기의 것으로 바꾼다
            t[held[1]], q[held[1]] = grip.t[0, held[1]], grip.q[0, held[1]]
        return t, q

    ts, qs = [], []
    for p in phases:
        live = [b for b in motion.beats if b.keys[0][0] - 1e-9 <= p <= b.keys[-1][0] + 1e-9]
        t, q = shown(live[0], p)
        for before, after in zip(live, live[1:]):
            start, stop = after.keys[0][0], before.keys[-1][0]
            u = np.clip((p - start) / (stop - start), 0, 1)
            w = u * u * (3 - 2 * u)
            t2, q2 = shown(after, p)
            both = grasped and all((b.arms or b).clip.startswith(grasped) for b in (before, after))
            ends = [world_pose(sk.parents, t, q), world_pose(sk.parents, t2, q2)]
            t, q = t * (1 - w) + t2 * w, mix(q, q2, w)
            for limb in LIMBS:
                tip = sk.idx(limb[2])
                if "Hand" not in limb[2]:  # 발은 두 동작의 자리 사이를 곧게 지난다. 관절만 섞으면 땅에서 뜨거나 파고든다
                    goal = ends[0][0][tip] * (1 - w) + ends[1][0][tip] * w
                    bend_to(sk, t, q, limb, goal, mix(ends[0][1][tip], ends[1][1][tip], w))
                elif both and limb[2][0] == "L":  # 왼손은 자루에서 떨어지지 않는다
                    held = [(qrot(qconj(r[weapon]), x[tip] - x[weapon]), qmul(qconj(r[weapon]), r[tip])) for x, r in ends]
                    x, r = world_pose(sk.parents, t, q)
                    goal = x[weapon] + qrot(r[weapon], held[0][0] * (1 - w) + held[1][0] * w)
                    bend_to(sk, t, q, limb, goal, qmul(r[weapon], mix(held[0][1], held[1][1], w)))
        ts.append(t)
        qs.append(q)
    ts, qs = np.array(ts), np.array(qs)
    if motion.stances:
        for i in range(len(motion.beats)):
            seen = slice(i * STANCE + 1, (i + 1) * STANCE)
            plant_feet(sk, ts[seen], qs[seen])
    else:
        settle_feet(sk, ts, qs, motion)
    if motion.reload:
        shift_back(sk, ts, qs, motion.reload)
    if motion.loop:
        ts[-1], qs[-1] = ts[0], qs[0]
    if not (np.isfinite(ts).all() and np.isfinite(qs).all()):
        raise ValueError(f"자리나 회전이 비어 있는 뼈가 있습니다: {sorted({sk.names[i] for i in np.argwhere(~np.isfinite(qs))[:, 1]})}")
    for f in range(1, frames):
        qs[f, np.sum(qs[f] * qs[f - 1], axis=1) < 0] *= -1
    scales = np.broadcast_to(sk.ref_s, (frames, len(sk.names), 3))
    return Animation(ts, qs, scales, motion.seconds, sk.names, [(0.0, MARK)])


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("archive", "motion-gen", "hkxc", "out"):
        parser.add_argument(f"--{name}", required=True, type=Path)
    parser.add_argument("--only", nargs="*", choices=MOTIONS)
    args = parser.parse_args()
    sys.path.append(str(args.motion_gen))
    from bsa_read import Bsa

    archive = Bsa(args.archive)
    sk = Skeleton(args.motion_gen / "data/skeleton.xml")
    args.out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out) as scratch:
        source, source_xml, binary, decoded = (Path(scratch) / f for f in ("a.hkx", "a.xml", "b.hkx", "b.xml"))

        def read(name: str) -> Animation:
            path = f"{ANIMATIONS}/{name}.hkx".replace("/", "\\")
            if path not in archive.files:  # 나중에 더해진 처형 동작은 따로 들어 있다
                path = f"{ANIMATIONS}/patch_1.5/{name}.hkx".replace("/", "\\")
            source.write_bytes(archive.read(path))
            convert(args.hkxc, source, source_xml, "xml")
            return load_spline(str(source_xml))
        library = Library(sk, read)
        for name in args.only or MOTIONS:
            motion = MOTIONS[name]
            clip = compose(sk, library, motion)
            shown = [piece(clip, i * STANCE + 1, (i + 1) * STANCE - 1) for i in range(len(motion.beats))] if motion.stances else [clip]
            if found := [fault for part in shown for fault in faults(sk, part, motion.loop, motion.carried)]:
                raise ValueError(f"{name}: " + ", ".join(found))
            xml = args.out / f"skill_{name}.xml"
            clip.save_xml(xml)
            convert(args.hkxc, xml, binary, "amd64")
            convert(args.hkxc, binary, decoded, "xml")
            verify_transforms(clip, decoded)
            if MARK not in decoded.read_text(encoding="utf-8"):
                raise ValueError("진행을 따라가게 하는 주석이 사라졌습니다.")
            binary.replace(xml.with_suffix(".hkx"))
            print(f"{name}: {clip.nframes}장", flush=True)


if __name__ == "__main__":
    main()
