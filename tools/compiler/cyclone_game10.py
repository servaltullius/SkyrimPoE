"""Extract the 1.0 Cyclone channel cost and stance hit evidence for offline checks."""

from __future__ import annotations

import argparse
from pathlib import Path
import sys

import preview_gems_poe2 as review
from client_version import CLIENT_VERSION


EFFECT = "CyclonePlayer"
VARIANT = "Cyclone"
COST = "ManaPerMinute"
STAT_SETS = (EFFECT, "CycloneSandPlayer", "CycloneBloodPlayer")


def anchored_effect(tables):
    item = review.CYCLONE_ITEM
    review.by_key(tables["baseitemtypes"], "Id", {item})[item]
    skill, = [row for row in tables["skillgems"] if (row["BaseItemType"] or {}).get("Id") == item]
    if review.ref_ids(skill, "GemEffects") != [VARIANT]:
        raise ValueError("Unexpected Cyclone gem variant")
    variant = review.by_key(tables["gemeffects"], "Id", {VARIANT})[VARIANT]
    if variant["GrantedEffect"]["Id"] != EFFECT or review.ref_ids(variant, "AdditionalGrantedEffects"):
        raise ValueError("Unexpected Cyclone granted effect")
    effect = review.by_key(tables["grantedeffects"], "Id", {EFFECT})[EFFECT]
    stat_sets = (effect["StatSet"]["Id"], *review.ref_ids(effect, "AdditionalStatSets"))
    if stat_sets != STAT_SETS or effect["ActiveSkill"]["Id"] != "cyclone":
        raise ValueError("Unexpected Cyclone active skill or stance links")
    return effect


def cost_evidence(tables, effect):
    if review.ref_ids(effect, "CostTypes") != [COST]:
        raise ValueError("Expected a single Cyclone mana cost per minute")
    cost_type = review.by_key(tables["costtypes"], "Id", {COST})[COST]
    if (cost_type["Divisor"] != 60 or cost_type["PerMinute"] is not True
            or cost_type["Stat"]["Id"] != "base_mana_cost_per_minute"):
        raise ValueError("Unexpected Cyclone mana cost unit")
    levels = review.index_levels(tables["grantedeffectsperlevel"], "GrantedEffect", "Level", {EFFECT})[EFFECT]
    if sorted(levels) != list(range(1, max(levels) + 1)):
        raise ValueError("Missing intermediate Cyclone cost levels")
    costs = {}
    for level, row in review.client_costs(effect, levels).items():
        cost = row["cost"][COST]
        if (type(cost) is not int or not 0 <= cost <= 0xFFFFFFFF or row["costMultiplierPercent"] != 100
                or row["reservation"] != 0 or row["reservationMultiplierPercent"] != 100):
            raise ValueError(f"Unexpected Cyclone mana cost at level {level}")
        costs[str(level)] = cost
    timing = {str(level): {"attackTime": row["AttackTime"], "attackSpeedMultiplier": row["AttackSpeedMultiplier"]}
              for level, row in sorted(levels.items())}
    return costs, timing


def stance_evidence(tables, cost_levels):
    selected = set(STAT_SETS)
    rows = review.by_key(tables["grantedeffectstatsets"], "Id", selected)
    levels = review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", selected)
    stances = {}
    for name in STAT_SETS:
        row = rows[name]
        keys = review.ref_ids(row, "ConstantStats")
        constants = dict(zip(keys, row["ConstantStatsValues"], strict=True))
        if len(keys) != len(constants):
            raise ValueError(f"Duplicate Cyclone stat in {name}")
        if {str(level) for level in levels[name]} != cost_levels:
            raise ValueError(f"Cyclone stance and cost level coverage differ: {name}")
        raw = {}
        for level, entry in sorted(levels[name].items()):
            if EFFECT not in review.ref_ids(entry, "GrantedEffects") or type(entry["BaseMultiplier"]) is not int:
                raise ValueError(f"Unexpected Cyclone stance row: {name}/{level}")
            raw[str(level)] = entry["BaseMultiplier"]
        stances[name] = {"label": (row["Label"] or {}).get("Id"), "constantStats": constants,
                         "implicitStats": review.ref_ids(row, "ImplicitStats"), "rawBaseMultiplierByLevel": raw}
    return stances


def build_cyclone_trial(game=review.DEFAULT_GAME, extra=review.DEFAULT_EXTRA):
    tables, hashes = review.read_indexed_tables(game, extra)
    effect = anchored_effect(tables)
    rows = review.by_key(tables["activeskills"], "Id", {"cyclone", "cyclone_channelled"})
    actives = [review.client_active_row(rows[key]) for key in ("cyclone", "cyclone_channelled")]
    if any(row["effectBackReference"] != EFFECT for row in actives):
        raise ValueError("Unexpected Cyclone active skill owner")
    costs, timing = cost_evidence(tables, effect)
    return {
        "schema": "skyrimpoe.cycloneTrial", "clientVersion": CLIENT_VERSION, "playable": False,
        "gameId": review.CYCLONE_ITEM, "variantId": VARIANT, "grantedEffectId": EFFECT,
        "costType": COST, "secondsPerCostUnit": 60, "costPerMinuteByLevel": costs,
        "rawAttackTimingByLevel": timing, "activeSkillRows": actives,
        "statSets": stance_evidence(tables, set(costs)), "sourceSha256": hashes,
        "unverified": ["in-game cost rounding and resource ticks", "attack-speed-dependent actual mana consumption",
                       "stance selection and transition", "hit ordering and overlap", "Skyrim weapon mapping"],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=review.DEFAULT_GAME)
    parser.add_argument("--extra", type=Path, default=review.DEFAULT_EXTRA)
    args = parser.parse_args()
    try:
        sys.stdout.buffer.write(review.json_bytes(build_cyclone_trial(args.game, args.extra), indent=2))
    except (OSError, KeyError, TypeError, ValueError) as exc:
        parser.exit(1, f"Cyclone trial failed: {exc}\n")


if __name__ == "__main__":
    main()
