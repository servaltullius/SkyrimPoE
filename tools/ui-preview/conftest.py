"""Shared headless Edge session for the local panel and HUD preview tests."""

import base64
import itertools
import json
import logging
import os
from pathlib import Path
import subprocess
import sys
import time
import urllib.request

import pytest


def _stop_process(process):
    process.terminate()
    try:
        process.wait(timeout=15)
    except subprocess.TimeoutExpired:
        # Edge runs renderers and other helpers under the preview process.
        try:
            subprocess.run(
                ["taskkill", "/PID", str(process.pid), "/T", "/F"],
                check=True,
                capture_output=True,
                timeout=15,
            )
        except (OSError, subprocess.SubprocessError) as exc:
            logging.warning("Could not stop preview process tree %s: %s", process.pid, exc)
            process.kill()
        try:
            process.wait(timeout=15)
        except subprocess.TimeoutExpired:
            logging.error("Preview process %s still pending after forced shutdown", process.pid)
            raise


@pytest.fixture
def preview_browser_factory():
    return _preview_browser


@pytest.fixture
def preview_browser(tmp_path):
    yield from _preview_browser(tmp_path)


def _preview_browser(tmp_path):
    websocket = pytest.importorskip("websocket")
    edge = (
        Path(os.environ.get("ProgramFiles(x86)", ""))
        / "Microsoft/Edge/Application/msedge.exe"
    )
    if not edge.is_file():
        pytest.skip("Headless Edge is unavailable")
    profile = tmp_path / "profile"
    env = dict(os.environ, TEMP=str(tmp_path), TMP=str(tmp_path))
    server = subprocess.Popen(
        [
            sys.executable,
            "-B",
            str(Path(__file__).with_name("serve.py")),
            "--port",
            "0",
        ],
        stdout=subprocess.PIPE,
        text=True,
        env=env,
    )
    try:
        url = server.stdout.readline().strip().split("/?")[0]
        browser = subprocess.Popen(
            [
                str(edge),
                "--headless=new",
                "--disable-gpu",
                "--disable-extensions",
                "--no-first-run",
                "--disable-background-networking",
                "--disable-crash-reporter",
                "--window-size=1400,950",
                "--remote-debugging-port=0",
                f"--user-data-dir={profile}",
                "about:blank",
            ],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            env=env,
        )
        try:
            endpoint = profile / "DevToolsActivePort"
            for _ in range(150):
                if endpoint.is_file():
                    port = endpoint.read_text().splitlines()[0]
                    with urllib.request.urlopen(
                        f"http://127.0.0.1:{port}/json/list", timeout=2
                    ) as response:
                        tabs = json.load(response)
                    pages = [tab for tab in tabs if tab["type"] == "page"]
                    if pages:
                        break
                time.sleep(0.1)
            else:
                pytest.fail("Headless Edge startup timed out")
            ws = websocket.create_connection(
                pages[0]["webSocketDebuggerUrl"], suppress_origin=True, timeout=15
            )
            try:
                yield url, ws
            finally:
                ws.close()
        finally:
            _stop_process(browser)
    finally:
        _stop_process(server)


@pytest.fixture
def preview_page(preview_browser, tmp_path):
    url, ws = preview_browser
    errors = []
    ids = itertools.count(1)

    def c(method, **params):
        n = next(ids)
        ws.send(json.dumps(dict(id=n, method=method, params=params)))
        while True:
            r = json.loads(ws.recv())
            if r.get("method") == "Runtime.exceptionThrown":
                errors.append(r["params"]["exceptionDetails"])
            if (
                r.get("method") == "Runtime.consoleAPICalled"
                and r["params"]["type"] == "error"
            ):
                errors.append(r["params"]["args"])
            if r.get("id") == n:
                assert "error" not in r, r
                return r.get("result")

    def js(code):
        res = c("Runtime.evaluate", expression=code, returnByValue=True)
        assert "exceptionDetails" not in res, res
        return res["result"].get("value")

    def wait(code):
        for _ in range(75):
            if js(code):
                return
            time.sleep(0.12)
        raise AssertionError(
            (
                code,
                errors[:1],
                js("document.querySelector('#panel-toast')?.textContent"),
            )
        )

    def shot(name):
        (tmp_path / name).write_bytes(
            base64.b64decode(c("Page.captureScreenshot", format="png")["data"])
        )

    c("Page.enable")
    c("Runtime.enable")
    return url, c, js, wait, shot, errors
