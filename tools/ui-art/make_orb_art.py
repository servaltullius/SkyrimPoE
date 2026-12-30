"""장비 탭의 오브 그림(ui/img/gear/orb_*.png)을 그려 둔 원본에서 만든다(결정 583).

원본은 assets/icons/concepts/의 큰 그림이고 저장소에는 넣지 않는다. 화면에는 바탕을 지운 192px 그림만 쓴다.
사용: python tools/ui-art/make_orb_art.py [이름,이름,...]     # 비우면 모두
"""

import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "assets" / "icons" / "concepts"
OUT = ROOT / "ui" / "img" / "gear"
SIZE = 192
WORK = 768  # 바탕을 지울 때의 크기
DARK = 9  # 이보다 어두우면서 가장자리와 이어진 곳을 바탕으로 본다
MARGIN = 0.02

# 화면이 쓰는 이름: 원본 파일
ORBS = {
    "orb_transmute": "orb_transmutation", "orb_augment": "orb_augmentation", "orb_regal": "orb_regal",
    "orb_alchemy": "orb_alchemy", "orb_exalt": "orb_exalted", "orb_chaos": "orb_chaos",
    "orb_annul": "orb_annulment", "orb_chance": "orb_chance", "orb_divine": "orb_divine",
    "orb_jeweller3": "orb_jeweller_lesser", "orb_jeweller4": "orb_jeweller_greater", "orb_jeweller5": "orb_jeweller_perfect",
}


def without_background(image: Image.Image) -> Image.Image:
    """투명도가 있는 원본은 그대로 쓰고, 없는 원본은 가장자리에서 이어진 검은 바탕을 지운다.

    얼굴의 그늘처럼 안쪽에 갇힌 검정은 남는다.
    """
    if image.mode == "RGBA":
        return image
    image = image.convert("RGB")
    red, green, blue = image.split()
    brightest = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    framed = Image.new("L", (image.width + 2, image.height + 2), 0)  # 그림이 닿은 가장자리도 돌아서 지나가게 한 줄 두른다
    framed.paste(brightest.point(lambda value: 0 if value <= DARK else 255), (1, 1))
    ImageDraw.floodfill(framed, (0, 0), 128)
    image.putalpha(framed.crop((1, 1, image.width + 1, image.height + 1)).point(lambda value: 0 if value == 128 else 255))
    return image


def make(source: Path) -> Image.Image:
    image = Image.open(source)
    image.thumbnail((WORK, WORK), Image.LANCZOS)
    image = without_background(image)
    image = image.crop(image.getchannel("A").point(lambda value: 255 if value > 24 else 0).getbbox())
    side = round(max(image.size) * (1 + 2 * MARGIN))
    square = Image.new("RGBA", (side, side))
    square.paste(image, ((side - image.width) // 2, (side - image.height) // 2))
    return square.resize((SIZE, SIZE), Image.LANCZOS)


def main() -> None:
    names = sys.argv[1].split(",") if len(sys.argv) > 1 else list(ORBS)
    missing = [f"{ORBS[name]}.png" for name in names if not (SOURCE / f"{ORBS[name]}.png").is_file()]
    if missing:
        sys.exit(f"{SOURCE}에 원본이 없습니다: {', '.join(missing)}")
    for name in names:
        make(SOURCE / f"{ORBS[name]}.png").save(OUT / f"{name}.png", optimize=True)
    print(f"{len(names)}개를 {OUT}에 저장했습니다.")


if __name__ == "__main__":
    main()
