"""Independent 1.0 choice answers from the client tables, without PoB, the skill graph or any compiled tree."""

from __future__ import annotations

import argparse
from collections import defaultdict
import json
from pathlib import Path
import re
import sys

if __package__ in ("", None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from extract_tree_game10 import CLIENT_VERSION, DEFAULT_EXTRA, DEFAULT_GAME
from tree_game10 import GameTables, ids, index, rid


ANSWERS = Path(__file__).resolve().parents[2] / "data/poe2/answers/p3-choices-1.0.json"
START_STAT = "display_can_take_character_start_point"


def client_answers(tables: GameTables) -> dict:
    # Start from all notable variant groups on the passive tree. Genesis and
    # attribute choices have their own namespaces and rules.
    rows = index(tables.table("passiveskills"))
    asc = index(tables.table("ascendancy"))
    variants = defaultdict(list)
    for link in tables.table("passiveskillvariants"):
        variants[rid(link["Type"])].append(rows[rid(link["Variant"])])
    gems = index(tables.table("skillgems"), lambda row: rid(row["BaseItemType"]))
    grants = index(tables.table("gemeffects"))
    csd = tables.csd("passive_skill_stat_descriptions").split(START_STAT, 1)[1].split('lang "', 1)[0]
    starts = dict(re.findall(r'''^\s*(\d+) "Can Allocate Passive Skills from the (\w+)'s starting point"''', csd, re.M))

    def graph(row):
        return row["PassiveSkillGraphId"]

    def choices(row):
        if row["VariantType"]:
            return variants[rid(row["VariantType"])]
        # Since 1.0.1 the options of Path Seeker are nodes of their own, named after their parent.
        if row["IsMultipleChoice"] and row["Id"].endswith("_Choice_"):
            prefix = row["Id"].removesuffix("Choice_")
            return [opt for opt in rows.values() if opt["IsMultipleChoiceOption"] and opt["Id"].startswith(prefix)]
        return []

    main = [r for r in rows.values() if rid(r["SkillType"]) == "PASSIVE_TREE"]
    children = defaultdict(list)
    points = []
    hints = []
    for row in main:
        for ref in ids(row["UnlockedBy"]):
            children[ref].append(graph(row))
        if row["SkillPointsGranted"]:
            points.append([graph(row), row["SkillPointsGranted"]])
        if "dummy_master_at_arms_warband_required" in ids(row["Stats"]):
            hints.append(graph(row))

    parents = []
    effects = set()
    for row in sorted(main, key=graph):
        options = sorted(choices(row), key=graph)
        if not row["IsNotable"] or not options:
            continue
        name = asc[rid(row["Ascendancy"])]["Name"]
        parent = {"nodeId": graph(row), "asc": "asc." + name.replace(" ", ""), "effects": []}
        if "dummy_display_weaponmaster_warband" in ids(row["Stats"]):
            parent["hints"] = sorted(hints)
        for opt in options:
            key = graph(opt)
            if key in effects or opt["Ascendancy"] != row["Ascendancy"] or opt["SkillType"] != row["SkillType"]:
                raise ValueError(f"Invalid choice {graph(row)}/{key}")
            effects.add(key)
            values = {tag: opt[f"Stat{i}Value"] for i, tag in enumerate(ids(opt["Stats"]), 1)}
            answer = {"effectId": key, "statValues": values}
            if item := rid(rid(opt["GrantedSkill"])):
                gem_effect, = ids(gems[item]["GemEffects"])
                answer["grantSkill"] = rid(grants[gem_effect]["GrantedEffect"])
            if START_STAT in values:
                answer["grantStartClass"] = "cls." + starts[str(values[START_STAT])]
            if opt["SkillPointsGranted"]:
                answer["grantPts"] = opt["SkillPointsGranted"]
            if opt["Id"] in children:
                answer["unlocks"] = sorted(children[opt["Id"]])
            parent["effects"].append(answer)
        parents.append(parent)
    if len(parents) != 15 or len(effects) != 47:
        raise ValueError("Incomplete choice answers")
    return {"gameDataVersion": CLIENT_VERSION, "parents": parents,
            "nodePoints": sorted(pair for pair in points if pair[0] not in effects)}


def verify_answers(tables: GameTables) -> None:
    if client_answers(tables) != json.loads(ANSWERS.read_bytes()):
        raise ValueError(f"{CLIENT_VERSION} client choice answers differ from {ANSWERS.name}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=DEFAULT_GAME)
    parser.add_argument("--extra", type=Path, default=DEFAULT_EXTRA)
    parser.add_argument("--print", action="store_true", dest="show", help="Print a candidate for review")
    args = parser.parse_args()
    tables = GameTables(args.game, args.extra, {"sourceSha256": {}})
    if args.show:
        print(json.dumps(client_answers(tables), indent=2))
    else:
        verify_answers(tables)
        print(f"Verified {ANSWERS.name} against the {CLIENT_VERSION} game tables")


if __name__ == "__main__":
    main()
