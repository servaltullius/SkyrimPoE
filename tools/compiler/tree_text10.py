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
