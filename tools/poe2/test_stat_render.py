"""Stat lines follow the client's own description rules."""

import json
from pathlib import Path

import pytest

from client_version import CLIENT_GAME
from stat_render import StatDescriptions, UnsupportedDescription


GENERAL = '''
description
\t1 damage_+%
\t2
\t\t1|# "{0}% increased Damage"
\t\t#|-1 "{0}% reduced Damage" negate 1 canonical_line
\tlang "Korean"
\t2
\t\t1|# "피해 {0}% 증가"
\t\t#|-1 "피해 {0}% 감소" negate 1
description
\t2 minimum_fire maximum_fire
\t1
\t\t# # "Adds {0} to {1} [Fire|Fire] Damage\\nLasts {0:+d} seconds"
description
\t1 per_minute
\t1
\t\t# "Regenerate {0}" per_minute_to_per_second 1
'''
PASSIVE = '''
description
\t1 damage_+%
\t1
\t\t!0 "{0}% more Passive Damage"
'''


def test_sign_ranges_links_and_line_breaks():
    text = StatDescriptions(GENERAL, "")
    assert text.lines({"damage_+%": 12}) == ["12% increased Damage"]
    assert text.lines({"damage_+%": -12}) == ["12% reduced Damage"]
    assert text.lines({"damage_+%": -12}, "Korean") == ["피해 12% 감소"]
    assert text.lines({"damage_+%": 0}) == []
    # The client orders lines by description, not by the order of the passive's stats.
    assert text.lines({"maximum_fire": 5, "minimum_fire": 2, "damage_+%": 1}) == [
        "1% increased Damage", "Adds 2 to 5 Fire Damage", "Lasts +2 seconds"]


def test_passive_descriptions_replace_general_ones():
    text = StatDescriptions(GENERAL, PASSIVE)
    assert text.lines({"damage_+%": 12}) == ["12% more Passive Damage"]
    assert text.lines({"minimum_fire": 2, "damage_+%": 1})[-1] == "1% more Passive Damage"


@pytest.mark.parametrize("values, language", [
    ({"unknown": 1}, None), ({"per_minute": 60}, None), ({"minimum_fire": 1}, "Korean")])
def test_unsupported_descriptions_are_reported(values, language):
    with pytest.raises(UnsupportedDescription):
        StatDescriptions(GENERAL, "").lines(values, language)


def test_new_client_passives_are_rendered_in_both_languages():
    extra = CLIENT_GAME.with_name(f"{CLIENT_GAME.name}-tree")
    files = (CLIENT_GAME / "stat_descriptions.csd", extra / "passive_skill_stat_descriptions.csd",
             CLIENT_GAME / "tables/data/balance/passiveskills.datc64.json")
    if not all(map(Path.is_file, files)):
        pytest.skip("Local client tables unavailable")
    text = StatDescriptions(*(path.read_bytes().decode("utf-16") for path in files[:2]))
    rows = {row["PassiveSkillGraphId"]: row for row in json.loads(files[2].read_bytes())}
    assert text.lines({"base_cast_speed_+%": 3}) == ["3% increased Cast Speed"]
    storms = rows[39640]
    values = {stat: storms[f"Stat{i}Value"] for i, stat in enumerate(storms["Stats"]["Ids"], 1)}
    assert text.lines(values) == ["All Damage from Hits Contributes to Chill Magnitude",
                                  "All Damage from Hits Contributes to Shock Chance"]
    assert len(text.lines(values, "Korean")) == 2
