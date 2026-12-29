"""Source-checked Korean displays for the pinned PoE2 1.0 passive tree."""

from __future__ import annotations

from collections import Counter, defaultdict
import re

from stat_text import game_display_text
from tree_game10 import ids, index, rid


def clean(text):
    return game_display_text(text.replace("•", ""))


def normalized(text):
    return clean(text).rstrip(".").casefold()


def descriptions(source):
    result = defaultdict(list)
    for section in re.split(r"(?m)^description[ \t]*\r?\n", source):
        header = re.match(r"\s*(\d+)\s+([^\r\n]+)", section)
        if not header:
            continue
        tags = header[2].split()
        if len(tags) != int(header[1]):
            raise ValueError("Invalid passive skill description header")
        parts = re.split(r'lang "([^"]+)"', section)
        korean = dict(zip(parts[1::2], parts[2::2], strict=True)).get("Korean", "")
        for tag in tags:
            result[tag].append((tags, parts[0], korean))
    return result


def literal(section):
    value, = re.findall(r'"([^"]+)"', section)
    return value


def split_lines(text):
    return [clean(s) for s in text.replace(r"\n", "\n").splitlines() if clean(s)]


def render(text, argument):
    value = text.replace("{0}", str(argument)).replace("<underline>", "").replace("{{", "").replace("}}", "")
    if "{" in value or "}" in value:
        raise ValueError("Invalid client string parameter")
    return clean(value)


def choice_text(tables, korean, descriptions_by_tag, groups, nodes):
    strings = index(tables.table("clientstrings"))
    strings_ko = index(tables.table("korean/clientstrings"))
    counts = Counter()
    sources = {}
    if 50098 in nodes:
        node = nodes[50098]
        grant = node["grantSkill"]
        code = "ItemDisplayGrantedSkillNoScaling"
        if node["stats"] != [render(strings[code]["Text"], grant["name"])]:
            raise ValueError("Unverified Waking Dream text")
        node["statsKo"] = [render(strings_ko[code]["Text"], grant["nameKo"])]
    for parent in groups:
        for option in nodes[parent]["choiceEffects"]:
            key = option["effectId"]
            passive = korean.passive[key]
            matches = {}

            def add(english, translated, origin):
                if normalized(english) in matches or not re.search("[가-힣]", translated):
                    raise ValueError(f"Ambiguous Korean choice display for {key}")
                matches[normalized(english)] = clean(translated), origin

            def client(code, arg, arg_ko):
                add(render(strings[code]["Text"], arg), render(strings_ko[code]["Text"], arg_ko), code)

            if grant := option.get("grantSkill"):
                client("ItemDisplayGrantedSkillNoScaling", grant["name"], grant["nameKo"])
            elif key == 15108:
                # Use the passive's own translated name. Its untyped foreign
                # row does not authorize creating an item or granting a skill.
                client("ItemDisplayGrantedItem", option["name"], option["nameKo"])
            elif parent == 16433:
                points = passive["SkillPointsGranted"]
                if points != 4 or option["grantPts"] != points:
                    raise ValueError(f"Invalid Path Seeker points at {key}")
                client("PassiveNodeGrantsPassivePoints", points, points)
                (tag,) = ids(passive["Stats"])
                (_, en, ko), = descriptions_by_tag[tag]
                selector = str(passive["Stat1Value"])
                for text, section in ((option["stats"][0], en), (option["statsKo"][0], ko)):
                    values = dict(re.findall(r'^\s*(\d+) "([^"]+)"', section, re.M))
                    if normalized(values[selector]) != normalized(text):
                        raise ValueError(f"Class start and display disagree at {key}")
            if parent in (15622, 52395):
                values = option["statValues"]
                for stat in values:
                    if parent == 52395 and not stat.startswith("can_only_spawn_"):
                        continue
                    (tags, en, ko), = descriptions_by_tag[stat]
                    if stat != tags[0]:
                        continue  # multi-stat template already handled under its first ID
                    fields = [values[tag] for tag in tags]
                    if not all(fields):
                        raise ValueError(f"Missing passive stat value for {key}")
                    add(literal(en).format(*fields), literal(ko).format(*fields), "passiveCsd/" + stat)
            origins = []
            for line, english in enumerate(option["stats"]):
                if normalized(english) in matches:
                    text, origin = matches.pop(normalized(english))
                    option["statsKo"][line] = text
                else:
                    origin = "base"
                if not re.search("[가-힣]", option["statsKo"][line]):
                    raise ValueError(f"No verified Korean choice display for {key} line {line + 1}")
                counts[origin.split("/")[0]] += 1
                origins.append(origin)
            if matches:
                raise ValueError(f"Unmatched Korean choice sources at {key}")
            sources[key] = origins
    return {"counts": dict(counts), "sources": sources}


def parent_text(tables, korean, templates, nodes):
    # A general CSD entry can contain multiple logical lines. Match the
    # complete source field before aligning the corresponding Korean lines.
    tag = "dummy_display_weaponmaster_warband"
    raw = tables.read("stat_descriptions.csd", extra=False).decode("utf-16")
    sections = re.split(r"(?m)^description[ \t]*\r?\n", raw)
    block, = (s for s in sections if re.match(rf"\s*1\s+{tag}\s", s))
    warband = descriptions("description\n" + block)
    origins = {}
    for key, source, stat in ((635, warband, tag), (15622, templates, "dummy_display_cadigans_forge")):
        (_, english, korean_section), = source[stat]
        en = split_lines(literal(english))
        ko = split_lines(literal(korean_section))
        if (stat not in ids(korean.passive[key]["Stats"]) or en != nodes[key]["stats"][:len(en)]
                or len(ko) != len(en) or not all(re.search("[가-힣]", line) for line in ko)):
            raise ValueError(f"Unverified choice parent display at {key}")
        nodes[key]["statsKo"][:len(ko)] = ko
        origins[key] = [stat] * len(ko)
    for key in (11312, 15622):
        parent = nodes[key]
        for pos, text in enumerate(parent["stats"]):
            if text != parent["statsKo"][pos]:
                continue
            values = set()
            for option in parent["choiceEffects"]:
                if option["stats"].count(text) != 1:
                    raise ValueError(f"Expected a common display at {key}")
                values.add(option["statsKo"][option["stats"].index(text)])
            parent["statsKo"][pos], = values
            origins.setdefault(key, []).append("commonChoiceLine")
    return origins


def keystone_text(tables, korean, descriptions_by_tag, nodes, kind):
    by_id = {row["Id"]: key for key, row in korean.passive.items()}

    def popups(prefix):
        rows = index(tables.table(prefix + "passivekeystonelist"), lambda row: by_id[rid(row["Passive"])])
        return {key: row["DisplayText"].strip("[]").split("|")[0] for key, row in rows.items()}

    keys = popups("")
    if keys != popups("korean/") or keys.keys() != {k for k, v in nodes.items() if v["k"] == kind}:
        raise ValueError("PoB and client keystone lists disagree")
    en, ko = index(tables.table("keywordpopups")), index(tables.table("korean/keywordpopups"))
    origins, counts = {}, Counter()
    for key, popup in sorted(keys.items()):
        node = nodes[key]
        tag, = ids(korean.passive[key]["Stats"])
        source = descriptions_by_tag.get(tag)
        translated = []
        if source:
            (_, english, korean_section), = source
            segments = split_lines(literal(english))
            if normalized(" ".join(segments)) != normalized(" ".join(node["stats"])):
                raise ValueError(f"Passive CSD does not match PoB at {key}")
            if korean_section:
                translated = split_lines(literal(korean_section))
                if len(translated) != len(segments):
                    raise ValueError(f"Keystone segment count differs at {key}")
                if len(node["stats"]) == 1:
                    translated = [" ".join(translated)]
                elif list(map(normalized, node["stats"])) != list(map(normalized, segments)):
                    raise ValueError(f"Keystone display order differs at {key}")
        english = list(map(normalized, split_lines(en[popup]["Definition"])))
        localized = split_lines(ko[popup]["Definition"])
        if len(english) != len(localized):
            raise ValueError(f"Popup segment count differs at {key}")
        lines = []
        for pos, text in enumerate(node["stats"]):
            if key == 55048 and pos == 0:
                # The Korean subject of Low Life differs from the other languages.
                origin, result = "subjectConflict", text
            elif translated:
                origin, result = "passiveCsd", translated[pos]
            elif english.count(normalized(text)) == 1:
                origin, result = "keywordPopup", localized[english.index(normalized(text))]
            else:
                origin, result = "unmatched", text
            if result != text and not re.search("[가-힣]", result):
                raise ValueError(f"Missing Korean keystone display at {key}")
            node["statsKo"][pos] = result
            lines.append(origin)
            counts[origin] += 1
        origins[key] = {"stat": tag, "popup": popup, "lines": lines}
    return {"counts": dict(counts), "sources": origins}


# 1.0 developer pack only. Keep English input and line counts intact. Match the
# whole line so a new value or condition cannot inherit an obsolete translation.
_GAMEPLAY_KO = {
    "Targets can be affected by two of your Shocks at the same time": "내가 건 감전 중 가장 강한 두 개가 함께 적용됨",
    "Totems you place grant Embankment Auras": (
        "4m 안에서 토템 종류별로 한 번씩 강화됨. 포격 쇠뇌는 스킬 속도 20% 증가, 공성 쇠뇌는 이동 불가 적에게 피해 25% 증폭, "
        "박격포는 피해의 25%를 추가 화염으로 획득, 충격파는 효과 범위 30% 증가, 선대 전사는 영광 획득 40% 증가, "
        "어둠의 우상은 지속 피해 40% 증가, 주문 토템은 치명타 확률 50% 증가"
    ),
    "Gain immunity to an Elemental Ailment if you have more socketed Support Gems of one colour than any other:":
        "장착한 보조 젬 중 한 색이 다른 두 색보다 각각 많으면 해당 상태 이상에 면역",
    "Red: Ignite": "빨간색은 점화 면역",
    "Green: Shock": "초록색은 감전 면역",
    "Blue: Chill": "파란색은 냉각 면역",
    "+10% to Chaos Resistance while you have a Totem": "토템이 있는 동안 카오스 저항 +10%",
    "Your Totems cannot die if they have been Summoned Recently": "토템이 설치된 뒤 4초 동안 죽지 않음",
    "+15 maximum Rage if you've used a Skill that Requires Glory in the past 20 seconds":
        "지난 20초 동안 영광이 필요한 스킬을 사용했으면 최대 격노 +15",
    "Gain 5 Rage on Melee Hit if you've spent a Frenzy Charge Recently":
        "최근 4초 동안 격분 충전을 소모했다면 근접 적중 시 격노 5 획득",
    "Skills can store up to double their maximum Glory": "스킬이 최대 영광의 두 배까지 저장 가능",
    "Consuming Glory grants you 3% increased Attack damage per Glory consumed for 6 seconds, up to 60%":
        "영광 소모 시 6초 동안 소모한 영광 1당 공격 피해 3% 증가, 최대 60%",
    "+1% to Maximum Elemental Resistances while you have a Totem": "토템이 있는 동안 모든 원소 저항 최대치 +1%",
    "+10% to Cold Resistance while you have a Totem": "토템이 있는 동안 냉기 저항 +10%",
    "+10% to Fire Resistance while you have a Totem": "토템이 있는 동안 화염 저항 +10%",
    "+10% to Lightning Resistance while you have a Totem": "토템이 있는 동안 번개 저항 +10%",
    "Gain 10% of Damage as Extra Lightning Damage while you have a Totem": "토템이 있는 동안 피해의 10%를 추가 번개 피해로 획득",
    "50% reduced duration of Shock inflicted on you while you have a Totem": "토템이 있는 동안 내가 받는 감전 지속시간 50% 감소",
    "Benefits from consuming Frenzy Charges for your Skills have 50% chance to be doubled":
        "스킬이 격분 충전을 소모하면 50% 확률로 충전 소모 효과를 두 배로 받음",
    "Enemies killed by your Melee Totems have a 10% chance to Explode, dealing 25% of their maximum Life as Fire Damage":
        "내 근접 토템이 처치한 적은 10% 확률로 폭발하여 자기 최대 생명력의 25%를 화염 피해로 줌",
    "4% increased Attack Speed while you have a Totem": "토템이 있는 동안 공격 속도 4% 증가",
    "Skills that have consumed a Frenzy Charge Gain 15% of Damage as Extra Lightning Damage":
        "격분 충전을 소모한 스킬이 피해의 15%를 추가 번개 피해로 획득",
    "50% reduced duration of Ignites inflicted on you while you have a Totem": "토템이 있는 동안 내가 받는 점화 지속시간 50% 감소",
    "Gain 10% of Damage as Extra Fire Damage while you have a Totem": "토템이 있는 동안 피해의 10%를 추가 화염 피해로 획득",
    "50% more Armour from Equipped Boots while you have a Totem": "토템이 있는 동안 장화에서 얻는 방어도 50% 증폭",
    "Hits against you have 50% reduced Critical Damage Bonus while you have a Totem":
        "토템이 있는 동안 내가 받는 치명타의 추가 피해 보너스 50% 감소",
    "25% of Armour also applies to Elemental Damage while you have a Totem": "토템이 있는 동안 원소 피격에도 방어도의 25% 적용",
    "Double the number of your Poisons that targets can be affected by at the same time":
        "한 대상에 내가 동시에 적용할 수 있는 중독 개수 두 배",
    "Skills that have consumed a Frenzy Charge Gain 15% of Damage as Extra Fire Damage":
        "격분 충전을 소모한 스킬이 피해의 15%를 추가 화염 피해로 획득",
    "Hit damage is taken from Mana before Life if your current Mana is higher than your current Life":
        "현재 마나가 현재 생명력보다 많으면 피격 피해를 마나에서 먼저 차감",
    "15% less maximum Life": "최대 생명력 15% 감폭",
    "10% chance for Enemies you Kill to Explode, dealing 100% of their maximum Life as Physical Damage":
        "직접 처치한 적이 10% 확률로 폭발하여 자기 최대 생명력의 100%를 주변에 물리 피해로 줌",
    "Chance is doubled against Undead and Demons": "언데드와 데이드라는 폭발 확률 두 배",
    "10% increased Poison Duration for each Poison you have inflicted Recently, up to a maximum of 100%":
        "최근 4초 동안 내가 유발한 중독 하나당 중독 지속시간 10% 증가, 최대 100%",
    "50% reduced duration of Chill inflicted on you while you have a Totem": "토템이 있는 동안 내가 받는 냉각 지속시간 50% 감소",
    "Gain 10% of Damage as Extra Cold Damage while you have a Totem": "토템이 있는 동안 피해의 10%를 추가 냉기 피해로 획득",
    "Attribute Passive Skills can instead grant 5% increased Damage": "능력치 대신 피해 5% 증가 선택 가능",
    "Attribute Passive Skills can instead grant 5% increased Armour, Evasion and Energy Shield":
        "능력치 대신 방어도·회피·에너지 보호막 각 5% 증가 선택 가능",
    "Attribute Passive Skills can instead grant 5% increased Cost Efficiency": "능력치 대신 소모 효율 5% 증가 선택 가능",
    "Gain 3 Rage when you summon a Totem": "토템 설치 성공 시 격노 3 획득",
    "Every Rage also grants 1% increased Totem Damage": "격노 1당 토템 피해 1% 증가",
    "Every Rage also grants 1% increased Totem Stun Buildup": "격노 1당 토템 기절 축적 1% 증가",
    "Skills that have consumed a Frenzy Charge Gain 15% of Damage as Extra Cold Damage":
        "격분 충전을 소모한 스킬이 피해의 15%를 추가 냉기 피해로 획득",
    "Every Third Slam skill that doesn't create Fissures which you use yourself causes 3 additional Aftershocks ahead and to each side of the initial area":
        "균열을 만들지 않는 강타를 직접 세 번 쓸 때마다 앞과 양옆에 여진 1회씩 발생",
    "Gain 3 Rage when you kill a Bleeding Enemy": "출혈 중인 적을 직접 처치하면 격노 3 획득",
    "Targets can be affected by two of your Chills at the same time": "내가 건 냉각 중 강한 두 개의 감속을 합산, 등급 보정 전 최대 70%",
    "Your Chills can Slow targets by up to a maximum of 35%": "각 냉각으로 최대 35% 감속",
    "25% less Magnitude of Chill you inflict": "냉각 강도 25% 감폭. 감폭 후 30% 미만은 적용되지 않음(강화하지 않은 얼음 지대 포함)",
    "Evasion Rating from Equipped Helmet, Gloves and Boots is doubled": "장착한 투구·장갑·장화에서 얻는 회피 두 배",
    "No Charge requirement for placing Totems": "토템 설치 시 마나와 충전이 필요 없음. 설치 뒤 토템의 스킬 비용은 유지",
    "Totems reserve 75 Spirit each": "토템 하나당 정신력 75 점유, 사라질 때 반환",
    "Totems only use Skills when you fire an Attack Projectile":
        "토템은 자동으로 공격하지 않음. 직접 활·쇠뇌를 쏠 때 준비된 토템마다 1회 공격",
    "Totems die 6 seconds after their Life is reduced to 0": "토템의 생명력이 0이 돼도 남은 지속시간 안에서 최대 6초 더 행동",
    "Enemies have an Accuracy Penalty against you based on Distance": "적이 4m 멀어질 때마다 나를 향한 정확도 10% 감소, 최대 30%",
    "Choose a culture from which to learn and unlock passive benefits": "세 문화 중 하나만 선택 가능. 바꾸려면 기존 선택을 먼저 회수",
    "Decimating Strike": "첫 일격이 적의 현재 생명력 5~30%를 추가 제거",
}


def gameplay_text(entry, support):
    """Apply checked gameplay wording without changing the parser's source lines."""
    if "statsKo" not in entry or not all(item["status"] == "full" for item in support):
        return
    for i, line in enumerate(entry.get("stats", ())):
        if line in _GAMEPLAY_KO:
            entry["statsKo"][i] = _GAMEPLAY_KO[line]
