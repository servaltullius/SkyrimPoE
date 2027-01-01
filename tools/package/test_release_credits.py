"""넥서스 공개 문구와 제삼자 고지의 소리 출처가 data/sound/README.md의 표와 같은지 확인한다."""

from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
SOUND = ROOT / "data" / "sound"
README = (SOUND / "README.md").read_text(encoding="utf-8")
PAGE = (ROOT / "docs/넥서스-공개-문구.md").read_text(encoding="utf-8")
NOTICES = (ROOT / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8")


def generated_audio_files():
    """생성음을 섞었다고 표에 적힌 파일. `gas_burst_1~3.wav`는 세 파일이다."""
    for row in README.splitlines():
        if row.startswith("| `") and "ElevenLabs" in row:
            for stem, first, last in re.findall(r"`([a-z0-9_]+)_(\d)(?:~(\d))?\.wav`", row.split("|")[1]):
                yield from (f"{stem}_{number}.wav" for number in range(int(first), int(last or first) + 1))


def test_generated_audio_is_listed_with_the_right_count():
    files = list(generated_audio_files())
    assert files and all((SOUND / name).is_file() for name in files)
    assert f"mixed into {len(files)} sound files" in PAGE
    assert f"소리 파일 {len(files)}개에 섞은 생성음" in PAGE
    listed = {stem for row in NOTICES.splitlines() if "AI 생성음" in row for stem in re.findall(r"`([a-z0-9_]+)_\*\.wav`", row)}
    assert listed == {name.rsplit("_", 1)[0] for name in files}


def test_every_recording_is_credited_on_the_mod_page():
    recordings = set(re.findall(r"freesound\.org/s/(\d+)/", README))
    assert recordings and recordings == set(re.findall(r"freesound\.org/s/(\d+)/", PAGE))
