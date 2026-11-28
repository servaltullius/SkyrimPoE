"""Generate independent reference answer cases for P4b from PoB-PoE2 and PoE2 game tables."""
from __future__ import annotations

import argparse
from decimal import Decimal
import json
import math
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

if __package__ in ("", None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from extract import InputFiles, json_bytes, returned, skills, write_atomic
from luadata import field, numeric_key, table_array, table_fields


ROOT = Path(__file__).resolve().parents[2]
POB_VERSION = "0.23.1"
DEFAULT_POB = Path("G:/poe/PathOfBuilding-PoE2-0.23.1")
DEFAULT_GAME_TABLES = Path("G:/poe/ggpk/out/tables")
DEFAULT_OUT = ROOT / "data/poe2/answers/p4b.json"
BUNDLE_PATH = ROOT / "data/poe2/gem-bundle.json"
GEN0_CORE_PATH = ROOT / "data/packs/gen0/core.json"

GEMS_LUA = "Data/Gems.lua"
COSTS_LUA = "Data/Costs.lua"
MOD_STORE = "Classes/ModStore.lua"
CALC_TOOLS = "Modules/CalcTools.lua"
COMMON = "Modules/Common.lua"
CALC_ACTIVE = "Modules/CalcActiveSkill.lua"
CALC_PERFORM = "Modules/CalcPerform.lua"
CALC_OFFENCE = "Modules/CalcOffence.lua"
CALC_DEFENCE = "Modules/CalcDefence.lua"
SKILL_STAT_DESC = "Data/StatDescriptions/skill_stat_descriptions.lua"
META_STAT_DESC = "Data/StatDescriptions/meta_gem_stat_descriptions.lua"
ARCHMAGE_STAT_DESC = "Data/StatDescriptions/Specific_Skill_Stat_Descriptions/archmage.lua"

ARCHMAGE_MANA_COST_STAT = "archmage_max_mana_permyriad_to_add_to_non_channelled_spell_mana_cost"
ARCHMAGE_GAIN_LIGHTNING_STAT = (
    "archmage_all_damage_%_to_gain_as_lightning_to_grant_to_non_channelling_spells_per_100_max_mana"
)
BASE_DEAL_NO_DAMAGE_STAT = "base_deal_no_damage"

ARCHMAGE_SCALING_LEVELS = (1, 20)
ARCHMAGE_SCALING_MANAS = (0, 99, 100, 250, 1234)
ARCHMAGE_SPARK_COST_LEVELS = (1, 20)
ARCHMAGE_SPARK_COST_MANA = 250
ARCHMAGE_SPARK_DAMAGE_LEVELS = (1, 20)
ARCHMAGE_SPARK_DAMAGE_MANAS = (100, 250, 1234)

UNCUT_TABLE = "uncutgems.datc64.json"
SKILLGEMS_TABLE = "skillgems.datc64.json"
CLIENTSTRINGS_TABLE = "clientstrings.datc64.json"

# Decision 271: Cyclone is borrowed from PoE1 (PathOfBuilding-2.68.1/Data/Gems.lua:4603-4605).
CYCLONE_POE1_RATIOS = {"reqStr": 40, "reqDex": 60, "reqInt": 0}
CYCLONE_POE1_REF = {"file": "PathOfBuilding-2.68.1/Data/Gems.lua", "line": 4603, "endLine": 4605}
CYCLONE_TIER = 1
CYCLONE_SPIRIT_RESERVATION = 0

COST_SAMPLE_LEVELS = (1, 5, 10, 20)
SPIRIT_SAMPLE_LEVELS = (1, 20)
META_ENERGY_LEVELS = (1, 20)
META_ENERGY_POWERS = (1, 20)
COST_COMBO_LEVELS = (1, 20)

REPRESENTATIVE_COST_COMBOS = (
    ("ice-nova-spell-echo", "gem.IceNova", ("sup.SpellEcho",)),
    ("ice-nova-spell-echo-magnified-area", "gem.IceNova", ("sup.SpellEcho", "sup.MagnifiedArea1")),
    ("fireball-chain-fork", "gem.Fireball", ("sup.Chain1", "sup.Fork")),
    ("arc-controlled-destruction", "gem.Arc", ("sup.ControlledDestruction",)),
    ("spark-unleash-lightning-penetration", "gem.Spark", ("sup.Unleash", "sup.LightningPenetration")),
)

REPRESENTATIVE_META_CAST_COMBOS = (
    ("spark", ("gem.Spark",)),
    ("spark-frost-darts", ("gem.Spark", "gem.FrostDarts")),
    ("fireball", ("gem.Fireball",)),
    ("arc-ice-nova", ("gem.Arc", "gem.IceNova")),
)


def ref(file: str, first: int, last: int | None = None, **extra) -> dict:
    entry = {"file": file, "line": first, "endLine": first if last is None else last}
    entry.update(extra)
    return entry


def case(name: str, inputs: dict, expected: dict, provenance: dict, tolerance: float = 0) -> dict:
    return {
        "id": name,
        "input": inputs,
        "expected": expected,
        "tolerance": tolerance,
        "provenance": provenance,
    }


def pob_round(value: float) -> int:
    """PoB Modules/Common.lua:648-654 round(val)."""
    return math.floor(value + 0.5)


def pob_floor_dec(value: float, dec: int) -> float:
    """PoB Modules/Common.lua:660-667 floor(val, dec)."""
    mult = 10 ** dec
    return math.floor(value * mult + 0.0001) / mult


def archmage_additional_mana_cost(max_mana: int, permyriad: int) -> tuple[Decimal, int]:
    """PoB CalcActiveSkill statMap div=100 + ModStore PercentStat(Mana, percent=1) with m_ceil."""
    raw = Decimal(max_mana) * Decimal(permyriad) / Decimal(10000)
    return raw, math.ceil(raw)


def archmage_gain_as_lightning_percent(max_mana: int, per_100_mana: int) -> tuple[int, int]:
    """PoB ModStore PerStat(Mana, div=100): m_floor(base / div + 0.0001) * value."""
    buckets = math.floor(max_mana / 100.0 + 0.0001)
    return buckets, per_100_mana * buckets


def gem_stat_requirement(level_requirement: int, multi: int, is_support: bool) -> int:
    """PoB Modules/CalcTools.lua:129-135 getGemStatRequirement(level, multi, isSupport)."""
    if multi == 0 or is_support:
        return 0
    req = pob_round((5 + (level_requirement - 3) * 1.7) * ((multi / 100) ** 0.9)) + 4
    return 0 if req < 8 else req


def does_type_expression_match(
    check_types: list[str],
    skill_types: set[str],
    minion_types: set[str] | None = None,
) -> bool:
    """PoB Modules/CalcTools.lua:61-82 doesTypeExpressionMatch(checkTypes, skillTypes, minionTypes)."""
    stack: list[bool] = []
    for skill_type in check_types:
        if skill_type == "OR":
            other = stack.pop()
            stack[-1] = stack[-1] or other
        elif skill_type == "AND":
            other = stack.pop()
            stack[-1] = stack[-1] and other
        elif skill_type == "NOT":
            stack[-1] = not stack[-1]
        else:
            matched = (skill_type in skill_types) or (minion_types is not None and skill_type in minion_types)
            stack.append(matched)
    return any(stack)


def can_granted_effect_support_active_skill(support: dict, active: dict) -> bool:
    """PoB Modules/CalcTools.lua:85-110 canGrantedEffectSupportActiveSkill(grantedEffect, activeSkill)."""
    if active.get("cannotBeSupported"):
        return False
    if support.get("supportGemsOnly") and not active.get("isGem", True):
        return False
    effective_skill_types = active["skillTypes"]
    effective_minion_types = None if support.get("ignoreMinionTypes") else active.get("minionSkillTypes")
    exclude_types = support.get("excludeSkillTypes") or []
    if exclude_types and does_type_expression_match(exclude_types, effective_skill_types):
        return False
    require_types = support.get("requireSkillTypes") or []
    return (not require_types) or does_type_expression_match(
        require_types, effective_skill_types, effective_minion_types
    )


def evaluate_support_group(active: dict, supports: list[dict]) -> list[bool]:
    """PoB Modules/CalcActiveSkill.lua:179-228 two-pass support application with addSkillTypes."""
    working_active = {
        **active,
        "skillTypes": set(active["skillTypes"]),
    }
    rejected: list[int] = []
    for index, support in enumerate(supports):
        if can_granted_effect_support_active_skill(support, working_active):
            working_active["skillTypes"].update(support.get("addSkillTypes") or ())
        else:
            rejected.append(index)

    while True:
        added_any = False
        remaining: list[int] = []
        for index in rejected:
            support = supports[index]
            if can_granted_effect_support_active_skill(support, working_active):
                added_any = True
                working_active["skillTypes"].update(support.get("addSkillTypes") or ())
            else:
                remaining.append(index)
        rejected = remaining
        if not added_any:
            break

    return [can_granted_effect_support_active_skill(support, working_active) for support in supports]


def validate_common_active_curve(
    curves: dict[tuple[int, ...], list[str]], expected_count: int = 23
) -> tuple[int, ...]:
    if len(curves) != 1:
        summary = {ids[0]: curve for curve, ids in curves.items()}
        raise ValueError(f"PoE2 액티브 {expected_count}종의 levelRequirement 곡선이 일치하지 않습니다: {summary}")
    common_curve = next(iter(curves))
    if len(curves[common_curve]) != expected_count:
        raise ValueError(f"PoE2 액티브 젬 수가 {expected_count}종이 아닙니다: {len(curves[common_curve])}")
    return common_curve


def clean_number(value: Decimal) -> int | float:
    normalized = value.normalize()
    if normalized == normalized.to_integral_value():
        return int(normalized)
    return float(normalized)


def resolve_balance_file(game_tables: Path, filename: str) -> tuple[Path, str]:
    candidates = (
        game_tables / "data" / "balance" / filename,
        game_tables / "balance" / filename,
        game_tables / filename,
    )
    for path in candidates:
        if path.is_file():
            return path, f"data/balance/{filename}"
    tried = ", ".join(str(path) for path in candidates)
    raise FileNotFoundError(f"게임 표 {filename}을 찾지 못했습니다 (확인 경로: {tried})")


def find_line_span(lines: list[str], start_pattern: str, end_pattern: str, filename: str, label: str) -> tuple[int, int]:
    start_re = re.compile(start_pattern)
    end_re = re.compile(end_pattern)
    start_idx = next((idx for idx, line in enumerate(lines) if start_re.search(line)), None)
    if start_idx is None:
        raise ValueError(f"{filename}: {label} 시작 줄을 찾지 못했습니다")
    end_idx = next((idx for idx in range(start_idx, len(lines)) if end_re.search(lines[idx])), None)
    if end_idx is None:
        raise ValueError(f"{filename}: {label} 끝 줄을 찾지 못했습니다")
    return start_idx + 1, end_idx + 1


def verify_pob_formulas(files: InputFiles) -> dict[str, dict]:
    """Verify required PoB formula implementations exist and record their line spans."""
    calc_tools_lines = files.lua(Path(CALC_TOOLS)).splitlines()
    common_lines = files.lua(Path(COMMON)).splitlines()
    calc_active_lines = files.lua(Path(CALC_ACTIVE)).splitlines()
    calc_offence_lines = files.lua(Path(CALC_OFFENCE)).splitlines()
    calc_defence_lines = files.lua(Path(CALC_DEFENCE)).splitlines()
    mod_store_lines = files.lua(Path(MOD_STORE)).splitlines()
    calc_perform_lines = files.lua(Path(CALC_PERFORM)).splitlines()

    does_match_span = find_line_span(
        calc_tools_lines, r"^function calcLib\.doesTypeExpressionMatch\(", r"^end$", CALC_TOOLS, "doesTypeExpressionMatch"
    )
    can_support_span = find_line_span(
        calc_tools_lines, r"^function calcLib\.canGrantedEffectSupportActiveSkill\(", r"^end$",
        CALC_TOOLS, "canGrantedEffectSupportActiveSkill",
    )
    stat_req_span = find_line_span(
        calc_tools_lines, r"^function calcLib\.getGemStatRequirement\(", r"^end$", CALC_TOOLS, "getGemStatRequirement"
    )
    stat_req_body = "\n".join(calc_tools_lines[stat_req_span[0] - 1:stat_req_span[1]])
    if "( 5 + ( level - 3 ) * 1.7 ) * ( multi / 100 ) ^ 0.9 ) + 4" not in stat_req_body or "req < 8 and 0 or req" not in stat_req_body:
        raise ValueError(f"{CALC_TOOLS}:{stat_req_span[0]}: getGemStatRequirement 공식이 달라졌습니다")

    round_span = find_line_span(common_lines, r"^function round\(", r"^end$", COMMON, "round")
    if "m_floor(val + 0.5)" not in "\n".join(common_lines[round_span[0] - 1:round_span[1]]):
        raise ValueError(f"{COMMON}:{round_span[0]}: round 공식이 달라졌습니다")

    floor_span = find_line_span(common_lines, r"^function floor\(", r"^end$", COMMON, "floor")
    if "m_floor(val * mult + 0.0001) / mult" not in "\n".join(common_lines[floor_span[0] - 1:floor_span[1]]):
        raise ValueError(f"{COMMON}:{floor_span[0]}: floor 공식이 달라졌습니다")

    pass1_start = next(
        (i + 1 for i, line in enumerate(calc_active_lines) if "Pass 1: Add skill types from compatible supports" in line),
        None,
    )
    pass2_start = next(
        (i + 1 for i, line in enumerate(calc_active_lines) if "Pass 2: Add all compatible supports" in line),
        None,
    )
    if pass1_start is None or pass2_start is None:
        raise ValueError(f"{CALC_ACTIVE}: 보조 적용 Pass 1/Pass 2 블록을 찾지 못했습니다")
    pass2_end = next(
        (i + 1 for i in range(pass2_start, len(calc_active_lines)) if calc_active_lines[i] == "\tend"),
        None,
    )
    if pass2_end is None:
        raise ValueError(f"{CALC_ACTIVE}: 보조 적용 Pass 2 끝 줄을 찾지 못했습니다")
    support_passes_span = (pass1_start - 1, pass2_end)

    mana_mult_line = next(
        (i + 1 for i, line in enumerate(calc_active_lines) if 'NewMod("SupportManaMultiplier", "MORE", level.manaMultiplier' in line),
        None,
    )
    extra_spirit_line = next(
        (i + 1 for i, line in enumerate(calc_active_lines) if 'NewMod("ExtraSpirit", "BASE", level.spiritReservationFlat' in line),
        None,
    )
    if mana_mult_line is None or extra_spirit_line is None:
        raise ValueError(f"{CALC_ACTIVE}: manaMultiplier 또는 spiritReservationFlat 적용 줄을 찾지 못했습니다")

    offence_mult_line = next(
        (i + 1 for i, line in enumerate(calc_offence_lines) if 'floor(skillModList:More(skillCfg, "SupportManaMultiplier"), 4)' in line),
        None,
    )
    offence_final_line = next(
        (i + 1 for i, line in enumerate(calc_offence_lines) if "val.finalBaseCost = m_floor(finalBaseCostRaw)" in line),
        None,
    )
    if offence_mult_line is None or offence_final_line is None:
        raise ValueError(f"{CALC_OFFENCE}: 마나 비용 배수 적용 줄을 찾지 못했습니다")

    defence_spirit_line = next(
        (i + 1 for i, line in enumerate(calc_defence_lines) if "pool.Spirit.baseFlat = activeSkill.skillData.spiritReservationFlat" in line),
        None,
    )
    if defence_spirit_line is None or 'Sum("BASE", skillCfg, "ExtraSpirit")' not in calc_defence_lines[defence_spirit_line]:
        raise ValueError(f"{CALC_DEFENCE}: Spirit 예약 가산 줄을 찾지 못했습니다")

    costs_tbl = returned(files, COSTS_LUA)
    mana_cost_entry = next(
        (entry for _, entry in table_fields(costs_tbl) if field(entry, "Resource") == "Mana"),
        None,
    )
    if mana_cost_entry is None or field(mana_cost_entry, "Divisor") != 1:
        raise ValueError(f"{COSTS_LUA}: Mana 비용 Divisor=1 항목을 찾지 못했습니다")

    per_stat_span = find_line_span(
        mod_store_lines, r'elseif tag\.type == "PerStat" then', r'elseif tag\.type == "PercentStat" then',
        MOD_STORE, "PerStat",
    )
    per_stat_span = (per_stat_span[0], per_stat_span[1] - 1)
    if "m_floor(base / (tag.div or 1) + 0.0001)" not in "\n".join(mod_store_lines[per_stat_span[0] - 1:per_stat_span[1]]):
        raise ValueError(f"{MOD_STORE}:{per_stat_span[0]}: PerStat 내림 공식이 달라졌습니다")

    percent_stat_span = find_line_span(
        mod_store_lines, r'elseif tag\.type == "PercentStat" then', r'elseif tag\.type == "StatThreshold" then',
        MOD_STORE, "PercentStat",
    )
    percent_stat_span = (percent_stat_span[0], percent_stat_span[1] - 1)
    percent_stat_body = "\n".join(mod_store_lines[percent_stat_span[0] - 1:percent_stat_span[1]])
    if "base * (percent and percent / 100 or 1)" not in percent_stat_body or "m_ceil(value * mult + (tag.base or 0))" not in percent_stat_body:
        raise ValueError(f"{MOD_STORE}:{percent_stat_span[0]}: PercentStat 공식이 달라졌습니다")

    skill_type_tag_span = find_line_span(
        mod_store_lines, r'elseif tag\.type == "SkillType" then', r'elseif tag\.type == "GemTag" then',
        MOD_STORE, "SkillType tag",
    )
    skill_type_tag_span = (skill_type_tag_span[0], skill_type_tag_span[1] - 1)
    skill_type_tag_body = "\n".join(mod_store_lines[skill_type_tag_span[0] - 1:skill_type_tag_span[1]])
    if "cfg and cfg.skillTypes and cfg.skillTypes[tag.skillType]" not in skill_type_tag_body:
        raise ValueError(f"{MOD_STORE}:{skill_type_tag_span[0]}: SkillType 태그 판정 공식이 달라졌습니다")

    stat_map_div_line = next(
        (i + 1 for i, line in enumerate(calc_active_lines)
         if "statValue * (map.mult or 1) * scalar / (map.div or 1) + (map.base or 0)" in line),
        None,
    )
    if stat_map_div_line is None:
        raise ValueError(f"{CALC_ACTIVE}: statMap div 적용 줄을 찾지 못했습니다")

    global_buff_span = find_line_span(
        calc_perform_lines, r'elseif buff\.type == "Buff" then', r'elseif buff\.type == "Guard" then',
        CALC_PERFORM, "GlobalEffect Buff",
    )
    global_buff_span = (global_buff_span[0], global_buff_span[1] - 1)
    apply_buffs_line = next(
        (i + 1 for i, line in enumerate(calc_perform_lines) if "for _, modList in pairs(buffs) do" in line),
        None,
    )
    if apply_buffs_line is None or "modDB:AddList(modList)" not in calc_perform_lines[apply_buffs_line]:
        raise ValueError(f"{CALC_PERFORM}: buffs 적용 줄을 찾지 못했습니다")

    no_mult_line = next(
        (i + 1 for i, line in enumerate(calc_offence_lines) if 'resource.."CostNoMult"' in line),
        None,
    )
    cost_after_inc_line = next(
        (i + 1 for i, line in enumerate(calc_offence_lines) if "output[costName] = m_max(0, output[costName] + val.totalCost)" in line),
        None,
    )
    if no_mult_line is None or cost_after_inc_line is None:
        raise ValueError(f"{CALC_OFFENCE}: ManaCostNoMult 비용 계산 단계를 찾지 못했습니다")
    if "val.baseCost * mult + val.baseCostNoMult" not in "\n".join(calc_offence_lines[no_mult_line - 1:offence_final_line]):
        raise ValueError(f"{CALC_OFFENCE}:{no_mult_line}: finalBaseCostRaw에 baseCostNoMult 합산식이 달라졌습니다")

    calc_gained_span = find_line_span(
        calc_offence_lines, r"^local function calcGainedDamage\(", r"^end$", CALC_OFFENCE, "calcGainedDamage"
    )
    calc_damage_span = find_line_span(
        calc_offence_lines, r"^local function calcDamage\(", r"^end$", CALC_OFFENCE, "calcDamage"
    )
    build_gain_span = find_line_span(
        calc_offence_lines, r"^\tlocal function buildGainTable\(\)", r"^\tend$", CALC_OFFENCE, "buildGainTable"
    )
    if '"DamageGainAs"..toType' not in "\n".join(calc_offence_lines[build_gain_span[0] - 1:build_gain_span[1]]):
        raise ValueError(f"{CALC_OFFENCE}:{build_gain_span[0]}: buildGainTable에 DamageGainAs가 없습니다")

    summed_base_start = next(
        (i + 1 for i, line in enumerate(calc_offence_lines)
         if "local gainedMin, gainedMax = calcGainedDamage(activeSkill, output, cfg, damageType)" in line),
        None,
    )
    summed_base_end = next(
        (i + 1 for i, line in enumerate(calc_offence_lines)
         if 'output[damageType.."SummedMaxBase"] = summedMax' in line),
        None,
    )
    if summed_base_start is None or summed_base_end is None:
        raise ValueError(f"{CALC_OFFENCE}: SummedMinBase/SummedMaxBase 계산 줄을 찾지 못했습니다")

    deal_no_damage_line = next(
        (i + 1 for i, line in enumerate(calc_offence_lines) if '"DealNo"..damageType, "DealNoDamage"' in line),
        None,
    )
    if deal_no_damage_line is None:
        raise ValueError(f"{CALC_OFFENCE}: DealNoDamage 판정 줄을 찾지 못했습니다")

    return {
        "doesTypeExpressionMatch": ref(CALC_TOOLS, *does_match_span),
        "canSupport": ref(CALC_TOOLS, does_match_span[0], can_support_span[1]),
        "getGemStatRequirement": ref(CALC_TOOLS, *stat_req_span),
        "round": ref(COMMON, *round_span),
        "floor": ref(COMMON, *floor_span),
        "supportPasses": ref(CALC_ACTIVE, *support_passes_span),
        "supportManaMult": ref(CALC_ACTIVE, mana_mult_line - 1, mana_mult_line + 1),
        "supportExtraSpirit": ref(CALC_ACTIVE, extra_spirit_line - 1, extra_spirit_line + 1),
        "offenceManaMult": ref(CALC_OFFENCE, offence_mult_line, offence_final_line),
        "defenceSpirit": ref(CALC_DEFENCE, defence_spirit_line, defence_spirit_line + 1),
        "perStat": ref(MOD_STORE, *per_stat_span),
        "percentStat": ref(MOD_STORE, *percent_stat_span),
        "skillTypeTag": ref(MOD_STORE, *skill_type_tag_span),
        "statMapDiv": ref(CALC_ACTIVE, stat_map_div_line, stat_map_div_line),
        "globalBuff": ref(CALC_PERFORM, *global_buff_span),
        "applyBuffs": ref(CALC_PERFORM, apply_buffs_line, apply_buffs_line + 2),
        "offenceManaCostNoMult": ref(CALC_OFFENCE, offence_mult_line, cost_after_inc_line),
        "offenceBuildGainTable": ref(CALC_OFFENCE, *build_gain_span),
        "offenceCalcGainedDamage": ref(CALC_OFFENCE, *calc_gained_span),
        "offenceCalcDamage": ref(CALC_OFFENCE, *calc_damage_span),
        "offenceSummedDamage": ref(CALC_OFFENCE, summed_base_start, summed_base_end),
        "offenceDealNoDamage": ref(CALC_OFFENCE, deal_no_damage_line, deal_no_damage_line),
    }


def index_gem_blocks(gems_lua_text: str) -> dict[str, tuple[int, int]]:
    lines = gems_lua_text.splitlines()
    pattern = re.compile(r'^\t\["([^"]+)"\] = \{$')
    spans: dict[str, tuple[int, int]] = {}
    current_key: str | None = None
    start_line = 0
    for idx, line in enumerate(lines, 1):
        match = pattern.match(line)
        if match:
            current_key = match.group(1)
            start_line = idx
        elif current_key is not None and line == "\t},":
            spans[current_key] = (start_line, idx)
            current_key = None
    return spans


def index_skill_blocks(files: InputFiles) -> dict[str, dict]:
    """Index line ranges of skill entries, their level rows, castTime, and statSet rows."""
    header_re = re.compile(r'^skills\["([^"]+)"\] = \{$')
    level_re = re.compile(r'^\t\t\[(\d+)\] = \{')
    stat_level_re = re.compile(r'^\t\t\t\t\[(\d+)\] = \{')
    const_stat_re = re.compile(r'^\t\t\t\t\{ "([^"]+)",')
    stat_name_re = re.compile(r'^\t\t\t\t"([^"]+)",$')
    indexed: dict[str, dict] = {}

    for rel_path in files.files("Data/Skills", "*.lua"):
        filename = rel_path.as_posix()
        lines = files.lua(rel_path).splitlines()
        starts: list[tuple[str, int]] = []
        for idx, line in enumerate(lines, 1):
            match = header_re.match(line)
            if match:
                starts.append((match.group(1), idx))
        for pos, (skill_id, start_line) in enumerate(starts):
            end_line = starts[pos + 1][1] - 1 if pos + 1 < len(starts) else len(lines)
            while end_line > start_line and lines[end_line - 1].strip() != "}":
                end_line -= 1
            info: dict = {
                "file": filename,
                "span": (start_line, end_line),
                "levels": {},
                "statSet1Levels": {},
                "statSet1ConstantStats": {},
                "statSet1ConstantStatsSpan": None,
                "statSet1StatMapSpan": None,
                "statSet1Stats": {},
                "castTimeLine": None,
            }
            in_levels = False
            in_statsets = False
            in_statset1 = False
            in_statset1_levels = False
            in_statset1_const = False
            in_statset1_statmap = False
            in_statset1_stats = False
            const_start: int | None = None
            statmap_start: int | None = None
            for line_no in range(start_line, end_line + 1):
                line = lines[line_no - 1]
                if line.startswith("\tcastTime = "):
                    info["castTimeLine"] = line_no
                if line == "\tlevels = {":
                    in_levels = True
                    continue
                if in_levels:
                    if line == "\t},":
                        in_levels = False
                    else:
                        m = level_re.match(line)
                        if m:
                            info["levels"][int(m.group(1))] = line_no
                if line == "\tstatSets = {":
                    in_statsets = True
                    continue
                if in_statsets:
                    if line in ("\t}", "\t},"):
                        in_statsets = False
                        in_statset1 = False
                        in_statset1_levels = False
                        in_statset1_const = False
                        in_statset1_statmap = False
                        in_statset1_stats = False
                    elif line == "\t\t[1] = {":
                        in_statset1 = True
                    elif in_statset1:
                        if line == "\t\t},":
                            in_statset1 = False
                            in_statset1_levels = False
                            in_statset1_const = False
                            in_statset1_statmap = False
                            in_statset1_stats = False
                        elif line == "\t\t\tstatMap = {":
                            in_statset1_statmap = True
                            statmap_start = line_no
                        elif in_statset1_statmap:
                            if line == "\t\t\t},":
                                in_statset1_statmap = False
                                if statmap_start is not None:
                                    info["statSet1StatMapSpan"] = (statmap_start, line_no)
                        elif line == "\t\t\tconstantStats = {":
                            in_statset1_const = True
                            const_start = line_no
                        elif in_statset1_const:
                            if line == "\t\t\t},":
                                in_statset1_const = False
                                if const_start is not None:
                                    info["statSet1ConstantStatsSpan"] = (const_start, line_no)
                            else:
                                cm = const_stat_re.match(line)
                                if cm:
                                    info["statSet1ConstantStats"][cm.group(1)] = line_no
                        elif line == "\t\t\tstats = {":
                            in_statset1_stats = True
                        elif in_statset1_stats:
                            if line == "\t\t\t},":
                                in_statset1_stats = False
                            else:
                                nm = stat_name_re.match(line)
                                if nm:
                                    info["statSet1Stats"][nm.group(1)] = line_no
                        elif line == "\t\t\tlevels = {":
                            in_statset1_levels = True
                        elif in_statset1_levels:
                            if line == "\t\t\t},":
                                in_statset1_levels = False
                            else:
                                sm = stat_level_re.match(line)
                                if sm:
                                    info["statSet1Levels"][int(sm.group(1))] = line_no
            indexed[skill_id] = info
    return indexed


def find_stat_description_ref(files: InputFiles, rel_file: str, stat_name: str, expected_formatter: str) -> dict:
    lines = files.lua(Path(rel_file)).splitlines()
    needle = f'="{stat_name}"'
    stat_line = next((i + 1 for i, line in enumerate(lines) if needle in line), None)
    if stat_line is None:
        raise ValueError(f"{rel_file}: 스탯 설명 {stat_name}을 찾지 못했습니다")
    block_start = next(
        (i + 1 for i in range(stat_line - 1, max(0, stat_line - 80), -1) if re.match(r"^\t\[\d+\]=\{$", lines[i])),
        None,
    )
    if block_start is None:
        raise ValueError(f"{rel_file}:{stat_line}: {stat_name} 블록 시작을 찾지 못했습니다")
    block_text = "\n".join(lines[block_start - 1:stat_line + 1])
    if expected_formatter not in block_text:
        raise ValueError(f"{rel_file}:{block_start}-{stat_line}: 포매터 {expected_formatter}를 찾지 못했습니다")
    return ref(rel_file, block_start, stat_line)


def find_json_object_line_spans(raw_text: str, key_name: str) -> dict[str, tuple[int, int]]:
    """Find 1-based (start, end) lines of top-level array objects keyed by a string field."""
    lines = raw_text.splitlines()
    key_re = re.compile(rf'^\s*"{re.escape(key_name)}":\s*"([^"]+)"')
    spans: dict[str, tuple[int, int]] = {}
    obj_start: int | None = None
    current_id: str | None = None
    depth = 0
    for idx, line in enumerate(lines, 1):
        stripped = line.strip()
        if depth == 0 and stripped == "{":
            obj_start = idx
            current_id = None
            depth = 1
            continue
        if depth > 0:
            if current_id is None:
                m = key_re.match(line)
                if m:
                    current_id = m.group(1)
            depth += stripped.count("{") - stripped.count("}")
            if depth == 0 and obj_start is not None:
                if current_id is not None:
                    spans[current_id] = (obj_start, idx)
                obj_start = None
                current_id = None
    return spans


def find_gen0_cyclone_span(raw_text: str) -> tuple[int, int]:
    lines = raw_text.splitlines()
    start = next((i + 1 for i, line in enumerate(lines) if re.match(r'^\s*"Cyclone":\s*\{', line)), None)
    if start is None:
        raise ValueError("data/packs/gen0/core.json: Cyclone 항목을 찾지 못했습니다")
    depth = 0
    for idx in range(start, len(lines) + 1):
        line = lines[idx - 1]
        depth += line.count("{") - line.count("}")
        if depth == 0:
            return start, idx
    raise ValueError("data/packs/gen0/core.json: Cyclone 블록 끝을 찾지 못했습니다")


def extract_skill_type_set(tbl) -> set[str]:
    if tbl is None:
        return set()
    result = set()
    for key, val in table_fields(tbl):
        if val is True:
            result.add(key["$name"].split(".")[-1] if isinstance(key, dict) else str(key))
    return result


def extract_skill_type_list(tbl) -> list[str]:
    if tbl is None:
        return []
    return [item["$name"].split(".")[-1] if isinstance(item, dict) else str(item) for item in table_array(tbl)]


def read_constant_stats(stat_set) -> dict[str, int | float]:
    const_tbl = field(stat_set, "constantStats")
    if const_tbl is None:
        return {}
    result: dict[str, int | float] = {}
    for entry in table_array(const_tbl):
        pair = table_array(entry)
        if len(pair) >= 2:
            result[pair[0]] = numeric_key(pair[1])
    return result


def read_statset_level_stat(stat_set, stat_name: str, level: int) -> int | float:
    stats = table_array(field(stat_set, "stats"))
    if stat_name not in stats:
        raise ValueError(f"statSet.stats에 {stat_name}이 없습니다")
    stat_idx = stats.index(stat_name)
    levels = dict(table_fields(field(stat_set, "levels")))
    if level not in levels:
        raise ValueError(f"statSet.levels에 레벨 {level}이 없습니다")
    values = table_array(levels[level])
    if stat_idx >= len(values):
        raise ValueError(f"statSet.levels[{level}]에 {stat_name}(인덱스 {stat_idx}) 값이 없습니다")
    return numeric_key(values[stat_idx])


def load_sources(
    pob: Path,
    game_tables: Path,
    bundle_path: Path = BUNDLE_PATH,
    gen0_core_path: Path = GEN0_CORE_PATH,
) -> dict:
    """Read and validate all independent source data from PoB-PoE2, game tables, and bundle index."""
    if not pob.is_dir():
        raise FileNotFoundError(f"PoB-PoE2 폴더가 없습니다: {pob}")
    if not game_tables.is_dir():
        raise FileNotFoundError(f"게임 표 폴더가 없습니다: {game_tables}")
    if not bundle_path.is_file():
        raise FileNotFoundError(f"젬 묶음 파일이 없습니다: {bundle_path}")
    if not gen0_core_path.is_file():
        raise FileNotFoundError(f"세대 0 core.json이 없습니다: {gen0_core_path}")

    files = InputFiles(pob)
    manifest = ET.fromstring(files.read(Path("manifest.xml")))
    version = manifest.find("Version")
    if version is None or version.attrib.get("number") != POB_VERSION:
        found = version.attrib.get("number") if version is not None else "없음"
        raise ValueError(f"PoB 판은 {POB_VERSION}이어야 합니다 (확인된 판: {found})")

    formula_refs = verify_pob_formulas(files)

    gems_lua_text = files.lua(Path(GEMS_LUA))
    gem_spans = index_gem_blocks(gems_lua_text)
    gems_table = dict(table_fields(returned(files, GEMS_LUA)))

    skill_index = index_skill_blocks(files)
    sk_raw = skills(files)
    skills_table = {entry["key"]: (entry["file"], entry["value"]) for entry in sk_raw["entries"]}

    bundle = json.loads(bundle_path.read_bytes())
    if len(bundle) != 43:
        raise ValueError(f"gem-bundle.json은 43종이어야 합니다 (확인: {len(bundle)}종)")

    gen0_text = gen0_core_path.read_text(encoding="utf-8-sig")
    gen0_core = json.loads(gen0_text)
    gen0_cyclone = gen0_core["gems"]["Cyclone"]
    gen0_cyclone_span = find_gen0_cyclone_span(gen0_text)

    uncut_path, uncut_rel = resolve_balance_file(game_tables, UNCUT_TABLE)
    skillgems_path, skillgems_rel = resolve_balance_file(game_tables, SKILLGEMS_TABLE)
    clientstrings_path, clientstrings_rel = resolve_balance_file(game_tables, CLIENTSTRINGS_TABLE)

    uncut_text = uncut_path.read_text(encoding="utf-8-sig")
    uncut_rows = json.loads(uncut_text)
    uncut_spans = find_json_object_line_spans(uncut_text, "Id")

    skillgems_text = skillgems_path.read_text(encoding="utf-8-sig")
    skillgems_rows = json.loads(skillgems_text)
    skillgems_spans = find_json_object_line_spans(skillgems_text, "Id")
    skillgems_by_id = {
        row["BaseItemType"]["Id"]: row
        for row in skillgems_rows
        if isinstance(row.get("BaseItemType"), dict) and "Id" in row["BaseItemType"]
    }

    clientstrings_text = clientstrings_path.read_text(encoding="utf-8-sig")
    clientstrings_rows = json.loads(clientstrings_text)
    support_desc_row = next(
        (row for row in clientstrings_rows if row.get("Id") == "ItemDescriptionSupportSkillGem"),
        None,
    )
    if support_desc_row is None or "same Category" not in support_desc_row.get("Text", ""):
        raise ValueError(f"{clientstrings_rel}: ItemDescriptionSupportSkillGem 같은 계열 제한 문구가 없습니다")
    clientstrings_lines = clientstrings_text.splitlines()
    support_desc_id_idx = next(
        (i for i, line in enumerate(clientstrings_lines) if '"Id": "ItemDescriptionSupportSkillGem"' in line),
        None,
    )
    if support_desc_id_idx is None:
        raise ValueError(f"{clientstrings_rel}: ItemDescriptionSupportSkillGem 줄 번호를 찾지 못했습니다")
    support_desc_line = next(
        i + 1
        for i in range(support_desc_id_idx + 1, len(clientstrings_lines))
        if clientstrings_lines[i].lstrip().startswith('"Text": ')
    )

    stat_desc_refs = {
        "crit": find_stat_description_ref(
            files, SKILL_STAT_DESC, "cast_on_crit_gain_X_centienergy_per_monster_power_on_crit",
            "divide_by_one_hundred_2dp_if_required",
        ),
        "freeze": find_stat_description_ref(
            files, SKILL_STAT_DESC, "cast_on_freeze_gain_X_centienergy_per_monster_power_on_freeze",
            "divide_by_one_hundred_2dp_if_required",
        ),
        "ignite": find_stat_description_ref(
            files, SKILL_STAT_DESC, "cast_on_ignite_gain_X_centienergy_per_monster_power_on_ignite",
            "divide_by_one_hundred_2dp_if_required",
        ),
        "shock": find_stat_description_ref(
            files, SKILL_STAT_DESC, "cast_on_shock_gain_X_centienergy_per_monster_power_on_shock",
            "divide_by_one_hundred_2dp_if_required",
        ),
        "maxEnergy": find_stat_description_ref(
            files, META_STAT_DESC, "generic_ongoing_trigger_1_maximum_energy_per_Xms_total_cast_time",
            "divide_by_one_hundred_2dp_if_required",
        ),
        "archmageManaCost": find_stat_description_ref(
            files, ARCHMAGE_STAT_DESC, ARCHMAGE_MANA_COST_STAT,
            "divide_by_one_hundred_2dp_if_required",
        ),
        "archmageGainLightning": find_stat_description_ref(
            files, ARCHMAGE_STAT_DESC, ARCHMAGE_GAIN_LIGHTNING_STAT,
            "Gain {0}% of Damage as extra Lightning damage for each 100 maximum Mana you have",
        ),
    }

    parsed_gems: dict[str, dict] = {}
    poe2_active_curves: dict[tuple[int, ...], list[str]] = {}
    bundle_order: list[str] = []

    for item in bundle:
        cid = item["contentId"]
        bundle_order.append(cid)
        if item.get("borrowedFrom"):
            if cid != "gem.Cyclone":
                raise ValueError(f"예상하지 못한 빌린 젬 항목입니다: {cid}")
            cyclone_levels = {}
            for lv in COST_SAMPLE_LEVELS:
                lv_entry = gen0_cyclone["levels"].get(str(lv))
                if lv_entry is None or "manaCost" not in lv_entry:
                    raise ValueError(f"gen0 Cyclone 레벨 {lv}의 manaCost가 없습니다")
                cyclone_levels[lv] = {"manaCost": int(lv_entry["manaCost"])}
            parsed_gems[cid] = {
                "contentId": cid,
                "borrowed": True,
                "isSupport": False,
                "tier": CYCLONE_TIER,
                "reqStr": CYCLONE_POE1_RATIOS["reqStr"],
                "reqDex": CYCLONE_POE1_RATIOS["reqDex"],
                "reqInt": CYCLONE_POE1_RATIOS["reqInt"],
                "naturalMaxLevel": 20,
                "gemFamily": None,
                "skillTypes": set(gen0_cyclone["skillTypes"]),
                "minionSkillTypes": None,
                "cannotBeSupported": False,
                "spiritReservationFlatByLevel": {lv: CYCLONE_SPIRIT_RESERVATION for lv in range(1, 21)},
                "manaCostByLevel": {lv: entry["manaCost"] for lv, entry in cyclone_levels.items()},
                "gen0Ref": ref("data/packs/gen0/core.json", *gen0_cyclone_span),
            }
            continue

        source_key = item["sourceKey"]
        granted_id = item["grantedEffectId"]
        if source_key not in gems_table:
            raise KeyError(f"{GEMS_LUA}: 젬 키를 찾지 못했습니다: {source_key}")
        if granted_id not in skills_table:
            raise KeyError(f"Data/Skills/*.lua: 스킬 키를 찾지 못했습니다: {granted_id}")

        gem_val = gems_table[source_key]
        sk_file, sk_val = skills_table[granted_id]
        sk_lines = skill_index[granted_id]
        is_support = field(gem_val, "gemType") == "Support"
        pob_tier = field(gem_val, "Tier")
        game_id = field(gem_val, "gameId")
        if type(pob_tier) is not int or pob_tier <= 0:
            raise ValueError(f"{GEMS_LUA}: {source_key}의 Tier가 올바르지 않습니다 ({pob_tier!r})")
        sg_row = skillgems_by_id.get(game_id)
        if sg_row is None:
            raise KeyError(f"{skillgems_rel}: {cid}의 gameId {game_id!r}를 찾지 못했습니다")
        if sg_row.get("CraftingLevel") != pob_tier:
            raise ValueError(
                f"{cid}: PoB Tier({pob_tier}) != {skillgems_rel} CraftingLevel({sg_row.get('CraftingLevel')})"
            )

        levels_tbl = dict(table_fields(field(sk_val, "levels")))
        natural_max = field(gem_val, "naturalMaxLevel")
        expected_max = 1 if is_support else 20
        if natural_max != expected_max:
            raise ValueError(f"{cid}: naturalMaxLevel={natural_max}, 기대값 {expected_max}")
        for lv in range(1, expected_max + 1):
            if lv not in levels_tbl:
                raise ValueError(f"{sk_file}: {granted_id} 레벨 {lv} 행이 없습니다")

        level_req_by_level = {}
        mana_cost_by_level = {}
        spirit_by_level = {}
        for lv in range(1, expected_max + 1):
            lv_row = levels_tbl[lv]
            lr = field(lv_row, "levelRequirement")
            if type(lr) is not int:
                raise ValueError(f"{sk_file}: {granted_id} 레벨 {lv}의 levelRequirement가 정수가 아닙니다")
            level_req_by_level[lv] = lr
            cost_tbl = field(lv_row, "cost")
            mana_cost = field(cost_tbl, "Mana", 0) if cost_tbl is not None else 0
            mana_cost_by_level[lv] = numeric_key(mana_cost)
            spirit_by_level[lv] = field(lv_row, "spiritReservationFlat", 0)

        if not is_support:
            curve = tuple(level_req_by_level[lv] for lv in range(1, 21))
            poe2_active_curves.setdefault(curve, []).append(cid)

        mana_mult_raw = field(levels_tbl[1], "manaMultiplier", 0) if is_support else 0
        if type(mana_mult_raw) not in (int, float):
            raise ValueError(f"{sk_file}: {granted_id}의 manaMultiplier가 숫자가 아닙니다")

        cast_time_raw = field(sk_val, "castTime")
        cast_time_dec = (
            Decimal(cast_time_raw["$number"])
            if isinstance(cast_time_raw, dict) and "$number" in cast_time_raw
            else (Decimal(str(cast_time_raw)) if cast_time_raw is not None else None)
        )

        gem_family = field(gem_val, "gemFamily")
        if is_support and not isinstance(gem_family, str):
            raise ValueError(f"{GEMS_LUA}: 보조 젬 {cid}의 gemFamily가 문자열이 아닙니다 ({gem_family!r})")

        hidden_support_id = None
        for add_key in ("additionalGrantedEffectId1", "additionalGrantedEffectId2", "additionalGrantedEffectId3"):
            add_id = field(gem_val, add_key)
            if add_id and add_id in skills_table:
                _, add_val = skills_table[add_id]
                if field(add_val, "support") is True and field(add_val, "hidden") is True:
                    hidden_support_id = add_id
                    break

        parsed_gems[cid] = {
            "contentId": cid,
            "borrowed": False,
            "sourceKey": source_key,
            "gameId": game_id,
            "grantedEffectId": granted_id,
            "isSupport": is_support,
            "tier": pob_tier,
            "reqStr": field(gem_val, "reqStr", 0),
            "reqDex": field(gem_val, "reqDex", 0),
            "reqInt": field(gem_val, "reqInt", 0),
            "naturalMaxLevel": natural_max,
            "gemFamily": gem_family,
            "skillTypes": extract_skill_type_set(field(sk_val, "skillTypes")),
            "minionSkillTypes": extract_skill_type_set(field(sk_val, "minionSkillTypes")) or None,
            "requireSkillTypes": extract_skill_type_list(field(sk_val, "requireSkillTypes")),
            "excludeSkillTypes": extract_skill_type_list(field(sk_val, "excludeSkillTypes")),
            "addSkillTypes": extract_skill_type_list(field(sk_val, "addSkillTypes")),
            "cannotBeSupported": field(sk_val, "cannotBeSupported") is True,
            "ignoreMinionTypes": field(sk_val, "ignoreMinionTypes") is True,
            "supportGemsOnly": field(sk_val, "supportGemsOnly") is True,
            "levelRequirementByLevel": level_req_by_level,
            "manaCostByLevel": mana_cost_by_level,
            "spiritReservationFlatByLevel": spirit_by_level,
            "manaMultiplierPercent": mana_mult_raw,
            "castTime": cast_time_dec,
            "gemRef": ref(GEMS_LUA, *gem_spans[source_key]),
            "skillRef": ref(sk_file, *sk_lines["span"]),
            "skillFile": sk_file,
            "skillLines": sk_lines,
            "skillVal": sk_val,
            "hiddenSupportId": hidden_support_id,
            "skillgemRef": ref(skillgems_rel, *skillgems_spans[game_id], id=game_id),
        }

    common_curve = validate_common_active_curve(poe2_active_curves, expected_count=23)

    # Assign PoE2 common curve to borrowed Cyclone per Decision 271.
    parsed_gems["gem.Cyclone"]["levelRequirementByLevel"] = {
        lv: common_curve[lv - 1] for lv in range(1, 21)
    }

    # Parse uncutgems.datc64.json entries (excluding quest uncut gem).
    uncut_entries = []
    for row in uncut_rows:
        bit_id = row["BaseItemType"]["Id"]
        tier = row["Tier"]
        if bit_id == "Metadata/Items/Gems/SkillGemUncutQuest1":
            continue
        match = re.fullmatch(r"Metadata/Items/Gems/(Skill|Support|Reservation)GemUncut(\d+)", bit_id)
        if not match:
            raise ValueError(f"{uncut_rel}: 예상하지 못한 미가공 젬 ID입니다: {bit_id}")
        raw_kind, raw_level = match.group(1), int(match.group(2))
        if raw_level != tier:
            raise ValueError(f"{uncut_rel}: {bit_id}의 Tier({tier}) != 레벨({raw_level})")
        kind = {"Skill": "skill", "Support": "support", "Reservation": "spirit"}[raw_kind]
        uncut_entries.append({
            "kind": kind,
            "level": tier,
            "baseItemTypeId": bit_id,
            "ref": ref(uncut_rel, *uncut_spans[bit_id], id=bit_id),
        })

    by_kind_levels = {
        k: sorted(entry["level"] for entry in uncut_entries if entry["kind"] == k)
        for k in ("skill", "support", "spirit")
    }
    expected_uncut_levels = {
        "skill": list(range(1, 21)),
        "support": list(range(1, 6)),
        "spirit": list(range(4, 21)),
    }
    if by_kind_levels != expected_uncut_levels:
        raise ValueError(f"{uncut_rel}: 미가공 젬 레벨 범위가 예상과 다릅니다: {by_kind_levels}")

    return {
        "bundleOrder": bundle_order,
        "gems": parsed_gems,
        "skills": skills_table,
        "skillIndex": skill_index,
        "formulaRefs": formula_refs,
        "statDescRefs": stat_desc_refs,
        "supportFamilyRuleRef": ref(
            clientstrings_rel, support_desc_line, support_desc_line, id="ItemDescriptionSupportSkillGem"
        ),
        "skillgemsRel": skillgems_rel,
        "uncutEntries": uncut_entries,
        "commonActiveCurve": common_curve,
    }


def build_requirement_cases(src: dict) -> list[dict]:
    cases = []
    frefs = src["formulaRefs"]
    for cid in src["bundleOrder"]:
        gem = src["gems"][cid]
        max_lv = 1 if gem["isSupport"] else 20
        for lv in range(1, max_lv + 1):
            level_req = gem["levelRequirementByLevel"][lv]
            expected = {
                "levelRequirement": level_req,
                "reqStr": gem_stat_requirement(level_req, gem["reqStr"], gem["isSupport"]),
                "reqDex": gem_stat_requirement(level_req, gem["reqDex"], gem["isSupport"]),
                "reqInt": gem_stat_requirement(level_req, gem["reqInt"], gem["isSupport"]),
            }
            if gem["borrowed"]:
                provenance = {
                    "grade": "project",
                    "decisions": [271],
                    "references": [frefs["getGemStatRequirement"], frefs["round"], CYCLONE_POE1_REF],
                }
            else:
                lv_line = gem["skillLines"]["levels"][lv]
                provenance = {
                    "grade": "pob",
                    "references": [
                        gem["gemRef"],
                        ref(gem["skillFile"], lv_line, lv_line),
                        frefs["getGemStatRequirement"],
                        frefs["round"],
                    ],
                }
            cases.append(case(f"req-{cid}-lv{lv}", {"gemId": cid, "level": lv}, expected, provenance))
    return cases


def build_support_compatibility_cases(src: dict) -> list[dict]:
    cases = []
    frefs = src["formulaRefs"]
    actives = [src["gems"][cid] for cid in src["bundleOrder"] if not src["gems"][cid]["isSupport"]]
    supports = [src["gems"][cid] for cid in src["bundleOrder"] if src["gems"][cid]["isSupport"]]

    for sup in supports:
        for act in actives:
            compatible = evaluate_support_group(act, [sup])[0]
            if act["borrowed"]:
                provenance = {
                    "grade": "project",
                    "decisions": [271],
                    "references": [sup["skillRef"], act["gen0Ref"], frefs["canSupport"], frefs["supportPasses"]],
                }
            else:
                provenance = {
                    "grade": "pob",
                    "references": [sup["skillRef"], act["skillRef"], frefs["canSupport"], frefs["supportPasses"]],
                }
            cases.append(case(
                f"compat-{sup['contentId']}-{act['contentId']}",
                {"supportId": sup["contentId"], "activeId": act["contentId"]},
                {"compatible": compatible},
                provenance,
            ))

    for meta_id in ("gem.CastOnCriticalStrike", "gem.CastOnElementalAilment"):
        meta_gem = src["gems"][meta_id]
        hidden_id = meta_gem["hiddenSupportId"]
        if not hidden_id:
            raise ValueError(f"{meta_id}: 숨은 보조 효과를 찾지 못했습니다")
        hidden_file, hidden_val = src["skills"][hidden_id]
        hidden_lines = src["skillIndex"][hidden_id]
        hidden_support = {
            "requireSkillTypes": extract_skill_type_list(field(hidden_val, "requireSkillTypes")),
            "excludeSkillTypes": extract_skill_type_list(field(hidden_val, "excludeSkillTypes")),
            "addSkillTypes": extract_skill_type_list(field(hidden_val, "addSkillTypes")),
            "ignoreMinionTypes": field(hidden_val, "ignoreMinionTypes") is True,
            "supportGemsOnly": field(hidden_val, "supportGemsOnly") is True,
        }
        eligible = sorted(
            act["contentId"] for act in actives if evaluate_support_group(act, [hidden_support])[0]
        )
        cases.append(case(
            f"meta-eligible-{meta_id}",
            {
                "metaGemId": meta_id,
                "hiddenSupportEffectId": hidden_id,
                "candidateActiveIds": [act["contentId"] for act in actives],
            },
            {"eligibleSpellIds": eligible},
            {
                "grade": "pob",
                "references": [
                    ref(hidden_file, *hidden_lines["span"]),
                    frefs["canSupport"],
                    frefs["supportPasses"],
                ],
            },
        ))
    return cases


def build_gem_family_conflict_cases(src: dict) -> list[dict]:
    supports = [src["gems"][cid] for cid in src["bundleOrder"] if src["gems"][cid]["isSupport"]]
    families_by_support = {sup["contentId"]: sup["gemFamily"] for sup in supports}
    conflicts = []
    for idx, left in enumerate(supports):
        for right in supports[idx + 1:]:
            if left["gemFamily"] == right["gemFamily"]:
                conflicts.append([left["contentId"], right["contentId"]])
    return [
        case(
            "support-family-conflicts",
            {"supportIds": [sup["contentId"] for sup in supports]},
            {
                "conflictPairs": conflicts,
                "hasConflicts": bool(conflicts),
                "distinctFamilyCount": len(set(families_by_support.values())),
                "familiesBySupport": families_by_support,
            },
            {
                "grade": "gameData",
                "references": [src["supportFamilyRuleRef"]],
                "pobConstants": [sup["gemRef"] for sup in supports],
            },
        )
    ]


def build_cost_cases(src: dict) -> list[dict]:
    cases = []
    frefs = src["formulaRefs"]
    actives = [src["gems"][cid] for cid in src["bundleOrder"] if not src["gems"][cid]["isSupport"]]
    supports = [src["gems"][cid] for cid in src["bundleOrder"] if src["gems"][cid]["isSupport"]]

    for act in actives:
        for lv in COST_SAMPLE_LEVELS:
            mana_cost = act["manaCostByLevel"][lv]
            if act["borrowed"]:
                provenance = {
                    "grade": "project",
                    "decisions": [271],
                    "references": [act["gen0Ref"]],
                }
            else:
                lv_line = act["skillLines"]["levels"][lv]
                provenance = {
                    "grade": "pob",
                    "references": [ref(act["skillFile"], lv_line, lv_line), frefs["offenceManaMult"]],
                }
            cases.append(case(
                f"mana-cost-{act['contentId']}-lv{lv}",
                {"gemId": act["contentId"], "level": lv},
                {"manaCost": mana_cost},
                provenance,
            ))

    for sup in supports:
        mm_pct = sup["manaMultiplierPercent"]
        mult = clean_number(Decimal(1) + Decimal(str(mm_pct)) / Decimal(100))
        lv_line = sup["skillLines"]["levels"][1]
        cases.append(case(
            f"cost-mult-{sup['contentId']}",
            {"supportId": sup["contentId"]},
            {"manaMultiplierPercent": mm_pct, "costMultiplier": mult},
            {
                "grade": "pob",
                "references": [
                    ref(sup["skillFile"], lv_line, lv_line),
                    frefs["supportManaMult"],
                    frefs["offenceManaMult"],
                ],
            },
            tolerance=1e-9,
        ))

    for slug, active_id, support_ids in REPRESENTATIVE_COST_COMBOS:
        act = src["gems"][active_id]
        sup_objs = [src["gems"][sid] for sid in support_ids]
        compat = evaluate_support_group(act, sup_objs)
        if not all(compat):
            raise ValueError(f"대표 비용 조합 {slug}에 호환되지 않는 보조가 있습니다: {list(zip(support_ids, compat))}")
        mult_dec = Decimal(1)
        sup_refs = []
        for sup in sup_objs:
            mult_dec *= Decimal(1) + Decimal(str(sup["manaMultiplierPercent"])) / Decimal(100)
            sup_refs.append(ref(sup["skillFile"], sup["skillLines"]["levels"][1], sup["skillLines"]["levels"][1]))
        floored_mult = pob_floor_dec(float(mult_dec), 4)
        for lv in COST_COMBO_LEVELS:
            base_cost = act["manaCostByLevel"][lv]
            raw_cost = clean_number(Decimal(str(base_cost)) * Decimal(str(floored_mult)))
            final_cost = math.floor(base_cost * floored_mult)
            lv_line = act["skillLines"]["levels"][lv]
            cases.append(case(
                f"cost-combo-{slug}-lv{lv}",
                {"activeId": active_id, "level": lv, "supportIds": list(support_ids)},
                {
                    "baseManaCost": base_cost,
                    "costMultiplier": clean_number(Decimal(str(floored_mult))),
                    "rawManaCost": raw_cost,
                    "finalManaCost": final_cost,
                },
                {
                    "grade": "pob",
                    "references": [
                        ref(act["skillFile"], lv_line, lv_line),
                        *sup_refs,
                        frefs["supportManaMult"],
                        frefs["offenceManaMult"],
                        frefs["floor"],
                    ],
                },
                tolerance=1e-9,
            ))
    return cases


def build_spirit_cases(src: dict) -> list[dict]:
    cases = []
    frefs = src["formulaRefs"]
    reservation_gems = [
        src["gems"][cid]
        for cid in src["bundleOrder"]
        if not src["gems"][cid]["isSupport"]
        and "HasReservation" in src["gems"][cid]["skillTypes"]
        and src["gems"][cid]["spiritReservationFlatByLevel"][1] > 0
    ]
    if len(reservation_gems) != 9:
        raise ValueError(f"Spirit 예약 젬 수가 9종이 아닙니다: {[g['contentId'] for g in reservation_gems]}")

    for gem in reservation_gems:
        for lv in SPIRIT_SAMPLE_LEVELS:
            val = gem["spiritReservationFlatByLevel"][lv]
            lv_line = gem["skillLines"]["levels"][lv]
            cases.append(case(
                f"spirit-{gem['contentId']}-lv{lv}",
                {"gemId": gem["contentId"], "level": lv},
                {"spiritReservationFlat": val},
                {
                    "grade": "pob",
                    "references": [ref(gem["skillFile"], lv_line, lv_line), frefs["defenceSpirit"]],
                },
            ))

    support_spirit_gems = [
        src["gems"][cid]
        for cid in src["bundleOrder"]
        if src["gems"][cid]["isSupport"] and src["gems"][cid]["spiritReservationFlatByLevel"][1] > 0
    ]
    if [g["contentId"] for g in support_spirit_gems] != ["sup.DeadlyHerald"]:
        raise ValueError(f"Spirit 가산 보조 젬 목록이 예상과 다릅니다: {[g['contentId'] for g in support_spirit_gems]}")
    deadly = support_spirit_gems[0]
    deadly_lv_line = deadly["skillLines"]["levels"][1]
    cases.append(case(
        f"spirit-support-{deadly['contentId']}",
        {"supportId": deadly["contentId"], "level": 1},
        {"extraSpiritFlat": deadly["spiritReservationFlatByLevel"][1]},
        {
            "grade": "pob",
            "references": [
                ref(deadly["skillFile"], deadly_lv_line, deadly_lv_line),
                frefs["supportExtraSpirit"],
                frefs["defenceSpirit"],
            ],
        },
    ))

    spirit_combos = (
        ("herald-deadly-herald", [{"gemId": "gem.HeraldOfIce", "level": 1, "supports": ["sup.DeadlyHerald"]}]),
        ("iron-ward-arctic-armour", [
            {"gemId": "gem.IronWard", "level": 1, "supports": []},
            {"gemId": "gem.ArcticArmour", "level": 1, "supports": []},
        ]),
        ("coc", [{"gemId": "gem.CastOnCriticalStrike", "level": 1, "supports": []}]),
    )
    for slug, entries in spirit_combos:
        total = 0
        refs = []
        has_support = False
        for entry in entries:
            act = src["gems"][entry["gemId"]]
            lv = entry["level"]
            total += act["spiritReservationFlatByLevel"][lv]
            act_lv_line = act["skillLines"]["levels"][lv]
            refs.append(ref(act["skillFile"], act_lv_line, act_lv_line))
            sup_objs = [src["gems"][sid] for sid in entry["supports"]]
            if sup_objs:
                has_support = True
                compat = evaluate_support_group(act, sup_objs)
                if not all(compat):
                    raise ValueError(f"Spirit 조합 {slug}에 호환되지 않는 보조가 있습니다")
                for sup in sup_objs:
                    total += sup["spiritReservationFlatByLevel"][1]
                    sup_lv_line = sup["skillLines"]["levels"][1]
                    refs.append(ref(sup["skillFile"], sup_lv_line, sup_lv_line))
        if has_support:
            refs.append(frefs["supportExtraSpirit"])
        refs.append(frefs["defenceSpirit"])
        cases.append(case(
            f"spirit-combo-{slug}",
            {"gems": entries},
            {"totalSpiritReserved": total},
            {"grade": "pob", "references": refs},
        ))
    return cases


def build_meta_energy_cases(src: dict) -> list[dict]:
    cases = []
    meta_specs = (
        ("gem.CastOnCriticalStrike", (
            ("crit", "cast_on_crit_gain_X_centienergy_per_monster_power_on_crit"),
        )),
        ("gem.CastOnElementalAilment", (
            ("ignite", "cast_on_ignite_gain_X_centienergy_per_monster_power_on_ignite"),
            ("shock", "cast_on_shock_gain_X_centienergy_per_monster_power_on_shock"),
            ("freeze", "cast_on_freeze_gain_X_centienergy_per_monster_power_on_freeze"),
        )),
    )

    energy_inc_by_meta: dict[str, dict[int, int]] = {}
    for meta_id, triggers in meta_specs:
        meta_gem = src["gems"][meta_id]
        ss = dict(table_fields(field(meta_gem["skillVal"], "statSets")))[1]
        const_stats = read_constant_stats(ss)
        energy_inc_by_meta[meta_id] = {}

        for lv in range(1, 21):
            inc_pct = read_statset_level_stat(ss, "energy_generated_+%", lv)
            energy_inc_by_meta[meta_id][lv] = inc_pct
            lv_line = meta_gem["skillLines"]["statSet1Levels"][lv]
            cases.append(case(
                f"meta-energy-gen-{meta_id}-lv{lv}",
                {"metaGemId": meta_id, "level": lv},
                {"energyGeneratedIncreasedPercent": inc_pct},
                {"grade": "pob", "references": [ref(meta_gem["skillFile"], lv_line, lv_line)]},
            ))

        for trigger, stat_key in triggers:
            if stat_key not in const_stats:
                raise ValueError(f"{meta_id}: constantStats에 {stat_key}가 없습니다")
            centi = const_stats[stat_key]
            const_line = meta_gem["skillLines"]["statSet1ConstantStats"][stat_key]
            base_energy = Decimal(str(centi)) / Decimal(100)
            for lv in META_ENERGY_LEVELS:
                inc_pct = energy_inc_by_meta[meta_id][lv]
                lv_line = meta_gem["skillLines"]["statSet1Levels"][lv]
                for power in META_ENERGY_POWERS:
                    gained = base_energy * Decimal(power) * (Decimal(1) + Decimal(str(inc_pct)) / Decimal(100))
                    cases.append(case(
                        f"meta-gain-{trigger}-lv{lv}-power{power}",
                        {
                            "metaGemId": meta_id,
                            "trigger": trigger,
                            "level": lv,
                            "monsterPower": power,
                        },
                        {
                            "baseCentienergyPerPower": centi,
                            "baseEnergyPerPower": clean_number(base_energy),
                            "energyGeneratedIncreasedPercent": inc_pct,
                            "energyGained": clean_number(gained),
                        },
                        {
                            "grade": "pob",
                            "references": [
                                ref(meta_gem["skillFile"], const_line, const_line),
                                ref(meta_gem["skillFile"], lv_line, lv_line),
                                src["statDescRefs"][trigger],
                            ],
                        },
                        tolerance=1e-9,
                    ))

    # Read maximum energy divisor and triggered damage modifier from both hidden supports.
    hidden_info = {}
    for meta_id in ("gem.CastOnCriticalStrike", "gem.CastOnElementalAilment"):
        hidden_id = src["gems"][meta_id]["hiddenSupportId"]
        h_file, h_val = src["skills"][hidden_id]
        h_lines = src["skillIndex"][hidden_id]
        h_ss = dict(table_fields(field(h_val, "statSets")))[1]
        h_consts = read_constant_stats(h_ss)
        ms_stat = "generic_ongoing_trigger_1_maximum_energy_per_Xms_total_cast_time"
        if ms_stat not in h_consts:
            raise ValueError(f"{hidden_id}: {ms_stat}가 없습니다")
        hidden_info[meta_id] = {
            "hiddenId": hidden_id,
            "file": h_file,
            "lines": h_lines,
            "consts": h_consts,
            "msPerEnergy": h_consts[ms_stat],
            "msRef": ref(h_file, h_lines["statSet1ConstantStats"][ms_stat], h_lines["statSet1ConstantStats"][ms_stat]),
            "supportDict": {
                "requireSkillTypes": extract_skill_type_list(field(h_val, "requireSkillTypes")),
                "excludeSkillTypes": extract_skill_type_list(field(h_val, "excludeSkillTypes")),
                "addSkillTypes": extract_skill_type_list(field(h_val, "addSkillTypes")),
                "ignoreMinionTypes": field(h_val, "ignoreMinionTypes") is True,
                "supportGemsOnly": field(h_val, "supportGemsOnly") is True,
            },
        }

    coc_ms = hidden_info["gem.CastOnCriticalStrike"]["msPerEnergy"]
    coea_ms = hidden_info["gem.CastOnElementalAilment"]["msPerEnergy"]
    if coc_ms != coea_ms:
        raise ValueError(f"CoC({coc_ms})와 CoEA({coea_ms})의 최대 에너지 계수가 다릅니다")

    for slug, spell_ids in REPRESENTATIVE_META_CAST_COMBOS:
        total_cast_time = Decimal(0)
        spell_refs = []
        for sid in spell_ids:
            spell = src["gems"][sid]
            for meta_id, hinfo in hidden_info.items():
                if not evaluate_support_group(spell, [hinfo["supportDict"]])[0]:
                    raise ValueError(f"{sid}는 {meta_id}에 담을 수 없는 주문입니다")
            if spell["castTime"] is None:
                raise ValueError(f"{sid}: castTime이 없습니다")
            total_cast_time += spell["castTime"]
            ct_line = spell["skillLines"]["castTimeLine"]
            if ct_line is None:
                raise ValueError(f"{sid}: castTime 줄 번호를 찾지 못했습니다")
            spell_refs.append(ref(spell["skillFile"], ct_line, ct_line))
        total_ms = total_cast_time * Decimal(1000)
        max_energy = total_ms / Decimal(str(coc_ms))
        cases.append(case(
            f"meta-max-energy-{slug}",
            {"socketedSpellIds": list(spell_ids)},
            {
                "totalCastTimeSeconds": clean_number(total_cast_time),
                "msPerEnergy": coc_ms,
                "maxEnergy": clean_number(max_energy),
            },
            {
                "grade": "pob",
                "references": [
                    hidden_info["gem.CastOnCriticalStrike"]["msRef"],
                    hidden_info["gem.CastOnElementalAilment"]["msRef"],
                    src["statDescRefs"]["maxEnergy"],
                    *spell_refs,
                ],
            },
            tolerance=1e-9,
        ))

    dmg_stat = "trigger_meta_gem_damage_+%_final"
    for meta_id in ("gem.CastOnCriticalStrike", "gem.CastOnElementalAilment"):
        hinfo = hidden_info[meta_id]
        dmg_pct = hinfo["consts"].get(dmg_stat, 0)
        dmg_mult = Decimal(1) + Decimal(str(dmg_pct)) / Decimal(100)
        if dmg_stat in hinfo["lines"]["statSet1ConstantStats"]:
            line_no = hinfo["lines"]["statSet1ConstantStats"][dmg_stat]
            dmg_ref = ref(hinfo["file"], line_no, line_no)
        else:
            dmg_ref = ref(hinfo["file"], *hinfo["lines"]["statSet1ConstantStatsSpan"])
        cases.append(case(
            f"meta-damage-mod-{meta_id}",
            {"metaGemId": meta_id, "hiddenSupportEffectId": hinfo["hiddenId"]},
            {"damageMorePercent": dmg_pct, "damageMultiplier": clean_number(dmg_mult)},
            {"grade": "pob", "references": [dmg_ref]},
            tolerance=1e-9,
        ))
    return cases


def build_uncut_gem_cases(src: dict) -> list[dict]:
    categories: dict[str, list[dict]] = {"skill": [], "spirit": [], "support": []}
    for cid in src["bundleOrder"]:
        gem = src["gems"][cid]
        if gem["isSupport"]:
            categories["support"].append(gem)
        elif "HasReservation" in gem["skillTypes"] and gem["spiritReservationFlatByLevel"][1] > 0:
            categories["spirit"].append(gem)
        elif gem["spiritReservationFlatByLevel"][1] == 0:
            categories["skill"].append(gem)
        else:
            raise ValueError(f"{cid}: 미가공 젬 분류 규칙에 맞지 않습니다")

    if sum(len(group) for group in categories.values()) != 43:
        raise ValueError("미가공 젬 분류 합계가 43종이 아닙니다")

    cases = []
    for entry in src["uncutEntries"]:
        kind = entry["kind"]
        level = entry["level"]
        matched_gems = sorted(
            (gem for gem in categories[kind] if gem["tier"] <= level),
            key=lambda g: g["contentId"],
        )
        engravable = [gem["contentId"] for gem in matched_gems]
        skillgem_refs = [gem["skillgemRef"] for gem in matched_gems if not gem["borrowed"]]
        cases.append(case(
            f"uncut-{kind}-lv{level}",
            {
                "uncutKind": kind,
                "uncutLevel": level,
                "baseItemTypeId": entry["baseItemTypeId"],
            },
            {"engravableGemIds": engravable},
            {
                "grade": "project",
                "decisions": [268, 271],
                "references": [entry["ref"], *skillgem_refs],
            },
        ))
    return cases


def build_archmage_cases(src: dict) -> list[dict]:
    cases: list[dict] = []
    frefs = src["formulaRefs"]
    arch = src["gems"]["gem.Archmage"]
    arch_ss = dict(table_fields(field(arch["skillVal"], "statSets")))[1]
    arch_consts = read_constant_stats(arch_ss)
    arch_stats = table_array(field(arch_ss, "stats"))
    arch_stat_map = dict(table_fields(field(arch_ss, "statMap")))

    if ARCHMAGE_GAIN_LIGHTNING_STAT not in arch_consts:
        raise ValueError(f"gem.Archmage: constantStats에 {ARCHMAGE_GAIN_LIGHTNING_STAT}가 없습니다")
    if ARCHMAGE_MANA_COST_STAT not in arch_stats or BASE_DEAL_NO_DAMAGE_STAT not in arch_stats:
        raise ValueError("gem.Archmage: statSet1.stats에 필수 스탯이 없습니다")
    if ARCHMAGE_MANA_COST_STAT not in arch_stat_map or ARCHMAGE_GAIN_LIGHTNING_STAT not in arch_stat_map:
        raise ValueError("gem.Archmage: statSet1.statMap에 필수 매핑이 없습니다")
    cost_map_div = field(arch_stat_map[ARCHMAGE_MANA_COST_STAT], "div")
    if cost_map_div != 100:
        raise ValueError(f"gem.Archmage: 비용 매핑 div가 100이 아닙니다 ({cost_map_div!r})")

    gain_per_100 = int(arch_consts[ARCHMAGE_GAIN_LIGHTNING_STAT])
    arch_file = arch["skillFile"]
    arch_lines = arch["skillLines"]
    const_gain_line = arch_lines["statSet1ConstantStats"][ARCHMAGE_GAIN_LIGHTNING_STAT]
    const_gain_ref = ref(arch_file, const_gain_line, const_gain_line)
    stat_map_span = arch_lines["statSet1StatMapSpan"]
    if stat_map_span is None:
        raise ValueError("gem.Archmage: statSet1 statMap 줄 범위를 찾지 못했습니다")
    stat_map_ref = ref(arch_file, *stat_map_span)
    no_dmg_line = arch_lines["statSet1Stats"][BASE_DEAL_NO_DAMAGE_STAT]
    no_dmg_ref = ref(arch_file, no_dmg_line, no_dmg_line)

    permyriad_by_level: dict[int, int] = {}
    for lv in range(1, 21):
        permyriad = int(read_statset_level_stat(arch_ss, ARCHMAGE_MANA_COST_STAT, lv))
        permyriad_by_level[lv] = permyriad
        spirit_flat = int(arch["spiritReservationFlatByLevel"][lv])
        ss_lv_line = arch_lines["statSet1Levels"][lv]
        lv_line = arch_lines["levels"][lv]
        cases.append(case(
            f"archmage-level-{lv}",
            {"gemId": "gem.Archmage", "level": lv},
            {
                "manaCostPermyriad": permyriad,
                "manaCostPercent": clean_number(Decimal(permyriad) / Decimal(100)),
                "gainAsLightningPercentPer100MaxMana": gain_per_100,
                "spiritReservationFlat": spirit_flat,
                "dealNoDamage": True,
            },
            {
                "grade": "pob",
                "references": [
                    ref(arch_file, ss_lv_line, ss_lv_line),
                    const_gain_ref,
                    ref(arch_file, lv_line, lv_line),
                    no_dmg_ref,
                    stat_map_ref,
                    frefs["statMapDiv"],
                    frefs["offenceDealNoDamage"],
                    src["statDescRefs"]["archmageManaCost"],
                    src["statDescRefs"]["archmageGainLightning"],
                ],
            },
            tolerance=1e-9,
        ))

    for lv in ARCHMAGE_SCALING_LEVELS:
        permyriad = permyriad_by_level[lv]
        ss_lv_line = arch_lines["statSet1Levels"][lv]
        for max_mana in ARCHMAGE_SCALING_MANAS:
            raw_add_cost, add_cost_no_mult = archmage_additional_mana_cost(max_mana, permyriad)
            buckets, gain_pct = archmage_gain_as_lightning_percent(max_mana, gain_per_100)
            cases.append(case(
                f"archmage-scaling-lv{lv}-mana{max_mana}",
                {"archmageLevel": lv, "maxMana": max_mana},
                {
                    "manaCostPermyriad": permyriad,
                    "rawAdditionalManaCost": clean_number(raw_add_cost),
                    "additionalManaCostNoMult": add_cost_no_mult,
                    "manaBucketsPer100": buckets,
                    "gainAsLightningPercent": gain_pct,
                },
                {
                    "grade": "pob",
                    "references": [
                        ref(arch_file, ss_lv_line, ss_lv_line),
                        const_gain_ref,
                        stat_map_ref,
                        frefs["statMapDiv"],
                        frefs["percentStat"],
                        frefs["perStat"],
                        frefs["globalBuff"],
                        frefs["applyBuffs"],
                    ],
                },
                tolerance=1e-9,
            ))

    spark = src["gems"]["gem.Spark"]
    unleash = src["gems"]["sup.Unleash"]
    if not evaluate_support_group(spark, [unleash])[0]:
        raise ValueError("gem.Spark와 sup.Unleash가 호환되지 않습니다")
    unleash_lv_line = unleash["skillLines"]["levels"][1]
    unleash_ref = ref(unleash["skillFile"], unleash_lv_line, unleash_lv_line)
    unleash_mult_dec = Decimal(1) + Decimal(str(unleash["manaMultiplierPercent"])) / Decimal(100)
    unleash_mult = pob_floor_dec(float(unleash_mult_dec), 4)

    for spark_lv in ARCHMAGE_SPARK_COST_LEVELS:
        base_cost = spark["manaCostByLevel"][spark_lv]
        spark_lv_line = spark["skillLines"]["levels"][spark_lv]
        for arch_lv in ARCHMAGE_SCALING_LEVELS:
            permyriad = permyriad_by_level[arch_lv]
            arch_ss_lv_line = arch_lines["statSet1Levels"][arch_lv]
            _, add_cost_no_mult = archmage_additional_mana_cost(ARCHMAGE_SPARK_COST_MANA, permyriad)
            for slug, support_ids, cost_mult, extra_refs in (
                ("bare", [], 1.0, []),
                ("unleash", ["sup.Unleash"], unleash_mult, [unleash_ref, frefs["supportManaMult"], frefs["floor"]]),
            ):
                final_raw = Decimal(str(base_cost)) * Decimal(str(cost_mult)) + Decimal(add_cost_no_mult)
                final_cost = math.floor(float(final_raw))
                cases.append(case(
                    f"archmage-spark-cost-sparkLv{spark_lv}-archLv{arch_lv}-mana{ARCHMAGE_SPARK_COST_MANA}-{slug}",
                    {
                        "activeId": "gem.Spark",
                        "activeLevel": spark_lv,
                        "supportIds": list(support_ids),
                        "archmageLevel": arch_lv,
                        "maxMana": ARCHMAGE_SPARK_COST_MANA,
                        "archmageActive": True,
                        "availableSpirit": 100,
                    },
                    {
                        "baseManaCost": base_cost,
                        "costMultiplier": clean_number(Decimal(str(cost_mult))),
                        "additionalManaCostNoMult": add_cost_no_mult,
                        "finalBaseCostRaw": clean_number(final_raw),
                        "finalManaCost": final_cost,
                    },
                    {
                        "grade": "pob",
                        "references": [
                            ref(spark["skillFile"], spark_lv_line, spark_lv_line),
                            ref(arch_file, arch_ss_lv_line, arch_ss_lv_line),
                            stat_map_ref,
                            *extra_refs,
                            frefs["statMapDiv"],
                            frefs["percentStat"],
                            frefs["skillTypeTag"],
                            frefs["globalBuff"],
                            frefs["applyBuffs"],
                            frefs["offenceManaCostNoMult"],
                        ],
                    },
                    tolerance=1e-9,
                ))

    spark_ss = dict(table_fields(field(spark["skillVal"], "statSets")))[1]
    for spark_lv in ARCHMAGE_SPARK_DAMAGE_LEVELS:
        base_min = int(read_statset_level_stat(spark_ss, "spell_minimum_base_lightning_damage", spark_lv))
        base_max = int(read_statset_level_stat(spark_ss, "spell_maximum_base_lightning_damage", spark_lv))
        spark_ss_lv_line = spark["skillLines"]["statSet1Levels"][spark_lv]
        for max_mana in ARCHMAGE_SPARK_DAMAGE_MANAS:
            _, gain_pct = archmage_gain_as_lightning_percent(max_mana, gain_per_100)
            gain_factor = Decimal(1) + Decimal(gain_pct) / Decimal(100)
            summed_min = Decimal(base_min) * gain_factor
            summed_max = Decimal(base_max) * gain_factor
            cases.append(case(
                f"archmage-spark-damage-sparkLv{spark_lv}-mana{max_mana}",
                {
                    "activeId": "gem.Spark",
                    "activeLevel": spark_lv,
                    "archmageLevel": 1,
                    "maxMana": max_mana,
                    "archmageActive": True,
                    "availableSpirit": 100,
                },
                {
                    "baseLightningMin": base_min,
                    "baseLightningMax": base_max,
                    "gainAsLightningPercent": gain_pct,
                    "summedLightningMinBase": clean_number(summed_min),
                    "summedLightningMaxBase": clean_number(summed_max),
                    "pobRoundedHitLightningMin": pob_round(float(summed_min)),
                    "pobRoundedHitLightningMax": pob_round(float(summed_max)),
                },
                {
                    "grade": "pob",
                    "references": [
                        ref(spark["skillFile"], spark_ss_lv_line, spark_ss_lv_line),
                        const_gain_ref,
                        stat_map_ref,
                        frefs["perStat"],
                        frefs["skillTypeTag"],
                        frefs["globalBuff"],
                        frefs["applyBuffs"],
                        frefs["offenceBuildGainTable"],
                        frefs["offenceCalcGainedDamage"],
                        frefs["offenceSummedDamage"],
                        frefs["offenceCalcDamage"],
                        frefs["round"],
                    ],
                },
                tolerance=1e-9,
            ))

    boneshatter = src["gems"]["gem.Boneshatter"]
    cyclone = src["gems"]["gem.Cyclone"]
    spark_lv1_cost = spark["manaCostByLevel"][1]
    spark_lv1_min = int(read_statset_level_stat(spark_ss, "spell_minimum_base_lightning_damage", 1))
    spark_lv1_max = int(read_statset_level_stat(spark_ss, "spell_maximum_base_lightning_damage", 1))
    if "Spell" in boneshatter["skillTypes"]:
        raise ValueError("gem.Boneshatter에 Spell 유형이 있습니다")
    if "Channel" not in cyclone["skillTypes"]:
        raise ValueError("gem.Cyclone에 Channel 유형이 없습니다")

    cases.append(case(
        "archmage-negative-attack-boneshatter",
        {
            "activeId": "gem.Boneshatter",
            "activeLevel": 1,
            "archmageLevel": 1,
            "maxMana": ARCHMAGE_SPARK_COST_MANA,
            "archmageActive": True,
            "availableSpirit": 100,
        },
        {
            "archmageApplied": False,
            "additionalManaCostNoMult": 0,
            "gainAsLightningPercent": 0,
            "finalManaCost": boneshatter["manaCostByLevel"][1],
        },
        {
            "grade": "pob",
            "references": [
                boneshatter["skillRef"],
                ref(boneshatter["skillFile"], boneshatter["skillLines"]["levels"][1], boneshatter["skillLines"]["levels"][1]),
                stat_map_ref,
                frefs["skillTypeTag"],
                frefs["offenceManaCostNoMult"],
            ],
        },
    ))

    cases.append(case(
        "archmage-negative-channel-cyclone",
        {
            "activeId": "gem.Cyclone",
            "activeLevel": 1,
            "archmageLevel": 1,
            "maxMana": ARCHMAGE_SPARK_COST_MANA,
            "archmageActive": True,
            "availableSpirit": 100,
        },
        {
            "archmageApplied": False,
            "additionalManaCostNoMult": 0,
            "gainAsLightningPercent": 0,
            "finalManaCost": cyclone["manaCostByLevel"][1],
        },
        {
            "grade": "project",
            "decisions": [271],
            "references": [
                cyclone["gen0Ref"],
                stat_map_ref,
                frefs["skillTypeTag"],
                frefs["offenceManaCostNoMult"],
            ],
        },
    ))

    cases.append(case(
        "archmage-negative-archmage-off",
        {
            "activeId": "gem.Spark",
            "activeLevel": 1,
            "archmageLevel": 1,
            "maxMana": ARCHMAGE_SPARK_COST_MANA,
            "archmageActive": False,
            "availableSpirit": 100,
        },
        {
            "archmageApplied": False,
            "archmageReserved": False,
            "additionalManaCostNoMult": 0,
            "gainAsLightningPercent": 0,
            "finalManaCost": spark_lv1_cost,
            "summedLightningMinBase": spark_lv1_min,
            "summedLightningMaxBase": spark_lv1_max,
        },
        {
            "grade": "pob",
            "references": [
                ref(spark["skillFile"], spark["skillLines"]["levels"][1], spark["skillLines"]["levels"][1]),
                ref(spark["skillFile"], spark["skillLines"]["statSet1Levels"][1], spark["skillLines"]["statSet1Levels"][1]),
                stat_map_ref,
                frefs["globalBuff"],
                frefs["applyBuffs"],
            ],
        },
    ))

    cases.append(case(
        "archmage-negative-insufficient-spirit",
        {
            "activeId": "gem.Spark",
            "activeLevel": 1,
            "archmageLevel": 1,
            "maxMana": ARCHMAGE_SPARK_COST_MANA,
            "archmageActive": True,
            "availableSpirit": 90,
        },
        {
            "archmageApplied": False,
            "archmageReserved": False,
            "spiritReservationFlat": int(arch["spiritReservationFlatByLevel"][1]),
            "additionalManaCostNoMult": 0,
            "gainAsLightningPercent": 0,
            "finalManaCost": spark_lv1_cost,
            "summedLightningMinBase": spark_lv1_min,
            "summedLightningMaxBase": spark_lv1_max,
        },
        {
            "grade": "pob",
            "references": [
                ref(arch_file, arch_lines["levels"][1], arch_lines["levels"][1]),
                ref(spark["skillFile"], spark["skillLines"]["levels"][1], spark["skillLines"]["levels"][1]),
                ref(spark["skillFile"], spark["skillLines"]["statSet1Levels"][1], spark["skillLines"]["statSet1Levels"][1]),
                frefs["defenceSpirit"],
                frefs["globalBuff"],
            ],
        },
    ))

    cases.append(case(
        "archmage-negative-self-no-damage",
        {
            "activeId": "gem.Archmage",
            "activeLevel": 1,
            "maxMana": ARCHMAGE_SPARK_COST_MANA,
            "archmageActive": True,
            "availableSpirit": 100,
        },
        {
            "dealNoDamage": True,
            "hitDamageTotal": 0,
            "spiritReservationFlat": int(arch["spiritReservationFlatByLevel"][1]),
            "archmageReserved": True,
        },
        {
            "grade": "pob",
            "references": [
                ref(arch_file, arch_lines["levels"][1], arch_lines["levels"][1]),
                no_dmg_ref,
                frefs["defenceSpirit"],
                frefs["offenceDealNoDamage"],
            ],
        },
    ))

    return cases


def generate_answers(
    pob: Path,
    game_tables: Path,
    bundle_path: Path = BUNDLE_PATH,
    gen0_core_path: Path = GEN0_CORE_PATH,
) -> dict:
    src = load_sources(pob, game_tables, bundle_path=bundle_path, gen0_core_path=gen0_core_path)
    return {
        "requirements": build_requirement_cases(src),
        "supportCompatibility": build_support_compatibility_cases(src),
        "gemFamilyConflicts": build_gem_family_conflict_cases(src),
        "costs": build_cost_cases(src),
        "spirit": build_spirit_cases(src),
        "metaEnergy": build_meta_energy_cases(src),
        "uncutGems": build_uncut_gem_cases(src),
        "archmage": build_archmage_cases(src),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pob", type=Path, required=True)
    parser.add_argument("--game-tables", type=Path, required=True)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--check", action="store_true", help="재생성 바이트가 저장된 파일과 같은지 확인합니다.")
    args = parser.parse_args(argv)
    try:
        payload = json_bytes(generate_answers(args.pob, args.game_tables), indent=2)
        if args.check:
            if not args.out.is_file():
                raise FileNotFoundError(f"비교할 정답표 파일이 없습니다: {args.out}")
            if payload != args.out.read_bytes():
                raise ValueError(f"재생성한 결과가 {args.out}과 일치하지 않습니다")
        else:
            write_atomic(args.out, payload)
    except (OSError, ValueError, KeyError, TypeError, AttributeError, ET.ParseError) as error:
        parser.exit(1, f"answers_p4b: {error}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
