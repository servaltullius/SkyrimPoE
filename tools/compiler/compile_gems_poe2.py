#!/usr/bin/env python3
"""Regenerate the generation-1 gem pack, effect report and ID baseline.

    python -I tools/compiler/compile_gems_poe2.py
    python -I tools/compiler/compile_gems_poe2.py --check

Use the PoE2 0.5 raw pack from tools/poe2/extract.py and the same PoB distribution
for the stat description templates and Lua source locations. Cyclone's values
come from the repository's generation-0 core pack and are adapted to PoE2 rules
per decision 271.
"""

from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
import math
from pathlib import Path
import re
import sys
from typing import Any
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "poe2"))
from extract import InputFiles, json_bytes, returned, write_atomic  # noqa: E402
from luadata import field, table_array, table_fields  # noqa: E402
sys.path.insert(0, str(ROOT / "tools" / "compiler"))
from id_baseline import (  # noqa: E402
    ACCEPTED_CHANGES_PATH, BASELINE_PATH, GEM_KINDS, baseline_bytes, load_accepted_changes, merge_owned,
)

DEFAULT_RAW = ROOT / "data/poe2/raw/0.5"
DEFAULT_POB = Path("G:/poe/PathOfBuilding-PoE2-0.23.1")
BUNDLE_PATH = ROOT / "data/poe2/gem-bundle.json"
EFFECTS_PATH = ROOT / "data/poe2/gem-effects.json"
CORE_PATH = ROOT / "data/packs/gen0/core.json"
PACK_PATH = ROOT / "data/packs/gen1/gems.json"
REPORT_PATH = ROOT / "data/poe2/reports/gem-table.json"
GEMS_FILE = "Data/Gems.lua"
STAT_ENGINE = "plugin/src/core/StatEngine.cpp"
META_BUFF_CORE = "plugin/src/core/MetaBuffCore.cpp"
STAT_READ_SOURCES = (STAT_ENGINE, META_BUFF_CORE)
# 스탯 읽기(첫째 또는 둘째 인자가 문자열, 줄바꿈 허용), statSet 플래그, 스탯 이름 상수(k...Stat).
STAT_READ_PATTERNS = (
    re.compile(r'\b(?:GetStat|GetMapStat|HasMapStat|HasFlagStat|GetEffectiveStat|HasEffectiveStat|GetConstantStat)'
               r'\((?:[^()"]*?,)?\s*"([^"\n]+)"'),
    re.compile(r'\bbaseFlags\.contains\(\s*"([^"\n]+)"\s*\)'),
    re.compile(r'\bconstexpr\s+const\s+char\s*\*\s*k\w*Stat\s*=\s*"([^"\n]+)"'),
)
AUTOTEST_PATH = "plugin/src/runtime/AutoTest.cpp"
SOURCE_KEYS = ("gameId", "variantId", "grantedEffectId", "Tier", "gemFamily")
ATTRIBUTES = ("reqStr", "reqDex", "reqInt")
REF_FIELD = re.compile(r"additional(GrantedEffectId|StatSet)\d*")
CONTENT_ID = re.compile(r"(?:gem|sup)\.[A-Za-z0-9._]{1,60}")
PYTEST_FUNC_NAME = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
AUTOTEST_ID = re.compile(r"^[A-Za-z0-9_]+$")
NO_INPUT = {
    "S8": "Spirit 예약 후 지속 또는 자동 반응",
    "S9": "Spirit 예약 후 처치 또는 후속 적중 조건으로 발동",
    "S10": "Spirit 예약 후 에너지가 차면 자동 발동",
    "S11": "연결한 스킬에 적용되는 보조 젬",
}
SELECTION_STATUSES = ("required", "notApplicable", "deferred")
STATUSES = ("implemented", "partial", "unsupported", "notApplicable", "deferred")
STRUCTURAL_STAT_SET_FIELDS = frozenset({
    "label", "statDescriptionScope", "baseFlags", "constantStats", "stats",
    "notMinionStat", "index", "levels", "baseMods", "levelValuesIncludeConstants",
})
STRUCTURAL_STAT_SET_LEVEL_FIELDS = frozenset({"values", "statInterpolation", "actorLevel"})
PASSTHROUGH_BORROWED_WEAPONS = frozenset({"Claw", "Dagger", "Staff", "Sceptre", "None"})


def lua_value(value: Any) -> Any:
    """Decode ordered Lua data, retaining symbolic expressions without evaluating Lua."""
    if not isinstance(value, dict):
        return value
    if "$number" in value:
        return float(value["$number"])
    if "$table" not in value:
        return value
    array = [lua_value(item) for item in table_array(value)]
    fields = table_fields(value)
    if not fields:
        return array
    if not array and all(type(key) is int for key, _ in fields):
        if [key for key, _ in fields] == list(range(1, len(fields) + 1)):
            return [lua_value(item) for _, item in fields]
    if not array and all(isinstance(key, str) for key, _ in fields):
        return {key: lua_value(item) for key, item in fields}
    return {"array": array, "fields": [[lua_value(key), lua_value(item)] for key, item in fields]}


def properties(value: dict, exclude: tuple[str, ...] = ()) -> dict:
    return {key: lua_value(item) for key, item in table_fields(value) if isinstance(key, str) and key not in exclude}


def numbered_fields(value: dict) -> list[tuple[int, Any]]:
    numbered = dict(enumerate(table_array(value), 1))
    for key, item in table_fields(value):
        if type(key) is int:
            numbered[key] = item
    return sorted(numbered.items())


def skill_types(value: dict) -> list[str]:
    keys = table_array(value) + [key for key, enabled in table_fields(value) if enabled]
    return [key["$name"].removeprefix("SkillType.") for key in keys]


def gem_requirement(level_requirement: int, multiplier: int, support: bool) -> int:
    # CalcTools.lua:getGemStatRequirement and Common.lua:round.
    if not multiplier or support:
        return 0
    requirement = math.floor((5 + (level_requirement - 3) * 1.7) * (multiplier / 100) ** 0.9 + 0.5) + 4
    return requirement if requirement >= 8 else 0


def convert_borrowed_weapon_types(weapons: list[str]) -> list[str]:
    """PoE1 무기 문자열을 PoE2 이름으로 바꾼다(결정 271)."""
    converted: list[str] = []
    for weapon in weapons:
        if weapon == "Thrusting One Handed Sword":
            mapped = "One Hand Sword"
        elif weapon.startswith("One Handed "):
            mapped = "One Hand " + weapon.removeprefix("One Handed ")
        elif weapon.startswith("Two Handed "):
            mapped = "Two Hand " + weapon.removeprefix("Two Handed ")
        elif weapon in PASSTHROUGH_BORROWED_WEAPONS:
            mapped = weapon
        else:
            raise ValueError(f"알 수 없는 빌린 무기 문자열입니다: {weapon!r}")
        if mapped not in converted:
            converted.append(mapped)
    return converted


def extract_common_active_level_curve(poe2_gems: dict[str, dict]) -> dict[int, int]:
    """PoE2 액티브 젬들의 공통 levelRequirement 곡선을 뽑는다. 서로 다르면 실패."""
    reference_id: str | None = None
    reference_curve: dict[int, int] | None = None
    for content_id, gem in poe2_gems.items():
        if gem.get("borrowedFrom") or gem["effects"][0]["support"]:
            continue
        levels = gem["effects"][0]["levels"]
        curve = {int(level): row["levelRequirement"] for level, row in levels.items()}
        if reference_curve is None:
            reference_id = content_id
            reference_curve = curve
        elif curve != reference_curve:
            raise ValueError(
                f"PoE2 액티브 젬 levelRequirement 곡선이 서로 다릅니다: {reference_id} vs {content_id}"
            )
    if reference_curve is None:
        raise ValueError("공통 levelRequirement 곡선을 읽을 PoE2 액티브 젬이 없습니다.")
    return reference_curve


def validate_gem_levels_and_interpolation(gem: dict) -> None:
    """액티브 젬 레벨 행 요구치(Tier > 0 vs Tier 0)와 statInterpolation == 1을 검사한다."""
    content_id = gem["contentId"]
    primary = gem["effects"][0]
    levels = primary["levels"]
    if "1" not in levels:
        raise ValueError(f"{content_id}: 1레벨 행이 없습니다.")
    if not primary["support"]:
        tier = gem["source"].get("Tier")
        if type(tier) is not int or tier < 0:
            raise ValueError(f"{content_id}: 액티브 젬 Tier는 0 이상의 정수여야 합니다 (현재: {tier!r})")
        if tier > 0:
            if gem["naturalMaxLevel"] != 20:
                raise ValueError(
                    f"{content_id}: Tier {tier} 액티브 젬의 naturalMaxLevel은 20이어야 합니다 "
                    f"(현재: {gem['naturalMaxLevel']})"
                )
            missing_levels = [lv for lv in range(1, 21) if str(lv) not in levels]
            if len(levels) < 20 or missing_levels:
                raise ValueError(
                    f"{content_id}: Tier {tier} 액티브 젬은 레벨 행이 20개 이상(1~20 포함)이어야 합니다 "
                    f"(현재: {len(levels)}, 누락: {missing_levels})"
                )
    for effect in gem["effects"]:
        for stat_set in effect["statSets"]:
            for level, stat_row in stat_set["levels"].items():
                for index, interp in enumerate(stat_row.get("statInterpolation", [])):
                    if type(interp) is bool or interp != 1:
                        raise ValueError(
                            f"{content_id} ({effect['grantedEffectId']} statSet {stat_set['index']} lv {level} "
                            f"index {index}): statInterpolation={interp!r}은 지원하지 않습니다 "
                            "(고정값 1만 지원; PoB Modules/CalcTools.lua:161-190 참고)"
                        )


def compile_stat_set(index: int, source: dict) -> dict:
    stat_set = properties(source, ("levels",))
    stat_set["index"] = index
    stat_set["levels"] = {
        str(level): {**properties(row), "values": [lua_value(value) for value in table_array(row)]}
        for level, row in numbered_fields(field(source, "levels"))
    }
    return stat_set


def compile_effect(source: dict, gem: dict) -> dict:
    raw = source["value"]
    effect = properties(raw, ("levels", "statSets", "icon"))
    support = effect.get("support", False)
    levels = {}
    for level, raw_level in numbered_fields(field(raw, "levels")):
        row = properties(raw_level)
        row["requirements"] = {
            key: gem_requirement(row["levelRequirement"], gem[key], support) for key in ATTRIBUTES
        }
        if support:
            row["costMultiplier"] = 1 + row.get("manaMultiplier", 0) / 100
        levels[str(level)] = row
    for key in ("skillTypes", "requireSkillTypes", "excludeSkillTypes", "addSkillTypes"):
        effect[key] = skill_types(field(raw, key)) if key in effect else []
    effect.update({
        "grantedEffectId": source["key"],
        "source": {"file": source["file"], "key": source["key"]},
        "support": support,
        "weaponTypes": [weapon for weapon, enabled in effect.get("weaponTypes", {}).items() if enabled],
        "levels": levels,
        "statSets": [compile_stat_set(index, value) for index, value in numbered_fields(field(raw, "statSets"))],
    })
    return effect


def gem_source_location(text: str, key: str, ref_field: str) -> str:
    declaration = rf'^\s*\["{re.escape(key)}"\]\s*=\s*\{{[^\n]*\n'
    for start in re.finditer(declaration, text, re.MULTILINE):
        end = re.search(r'^\t\},', text[start.end():], re.MULTILINE)
        body = text[start.end():start.end() + end.start()] if end else ""
        match = re.search(rf'^\s*{re.escape(ref_field)}\s*=', body, re.MULTILINE)
        if match:
            line = text.count("\n", 0, start.end() + match.start()) + 1
            return f"{GEMS_FILE}:{line} {ref_field}"
    return f"{GEMS_FILE} [{key}] {ref_field}"


def compile_poe2_gem(row: dict, source: dict, skills: dict, gems_lua: str) -> dict:
    raw = dict(table_fields(source["value"]))
    for key in SOURCE_KEYS:
        if row[key] != raw.get(key):
            raise ValueError(f"{row['contentId']}: bundle {key} differs from {source['key']}")
    primary = skills.get(row["grantedEffectId"])
    if primary is None:
        raise ValueError(f"{row['contentId']}: primary effect {row['grantedEffectId']} is missing")
    effect = compile_effect(primary, raw)
    effects = [effect]
    references = []
    missing = []
    bindings = row.get("additionalEffects", {})
    source_refs = [(key, ref) for key, ref in raw.items() if REF_FIELD.fullmatch(key)]
    if set(bindings) - {ref for _, ref in source_refs}:
        raise ValueError(f"{row['contentId']}: bundle lists a reference absent from {GEMS_FILE}")
    stat_sets = {stat_set["label"]: stat_set for stat_set in effect["statSets"]}
    if len(stat_sets) != len(effect["statSets"]):
        raise ValueError(f"{row['contentId']}: duplicate stat set label")
    bound_indices = set()
    for key, ref in source_refs:
        binding = bindings.get(ref, {})
        located = gem_source_location(gems_lua, source["key"], key)
        reference = {"field": key, "ref": ref, "where": located}
        if "condition" in binding:
            reference.update(condition=binding["condition"], conditionSource={**effect["source"], "field": "description"})
        if key.startswith("additionalGrantedEffectId"):
            if ref in skills:
                effects.append(compile_effect(skills[ref], raw))
                reference["grantedEffectId"] = ref
        else:
            # PoB's numbered stat sets have labels and scopes, but omit their game IDs.
            # The bundle records the reviewed association, including any absent set.
            stat_set = stat_sets.get(binding.get("statSet"))
            if stat_set is not None:
                stat_set_index = stat_set["index"]
                if stat_set_index <= 1 or stat_set_index in bound_indices:
                    raise ValueError(f"{row['contentId']}: ambiguous association for {ref}")
                bound_indices.add(stat_set_index)
                reference.update(grantedEffectId=effect["grantedEffectId"], statSet=stat_set_index)
        if "grantedEffectId" not in reference:
            missing.append({"ref": ref, "where": located, "reason": "PoB 0.23.1 Skills에 정의 없음"})
        references.append(reference)
    if {stat_set["index"] for stat_set in stat_sets.values()} - {1} - bound_indices:
        raise ValueError(f"{row['contentId']}: some primary stat sets have no source reference")
    return {
        "name": raw["name"],
        "source": {
            "file": source["file"], "key": source["key"], **{key: raw.get(key) for key in SOURCE_KEYS},
        },
        "tags": [tag for tag, enabled in table_fields(raw["tags"]) if enabled],
        "tagString": raw["tagString"],
        "gemType": raw["gemType"],
        "attributeMultipliers": {key: raw[key] for key in ATTRIBUTES},
        "naturalMaxLevel": raw["naturalMaxLevel"],
        "calculationLevelCount": len(effect["levels"]),
        "effects": effects,
        "references": references,
        "missingInSource": missing,
    }


def compile_borrowed_gem(row: dict, core: dict, active_level_curve: dict[int, int]) -> dict:
    source = core["gems"][row["grantedEffectId"]]
    multipliers = row.get("attributeMultipliers")
    if not isinstance(multipliers, dict) or set(multipliers) != set(ATTRIBUTES):
        raise ValueError(f"{row['contentId']}: 빌린 젬 묶음 행에 attributeMultipliers({ATTRIBUTES})가 필요합니다.")
    if any(type(multipliers[key]) is not int or multipliers[key] < 0 for key in ATTRIBUTES):
        raise ValueError(f"{row['contentId']}: attributeMultipliers 값은 0 이상의 정수여야 합니다.")
    tier = row.get("Tier")
    if type(tier) is not int or tier < 0:
        raise ValueError(f"{row['contentId']}: 빌린 젬 묶음 행에 0 이상의 정수 Tier가 필요합니다.")
    converted_weapons = convert_borrowed_weapon_types(source["weaponTypes"])
    levels = {}
    for level, entry in source["levels"].items():
        level_num = int(level)
        if level_num not in active_level_curve:
            raise ValueError(f"{row['contentId']}: PoE2 공통 곡선에 레벨 {level_num}이 없습니다.")
        level_req = active_level_curve[level_num]
        levels[level] = {
            **{key: value for key, value in entry.items()
               if key not in (*ATTRIBUTES, "levelRequirement", "manaCost", "spiritCost", "stats")},
            "levelRequirement": level_req,
            "cost": {"Mana": entry["manaCost"]},
            "spiritReservationFlat": entry["spiritCost"],
            "requirements": {
                key: gem_requirement(level_req, multipliers[key], False) for key in ATTRIBUTES
            },
        }
    # The legacy pack has already resolved PoE1 stat rows. Retain every value,
    # including where the pack has the same key in the constant and level tables.
    stats = list(dict.fromkeys(key for entry in source["levels"].values() for key in entry["stats"]))
    effect = {
        **{key: value for key, value in source.items() if key not in ("id", "levels", "constantStats", "weaponTypes")},
        "grantedEffectId": source["id"],
        "weaponTypes": converted_weapons,
        "levels": levels,
        "source": {"file": CORE_PATH.relative_to(ROOT).as_posix(), "key": source["id"]},
        "statSets": [{
            "index": 1, "label": source["name"], "stats": stats, "baseFlags": [],
            "constantStats": list(source["constantStats"].items()),
            "levels": {level: {"values": [entry["stats"].get(key) for key in stats]}
                       for level, entry in source["levels"].items()},
            "levelValuesIncludeConstants": True,
        }],
    }
    adaptations = {
        "decision": 271,
        "tier": {"value": tier, "rule": "결정 271 빌린 젬 새기기 등급"},
        "levelRequirement": {"rule": "PoE2 액티브 젬 공통 levelRequirement 곡선 적용"},
        "requirements": {
            "rule": "PoE2 gem_requirement 공식(CalcTools.lua:129-134) + PoE1 3.30 능력치 비율",
            "source": row.get("attributeMultipliersSource", "PoE1 3.30 PoB 2.68.1 Data/Gems.lua:4603-4605"),
        },
        "weaponTypes": {
            "rule": "PoE1 무기 문자열을 PoE2 이름으로 변환(Thrusting One Handed Sword -> One Hand Sword 포함)",
            "original": source["weaponTypes"],
        },
    }
    return {
        "name": source["name"],
        "borrowedFrom": row["borrowedFrom"],
        "borrowedAdaptations": adaptations,
        "source": {"file": GEMS_FILE, "key": row["sourceKey"], **{key: row[key] for key in SOURCE_KEYS}},
        "tags": row["tags"],
        "gemType": "Attack",
        "attributeMultipliers": {key: multipliers[key] for key in ATTRIBUTES},
        "naturalMaxLevel": row["naturalMaxLevel"],
        "calculationLevelCount": len(levels),
        "effects": [effect],
        "references": [],
        "missingInSource": [],
    }


def stat_keys(stat_set: dict) -> list[str]:
    return list(dict.fromkeys([*stat_set["stats"], *stat_set["baseFlags"],
                               *(pair[0] for pair in stat_set.get("constantStats", []))]))


class StatDescriptions:
    """Read PoB's description scope and its ancestors for the selected stats."""

    def __init__(self, files: InputFiles):
        self.files = files
        self.scopes: dict[str, tuple[str | None, list[tuple[list, dict]]]] = {}

    def matching(self, scope: str | None, stats: set[str]) -> list[dict]:
        if not scope:
            return []
        if scope not in self.scopes:
            name = scope.removeprefix("specific_skill_stat_descriptions/") + ".lua"
            directory = Path("Data/StatDescriptions")
            path = directory / "Specific_Skill_Stat_Descriptions" / name
            if not (self.files.pob / path).is_file():
                path = directory / name
            raw = returned(self.files, path.as_posix())
            self.scopes[scope] = (field(raw, "parent"), [
                (lua_value(field(entry, "stats")), lua_value(entry)) for _, entry in numbered_fields(raw)
            ])
        parent, entries = self.scopes[scope]
        selected = [entry for keys, entry in entries if stats.intersection(keys)]
        return selected + self.matching(parent, stats)


def bundle_fields(row: dict) -> dict:
    """묶음에서 팩으로 옮기는 표시·실행 필드. ready 젬은 화면 설명(helpKo), 보조 젬은 짧은 효과(effectKo)도 있어야 한다."""
    if row["ready"] and not row.get("helpKo", "").strip():
        raise ValueError(f"{row['contentId']}: ready 젬에 화면 설명(helpKo)이 없습니다.")
    if row["ready"] and row["shape"] == "S11" and not row.get("effectKo", "").strip():
        raise ValueError(f"{row['contentId']}: ready 보조 젬에 짧은 효과(effectKo)가 없습니다.")
    fields = {key: row[key] for key in ("contentId", "nameKo", "displayGrade", "shape", "defaultInput", "ready")}
    for key in ("helpKo", "effectKo"):
        if key in row:
            fields[key] = row[key]
    return fields


def fingerprint(gem: dict, descriptions: StatDescriptions) -> str:
    effects = []
    for effect in gem["effects"]:
        sets = []
        quality_keys = {stat[0] for key in ("qualityStats", "altQualityStats") for stat in effect.get(key, [])}
        for stat_set in effect["statSets"]:
            # Ordered stat IDs and PoB's formatting rules carry the units, value
            # order, display ranges and conditions independently of magnitudes.
            scope = stat_set.get("statDescriptionScope")
            sets.append({
                "index": stat_set["index"], "label": stat_set["label"], "scope": scope,
                "stats": stat_set["stats"], "baseFlags": stat_set["baseFlags"],
                "constants": [pair[0] for pair in stat_set.get("constantStats", [])],
                "levelFields": sorted({key for level in stat_set["levels"].values() for key in level}),
                "interpolation": sorted({tuple(level.get("statInterpolation", []))
                                         for level in stat_set["levels"].values()}),
                "modifiers": {key: stat_set[key] for key in ("statMap", "baseMods", "notMinionStat") if key in stat_set},
                "descriptions": descriptions.matching(scope, set(stat_keys(stat_set)) | quality_keys),
            })
        effects.append({
            **{key: value for key, value in effect.items() if key not in (
                "levels", "statSets", "castTime", "qualityStats", "altQualityStats", "color", "spiritCost", "source",
            )},
            # 품질 스탯의 적용 대상(PoB 셋째 원소 statSetIndexes)은 행동 필드라 지문에 넣고, 수치(둘째 원소)는 뺀다.
            "qualityStats": {key: [[stat[0], stat[2] if len(stat) > 2 else []] for stat in effect[key]]
                             for key in ("qualityStats", "altQualityStats") if key in effect},
            "levelFields": sorted({key for level in effect["levels"].values() for key in level}),
            "costUnits": sorted({unit for level in effect["levels"].values() for unit in level.get("cost", {})}),
            "statSets": sets,
        })
    meaning = {
        **{key: gem[key] for key in ("name", "tags", "gemType", "shape", "defaultInput", "naturalMaxLevel")},
        "effects": effects,
        "references": [{key: value for key, value in reference.items() if key != "where"}
                       for reference in gem["references"]],
    }
    return hashlib.sha256(json_bytes(meaning)).hexdigest()


def engine_stat_reads() -> dict[str, list[dict]]:
    """코드가 젬 데이터 키를 실제로 읽는 자리를 근거로 모은다(P4b-3 P3-1: 스탯 엔진과 메타·버프 core)."""
    reads: dict[str, list[dict]] = {}
    for rel_path in STAT_READ_SOURCES:
        source = (ROOT / rel_path).read_text(encoding="utf-8")
        keys = set()
        for pattern in STAT_READ_PATTERNS:
            keys.update(pattern.findall(source))
        for key in sorted(keys):
            reads.setdefault(key, []).append({"file": rel_path, "key": key})
    return reads


def _read_cached(path: Path, cache: dict[Path, str]) -> str:
    if path not in cache:
        cache[path] = path.read_text(encoding="utf-8")
    return cache[path]


def validate_test_spec(spec: Any, context: str, repo_root: Path, file_cache: dict[Path, str]) -> None:
    """gem-effects.json의 test 항목 형식과 저장소 내 실재 여부를 검사한다(결정 271)."""
    if isinstance(spec, str):
        specs = [spec]
    elif isinstance(spec, list) and spec and all(isinstance(item, str) for item in spec):
        specs = spec
    else:
        raise ValueError(f"{context}: test는 비어 있지 않은 문자열 또는 문자열 배열이어야 합니다 (현재: {spec!r})")
    resolved_root = repo_root.resolve()
    for item in specs:
        if item.startswith("pytest:"):
            rest = item.removeprefix("pytest:")
            if rest.count("::") != 1:
                raise ValueError(f"{context}: pytest 시험 형식 오류 ({item!r}, 기대: pytest:<경로>::<함수>)")
            rel_path, func_name = rest.split("::", 1)
            if not rel_path or not PYTEST_FUNC_NAME.fullmatch(func_name):
                raise ValueError(f"{context}: pytest 시험 형식 오류 ({item!r})")
            target = (resolved_root / rel_path).resolve()
            if not target.is_relative_to(resolved_root) or not target.is_file():
                raise ValueError(f"{context}: pytest 시험 파일을 찾지 못했습니다: {rel_path}")
            text = _read_cached(target, file_cache)
            if not re.search(rf"^\s*def\s+{re.escape(func_name)}\s*\(", text, re.MULTILINE):
                raise ValueError(f"{context}: {rel_path}에 def {func_name} 함수가 없습니다.")
        elif item.startswith("unit:"):
            rest = item.removeprefix("unit:")
            if rest.count("::") != 1:
                raise ValueError(f"{context}: unit 시험 형식 오류 ({item!r}, 기대: unit:plugin/tests/<파일>::<POE_TEST 이름>)")
            rel_path, test_name = rest.split("::", 1)
            if not rel_path.startswith("plugin/tests/") or not test_name.strip():
                raise ValueError(f"{context}: unit 시험 경로는 plugin/tests/ 아래이고 이름이 비어 있지 않아야 합니다 ({item!r})")
            tests_dir = (resolved_root / "plugin/tests").resolve()
            target = (resolved_root / rel_path).resolve()
            if not target.is_relative_to(tests_dir) or not target.is_file():
                raise ValueError(f"{context}: unit 시험 파일을 찾지 못했습니다: {rel_path}")
            text = _read_cached(target, file_cache)
            if not re.search(rf'\bPOE_TEST\(\s*"{re.escape(test_name)}"\s*\)', text):
                raise ValueError(f'{context}: {rel_path}에 POE_TEST("{test_name}")가 없습니다.')
        elif item.startswith("autotest:"):
            check_id = item.removeprefix("autotest:")
            if not AUTOTEST_ID.fullmatch(check_id):
                raise ValueError(f"{context}: autotest 확인 ID 형식 오류 ({item!r})")
            target = resolved_root / AUTOTEST_PATH
            if not target.is_file():
                raise ValueError(f"{context}: AutoTest 파일을 찾지 못했습니다: {AUTOTEST_PATH}")
            text = _read_cached(target, file_cache)
            if f'"{check_id}"' not in text:
                raise ValueError(f'{context}: {AUTOTEST_PATH}에 확인 ID "{check_id}"가 없습니다.')
        else:
            raise ValueError(
                f"{context}: 지원하지 않는 test 접두사입니다 ({item!r}). "
                "pytest:, unit:, autotest: 중 하나여야 합니다."
            )


def _validate_rule_body(
    rule: Any,
    context: str,
    stages: dict[str, str],
    repo_root: Path,
    file_cache: dict[Path, str],
) -> None:
    if not isinstance(rule, dict):
        raise ValueError(f"{context}: 규칙은 객체여야 합니다.")
    status = rule.get("status")
    if status not in SELECTION_STATUSES:
        raise ValueError(f"{context}: 알 수 없는 status {status!r} (허용: {SELECTION_STATUSES})")
    if status in ("notApplicable", "deferred"):
        reason = rule.get("reason")
        if not isinstance(reason, str) or not reason.strip():
            raise ValueError(f"{context}: status={status}에는 비어 있지 않은 reason이 필수입니다.")
        if "test" in rule:
            raise ValueError(f"{context}: status={status}에는 test를 적을 수 없습니다.")
    if status == "deferred":
        stage = rule.get("stage")
        if not isinstance(stage, str) or stage not in stages:
            raise ValueError(f"{context}: deferred stage {stage!r}가 stages에 정의되어 있지 않습니다.")
    if "gap" in rule:
        gap = rule["gap"]
        if not isinstance(gap, str) or not gap.strip():
            raise ValueError(f"{context}: gap은 비어 있지 않은 문자열이어야 합니다.")
    if "test" in rule:
        validate_test_spec(rule["test"], context, repo_root, file_cache)


def validate_effect_selection(
    selection: dict,
    catalog: dict[str, dict],
    repo_root: Path = ROOT,
) -> tuple[dict[str, dict], dict[tuple[str, str, int], dict], dict[tuple, dict]]:
    """gem-effects.json의 규칙·필드 완전성·낡은 규칙·시험 실재를 검사한다(결정 271·276)."""
    if not isinstance(selection, dict):
        raise ValueError("gem-effects.json의 최상위 값은 객체여야 합니다.")
    stages = selection.get("stages")
    if not isinstance(stages, dict) or not stages or not all(
        isinstance(k, str) and k.strip() and isinstance(v, str) and v.strip() for k, v in stages.items()
    ):
        raise ValueError("gem-effects.json의 stages는 비어 있지 않은 문자열 사전이어야 합니다.")

    file_cache: dict[Path, str] = {}

    level_fields = selection.get("levelFields")
    stat_set_fields = selection.get("statSetFields")
    keys_rules = selection.get("keys")
    stat_set_list = selection.get("statSets")
    effects_list = selection.get("effects")
    if not isinstance(level_fields, dict):
        raise ValueError("gem-effects.json의 levelFields는 객체여야 합니다.")
    if not isinstance(stat_set_fields, dict):
        raise ValueError("gem-effects.json의 statSetFields는 객체여야 합니다.")
    if not isinstance(keys_rules, dict):
        raise ValueError("gem-effects.json의 keys는 객체여야 합니다.")
    if not isinstance(stat_set_list, list):
        raise ValueError("gem-effects.json의 statSets는 배열이어야 합니다.")
    if not isinstance(effects_list, list):
        raise ValueError("gem-effects.json의 effects는 배열이어야 합니다.")

    for name, rule in level_fields.items():
        _validate_rule_body(rule, f"levelFields.{name}", stages, repo_root, file_cache)
    for name, rule in stat_set_fields.items():
        _validate_rule_body(rule, f"statSetFields.{name}", stages, repo_root, file_cache)
    for key, rule in keys_rules.items():
        _validate_rule_body(rule, f"keys.{key}", stages, repo_root, file_cache)

    # 카탈로그의 실제 효과·필드 수집
    actual_keys: set[str] = set()
    actual_stat_sets: set[tuple[str, str, int]] = set()
    actual_stat_effects: set[tuple[str, str, int, str]] = set()
    actual_missing_effects: set[tuple[str, str]] = set()

    for content_id, gem in catalog.items():
        for effect in gem["effects"]:
            granted_id = effect["grantedEffectId"]
            for level, row in effect["levels"].items():
                unknown_lvl = sorted(set(row) - set(level_fields))
                if unknown_lvl:
                    raise ValueError(
                        f"{content_id} ({granted_id} lv {level}): levelFields에 규칙이 없는 레벨 행 필드: {unknown_lvl}"
                    )
            for stat_set in effect["statSets"]:
                ss_index = stat_set["index"]
                unknown_ss = sorted(set(stat_set) - STRUCTURAL_STAT_SET_FIELDS - set(stat_set_fields))
                if unknown_ss:
                    raise ValueError(
                        f"{content_id} ({granted_id} statSet {ss_index}): "
                        f"statSetFields에 규칙이 없는 statSet 필드: {unknown_ss}"
                    )
                for level, ss_row in stat_set["levels"].items():
                    unknown_ss_lvl = sorted(set(ss_row) - STRUCTURAL_STAT_SET_LEVEL_FIELDS - set(level_fields))
                    if unknown_ss_lvl:
                        raise ValueError(
                            f"{content_id} ({granted_id} statSet {ss_index} lv {level}): "
                            f"levelFields에 규칙이 없는 statSet 레벨 행 필드: {unknown_ss_lvl}"
                        )
                ss_target = (content_id, granted_id, ss_index)
                keys = stat_keys(stat_set)
                if keys:
                    actual_stat_sets.add(ss_target)
                for key in keys:
                    actual_keys.add(key)
                    actual_stat_effects.add((content_id, granted_id, ss_index, key))
        for missing in gem["missingInSource"]:
            actual_missing_effects.add((content_id, missing["ref"]))

    stale_keys = sorted(set(keys_rules) - actual_keys)
    if stale_keys:
        raise ValueError(f"gem-effects.json keys에 완성표에 없는 낡은 규칙이 있습니다: {stale_keys}")

    stat_set_rules: dict[tuple[str, str, int], dict] = {}
    for index, rule in enumerate(stat_set_list):
        ctx = f"statSets[{index}]"
        _validate_rule_body(rule, ctx, stages, repo_root, file_cache)
        target = (rule.get("contentId"), rule.get("grantedEffectId"), rule.get("statSet"))
        if target not in actual_stat_sets:
            raise ValueError(f"{ctx}: 완성표에 없는 낡은 statSet 규칙입니다: {target}")
        if target in stat_set_rules:
            raise ValueError(f"{ctx}: 중복된 statSet 규칙입니다: {target}")
        stat_set_rules[target] = rule

    effect_rules: dict[tuple, dict] = {}
    for index, rule in enumerate(effects_list):
        ctx = f"effects[{index}]"
        _validate_rule_body(rule, ctx, stages, repo_root, file_cache)
        content_id = rule.get("contentId")
        if "ref" in rule:
            target = ("ref", content_id, rule["ref"])
            if (content_id, rule["ref"]) not in actual_missing_effects:
                raise ValueError(f"{ctx}: 완성표에 없는 낡은 원천 누락 효과 규칙입니다: {target}")
        elif all(field_name in rule for field_name in ("grantedEffectId", "statSet", "key")):
            target = ("stat", content_id, rule["grantedEffectId"], rule["statSet"], rule["key"])
            if (content_id, rule["grantedEffectId"], rule["statSet"], rule["key"]) not in actual_stat_effects:
                raise ValueError(f"{ctx}: 완성표에 없는 낡은 효과 규칙입니다: {target}")
        else:
            raise ValueError(f"{ctx}: effects 항목은 (contentId, ref) 또는 (contentId, grantedEffectId, statSet, key)를 가져야 합니다.")
        if target in effect_rules:
            raise ValueError(f"{ctx}: 중복된 효과 규칙입니다: {target}")
        effect_rules[target] = rule

    return keys_rules, stat_set_rules, effect_rules


def _resolve_status(rule: dict) -> str:
    selection_status = rule["status"]
    if selection_status in ("notApplicable", "deferred"):
        return selection_status
    if rule.get("test"):
        return "partial" if rule.get("gap") else "implemented"
    return "unsupported"


def effect_rows(
    gem: dict,
    engine_reads: dict,
    key_rules: dict[str, dict],
    stat_set_rules: dict[tuple[str, str, int], dict],
    effect_rules: dict[tuple, dict],
) -> tuple[list[dict], list[dict]]:
    rows = []
    blockers = []
    content_id = gem["contentId"]
    default_rule = {"status": "required"}
    for effect in gem["effects"]:
        granted_id = effect["grantedEffectId"]
        for stat_set in effect["statSets"]:
            ss_index = stat_set["index"]
            ss_rule = stat_set_rules.get((content_id, granted_id, ss_index))
            for key in stat_keys(stat_set):
                rule = (
                    effect_rules.get(("stat", content_id, granted_id, ss_index, key))
                    or ss_rule
                    or key_rules.get(key)
                    or default_rule
                )
                status = _resolve_status(rule)
                rows.append({
                    "grantedEffectId": granted_id,
                    "statSet": ss_index,
                    "key": key,
                    "status": status,
                    "reason": rule.get("reason"),
                    "stage": rule.get("stage"),
                    "test": rule.get("test"),
                    "gap": rule.get("gap"),
                    "evidence": {"reads": engine_reads.get(key, [])},
                })
                if rule["status"] == "required" and status not in ("implemented", "partial"):
                    blockers.append({"grantedEffectId": granted_id, "statSet": ss_index, "key": key})
    for missing in gem["missingInSource"]:
        rule = effect_rules.get(("ref", content_id, missing["ref"])) or default_rule
        status = _resolve_status(rule)
        rows.append({
            "ref": missing["ref"],
            "status": status,
            "reason": rule.get("reason", "원천 누락"),
            "stage": rule.get("stage"),
            "test": rule.get("test"),
            "gap": rule.get("gap"),
            "evidence": missing,
        })
        if rule["status"] == "required" and status not in ("implemented", "partial"):
            blockers.append({"ref": missing["ref"]})
    return rows, blockers


def report_cost(gem: dict) -> list[dict]:
    costs = []
    for effect in gem["effects"]:
        levels = effect["levels"]
        first, twentieth = levels["1"], levels.get("20", {})
        unavailable = "해당 없음"
        units = sorted({unit for level in levels.values() for unit in level.get("cost", {})})
        values = [{"unit": unit, "level1": first.get("cost", {}).get(unit, unavailable),
                   "level20": twentieth.get("cost", {}).get(unit, unavailable)} for unit in units]
        if any("spiritReservationFlat" in level for level in levels.values()):
            values.append({"unit": "Spirit 가산" if effect["support"] else "Spirit 예약",
                           "level1": first.get("spiritReservationFlat", unavailable),
                           "level20": twentieth.get("spiritReservationFlat", unavailable)})
        if effect["support"]:
            # PoB's MORE modifier represents a multiplier via a percent delta.
            values.append({"unit": "비용 배수 증감 (%)", "level1": first.get("manaMultiplier", 0),
                           "level20": twentieth.get("manaMultiplier", 0) if twentieth else unavailable})
        costs.append({"grantedEffectId": effect["grantedEffectId"],
                      "values": values or [{"unit": unavailable, "level1": unavailable, "level20": unavailable}]})
    return costs


def report_requirements(gem: dict) -> dict:
    levels = gem["effects"][0]["levels"]
    unavailable = "해당 없음"
    return {label: levels[level]["requirements"] if level in levels else unavailable
            for label, level in (("level1", "1"), ("level20", "20"))}


def report_row(
    gem: dict,
    row: dict,
    engine_reads: dict,
    key_rules: dict[str, dict],
    stat_set_rules: dict[tuple[str, str, int], dict],
    effect_rules: dict[tuple, dict],
) -> dict:
    effects, blockers = effect_rows(gem, engine_reads, key_rules, stat_set_rules, effect_rules)
    counts = Counter(effect["status"] for effect in effects)
    control = ({"reason": NO_INPUT[gem["shape"]]} if gem["defaultInput"] == "none"
               else {"default": gem["defaultInput"]})
    return {
        "contentId": gem["contentId"], "name": gem["nameKo"],
        "acquisition": {"dropCandidate": row["dropCandidate"], "readyDrop": row["dropCandidate"] and gem["ready"]},
        "form": row["form"], "input": control, "cost": report_cost(gem), "requirements": report_requirements(gem),
        "shape": gem["shape"],
        "effects": effects, "effectCounts": {status: counts[status] for status in STATUSES},
        "readyBlockers": blockers,
        "missingInSource": gem["missingInSource"], "ready": gem["ready"],
        "storage": {"inventory": "폼 아이템", "GENR": 1, "CORE": "v3 콘텐츠 ID", "GKEY": "v2 콘텐츠 ID"},
    }


def rebuild(
    raw: Path = DEFAULT_RAW,
    pob: Path = DEFAULT_POB,
    bundle: Path = BUNDLE_PATH,
    effects_path: Path = EFFECTS_PATH,
    accepted_changes_path: Path = ACCEPTED_CHANGES_PATH,
) -> dict[Path, bytes]:
    def load(path: Path, logical_path: Path) -> Any:
        contents = path.read_bytes()
        input_hashes[logical_path.relative_to(ROOT).as_posix()] = hashlib.sha256(contents).hexdigest()
        return json.loads(contents)

    input_hashes: dict[str, str] = {}
    raw_meta = json.loads((raw / "meta.json").read_bytes())
    if (raw_meta["game"], raw_meta["gameVersion"], raw_meta["pobVersion"]) != ("poe2", "0.5", "0.23.1"):
        raise ValueError("PoE2 0.5 raw pack from PoB 0.23.1 required")
    gems = {entry["key"]: entry for entry in load(raw / "gems.json", DEFAULT_RAW / "gems.json")}
    skills = {entry["key"]: entry for entry in load(raw / "skills.json", DEFAULT_RAW / "skills.json")["entries"]}
    core = load(CORE_PATH, CORE_PATH)
    rows = load(bundle, BUNDLE_PATH)
    selection = load(effects_path, EFFECTS_PATH)
    files = InputFiles(pob)
    manifest = ET.fromstring(files.read(Path("manifest.xml")))
    if manifest.find("Version").attrib["number"] != raw_meta["pobVersion"]:
        raise ValueError("PoB distribution and raw pack versions differ")
    manifest_hashes = {entry.attrib["name"].replace("\\", "/"): entry.attrib["sha1"]
                       for entry in manifest.findall("File") if "sha1" in entry.attrib}
    gems_lua = files.lua(Path(GEMS_FILE))
    files.read(Path("Modules/CalcTools.lua"))
    files.read(Path("Modules/Common.lua"))
    descriptions = StatDescriptions(files)
    engine_reads = engine_stat_reads()

    seen_ids: set[str] = set()
    for row in rows:
        content_id = row["contentId"]
        if not CONTENT_ID.fullmatch(content_id) or content_id in seen_ids:
            raise ValueError(f"Invalid or duplicate content ID: {content_id}")
        seen_ids.add(content_id)

    poe2_compiled: dict[str, dict] = {}
    for row in rows:
        if row.get("borrowedFrom") != "poe1-3.30":
            gem = compile_poe2_gem(row, gems[row["sourceKey"]], skills, gems_lua)
            gem.update(bundle_fields(row))
            poe2_compiled[row["contentId"]] = gem

    active_level_curve = extract_common_active_level_curve(poe2_compiled)

    catalog: dict[str, dict] = {}
    ids: dict[str, dict[str, list[str]]] = {"gem": {}, "sup": {}}
    for row in rows:
        content_id = row["contentId"]
        if row.get("borrowedFrom") == "poe1-3.30":
            gem = compile_borrowed_gem(row, core, active_level_curve)
            gem.update(bundle_fields(row))
        else:
            gem = poe2_compiled[content_id]
        validate_gem_levels_and_interpolation(gem)
        catalog[content_id] = gem
        ids[content_id.split(".", 1)[0]][content_id] = [gem["name"], fingerprint(gem, descriptions)]

    key_rules, stat_set_rules, effect_rules = validate_effect_selection(selection, catalog, ROOT)
    table = [
        report_row(catalog[row["contentId"]], row, engine_reads, key_rules, stat_set_rules, effect_rules)
        for row in rows
    ]

    for path, actual_hash in files.sha256.items():
        expected_hash = raw_meta["sourceSha256"].get(path)
        if expected_hash is not None and actual_hash != expected_hash:
            raise ValueError(f"PoB file differs from raw pack provenance: {path}")
    used_sources = {GEMS_FILE, *(effect["source"]["file"] for gem in catalog.values() for effect in gem["effects"])}
    source_hashes = {key: value for key, value in raw_meta["sourceSha256"].items() if key in used_sources}
    source_hashes.update(files.sha256)
    source_hashes.update(input_hashes)
    meta = {
        "schema": "skyrimpoe.gems", "schemaVersion": 1, "game": "poe2", "contentGeneration": 1,
        "gameVersion": raw_meta["gameVersion"], "pobVersion": raw_meta["pobVersion"],
        "extractorVersion": "compile_gems_poe2/1", "sourceSha256": dict(sorted(source_hashes.items())),
        "pobManifestSha1": {key: manifest_hashes[key] for key in sorted(source_hashes) if key in manifest_hashes},
    }
    report = {
        "contentGeneration": 1, "gameVersion": meta["gameVersion"], "pobVersion": meta["pobVersion"],
        "effectCounts": {status: sum(row["effectCounts"][status] for row in table) for status in STATUSES},
        "gems": table,
    }
    # 한 기준선 파일에서 gem·sup만 이 생성기가 맡는다. 트리 종류는 그대로 두고, 있던 젬 ID의 삭제·미등록 의미 변경은 거부한다.
    existing = json.loads(BASELINE_PATH.read_bytes())
    if existing.get("contentGeneration") != 1:
        raise ValueError(f"{BASELINE_PATH.relative_to(ROOT)} must be the generation-1 baseline")
    accepted_changes = load_accepted_changes(accepted_changes_path)
    baseline = merge_owned(existing, GEM_KINDS, ids, accepted_changes=accepted_changes)
    # Keep PoB skill prose available for fingerprints and compile-time evidence only.
    pack_gems = {
        content_id: {
            **gem,
            "effects": [
                {key: value for key, value in effect.items() if key != "description"}
                for effect in gem["effects"]
            ],
        }
        for content_id, gem in catalog.items()
    }
    pack = {"meta": meta, "gems": pack_gems}
    return {PACK_PATH: json_bytes(pack), REPORT_PATH: json_bytes(report, indent=2),
            BASELINE_PATH: baseline_bytes(baseline)}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--raw", type=Path, default=DEFAULT_RAW)
    parser.add_argument("--pob", type=Path, default=DEFAULT_POB)
    parser.add_argument("--check", action="store_true", help="Compare regenerated bytes with the checked-in files")
    args = parser.parse_args()
    try:
        for path, contents in rebuild(args.raw.resolve(), args.pob).items():
            if args.check:
                if contents != path.read_bytes():
                    raise ValueError(f"Regenerated file differs: {path.relative_to(ROOT)}")
            else:
                write_atomic(path, contents)
            print(f"{'Verified' if args.check else 'Wrote'} {path.relative_to(ROOT)} ({len(contents)} bytes)")
    except (OSError, ValueError, KeyError, ET.ParseError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
