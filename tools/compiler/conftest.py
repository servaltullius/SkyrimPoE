"""Shared discovery for native compiler checks."""

import os
from pathlib import Path
import re

import pytest


ROOT = Path(__file__).resolve().parents[2]


def default_build_roots():
    """Build roots in priority order: the env override, the in-repo build folder,
    then the default BUILD_ROOT that plugin/build.bat uses."""
    roots = []
    if os.environ.get("POE_PLUGIN_BUILD_ROOT"):
        roots.append(Path(os.environ["POE_PLUGIN_BUILD_ROOT"]))
    roots.append(ROOT / "build")
    build_bat = ROOT / "plugin" / "build.bat"
    if build_bat.is_file():
        match = re.search(r'^set "BUILD_ROOT=([^"]+)"', build_bat.read_text(encoding="utf-8"), re.MULTILINE)
        if match:
            roots.append(Path(match.group(1)))
    return roots


def find_cpp_test_executable():
    exe = os.environ.get("POE_PLUGIN_TEST_EXE")
    if exe:
        return Path(exe)
    filenames = ("skyrimpoe_tests.exe", "skyrimpoe_tests")
    for root in default_build_roots():
        if not root.is_dir():
            continue
        candidates = [path for path in root.rglob("skyrimpoe_tests*") if path.is_file() and path.name in filenames]
        if len(candidates) > 1:
            raise AssertionError(f"Several C++ test executables under {root}; set POE_PLUGIN_TEST_EXE")
        if candidates:
            return candidates[0]
    return None


@pytest.fixture(scope="session")
def cpp_tests():
    tests = find_cpp_test_executable()
    if tests is None:
        pytest.skip("C++ test executable not built; set POE_PLUGIN_TEST_EXE or POE_PLUGIN_BUILD_ROOT")
    return tests.resolve()
