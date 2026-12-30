"""Shared headless Edge session for the local panel and HUD preview tests."""

import base64
import ctypes
from ctypes import wintypes
import itertools
import json
import os
from pathlib import Path
import subprocess
import sys
import time
import urllib.error
import urllib.request

import pytest


class ProcessJob:
    """A Windows job that owns every process started in it and everything those start.

    msedge.exe relaunches itself and its first process exits, so the PID from Popen is not the browser.
    Windows ends the whole job when its last handle closes, which also covers a pytest that is killed.
    """

    _own_job = None

    _CREATE_SUSPENDED = 0x4
    _KILL_ON_JOB_CLOSE = 0x2000
    _BASIC_ACCOUNTING, _EXTENDED_LIMIT = 1, 9

    class _Accounting(ctypes.Structure):
        _fields_ = [("times", ctypes.c_int64 * 4), ("page_faults", ctypes.c_uint32), ("total", ctypes.c_uint32),
                    ("active", ctypes.c_uint32), ("terminated", ctypes.c_uint32)]

    class _Limits(ctypes.Structure):
        _fields_ = [("times", ctypes.c_int64 * 2), ("flags", ctypes.c_uint32), ("working_set", ctypes.c_size_t * 2),
                    ("process_limit", ctypes.c_uint32), ("affinity", ctypes.c_size_t), ("classes", ctypes.c_uint32 * 2),
                    ("io", ctypes.c_uint64 * 6), ("memory", ctypes.c_size_t * 4)]

    def __init__(self):
        self._kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        self._kernel.CreateJobObjectW.restype = self._kernel.GetCurrentProcess.restype = wintypes.HANDLE
        for name, arguments in (
            ("SetInformationJobObject", (wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD)),
            ("QueryInformationJobObject", (wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD, ctypes.c_void_p)),
            ("AssignProcessToJobObject", (wintypes.HANDLE, wintypes.HANDLE)),
            ("TerminateJobObject", (wintypes.HANDLE, wintypes.UINT)),
            ("CloseHandle", (wintypes.HANDLE,)),
        ):
            getattr(self._kernel, name).argtypes = arguments
        self._resume = ctypes.WinDLL("ntdll").NtResumeProcess
        self._resume.argtypes = (wintypes.HANDLE,)
        self._processes = []
        if ProcessJob._own_job is None:
            # Children are born into the job of pytest itself, so one that has not reached its own job yet dies with pytest too.
            own_job = self._create_job()
            self._require(self._kernel.AssignProcessToJobObject(own_job, self._kernel.GetCurrentProcess()))
            ProcessJob._own_job = own_job
        self._job = self._create_job()

    def _create_job(self):
        job = self._kernel.CreateJobObjectW(None, None)
        self._require(job)
        try:
            limits = self._Limits(flags=self._KILL_ON_JOB_CLOSE)
            self._require(self._kernel.SetInformationJobObject(job, self._EXTENDED_LIMIT, ctypes.byref(limits), ctypes.sizeof(limits)))
        except OSError:
            self._kernel.CloseHandle(job)
            raise
        return job

    @staticmethod
    def _require(succeeded):
        if not succeeded:
            raise ctypes.WinError(ctypes.get_last_error())

    def start(self, command, **options):
        # Suspended until it belongs to the job, so it cannot start a child outside it.
        process = subprocess.Popen(command, creationflags=self._CREATE_SUSPENDED, **options)
        self._processes.append(process)
        try:
            self._require(self._kernel.AssignProcessToJobObject(self._job, int(process._handle)))
            if status := self._resume(int(process._handle)):
                raise OSError(f"NtResumeProcess failed: {status & 0xFFFFFFFF:#x}")
        except OSError:
            process.kill()
            raise
        return process

    def active(self):
        counts = self._Accounting()
        self._require(self._kernel.QueryInformationJobObject(
            self._job, self._BASIC_ACCOUNTING, ctypes.byref(counts), ctypes.sizeof(counts), None))
        return counts.active

    def __enter__(self):
        return self

    def __exit__(self, *failure):
        try:
            self._require(self._kernel.TerminateJobObject(self._job, 1))
            deadline = time.monotonic() + 15
            while remaining := self.active():
                if time.monotonic() > deadline:
                    raise TimeoutError(f"{remaining} preview processes are still running")
                time.sleep(0.02)
            for process in self._processes:
                process.wait(timeout=15)
                if process.stdout:
                    process.stdout.close()
        finally:
            self._kernel.CloseHandle(self._job)


@pytest.fixture
def process_job():
    with ProcessJob() as job:
        yield job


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
    with ProcessJob() as job:
        server = job.start(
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
        url = server.stdout.readline().strip().split("/?")[0]
        job.start(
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
        endpoint = profile / "DevToolsActivePort"
        for _ in range(150):
            if endpoint.is_file():
                # Edge can keep the new file locked until both lines are written on Windows.
                try:
                    lines = endpoint.read_text().splitlines()
                    if lines and lines[0].isdecimal():
                        with urllib.request.urlopen(
                            f"http://127.0.0.1:{lines[0]}/json/list", timeout=2
                        ) as response:
                            tabs = json.load(response)
                        pages = [tab for tab in tabs if tab["type"] == "page"]
                        if pages:
                            break
                except (PermissionError, FileNotFoundError, ConnectionError, urllib.error.URLError):
                    pass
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
