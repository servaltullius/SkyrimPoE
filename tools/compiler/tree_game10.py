"""PoE2 1.0 tree joins. Only forward game-table references grant skills."""

from __future__ import annotations

from collections import Counter, defaultdict
from functools import cached_property
import hashlib
import json
from pathlib import Path
import re

from extract_tree_game10 import ALL_FILES, PROGRESSION, TABLES, verify_extra


EXPERIENCE_TYPE = "PoE2GemProgressionRegular"
FIXED_CHAOS = {
    63530: ("base_chaos_damage_can_ignite", "chaosCanIgnite"),
    48096: ("chaos_damage_can_freeze", "chaosCanFreeze"),
    53592: ("chaos_damage_can_shock", "chaosCanShock"),
}


def rid(link):
    return link["Id"] if link else None


def ids(link):
    return link["Ids"] if link else []


def index(rows, key=lambda row: row["Id"]):
    result = {}
    for row in rows:
        identifier = key(row)
        if not identifier or identifier in result:
            raise ValueError(f"Invalid or duplicate game row {identifier!r}")
        result[identifier] = row
    return result


def keyed(keys, values):
    result = dict(zip(keys, values, strict=True))
    if len(result) != len(keys):
        raise ValueError("Duplicate stat in skill data")
    return result


def stat_values(row):
    return {stat: row[f"Stat{i}Value"] for i, stat in enumerate(ids(row["Stats"]), 1)}


def level_rows(rows, reference, field, expected):
    groups = defaultdict(dict)
    for row in rows:
        identifier = rid(row[reference])
        if identifier not in expected:
            continue
        level = row[field]
        if type(level) is not int or level in groups[identifier]:
            raise ValueError(f"Invalid or duplicate level {identifier}/{level}")
        groups[identifier][level] = row
    for identifier in expected:
        if groups[identifier].keys() != set(range(1, 41)):
            raise ValueError(f"Expected levels 1 through 40 for {identifier}")
    return {key: [group[level] for level in range(1, 41)] for key, group in groups.items()}


def activation(active):
    types = ids(active["ActiveSkillTypes"])
    if active["IsManuallyCasted"]:
        return "manual"
    if {"InbuiltTrigger", "Triggered"} <= set(types):
        return "builtIn"
    if {"Persistent", "OngoingSkill"} <= set(types):
        return "persistent"
    raise ValueError(f"Unknown activation for {active['Id']}")


# One explanation goes to the choice dialog, the selected node and the skill panel.
DEFERRED_REASON = {
    635: "선택한 군벌의 경로만 열립니다. 무기 투척·회수와 후속 효과는 아직 지원하지 않습니다.",
    11312: "은신·음영과 튕겨내기 연동을 아직 지원하지 않습니다.",
    15622: "직접 사용하는 룬 스킬과 연결된 효과는 아직 적용되지 않습니다.",
    18158: "계약의 자원 소모와 범위 효과를 아직 지원하지 않습니다.",
    36189: "현재 팩에는 이 효과에 필요한 깃발을 설치하는 스킬이 없습니다.",
    42151: "토템 및 보초 효과를 아직 지원하지 않습니다.",
    57141: "현재 팩에서는 마나 플라스크 충전을 소모할 수 없습니다.",
}


# Decision 453. These short notes are authored for the in-game panel. Keep the
# client text only in the original tables; hash each language to detect drift.
GRANT_HELP = {
    "IntoTheBreachPlayer": "주변에 차율라의 화염이 나타납니다. 붉은색은 생명력을, 푸른색은 마나를 흡수하고 보라색은 카오스 피해를 더합니다.",
    "RedbladeForgePlayer": "투척 지점에서 벼림을 얻습니다. 타격으로 벼림을 쓰거나 강타로 용암을 일으킵니다.",
    "MutewindTempestPlayer": "무기를 던져 얼음 폭풍을 만듭니다. 투사체와 강타에 각각 반응합니다.",
    "BrinerotConduitPlayer": "무기를 던져 도관을 세웁니다. 타격은 도관을 깨우고 투사체는 연쇄 번개를 일으킵니다.",
    "IntoTheShadowsPlayer": "피격 시 은신하면서 음영을 남기고 주변 적의 감지를 방해합니다.",
    "AscendancyLeylinesPlayer": "지맥에 서 있는 동안 룬 수호를 피해 보너스로 바꿉니다.",
    "AscendancyMetaRemnantsOfKalguurPlayer": "적을 처치하거나 움직이지 못하게 만들면 룬 수호를 채울 기회가 생깁니다.",
    "AscendancyConductiveRunesPlayer": "룬 수호를 내고 앞쪽에 룬을 깝니다. 무장된 룬이 터지면 전기 처형을 축적합니다.",
    "AscendancyFragmentsOfThePastPlayer": "룬 수호를 써서 화산을 일으킵니다. 첫 분출에 얼음 파편이 따라옵니다.",
    "CovenantOfBeidatPlayer": "언데드를 희생하고 마나를 소모합니다. 영역 안에서 주문이 강해지고 처치로 마나를 얻습니다.",
    "CovenantOfGhorrPlayer": "생명력을 소모해 위축을 퍼뜨립니다. 영역 안에서 지속 피해와 처치 시 생명력 회복을 얻습니다.",
    "CovenantOfKtashPlayer": "보호막 소모와 재충전 중단을 감수하고 영역 내 소환수와 동료를 강화합니다.",
    "WeaponmasterTriggeredBladePillarPlayer": "강타 위치에 칼날이 솟습니다. 연쇄 번개로 충전한 칼날은 직접 번개를 쏩니다.",
    "WeaponmasterBloodLossReservationPlayer": "켜면 물리 명중으로 잃은 체력의 20%가 혈액상실로 쌓입니다. 직접 명중으로 처치하면 누적량 일부를 흡수합니다.",
    "SandDiskPlayer": "강한 기절을 일으킨 위치에 원반이 생깁니다. 원반은 제자리에서 커지며 주변 적을 여러 번 공격합니다.",
    "CulturalBannerMarakethPlayer": "깃발 주변의 와류가 적을 느리게 하고 시야를 가립니다. 경계를 넘으면 와류가 무너집니다.",
    "CulturalBannerKaruiPlayer": "깃발이 만든 돌출물을 함성으로 깨뜨려 주변 적을 강타하고 동료를 돕습니다.",
    "CulturalBannerVaalPlayer": "깃발이 만든 지대는 적에게 지속 피해를 주고 진입한 동료를 잠시 강화합니다.",
    "CulturalBannerEzomytePlayer": "연결한 저주를 깃발 주변의 적에게 겁니다.",
    "CulturalBannerKalguurPlayer": "적이 가까워지면 깃발의 룬이 터집니다. 적에게 전기 처형이 쌓이고 동료는 강화됩니다.",
    "IzarosPrototypePlayer": "토템이 덫의 접촉 발동을 멈춥니다. 대신 주기적인 파동으로 발동하고 다시 무장합니다.",
    "CadigansMasterworkPlayer": "함께 다니는 보초가 지역을 옮길 때마다 룬 효과를 새로 뽑습니다.",
    "ExplosiveConcoctionPlayer": "마나 플라스크를 소모하는 화염 공격입니다. 이미 불붙은 적에게 추가 폭발을 일으킵니다.",
    "ShatteringConcoctionPlayer": "마나 플라스크를 소모해 적 무리에 냉기 피해와 노출을 줍니다.",
    "FulminatingConcoctionPlayer": "마나 플라스크를 소모해 넓은 범위에 번개 피해를 주고 감전을 노립니다.",
    "AcidicConcoctionPlayer": "마나 플라스크를 소모하는 물리 공격입니다. 중독된 적을 맞히면 가스가 남습니다.",
    "BleedingConcoctionPlayer": "마나 플라스크를 소모하는 물리 공격입니다. 적에게 걸린 출혈을 가중합니다.",
}


def skill_descriptions(en, ko):
    if (en["Id"] != ko["Id"] or en["ActiveSkillTypes"] != ko["ActiveSkillTypes"]
            or en["IsManuallyCasted"] != ko["IsManuallyCasted"]
            or not re.search("[A-Za-z]", en["Description"] or "")
            or not re.search("[가-힣]", ko["Description"] or "")):
        raise ValueError(f"Inconsistent bilingual skill descriptions for {en['Id']}")
    return {"descriptionSha256": {lang: hashlib.sha256(row["Description"].encode()).hexdigest()
                                  for lang, row in (("en", en), ("ko", ko))}}


def skill_progression(types, levels, sockets, costs, required_costs):
    """Both vectors are indexed by natural gem level minus one. Stat rows extend to level 40."""
    if EXPERIENCE_TYPE not in index(types):
        raise ValueError(f"Missing skill progression type {EXPERIENCE_TYPE}")
    levels = index((row for row in levels if rid(row["ItemExperienceType"]) == EXPERIENCE_TYPE),
                   lambda row: row["ItemCurrentLevel"])
    if any(type(i) is not int for i in levels) or levels.keys() != set(range(1, 21)):
        raise ValueError("Expected gem progression levels 1 through 20")
    requirements = [levels[i]["Level"] for i in range(1, 21)]
    if (any(type(value) is not int for value in requirements) or requirements[0] != 0
            or any(a >= b for a, b in zip(requirements, requirements[1:]))):
        raise ValueError("Invalid skill level requirements")
    steps = index(sockets, lambda row: row["Level"])
    if (any(type(i) is not int for i in steps) or sorted(steps) != [1, 10, 15, 20]
            or any(type(row["Sockets"]) is not int for row in steps.values())
            or [steps[i]["Sockets"] for i in sorted(steps)] != [2, 3, 4, 5]):
        raise ValueError("Invalid granted skill socket progression")
    counts = [steps[max(k for k in steps if k <= i)]["Sockets"] for i in range(1, 21)]
    divisors = {}
    for name, row in index(costs).items():
        rate = name.endswith("PerMinute")
        if (row["PerMinute"] is not rate or type(row["Divisor"]) is not int
                or row["Divisor"] != (60 if rate else 1)):
            raise ValueError(f"Invalid cost divisor for {name}")
        divisors[name] = row["Divisor"]
    if not required_costs <= divisors.keys():
        raise ValueError(f"Missing skill cost types: {sorted(required_costs - divisors.keys())}")
    return {"levelRequirements": requirements, "socketCounts": counts, "costDivisors": divisors}


def set_ids(effect):
    return [rid(effect["StatSet"]), *ids(effect["AdditionalStatSets"])]


def effect_level(row, costs):
    if len(row["CostAmounts"]) != len(costs):
        raise ValueError(f"Missing cost for {rid(row['GrantedEffect'])} at {row['Level']}")
    return {
        "level": row["Level"], "actorLevel": row["ActorLevel"], "costAmounts": row["CostAmounts"],
        "costMultiplier": row["CostMultiplier"], "reservation": row["Reservation"],
        "reservationMultiplier": row["ReservationMultiplier"], "storedUses": row["StoredUses"],
        "cooldown": row["Cooldown"], "cooldownGroup": row["CooldownGroup"],
        "cooldownBypassType": row["CooldownBypassType"]["RowIndex"],
        "attackSpeedMultiplier": row["AttackSpeedMultiplier"], "attackTime": row["AttackTime"],
    }


def stat_level(row, owners):
    if not owners.issubset(ids(row["GrantedEffects"])):
        raise ValueError(f"Missing effect reference at {rid(row['StatSet'])}/{row['GemLevel']}")
    floats = keyed(ids(row["FloatStats"]), row["FloatStatsValues"])
    added = keyed(ids(row["AdditionalStats"]), row["AdditionalStatsValues"])
    bases = ids(row["InterpolationBases"])
    interp = ids(row["StatInterpolations"])
    if (len(floats) != len(bases) or len(floats) != len(row["BaseResolvedValues"])
            or len(interp) != len(floats) + len(added)):
        raise ValueError(f"Missing interpolation data at {rid(row['StatSet'])}/{row['GemLevel']}")
    return {
        "level": row["GemLevel"], "actorLevel": row["ActorLevel"], "baseMultiplier": row["BaseMultiplier"],
        "spellCritChance": row["SpellCritChance"], "attackCritChance": row["AttackCritChance"],
        "additionalStats": added, "floatStats": floats, "baseResolvedValues": row["BaseResolvedValues"],
        # Explicit key order survives JSON consumers that sort object keys.
        "floatStatIds": list(floats), "additionalStatIds": list(added),
        "interpolationBases": bases, "statInterpolations": interp,
    }


class GameTables:
    def __init__(self, game: Path, extra: Path, meta: dict):
        self.base = json.loads((game / "extract-manifest.json").read_bytes())
        verify_extra(extra, self.base)
        self.game, self.extra = game, extra
        self.hashes = meta["sourceSha256"]

    def read(self, name, *, extra):
        data = ((self.extra if extra else self.game) / name).read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        if (ALL_FILES if extra else self.base["files"]).get(name) != digest:
            raise ValueError(f"Unverified game input: {name}")
        if extra:
            logical = "treeGame10/" + name
        elif name.startswith("tables/"):
            locale = "ko" if "/korean/" in name else "en"
            logical = f"ggpk/{locale}/{Path(name).name}"
        else:
            logical = f"ggpk/{name}"
        if self.hashes.setdefault(logical, digest) != digest:
            raise ValueError(f"Game input changed during compilation: {logical}")
        return data

    def table(self, name):
        path = f"tables/data/balance/{name}.datc64.json"
        if name in PROGRESSION:
            return json.loads(self.read("progression/" + path, extra=True))
        return json.loads(self.read(path, extra=name in TABLES))

    def csd(self, name):
        return self.read(f"{name}.csd", extra=True).decode("utf-16")

    @cached_property
    def items(self):
        return index(self.table("baseitemtypes"))

    @cached_property
    def items_ko(self):
        return index(self.table("korean/baseitemtypes"))

    def item_review(self, korean):
        """An untyped row with a matching name is only a candidate, never a grant."""
        row = korean.passive[15108]
        review = {"effectId": 15108, "status": "unconfirmed", "grant": False}
        ref = row.get("unknown_25")
        if not ref or ref.get("TableName") or ref != korean.passive_ko[row["Id"]].get("unknown_25"):
            return review
        position = ref["RowIndex"]
        if type(position) is not int or not 0 <= position < min(len(self.items), len(self.items_ko)):
            return review
        item = list(self.items)[position]
        if (list(self.items_ko)[position] == item and self.items[item]["Name"] == row["Name"]
                and self.items_ko[item]["Name"] == korean.passive_ko[row["Id"]]["Name"]):
            review.update(untypedRow=position, candidateBaseItem=item)
        return review

    def check_variants(self, nodes, passive, hubs):
        """Hubs list the options of a choice that the client connects in the graph instead."""
        types = index(self.table("passiveskillvarianttypes"))
        by_id = {row["Id"]: graph for graph, row in passive.items()}
        ordered = defaultdict(list)
        for row in self.table("passiveskillvariants"):
            kind = rid(row["Type"])
            if kind not in types:
                raise ValueError(f"Invalid passive variant type {kind}")
            ordered[kind].append(by_id[rid(row["Variant"])])
        inherited = set(re.findall(r"(?m)^no_description (\S+)",
                                   self.csd("passive_skill_variant_stat_descriptions")))
        seen, groups = set(), {}
        for key, node in nodes.items():
            base = passive[key]
            kind = rid(base["VariantType"])
            if key in hubs:
                kind = f"PassiveSkills/{base['Id']}"
                ordered[kind] = hubs[key]
            if not kind:
                continue
            if base["IsNotable"]:
                choices = [option["effectId"] for option in node["choiceEffects"]]
                shared = stat_values(base).keys() & inherited
                for effect_id in choices:
                    values = stat_values(passive[effect_id])
                    if (values.keys() & inherited != shared or
                            any(values[tag] != stat_values(base)[tag] for tag in shared)):
                        raise ValueError(f"Inconsistent parent and choice stats at {key}/{effect_id}")
                seen.update(shared)
                groups[key] = {"variantType": kind, "order": choices, "repeatedStats": sorted(shared)}
            else:
                choices = [option["id"] for option in node["attrOptions"]]
            if not choices or ordered[kind] != choices:
                raise ValueError(f"Passive variant order or membership differs at {key}")
        if (len(groups) != 15 or sum(len(group["order"]) for group in groups.values()) != 47
                or seen != inherited or len(inherited) != 7):
            raise ValueError("Incomplete variant groups")
        return groups

    def connect_skills(self, nodes, passive, groups):
        gems = index(self.table("skillgems"), lambda row: rid(row["BaseItemType"]))
        gem_effects = index(self.table("gemeffects"))
        granted = index(self.table("grantedeffects"))
        active = index(self.table("activeskills"))
        active_ko = index(self.table("korean/activeskills"))

        def read_grant(key, row):
            item = rid(rid(row["GrantedSkill"]))
            if not item:
                return None
            gem = gems[item]
            if rid(gem["ItemExperienceType"]) != EXPERIENCE_TYPE or gem["MinLevelReq"] != 1:
                raise ValueError(f"Unexpected granted skill progression for {item}")
            gem_effect, = ids(gem["GemEffects"])
            source = gem_effects[gem_effect]
            effect = rid(source["GrantedEffect"])
            act = rid(granted[effect]["ActiveSkill"])
            skill = active[act]
            name, ko = self.items[item]["Name"], self.items_ko[item]["Name"]
            if (name.casefold() != skill["DisplayedName"].casefold() or ko != active_ko[act]["DisplayedName"]
                    or not re.search("[가-힣]", ko)):
                raise ValueError(f"Granted skill names disagree for {item}")
            if key == 11312 and rid(rid(passive[key]["GrantedSkill"])) != item:
                raise ValueError("Into the Shadows choice differs from parent grant")
            # The ActiveSkills reverse link can point at a different skill
            # (Izaro's Prototype). Never substitute that ID for the grant.
            return {
                "id": effect, "name": name, "nameKo": ko, "active": act, "activation": activation(skill),
                **skill_descriptions(skill, active_ko[act]), "descriptionKo": GRANT_HELP[effect],
                "gem": item, "gemEffect": gem_effect, "gemType": rid(gem["GemType"]),
                "additional": ids(source["AdditionalGrantedEffects"]), "statSets": set_ids(granted[effect]),
                "tags": ids(source["GemTags"]), "weaponRequirement": rid(skill["WeaponRequirements"]),
                "requirements": [gem[attr + "RequirementPercent"] for attr in ("Strength", "Dexterity", "Intelligence")],
            }

        primary, additional = {}, set()
        count = 0
        for key in groups:
            for option in nodes[key]["choiceEffects"]:
                row = passive[option["effectId"]]
                option["statValues"] = stat_values(row)
                option["deferred"] = not (key in (16433, 60287, 3781, 42416, 57008, 52121, 52395)
                                          or (key == 15622 and option["effectId"] in (53147, 51605))
                                          or (key == 30726 and option["effectId"] in (52303, 49529, 19496)))
                if option["deferred"]:
                    option["deferredReason"] = (
                        "지급 대상과 회수 규칙이 확인되지 않아 아이템을 지급하지 않습니다."
                        if (key, option["effectId"]) == (42151, 15108) else DEFERRED_REASON[key]
                    )
                if key == 52121:
                    option["gloryRequirementNote"] = "현재 팩에는 영광을 요구하는 스킬이 없습니다. 두 피해 조건은 적용됩니다."
                grant = read_grant(key, row)
                if not grant:
                    continue
                effect = grant["id"]
                if primary.setdefault(effect, grant) != grant:
                    raise ValueError(f"Conflicting grants for {effect}")
                option["grantSkill"] = grant
                additional.update(grant["additional"])
                count += 1
        if (count != 27 or len(additional) != 13 or primary.keys() & additional or
                Counter(x["activation"] for x in primary.values()) != {"manual": 14, "persistent": 9, "builtIn": 3}):
            raise ValueError("Unexpected skill grants")
        # Lucid Dreaming modifies a skill that belongs to Waking Dream, even without a colour choice.
        breach = read_grant(50098, passive[50098])
        if (not breach or breach["id"] != "IntoTheBreachPlayer" or breach["activation"] != "persistent"
                or breach["additional"] or breach["id"] in primary or breach["id"] in additional):
            raise ValueError("Unexpected Waking Dream grant")
        nodes[50098]["grantSkill"] = breach
        return self.skill_data(primary.keys() | additional | {breach["id"]}, granted, active)

    def skill_data(self, grants, granted, active):
        costs = level_rows(self.table("grantedeffectsperlevel"), "GrantedEffect", "Level", grants)
        owners = defaultdict(set)
        effects = {}
        for key in sorted(grants):
            row = granted[key]
            for stat_set in set_ids(row):
                owners[stat_set].add(key)
            cost_types = ids(row["CostTypes"])
            act = rid(row["ActiveSkill"])
            effects[key] = {
                "active": act, "isSupport": row["IsSupport"], "statSets": set_ids(row),
                "activeTypes": ids(active[act]["ActiveSkillTypes"]) if act else [],
                "allowedTypes": ids(row["AllowedActiveSkillTypes"]), "addedTypes": ids(row["AddedActiveSkillTypes"]),
                "excludedTypes": ids(row["ExcludedActiveSkillTypes"]),
                "castTime": row["CastTime"], "costTypes": cost_types,
                "levels": [effect_level(level, cost_types) for level in costs[key]],
            }
        if len(owners) != 49:
            raise ValueError("Unexpected skill stat sets")
        stats = index(self.table("grantedeffectstatsets"))
        rows = level_rows(self.table("grantedeffectstatsetsperlevel"), "StatSet", "GemLevel", owners)
        stat_sets = {}
        for key in sorted(owners):
            row = stats[key]
            stat_sets[key] = {
                "constants": keyed(ids(row["ConstantStats"]), row["ConstantStatsValues"]),
                "implicit": ids(row["ImplicitStats"]), "ignored": ids(row["IgnoredStats"]),
                "label": rid(row["Label"]), "baseEffectiveness": row["BaseEffectiveness"],
                "incrementalEffectiveness": row["IncrementalEffectiveness"],
                "damageIncrementalEffectiveness": row["DamageIncrementalEffectiveness"],
                "useSetAttackMulti": row["UseSetAttackMulti"],
                "levels": [stat_level(level, owners[key]) for level in rows[key]],
            }
        progression = skill_progression(
            self.table("itemexperiencetypes"), self.table("itemexperienceperlevel"),
            self.table("grantedskillsocketnumbers"), self.table("costtypes"),
            {cost for effect in effects.values() for cost in effect["costTypes"]})
        return {"effects": effects, "statSets": stat_sets, **progression}
