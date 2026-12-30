"""The panel and tree previews must reach the browser without changing its settings."""

from unittest.mock import Mock

import pytest

from serve import bind_preview


def test_auto_port_releases_blocked_listeners_and_preserves_the_selected_one():
    listeners = [Mock(server_port=p) for p in (80, 1720, 6666, 10080, 1721)]
    server = Mock(side_effect=listeners)
    handler = object()
    selected = bind_preview(server, handler, 0)
    assert selected is listeners[-1] and server.call_count == len(listeners)
    assert all(c.args == (("127.0.0.1", 0), handler) for c in server.call_args_list)
    for rejected in listeners[:-1]:
        rejected.server_close.assert_called_once_with()
    selected.server_close.assert_not_called()


def test_explicit_preview_port_is_never_silently_replaced():
    server = Mock(return_value=Mock(server_port=1720))
    assert bind_preview(server, None, 1720) is server.return_value
    server.assert_called_once_with(("127.0.0.1", 1720), None)
    server.return_value.server_close.assert_not_called()


def test_repeated_blocked_assignments_stop_and_real_bind_errors_propagate():
    server = Mock(side_effect=lambda *_: Mock(server_port=6666))
    with pytest.raises(OSError, match="browser-compatible"):
        bind_preview(server, None, 0)
    assert 1 < server.call_count <= 16
    failed = Mock(side_effect=OSError("bind failed"))
    with pytest.raises(OSError, match="bind failed"):
        bind_preview(failed, None, 0)
    failed.assert_called_once()
