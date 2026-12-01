"""Generate P4b-4 reference answers from PoB-PoE2 0.23.1."""
from __future__ import annotations

import argparse
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

if __package__ in ("", None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from answers_p4b import (
    CALC_SETUP, CALC_TOOLS, DEFAULT_POB, POB_VERSION, ROOT,
    InputFiles, build_statset_stats, can_granted_effect_support_active_skill, case,
    extract_skill_type_list, find_line_span, find_stat_description_ref,
    index_skill_blocks, json_bytes, ref, skills, write_atomic,
)
from luadata import field, numeric_key, table_fields


DEFAULT_OUT = ROOT / "data/poe2/answers/p4b4.json"
HERALDS = {
    "ice": "HeraldOfIcePlayer",
    "ash": "HeraldOfAshPlayer",
    "thunder": "HeraldOfThunderPlayer",
}
SUPPORTS = {
    "sup.Brutality1": "SupportBrutalityPlayer",
    "sup.HeavySwing": "SupportMeleePhysicalDamagePlayer",
    "sup.Aftershock1": "SupportAftershockChancePlayer",
    "sup.FistOfWar1": "FistOfWarSupportPlayer",
    "sup.DeadlyHerald": "SupportDeadlyHeraldsPlayer",
    "sup.Fork": "SupportForkPlayer",
}
# The active type sets are the project mapping from decision 321, using PoB's type names.
NATIVE_TYPES = {
    "attack:MeleeStrike": ["Attack", "Melee", "MeleeSingleTarget"],
    "attack:MeleeSlam": ["Attack", "Melee", "Slam", "Area"],
}
ASH_DESC = "Data/StatDescriptions/Specific_Skill_Stat_Descriptions/herald_of_ash.lua"
ASH_BURN = "herald_of_ash_burning_%_overkill_damage_per_minute"
ASH_THRESHOLD = "herald_of_ash_overkill_threshold_%"
STAT_DESCRIBER = "Modules/StatDescriber.lua"
GLOBAL = "Data/Global.lua"


def more_multiplier(percent: int | float) -> float:
    return 1 + percent / 100


def build_herald_cases(files: InputFiles, values: dict, index: dict) -> list[dict]:
    formatter = "per_minute_to_per_second_2dp_if_required"
    ash_desc_ref = find_stat_description_ref(files, ASH_DESC, ASH_BURN, formatter)
    lines = files.lua(Path(STAT_DESCRIBER)).splitlines()
    formatter_start = next(i for i, line in enumerate(lines) if f'spec.k == "{formatter}"' in line)
    divisor_match = re.search(r"\.min / (\d+)", lines[formatter_start + 1])
    if divisor_match is None:
        raise ValueError(f"{STAT_DESCRIBER}: missing {formatter} divisor")
    divisor = int(divisor_match.group(1))
    formatter_ref = ref(STAT_DESCRIBER, formatter_start + 1, formatter_start + 3)
    result = []

    for herald, effect_id in HERALDS.items():
        sets = dict(table_fields(field(values[effect_id], "statSets")))
        proc = sets[2]
        rows = dict(table_fields(field(proc, "levels")))
        source = index[effect_id]
        filename = source["file"]
        proc_lines = source["statSets"][2]
        for level in (1, 5, 10, 20):
            stats = build_statset_stats(proc, level)
            expected = {"radius": stats["active_skill_base_area_of_effect_radius"]}
            refs = [ref(filename, proc_lines["levels"][level]), ref(filename, *proc_lines["constantStatsSpan"])]
            if herald == "ash":
                per_minute = stats[ASH_BURN]
                expected.update(
                    overkillThresholdPct=build_statset_stats(sets[1], level)[ASH_THRESHOLD],
                    overkillDamagePerMinutePct=per_minute,
                    overkillDamagePerSecondPct=per_minute / divisor,
                    baseIgniteDamagePerSecondRatio=per_minute / divisor / 100,
                    durationSec=stats["base_skill_effect_duration"] / 1000,
                )
                refs.extend([ref(filename, *source["statSets"][1]["constantStatsSpan"]), ash_desc_ref, formatter_ref])
                refs.extend(ref(filename, line) for line in proc_lines["stats"][ASH_BURN])
            else:
                damage_type = "cold" if herald == "ice" else "lightning"
                expected.update(
                    attackDamageMultiplier=numeric_key(field(rows[level], "baseMultiplier")),
                    physicalConversionPct=stats[f"active_skill_base_physical_damage_%_to_convert_to_{damage_type}"],
                )
                if herald == "thunder":
                    max_hits = "herald_of_thunder_storm_max_hits"
                    expected["maxHits"] = stats[max_hits]
                    refs.extend(ref(filename, line) for line in proc_lines["stats"][max_hits])
            result.append(case(f"herald-{herald}-{level}", {"herald": herald, "level": level},
                               expected, {"grade": "pob", "references": refs}, 1e-9))
    return result


def ancestral_boost(files: InputFiles) -> tuple[dict, list[dict]]:
    result = {}
    refs = []
    lines = files.lua(Path(CALC_SETUP)).splitlines()
    for mod, mode, output, negated in (
        ("AncestralBoostMoreDamage", "BASE", "ancestralBoostDamageMorePct", False),
        ("AncestralBoostAreaOfEffect", "INC", "ancestralBoostAreaIncPct", False),
        ("AdditionalStrikeTarget", "BASE", "ancestralBoostAdditionalStrikeTargets", True),
    ):
        pattern = rf'NewMod\("{mod}", "{mode}", (\d+),.*skillType = SkillType\.Slam'
        pattern += r", neg = true" if negated else ""
        pattern += r" \}"
        line, match = next(((i, m) for i, text in enumerate(lines, 1) if (m := re.search(pattern, text))), (0, None))
        if match is None:
            raise ValueError(f"{CALC_SETUP}: missing Slam modifier rule for {mod}")
        result[output] = int(match.group(1))
        refs.append(ref(CALC_SETUP, line))
    result["ancestralBoostDamageMult"] = more_multiplier(result["ancestralBoostDamageMorePct"])
    return result, refs


def build_support_cases(files: InputFiles, values: dict, index: dict) -> list[dict]:
    result = []
    boost, boost_refs = ancestral_boost(files)
    for gem_id, effect_id in SUPPORTS.items():
        if gem_id == "sup.Fork":
            continue
        value = values[effect_id]
        level = dict(table_fields(field(value, "levels")))[1]
        stats = build_statset_stats(dict(table_fields(field(value, "statSets")))[1], 1)
        mana_pct = field(level, "manaMultiplier")
        expected = {"costMult": more_multiplier(numeric_key(mana_pct) if mana_pct is not None else 0)}
        source = index[effect_id]
        refs = [ref(source["file"], source["levels"][1]), ref(source["file"], *source["statSets"][1]["span"])]
        if gem_id == "sup.Brutality1":
            expected.update(
                physicalDamageMult=more_multiplier(stats["support_brutality_physical_damage_+%_final"]),
                dealNoElemental=bool(stats["deal_no_elemental_damage"]),
                dealNoChaos=bool(stats["base_deal_no_chaos_damage"]),
            )
        elif gem_id == "sup.HeavySwing":
            expected.update(
                physicalDamageMult=more_multiplier(stats["support_melee_physical_damage_+%_final"]),
                attackSpeedMult=more_multiplier(stats["support_melee_physical_damage_attack_speed_+%_final"]),
            )
        elif gem_id == "sup.Aftershock1":
            expected["aftershockChancePct"] = stats["slam_aftershock_chance_%"]
        elif gem_id == "sup.FistOfWar1":
            expected.update(
                ancestralBoostIntervalSec=stats["ancestral_slam_interval_duration"] / 1000,
                ancestralBoostMaxCount=stats["support_ancestral_slam_big_hit_max_count"],
                **boost,
            )
            refs.extend(boost_refs)
        elif gem_id == "sup.DeadlyHerald":
            expected.update(
                damageMultiplier=more_multiplier(stats["support_deadly_heralds_damage_+%_final"]),
                spiritAddition=numeric_key(field(level, "spiritReservationFlat")),
            )
        result.append(case(f"melee-{gem_id}", {"gemId": gem_id, "level": 1}, expected,
                           {"grade": "pob", "references": refs}, 1e-9))
    return result


def build_compat_cases(files: InputFiles, values: dict, index: dict) -> list[dict]:
    global_lines = files.lua(Path(GLOBAL)).splitlines()
    type_first, type_last = find_line_span(global_lines, r"^SkillType = \{$", r"^\}$", GLOBAL, "SkillType")
    known_types = {
        match.group(1): i
        for i in range(type_first + 1, type_last)
        if (match := re.match(r"\s*(\w+) = \d+,", global_lines[i - 1]))
    }
    calc_lines = files.lua(Path(CALC_TOOLS)).splitlines()
    rules_first, _ = find_line_span(calc_lines, r"^function calcLib\.doesTypeExpressionMatch\(", r"^end$", CALC_TOOLS, "RPN")
    _, rules_last = find_line_span(calc_lines, r"^function calcLib\.canGrantedEffectSupportActiveSkill\(",
                                    r"^end$", CALC_TOOLS, "support compatibility")
    result = []
    for binding_id, types in NATIVE_TYPES.items():
        for gem_id, effect_id in SUPPORTS.items():
            value = values[effect_id]
            support = {name: extract_skill_type_list(field(value, name))
                       for name in ("requireSkillTypes", "excludeSkillTypes")}
            support["supportGemsOnly"] = field(value, "supportGemsOnly")
            skill_refs = [ref(GLOBAL, known_types[name]) for name in types]
            source = index[effect_id]
            refs = [*skill_refs, ref(source["file"], source["span"][0], source["levels"][1]),
                    ref(CALC_TOOLS, rules_first, rules_last)]
            compatible = can_granted_effect_support_active_skill(support, {"skillTypes": set(types), "isGem": False})
            result.append(case(f"{binding_id}-{gem_id}", {"bindingId": binding_id, "skillTypes": types, "gemId": gem_id},
                               {"compatible": compatible}, {"grade": "pob", "decisions": [321], "references": refs}))
    return result


def generate_answers(pob: Path) -> dict:
    files = InputFiles(pob)
    manifest = ET.fromstring(files.read(Path("manifest.xml")))
    version = manifest.find("Version")
    if version is None or version.get("number") != POB_VERSION:
        raise ValueError(f"PoB {POB_VERSION} is required")
    values = {entry["key"]: entry["value"] for entry in skills(files)["entries"]}
    index = index_skill_blocks(files)
    return {
        "herald": build_herald_cases(files, values, index),
        "meleeSupport": build_support_cases(files, values, index),
        "nativeAttackCompat": build_compat_cases(files, values, index),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pob", type=Path, default=DEFAULT_POB)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    try:
        payload = json_bytes(generate_answers(args.pob), indent=2)
        if args.check:
            if payload != args.out.read_bytes():
                raise ValueError(f"Regenerated bytes differ from {args.out}")
        else:
            write_atomic(args.out, payload)
    except (OSError, ValueError, KeyError, TypeError, ET.ParseError) as error:
        parser.exit(1, f"answers_p4b4: {error}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
