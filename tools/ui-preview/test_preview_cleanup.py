"""Exercise both fixture finalizers without starting Edge or a server."""

from io import StringIO
from pathlib import Path
import subprocess
import sys
import urllib.request
from unittest.mock import Mock

import pytest


@pytest.mark.parametrize("slow,kill_failed", [("browser", False), ("server", False), ("browser", True), (None, False)])
def test_preview_cleanup(monkeypatch, tmp_path, slow, kill_failed, preview_browser_factory):
    server = Mock(pid=101, stdout=StringIO("http://localhost/\n"))
    browser = Mock(pid=102)
    processes = {"browser": browser, "server": server}
    if slow:
        processes[slow].wait.side_effect = [subprocess.TimeoutExpired(slow, 15), 0]
    monkeypatch.setattr(subprocess, "Popen", Mock(side_effect=[server, browser]))
    taskkill = Mock(side_effect=OSError("unavailable") if kill_failed else None)
    monkeypatch.setattr(subprocess, "run", taskkill)
    monkeypatch.setitem(sys.modules, "websocket", Mock())
    monkeypatch.setattr(Path, "is_file", lambda path: True)
    monkeypatch.setattr(Path, "read_text", lambda path: "1234")
    monkeypatch.setattr(
        urllib.request, "urlopen",
        lambda *args, **kwargs: StringIO('[{"type":"page","webSocketDebuggerUrl":"ws://fake"}]'),
    )

    session = preview_browser_factory(tmp_path)
    next(session)
    session.close()

    for name, process in processes.items():
        process.terminate.assert_called_once_with()
        assert process.kill.call_count == int(kill_failed and name == slow)
        assert process.wait.call_count == (2 if name == slow else 1)
    if slow:
        taskkill.assert_called_once()
        assert taskkill.call_args.kwargs["capture_output"]
        command = taskkill.call_args.args[0]
        assert command[0] == "taskkill"
        assert "/T" in command and "/F" in command
        assert command[command.index("/PID") + 1] == str(processes[slow].pid)
    else:
        taskkill.assert_not_called()
