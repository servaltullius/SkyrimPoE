"""패널 창틀 장식 PNG를 만든다(결정 310).

UI 호스트가 그림자·그라데이션·흐림을 CPU로 계산하지 않도록, 질감과 장식은 여기서
미리 그린 그림으로 둔다. 모두 이 스크립트로 직접 그린 것이며 원작 게임 그림은 쓰지 않는다.

사용: python tools/ui-art/make_frame_art.py            # ui/img/에 쓴다
      python tools/ui-art/make_frame_art.py --check    # 저장소의 그림과 같은지만 본다
"""

import argparse
import io
import random
import sys
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "ui" / "img"
SS = 4  # 가장자리를 부드럽게 하려고 4배로 그린 뒤 줄인다.

BRASS = (184, 149, 90)
BRASS_LIGHT = (226, 197, 138)
BRASS_DARK = (110, 86, 49)


def downsample(img: Image.Image, size: tuple[int, int]) -> Image.Image:
    return img.resize(size, Image.LANCZOS)


def diamond(draw: ImageDraw.ImageDraw, cx: float, cy: float, r: float, fill) -> None:
    draw.polygon([(cx, cy - r), (cx + r, cy), (cx, cy + r), (cx - r, cy)], fill=fill)


def make_grain() -> Image.Image:
    """창 바탕에 까는 아주 옅은 잡음. 타일로 반복해도 이음매가 없게 픽셀 단위 무작위."""
    size = 160
    rng = random.Random(310)
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    px = img.load()
    for y in range(size):
        for x in range(size):
            v = rng.random()
            if v < 0.18:
                px[x, y] = (255, 240, 214, rng.randint(4, 10))
            elif v > 0.84:
                px[x, y] = (0, 0, 0, rng.randint(10, 22))
    return img


def make_corner() -> Image.Image:
    """왼쪽 위 모서리 장식(다른 모서리는 CSS에서 뒤집어 쓴다). 표시 크기 48px, 원본 96px."""
    size = 96
    n = size * SS
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    u = SS  # 원본 1px = 표시 0.5px
    # 바깥 L자: 창 테두리 바로 위에 얹히는 굵은 선, 빛을 받는 바깥쪽 한 줄
    d.rectangle([0, 0, n, 4 * u], fill=BRASS + (255,))
    d.rectangle([0, 0, 4 * u, n], fill=BRASS + (255,))
    d.rectangle([0, 0, n, 1.5 * u], fill=BRASS_LIGHT + (255,))
    d.rectangle([0, 0, 1.5 * u, n], fill=BRASS_LIGHT + (255,))
    # 안쪽 가는 L자(이중선)
    inner = 12 * u
    d.rectangle([inner, inner, 64 * u, inner + 2 * u], fill=BRASS + (210,))
    d.rectangle([inner, inner, inner + 2 * u, 64 * u], fill=BRASS + (210,))
    # 두 선을 잇는 사선
    d.line([(4 * u, 4 * u), (inner, inner)], fill=BRASS + (255,), width=2 * u)
    # 모서리 마름모와 그 안의 어두운 점
    c = inner + u
    diamond(d, c, c, 9 * u, BRASS_LIGHT + (255,))
    diamond(d, c, c, 4.5 * u, (20, 18, 22, 255))
    diamond(d, c, c, 2 * u, BRASS_LIGHT + (255,))
    # 안쪽 선 끝의 작은 마름모
    diamond(d, 68 * u, inner + u, 3 * u, BRASS + (255,))
    diamond(d, inner + u, 68 * u, 3 * u, BRASS + (255,))
    return downsample(img, (size, size))


def make_rule() -> Image.Image:
    """머리줄 아래 가운데에 얹는 장식. 표시 크기 180×12px, 원본 360×24px."""
    w, h = 360 * SS, 24 * SS
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    u = 2 * SS  # 원본 2px = 표시 1px
    cy = h / 2
    cx = w / 2
    # 가운데에서 양쪽으로 옅어지는 선(그라데이션 대신 그림에 구움)
    half = w / 2
    steps = 90
    for i in range(steps):
        t0 = i / steps
        t1 = (i + 1) / steps
        a = int(220 * (1 - t0) ** 1.6)
        for sign in (-1, 1):
            x0 = cx + sign * (14 * u + t0 * (half - 14 * u))
            x1 = cx + sign * (14 * u + t1 * (half - 14 * u))
            d.rectangle([min(x0, x1), cy - u / 2, max(x0, x1), cy + u / 2], fill=BRASS + (a,))
    diamond(d, cx, cy, 9 * u, BRASS_LIGHT + (255,))
    diamond(d, cx, cy, 4.5 * u, (20, 18, 22, 255))
    diamond(d, cx, cy, 2 * u, BRASS_LIGHT + (255,))
    for sign in (-1, 1):
        diamond(d, cx + sign * 16 * u, cy, 2.5 * u, BRASS + (255,))
    return downsample(img, (360, 24))


def make_lock() -> Image.Image:
    """잠긴 탭·안내 카드의 자물쇠. 표시 12~40px, 원본 80px."""
    n = 80 * SS
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    u = SS
    color = (201, 186, 158, 255)
    # 고리
    d.rounded_rectangle([24 * u, 8 * u, 56 * u, 48 * u], radius=16 * u, outline=color, width=7 * u)
    # 몸통
    d.rounded_rectangle([14 * u, 34 * u, 66 * u, 74 * u], radius=5 * u, fill=color)
    # 열쇠 구멍
    d.ellipse([35 * u, 46 * u, 45 * u, 56 * u], fill=(0, 0, 0, 0))
    d.rectangle([38 * u, 52 * u, 42 * u, 64 * u], fill=(0, 0, 0, 0))
    return downsample(img, (80, 80))


ART = {
    "grain.png": make_grain,
    "corner.png": make_corner,
    "rule.png": make_rule,
    "lock.png": make_lock,
}


def encode(img: Image.Image) -> bytes:
    buf = io.BytesIO()
    img.save(buf, format="PNG", optimize=True)
    return buf.getvalue()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="쓰지 않고 저장소의 그림과 같은지만 본다")
    args = parser.parse_args()

    problems = []
    if not args.check:
        OUT.mkdir(parents=True, exist_ok=True)
    for name, make in ART.items():
        data = encode(make())
        path = OUT / name
        if args.check:
            if not path.is_file() or path.read_bytes() != data:
                problems.append(f"{path.relative_to(ROOT)}: 다시 만든 그림과 다릅니다")
        else:
            path.write_bytes(data)
            print(f"{path.relative_to(ROOT)} ({len(data)} B)")
    for problem in problems:
        print(problem, file=sys.stderr)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
