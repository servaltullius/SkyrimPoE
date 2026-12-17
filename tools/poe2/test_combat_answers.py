"""The client proof must fail closed on changed or ambiguous keywords."""
import json

import pytest

import combat_answers as combat


@pytest.fixture(scope="module")
def snapshot():
    if not (combat.GAME / "extract-manifest.json").exists():
        pytest.skip("Local 1.0.0 client tables unavailable")
    return combat.GAME


def test_reference_matches_verified_client(snapshot):
    assert combat.build(snapshot) == json.loads(combat.ANSWER.read_bytes())


def test_client_requires_unique_rows_and_target_specific_duration(snapshot):
    rows = json.loads((snapshot / combat.KEYWORDS).read_bytes())
    bleed = next(r for r in rows if r["Id"] == "Bleeding")
    with pytest.raises(ValueError, match="exactly one"):
        combat.values(rows + [bleed])
    bleed["Definition"] = bleed["Definition"].replace("8 seconds on non-players", "8 seconds")
    with pytest.raises(ValueError, match="client rule"):
        combat.values(rows)


def test_drift_is_visible_even_if_other_rows_are_unchanged(snapshot):
    rows = json.loads((snapshot / combat.KEYWORDS).read_bytes())
    poison = next(r for r in rows if r["Id"] == "Poison")
    poison["Definition"] = poison["Definition"].replace("4 seconds by default", "2 seconds by default")
    changed = combat.values(rows)
    expected = json.loads(combat.ANSWER.read_bytes())["values"]
    assert changed["poison"]["durationSeconds"] == 2
    assert {key for key in expected if changed[key] != expected[key]} == {"poison"}
