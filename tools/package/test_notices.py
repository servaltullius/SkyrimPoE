import json
from pathlib import Path
import shutil
import subprocess
import sys

import pytest

from test_stamp_sources import build_package, stamp


@pytest.fixture
def notice_sources(tmp_path):
    commonlib = tmp_path / "CommonLib source"
    hde64 = tmp_path / "hde64-src"
    share = tmp_path / "installed triplet" / "share"
    external_notices = {
        "CommonLibSSE-NG-COPYING.txt": commonlib / "COPYING.txt",
        "CommonLibSSE-NG-EXCEPTIONS.md": commonlib / "EXCEPTIONS.md",
        "HDE64-LICENSE.txt": hde64 / "LICENSE.txt",
        **{f"{name}-copyright": share / name / "copyright" for name in (
            "spdlog", "fmt", "nlohmann-json", "directxtk", "directxmath", "rapidcsv",
        )},
    }
    for name, path in external_notices.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(f"{name}\r\nExample notice\r\n".encode("ascii"))
    notice_files = {
        "LICENSE": stamp.ROOT / "LICENSE",
        "EXCEPTIONS.md": stamp.ROOT / "EXCEPTIONS.md",
        "THIRD_PARTY_NOTICES.md": stamp.ROOT / "THIRD_PARTY_NOTICES.md",
        "MagelightUI-LICENSE": stamp.ROOT / "plugin/src/runtime/magelight/LICENSE",
        "SKSEMenuFramework-LICENSE": stamp.ROOT / "plugin/external/SKSEMenuFramework/LICENSE",
        "SKSEMenuFramework-README.md": stamp.ROOT / "plugin/external/SKSEMenuFramework/README.md",
        "GridInventoryAPI-README.md": stamp.ROOT / "plugin/external/GridInventoryAPI/README.md",
        "GridInventoryAPI-EXCEPTIONS.txt": stamp.ROOT / "tools/package/licenses/GridInventoryAPI-EXCEPTIONS.txt",
        **external_notices,
    }
    return commonlib, hde64, share, notice_files


def run_licenses(package: Path, commonlib: Path, hde64: Path, share: Path):
    return subprocess.run(
        [sys.executable, "-I", str(Path(stamp.__file__)), "licenses", "--package", str(package),
         "--commonlib-dir", str(commonlib), "--hde64-dir", str(hde64), "--vcpkg-share", str(share)],
        capture_output=True, encoding="utf-8", check=False,
    )


def test_licenses_copies_exact_source_bytes_and_manifest_protects_them(tmp_path, notice_sources):
    commonlib, hde64, share, notice_files = notice_sources
    package = build_package(tmp_path, generation=0)
    (package / stamp.DLL_PATH).write_bytes(b"test DLL")
    assert any("HDE64-LICENSE.txt" in problem for problem in stamp.write_manifest(package))

    result = run_licenses(package, commonlib, hde64, share)
    assert result.returncode == 0, result.stderr
    licenses = package / stamp.LICENSE_DIR
    assert {path.name: path.read_bytes() for path in licenses.iterdir()} == {
        name: source.read_bytes() for name, source in notice_files.items()
    }
    assert stamp.write_manifest(package) == []
    assert stamp.verify(package, release=True) == []

    target = tmp_path / "deployed copy"
    shutil.copytree(package, target)
    installed_licenses = target / stamp.LICENSE_DIR
    outdated_notice = installed_licenses / "obsolete.txt"
    outdated_notice.touch()
    assert stamp.deploy_clean(package, target) == []
    assert not outdated_notice.exists()
    (installed_licenses / "HDE64-LICENSE.txt").write_bytes(b"changed")
    assert any("HDE64-LICENSE.txt: sha256" in problem for problem in stamp.deploy_clean(package, target))

    # Removing a notice from the artifact and its manifest still invalidates the DLL package.
    (licenses / "HDE64-LICENSE.txt").unlink()
    manifest_path = package / stamp.MANIFEST
    manifest = json.loads(manifest_path.read_bytes())
    manifest["files"] = [entry for entry in manifest["files"] if not entry["path"].endswith("/HDE64-LICENSE.txt")]
    manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
    with pytest.raises(ValueError, match="HDE64-LICENSE.txt"):
        stamp.verify(package, release=True)
    with pytest.raises(ValueError, match="HDE64-LICENSE.txt"):
        stamp.deploy_clean(package, target)


def test_packaging_fails_if_license_source_is_missing(tmp_path, notice_sources):
    commonlib, hde64, share, notice_files = notice_sources
    missing_source = notice_files["HDE64-LICENSE.txt"]
    missing_source.unlink()
    package = tmp_path / "package"

    result = run_licenses(package, commonlib, hde64, share)

    assert result.returncode == 1
    assert "hde64-src" in result.stderr
    assert "LICENSE.txt" in result.stderr
    assert not (package / stamp.LICENSE_DIR).exists()


def test_deploy_clean_preserves_notices_when_manifest_omits_deployed_dll(tmp_path):
    package = build_package(tmp_path, generation=0)
    target = tmp_path / "deployed copy"
    shutil.copytree(package, target)
    (target / stamp.DLL_PATH).write_bytes(b"test DLL")
    existing_notice = target / stamp.LICENSE_DIR / "HDE64-LICENSE.txt"
    existing_notice.parent.mkdir()
    existing_notice.write_bytes(b"existing notice")

    assert stamp.deploy_clean(package, target) == [
        f"{stamp.DLL_PATH}: 배치 대상에 DLL이 있지만 manifest에 없습니다"
    ]
    assert existing_notice.read_bytes() == b"existing notice"
