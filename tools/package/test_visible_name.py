"""게임 안에 보이는 이름이 모두 공개 제목(결정 574)인지 확인한다. 제목은 plugin/src/runtime/ModTitle.h가 정한다."""

import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "plugin" / "src"
TITLE = re.search(r'#define POE_MOD_TITLE "([^"]+)"', (SOURCES / "runtime/ModTitle.h").read_text(encoding="utf-8"))[1]
# 내부 이름 SkyrimPoE는 경로·로그·저장 키에 그대로 쓴다. 아래는 알림과 메뉴의 머리말로 쓴 꼴이다.
OLD_NAME = re.compile(r'"\[?SkyrimPoE(?:\]|: | (?=[가-힣]))|Skyrim PoE|SKYRIM POE')
NOT_SHOWN = re.compile(r"^\s*//|log::|LogInfo|LogError|OutputDebugString")


def test_messages_and_menus_use_the_public_title():
    files = [path for folder in (SOURCES, ROOT / "ui") for path in folder.rglob("*") if path.suffix in {".cpp", ".h", ".inl", ".js", ".html"}]
    assert files
    old = [f"{path.relative_to(ROOT).as_posix()}:{number}: {line.strip()}"
           for path in files
           for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1)
           if OLD_NAME.search(line) and not NOT_SHOWN.search(line)]
    assert not old, '"SkyrimPoE: …" 대신 POE_MOD_TITLE ": …"를 쓴다.\n' + "\n".join(old)


def test_menu_and_view_are_registered_with_the_title():
    assert "SKSEMenuFramework::SetSection(POE_MOD_TITLE);" in (SOURCES / "runtime/SettingsMenu.cpp").read_text(encoding="utf-8")
    assert "kDisplayName = POE_MOD_TITLE;" in (SOURCES / "runtime/UiHost.cpp").read_text(encoding="utf-8")


def test_files_outside_the_dll_repeat_the_same_title():
    assert f'<h1 class="panel-title">{TITLE.upper()}</h1>' in (ROOT / "ui/index.html").read_text(encoding="utf-8").replace("&nbsp;", " ")
    assert f"의 {TITLE}에서 바꿉니다" in (ROOT / "ui/app.js").read_text(encoding="utf-8")
    assert f"메뉴의 {TITLE}에서" in (ROOT / "plugin/dist/SKSE/Plugins/SkyrimPoE.ini").read_text(encoding="utf-8")
    assert json.loads((ROOT / "assets/oar/mod-config.json").read_text(encoding="utf-8"))["name"] == TITLE
    esp = (ROOT / "esp/SkyrimPoE.esp").read_bytes()
    names = [op["value"] for record in json.loads((ROOT / "esp/records.json").read_text(encoding="utf-8"))
             for op in record["ops"] if op["field_path"] == "Name" and "대리" in str(op.get("value"))]
    assert len(names) == 2
    for name in names:
        assert name.startswith(TITLE + " ") and name.encode() + b"\0" in esp
