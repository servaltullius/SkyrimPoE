"""장비 탭 그림(ui/img/gear)을 만든다(결정 571).

gear_art_models.py가 모형을 렌더하고, 이 파일이 화면에서 쓰는 크기로 줄여 저장한다.
큰 그림(320px)은 가운데의 고른 장비와 인형의 큰 칸, 작은 그림(s/, 128px)은 작은 칸과 가방에 쓴다. 오브 그림은 make_orb_art.py가 만든다.
크게 줄여 그리면 게임 화면에서 가장자리가 깨지므로 쓰는 크기에 가까운 그림을 따로 둔다.

사용: python tools/ui-art/make_gear_art.py [이름,이름,...]     # 비우면 모두
      BLENDER에 blender.exe 경로를 적으면 그것을 쓴다.
"""

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageOps

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "ui" / "img" / "gear"
MODELS = Path(__file__).with_name("gear_art_models.py")
# 게임이 찍는 무기(LayDiagonally)처럼 위쪽 끝이 왼쪽 위로 가게 뒤집는다. 개수와 요구치 표시가 비는 두 구석에 놓인다.
WEAPONS = {"axe", "battleaxe", "bow", "crossbow", "dagger", "greatsword", "mace", "staff", "sword", "warhammer"}


def blender() -> str:
    found = os.environ.get("BLENDER") or shutil.which("blender")
    if not found:
        installed = sorted(Path(r"C:\Program Files\Blender Foundation").glob("Blender */blender.exe"))
        found = str(installed[-1]) if installed else None
    if not found:
        sys.exit("Blender를 찾지 못했습니다. BLENDER 환경 변수에 blender.exe 경로를 적으세요.")
    return found


def sizes(name: str) -> list[tuple[Path, int]]:
    small = (OUT / "s" / f"{name}.png", 128)
    return [small] if name.startswith("token_") else [small, (OUT / f"{name}.png", 320)]


def save(image: Image.Image, path: Path, size: int) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    image.resize((size, size), Image.LANCZOS).save(path, optimize=True)


def main() -> None:
    names = sys.argv[1] if len(sys.argv) > 1 else ""
    with tempfile.TemporaryDirectory() as folder:
        subprocess.run([blender(), "-b", "--factory-startup", "-P", str(MODELS), "--", folder, names], check=True)
        rendered = sorted(Path(folder).glob("*.png"))
        for source in rendered:
            image = Image.open(source).convert("RGBA")
            if source.stem in WEAPONS:
                image = ImageOps.mirror(image)
            for path, size in sizes(source.stem):
                save(image, path, size)
    print(f"{len(rendered)}개를 {OUT}에 저장했습니다.")


if __name__ == "__main__":
    main()
