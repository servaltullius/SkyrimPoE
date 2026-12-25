"""Offline PoE2 1.0 combat evidence. No runtime pack or PoB input."""
import argparse
import hashlib
import json
from pathlib import Path
import re

from client_version import CLIENT_GAME, CLIENT_TAG, CLIENT_VERSION
from diffinputs import read_game_manifest

GAME = CLIENT_GAME
ANSWER = Path(__file__).resolve().parents[2] / "data/poe2/answers/p2-combat-1.0.json"
KEYWORDS = "tables/data/balance/keywordpopups.datc64.json"


def unique(pattern, text):
    matches = re.findall(pattern, text)
    if len(matches) != 1:
        raise ValueError(f"Review ambiguous or missing client rule: {pattern}")
    return int(matches[0])


def values(rows):
    def definition(key):
        matches = [r["Definition"] for r in rows if r["Id"] == key]
        if len(matches) != 1:
            raise ValueError(f"Expected exactly one {key} keyword")
        return re.sub(r"\[(?:[^\]|]+\|)?([^\]]+)\]", r"\1", matches[0])

    bleed = definition("Bleeding")
    ignite = definition("Ignite")
    poison = definition("Poison")
    armour = definition("ArmourBreak")
    return {
        "bleed": {
            "damagePercentPerMinute": 60 * unique(r"Physical damage per second equal to (\d+)% of the Pre-mitigation Physical damage", bleed),
            "enemySeconds": unique(r"on players and (\d+) seconds on non-players", bleed),
            "playerSeconds": unique(r"Bleeding lasts (\d+) seconds on players", bleed),
        },
        "ignite": {
            "damagePercentPerMinute": 60 * unique(r"Fire damage per second equal to (\d+)% of the Fire damage", ignite),
            "durationSeconds": unique(r"lasts for (\d+) seconds by default", ignite),
        },
        "poison": {
            "damagePercentPerMinute": 60 * unique(r"Chaos damage per second equal to (\d+)% of the Pre-mitigation Physical and Chaos damage", poison),
            "durationSeconds": unique(r"lasts (\d+) seconds by default", poison),
        },
        "armour": {
            "brokenEnemyDurationSeconds": unique(r"Fully Broken for (\d+) seconds,", armour),
            "brokenPlayerDurationSeconds": unique(r"Fully Broken for \d+ seconds, or (\d+) seconds for players", armour),
            "brokenEnemyHitDamageTakenPercent": unique(r"non-player targets with Fully Broken Armour take (\d+)% increased Physical damage from Hits", armour),
        },
    }


def build(game):
    manifest = read_game_manifest(game, {KEYWORDS}, required=True)
    if (manifest["tag"] != CLIENT_TAG or manifest["missingFiles"]
            or manifest.get("schemaErrors")):
        raise ValueError("Incomplete or unexpected game snapshot")
    source = (game / KEYWORDS).read_bytes()
    digest = hashlib.sha256(source).hexdigest()
    if digest != manifest["files"][KEYWORDS]:
        raise ValueError("Keyword table changed after verification")
    return {"tag": manifest["tag"], "keywordSha256": digest, "values": values(json.loads(source))}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=GAME)
    parser.add_argument("--print", action="store_true", help="Print a review candidate without replacing the answer")
    args = parser.parse_args()
    candidate = build(args.game)
    if args.print:
        print(json.dumps(candidate, indent=2))
    elif candidate != json.loads(ANSWER.read_bytes()):
        raise SystemExit("Combat reference changed. Review --print before updating the fixture.")
    else:
        print(f"{CLIENT_VERSION} combat reference matches the verified client table")
