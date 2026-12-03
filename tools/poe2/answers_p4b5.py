"""Generate bow gem and support reference values from PoB-PoE2 0.23.1."""
from __future__ import annotations

import argparse
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

if __package__ in ("", None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from answers_p4b import (
    CALC_OFFENCE, DEFAULT_POB, MISC_LUA, POB_VERSION, ROOT, SKILL_STAT_MAP,
    InputFiles, build_statset_stats, case, find_line_span, index_skill_blocks,
    json_bytes, ref, write_atomic,
)
from extract import assignments
from luadata import field, numeric_key, parse, table_fields


DEFAULT_OUT = ROOT / "data/poe2/answers/p4b5.json"
GEMS = {
    "gem.LightningArrow": "LightningArrowPlayer",
    "gem.IceShot": "IceShotPlayer",
    "gem.PoisonBurstArrow": "PoisonBurstArrowPlayer",
}
SUPPORTS = {
    "sup.Brutality1": "SupportBrutalityPlayer",
    "sup.PinpointCritical": "SupportPinpointCriticalPlayer",
    "sup.Multishot1": "SupportMultishotPlayer",
    "sup.Pierce1": "SupportPiercePlayer",
    "sup.Chain1": "SupportChainPlayer",
    "sup.Fork": "SupportForkPlayer",
    "sup.FirePenetration1": "SupportFirePenetrationPlayer",
    "sup.ColdPenetration": "SupportColdPenetrationPlayer",
    "sup.LightningPenetration": "SupportLightningPenetrationPlayer",
}
DATA_MODULE = "Modules/Data.lua"


def more(percent):
    return 1 + percent / 100


def build_bow_cases(values: dict, index: dict) -> list[dict]:
    cases = []
    for gem_id, effect_id in GEMS.items():
        value = values[effect_id]
        rows = dict(table_fields(field(value, "levels")))
        sets = dict(table_fields(field(value, "statSets")))
        source = index[effect_id]
        filename = source["file"]
        primary, secondary = source["statSets"][1], source["statSets"][2]
        for level in range(1, 21):
            row = rows[level]
            main = build_statset_stats(sets[1], level)
            effect = build_statset_stats(sets[2], level)
            expected = {
                "manaCost": numeric_key(field(field(row, "cost"), "Mana")),
                "attackDamageMult": numeric_key(field(row, "baseMultiplier")),
                "attackSpeedMult": more(numeric_key(field(row, "attackSpeedMultiplier") or 0)),
            }
            # 결정 393: 스카이림 발사 속도를 유지하고 PoB 공격 속도 차이를 적중 피해에 반영한다.
            expected["engineHitDamageMult"] = round(expected["attackDamageMult"] * expected["attackSpeedMult"], 12)
            if gem_id == "gem.LightningArrow":
                convert = "active_skill_base_physical_damage_%_to_convert_to_lightning"
                expected.update(
                    physicalConversionPct=main[convert], effectConversionPct=effect[convert],
                    additionalTargets=main["lightning_arrow_maximum_number_of_extra_targets"],
                    effectAdditionalTargets=effect["lightning_arrow_maximum_number_of_extra_targets"],
                    radius=main["active_skill_base_area_of_effect_radius"],
                    effectRadius=effect["active_skill_base_area_of_effect_radius"],
                    arrowCannotChain=bool(main["base_projectiles_cannot_chain"]),
                    beamChainCount=effect["number_of_chains"],
                )
            elif gem_id == "gem.IceShot":
                convert = "active_skill_base_physical_damage_%_to_convert_to_cold"
                expected.update(
                    physicalConversionPct=main[convert], effectConversionPct=effect[convert],
                    chillEffectMult=more(main["active_skill_chill_effect_+%_final"]),
                    freezeBuildupMult=more(main["active_skill_hit_damage_freeze_multiplier_+%_final"]),
                    shards=effect["base_number_of_projectiles"], spreadRadius=effect["projectile_spread_radius"],
                    spreadAngleRaw=effect["total_projectile_spread_angle_override"],
                    speedVariationPct=effect["active_skill_projectile_speed_+%_variation_final"],
                )
            else:
                expected.update(
                    radius=effect["active_skill_base_area_of_effect_radius"],
                    durationSec=effect["base_skill_effect_duration"] / 1000,
                    noHitDamage=bool(effect["display_statset_no_hit_damage"]),
                    poisonsWithoutHit=bool(effect["display_skill_poisons_without_hit"]),
                    useSkillDuration=bool(effect["poison_duration_is_skill_duration"]),
                )
            refs = [ref(filename, source["levels"][level])]
            for stat_set in (primary, secondary):
                refs.append(ref(filename, stat_set["levels"][level]))
                refs.append(ref(filename, *stat_set["constantStatsSpan"]))
                flags = [line for lines in stat_set["stats"].values() for line in lines]
                refs.append(ref(filename, min(flags), max(flags)))
            cases.append(case(f"{gem_id}-lv{level}", {"gemId": gem_id, "level": level}, expected,
                              {"grade": "pob", "references": refs}, 1e-9))
    return cases


def build_support_cases(values: dict, index: dict) -> list[dict]:
    cases = []
    for gem_id, effect_id in SUPPORTS.items():
        value = values[effect_id]
        row = dict(table_fields(field(value, "levels")))[1]
        stats = build_statset_stats(dict(table_fields(field(value, "statSets")))[1], 1)
        expected = {"costMult": more(numeric_key(field(row, "manaMultiplier") or 0))}
        if gem_id == "sup.Brutality1":
            expected.update(physicalDamageMult=more(stats["support_brutality_physical_damage_+%_final"]),
                            dealNoElemental=bool(stats["deal_no_elemental_damage"]),
                            dealNoChaos=bool(stats["base_deal_no_chaos_damage"]))
        elif gem_id == "sup.PinpointCritical":
            expected.update(critChanceMult=more(stats["support_pinpoint_critical_strike_chance_+%_final"]),
                            critBonusMult=more(stats["support_pinpoint_critical_strike_multiplier_+%_final"]))
        elif gem_id == "sup.Multishot1":
            expected.update(additionalProjectiles=stats["number_of_additional_projectiles"],
                            hitDamageMult=more(stats["support_multiple_damage_+%_final"]),
                            attackSpeedMult=more(stats["support_scattershot_skill_speed_+%_final"]))
        elif gem_id == "sup.Pierce1":
            expected.update(pierceChancePct=stats["base_chance_to_pierce_%"],
                            piercedEnemyDamageMult=more(stats["support_pierce_projectile_damage_+%_final_if_pierced_enemy"]))
        elif gem_id == "sup.Chain1":
            expected.update(chainCount=stats["number_of_chains"], hitDamageMult=more(stats["support_chain_hit_damage_+%_final"]))
        elif gem_id == "sup.Fork":
            expected.update(forkEnabled=bool(stats["projectiles_fork"]),
                            forkedDamageMult=more(stats["support_fork_forked_projectile_damage_+%_final"]))
        else:
            element = {"sup.FirePenetration1": "fire", "sup.ColdPenetration": "cold",
                       "sup.LightningPenetration": "lightning"}[gem_id]
            expected["penetrationPct"] = stats[f"base_reduce_enemy_{element}_resistance_%"]
        block = index[effect_id]
        refs = [ref(block["file"], block["levels"][1]), ref(block["file"], *block["statSets"][1]["span"])]
        cases.append(case(f"bow-{gem_id}", {"bindingId": "attack:Bow", "gemId": gem_id, "level": 1}, expected,
                          {"grade": "pob", "references": refs}, 1e-9))
    return cases


def poison_rule(files: InputFiles, index: dict) -> dict:
    # Resolve both operands and check that PoB still uses the same source-damage formula.
    lines = files.lua(Path(MISC_LUA)).splitlines()
    constant = next((i, m) for i, text in enumerate(lines, 1)
                    if (m := re.search(r'\["PoisonHitDamagePercentPerMinute"\] = (\d+)', text)))
    lines = files.lua(Path(DATA_MODULE)).splitlines()
    divisor = next((i, m) for i, text in enumerate(lines, 1)
                   if (m := re.search(r'PoisonPercentBase = data\.gameConstants\["PoisonHitDamagePercentPerMinute"\] / (\d+) / (\d+)', text)))
    base_ratio = int(constant[1].group(1)) / int(divisor[1].group(1)) / int(divisor[1].group(2))
    refs = [ref(MISC_LUA, constant[0]), ref(DATA_MODULE, divisor[0])]
    first, last = find_line_span(lines, r'^\s*\["Poison"\] = \{$', r'\["DamageType"\] = "Chaos"', DATA_MODULE, "poison source")
    damage_types = [match.group(1) for line in lines[first:last]
                    if (match := re.search(r'\["(\w+)"\] = true', line))]
    refs.append(ref(DATA_MODULE, first, last))
    map_lines = files.lua(Path(SKILL_STAT_MAP)).splitlines()
    first, last = find_line_span(map_lines, r'^\["display_fake_attack_hit_poison"\]', r'^\},$',
                                 SKILL_STAT_MAP, "virtual poison hit")
    block = "\n".join(map_lines[first - 1:last])
    chance = re.search(r'mod\("PoisonChance", "BASE", nil, ModFlag.Attack\),\s*value = (\d+)', block)
    if not chance:
        raise ValueError("PoB virtual attack poison chance changed")
    refs.append(ref(SKILL_STAT_MAP, first, last))
    for filename, start, end in (
        (SKILL_STAT_MAP, r'^\["poison_duration_is_skill_duration"\]', r'^\},$'),
        (CALC_OFFENCE, r'local durationBase = skillData\[ailment:lower\(\) .. "DurationIsSkillDuration"\]',
         r'globalOutput\[ailment .. "Duration"\] = durationBase'),
        (CALC_OFFENCE, r'local hitMin, hitMax, critMin, critMax = calcMinMaxUnmitigatedAilmentSourceDamage',
         r'local critAvg = critMin'),
        (CALC_OFFENCE, r'local ailmentPercentBase = data\.misc\[ailment .. "PercentBase"\]',
         r'local baseVal = calcAilmentDamage.*\* ailmentPercentBase'),
    ):
        refs.append(ref(filename, *find_line_span(files.lua(Path(filename)).splitlines(), start, end, filename, "poison formula")))
    skill = index[GEMS["gem.PoisonBurstArrow"]]
    refs.append(ref(skill["file"], *skill["statSets"][2]["span"]))
    # Isolate a single application, before magnitude, rate, critical hits, and enemy mitigation.
    inputs = {"physicalDamage": 80, "chaosDamage": 20, "elementalDamage": 40}
    base = sum(inputs[f"{kind.lower()}Damage"] for kind in damage_types)
    return case("poisonburst-base-dps", inputs, {"sourceTypes": damage_types, "damagePerSecondRatio": base_ratio,
                                                "baseDps": base * base_ratio, "chancePct": int(chance.group(1))},
                {"grade": "pob", "references": refs}, 1e-9)


def generate_answers(pob: Path) -> dict:
    files = InputFiles(pob)
    version = ET.fromstring(files.read(Path("manifest.xml"))).find("Version")
    if version is None or version.get("number") != POB_VERSION:
        raise ValueError(f"PoB {POB_VERSION} is required")
    index = index_skill_blocks(files)
    values = {}
    # Parse only the requested records from the pinned Lua, keeping the full-file line numbers for citations.
    for effect_id in [*GEMS.values(), *SUPPORTS.values()]:
        info = index[effect_id]
        path = Path(info["file"])
        first, last = info["span"]
        lines = files.lua(path).splitlines()
        block = "\n".join(lines[first - 1:last])
        records = assignments(parse(block, path.as_posix()), path, "skills")
        values[effect_id] = next(record["value"] for record in records if record["key"] == effect_id)
    return {"bowGem": build_bow_cases(values, index), "bowSupport": build_support_cases(values, index),
            "poison": [poison_rule(files, index)]}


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
    except (OSError, ValueError, KeyError, TypeError, StopIteration, ET.ParseError) as error:
        parser.exit(1, f"answers_p4b5: {error}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
