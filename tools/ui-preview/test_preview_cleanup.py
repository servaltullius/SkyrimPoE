"""No Edge or server process may outlive a preview session, however the session ends.

These tests start the real Edge. msedge.exe relaunches itself, so a mocked process cannot show whether the browser is gone.
"""

import json
import os
from pathlib import Path
import subprocess
import sys
import time

import pytest

HERE = Path(__file__).resolve().parent
HOLD = '''
import subprocess
import time
from pathlib import Path

READY = Path(__file__).with_name("ready")
popen = subprocess.Popen

def popen_and_stall(command, **options):
    process = popen(command, **options)
    if "--headless=new" in command:
        READY.touch()
        time.sleep(120)
    return process

if {stall}:
    subprocess.Popen = popen_and_stall

def test_hold(preview_browser):
    READY.touch()
    {ending}
'''


def processes_using(folder):
    """Command lines of the running Edge processes that name this folder."""
    listing = subprocess.run(
        ["powershell", "-NoProfile", "-Command",
         "$ErrorActionPreference = 'Stop'; [Console]::OutputEncoding = [Text.Encoding]::UTF8; "
         "ConvertTo-Json @(Get-CimInstance Win32_Process -Filter \"Name='msedge.exe'\" | ForEach-Object { [string]$_.CommandLine })"],
        capture_output=True, encoding="utf-8", check=True, timeout=60,
    ).stdout
    return [line for line in json.loads(listing) if str(folder).lower() in line.lower()]


@pytest.mark.parametrize("how,ending", [
    ("passed", "pass"),
    ("failed", "assert False"),
    ("killed", "time.sleep(120)"),
    ("killed-while-starting", "pass"),
])
def test_nothing_is_left_after_pytest(tmp_path, process_job, how, ending):
    pytest.importorskip("websocket")
    test_file = tmp_path / "test_hold.py"
    test_file.write_text(HOLD.format(ending=ending, stall=how == "killed-while-starting"), encoding="utf-8")
    killed = how.startswith("killed")
    env = dict(os.environ, PYTHONPATH=str(HERE), PYTHONDONTWRITEBYTECODE="1")
    log = tmp_path / "run.log"
    with log.open("wb") as output:
        run = process_job.start(
            [sys.executable, "-m", "pytest", "-q", "-p", "conftest", "-p", "no:cacheprovider", f"--basetemp={tmp_path / 'base'}",
             f"--rootdir={tmp_path}", str(test_file)],
            cwd=tmp_path, env=env, stdout=output, stderr=subprocess.STDOUT,
        )
        ready = tmp_path / "ready"
        deadline = time.monotonic() + 60
        while not ready.is_file() and run.poll() is None and time.monotonic() < deadline:
            time.sleep(0.05)
        if killed and ready.is_file():
            assert processes_using(tmp_path), "the check itself must see the running browser"
            run.kill()
        code = run.wait(timeout=60)
    if "skipped" in log.read_text(encoding="utf-8", errors="replace"):
        pytest.skip("Headless Edge is unavailable")
    assert ready.is_file(), log.read_text(encoding="utf-8", errors="replace")
    if not killed:
        assert code == (0 if how == "passed" else 1), log.read_text(encoding="utf-8", errors="replace")
    assert processes_using(tmp_path) == []
    assert process_job.active() == 0, "the server or another child is still running"


@pytest.mark.parametrize("pause", [0.0, 0.02])
def test_nothing_is_left_when_startup_fails(tmp_path, monkeypatch, preview_browser_factory, pause):
    # No pause gives up before Edge has relaunched itself, the short one after it.
    sleep = time.sleep
    monkeypatch.setattr(time, "sleep", lambda seconds: sleep(pause))
    monkeypatch.setattr(json, "load", lambda response: [])
    session = preview_browser_factory(tmp_path)
    with pytest.raises(pytest.fail.Exception, match="startup timed out"):
        next(session)
    monkeypatch.undo()
    time.sleep(1.0)
    assert processes_using(tmp_path) == []
