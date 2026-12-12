"""Compare two PoE2 raw packs by source key and meaning."""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from decimal import Decimal
from fractions import Fraction
from fnmatch import fnmatchcase
import json
from pathlib import Path
import re
import sys

if __package__ in ("", None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from adopted import build_adopted, migration_input, name_stem, numbered_values
from extract import json_bytes, write_atomic
from luadata import field, table_array, table_fields


CLASSES = ("added", "removed", "unchanged", "numericChange", "semanticReview", "meaningChange", "layoutChange")
PRIORITY = ("meaningChange", "semanticReview", "numericChange", "layoutChange")
TREE_LAYOUT = frozenset(("x", "y", "group", "orbit", "orbitIndex", "$connectionOrbits"))
# Art and flavour text: neither the tree compiler nor the plugin reads them, so they rebuild like layout.
TREE_DISPLAY = frozenset(("icon", "activeEffectImage", "nodeOverlay", "connectionArt", "flavourText"))
LAYOUT_FIELDS = {"tree": TREE_LAYOUT | TREE_DISPLAY, "ascendancies": frozenset(("background",))}
IDENTITY_FIELDS = frozenset(("connections", "statOrder", "weightKey", "tags", "grantedEffectId"))
IDENTITY_PATHS = {
    "classes": (("integerId",),),
    "tree": (("skill",), ("unlockConstraint",), ("options", "*", "id"), ("options", "$array", "*", "id"),
             ("options", "*", "effectId"), ("options", "$array", "*", "effectId")),
}
KINDS = ("gems", "skills", "tree", "bases", "mods", "uniques", "misc", "essences")
OPTIONAL_KINDS = ("questRewards", "ko")
_STAT_NUMBER = re.compile(r"[0-9]+(?:\.[0-9]+)?|(?<![0-9])\.[0-9]+")
_PROTECTED_STAT = re.compile(r"\{[^}]*\}|\^x[0-9a-fA-F]{6}|\^[0-9]|(" + _STAT_NUMBER.pattern + ")")
IMPLICIT_COUNT = re.compile(r"Implicits: [0-9]+")
PASSIVE_POINTS = re.compile(r"Grants ([0-9]+) Passive Skill Points?")
CONSTANT_CAP_RULES = tuple(
    ((pattern,), "constantCap")
    for pattern in ("*[Mm]ax*", "*[Ll]imit*", "*allowed*", "*number_of*", "*_cap", "*StartLevel*")
)

# Keys are comparison kind and, where the rule only applies to one entry, its raw key.
SEMANTIC_RULES = {
    ("mods", None): (
        (("weightVal", "$array", "*"), "spawnWeightZero"),
        (("level",), "itemLevelRequirement"),
    ),
    ("gems", None): (
        (("reqStr",), "attributeRequirement"),
        (("reqDex",), "attributeRequirement"),
        (("reqInt",), "attributeRequirement"),
        (("Tier",), "gemTier"),
        (("naturalMaxLevel",), "gemMaxLevel"),
    ),
    ("skills", None): (
        (("levels", "*", "levelRequirement"), "levelRequirement"),
        (("levels", "*", "*[Rr]eservation*"), "reservation"),
        (("levels", "*", "storedUses"), "storedUses"),
    ),
    ("bases", None): (
        (("req", "*"), "baseRequirement"),
        (("socketLimit",), "baseCap"),
        (("charmLimit",), "baseCap"),
        (("spirit",), "baseCap"),
        (("charm", "chargesMax"), "baseCap"),
        (("flask", "chargesMax"), "baseCap"),
    ),
    ("essences", None): ((("tierLevel",), "essenceTier"),),
    ("misc", "characterConstants"): CONSTANT_CAP_RULES,
    ("misc", "gameConstants"): CONSTANT_CAP_RULES,
    ("misc", "monsterConstants"): CONSTANT_CAP_RULES,
    ("classes", None): (
        (("base_str",), "classBaseAttribute"),
        (("base_dex",), "classBaseAttribute"),
        (("base_int",), "classBaseAttribute"),
    ),
    ("questRewards", None): ((("questPoints",), "questPoints"),),
}
STAT_RULES = {
    # PoB writes node stats as explicit integer keys ([1] = "..."); an array form is also accepted.
    "tree": (
        (("stats", "*"), "passivePoints"),
        (("stats", "$array", "*"), "passivePoints"),
        # Attribute-choice and other variant nodes carry their own stat lines under options.
        (("options", "*", "stats", "*"), "passivePoints"),
        (("options", "*", "stats", "$array", "*"), "passivePoints"),
    ),
    "mods": (
        (("$array", "*"), "affixRange"),
        (("tradeHashes", "*", "$array", "*"), "affixRange"),
    ),
    "ModRunes": (
        (("*", "$array", "*"), "affixRange"),
        (("*", "tradeHashes", "*", "$array", "*"), "affixRange"),
    ),
    "uniques": (((), "uniqueRange"),),
    "questRewards": (
        (("Stat",), "questReward"),
        (("Options", "$array", "*"), "questReward"),
        (("Options", int), "questReward"),
    ),
    "ko": (((), "numericChange"),),
}
POSITIONAL_VALUES = {("tree", ("stats",)), ("tree", ("stats", "$array")), ("mods", ("weightVal", "$array"))}


def path_matches(path, pattern):
    return len(pattern) == len(path) and all(
        type(label) is int if part is int else fnmatchcase(str(label), part)
        for label, part in zip(path, pattern)
    )


def rule_at(path, rules):
    for pattern, rule in rules:
        if path_matches(path, pattern):
            return rule
    return None


def stat_shape(line: str) -> str:
    return _STAT_NUMBER.sub("#", " ".join(line.split()))


def comparison_stat_shape(text, kind):
    if kind == "tree":
        return stat_shape(text)
    unique = kind == "uniques"
    lines = text.split("\n") if unique else [text]
    result = []
    for line in lines:
        normalized = " ".join(line.split())
        if not (unique and IMPLICIT_COUNT.fullmatch(normalized)):
            normalized = _PROTECTED_STAT.sub(lambda match: "#" if match[1] else match[0], normalized)
        result.append(normalized)
    return "\n".join(result)


def number_value(value):
    if type(value) in (int, float):
        return Decimal(str(value))
    if isinstance(value, dict) and "$number" in value:
        spelling = value["$number"].lower()
        if not spelling.lstrip("-").startswith("0x"):
            return Decimal(spelling)
        mantissa, _, exponent = spelling.lstrip("-")[2:].partition("p")
        whole, _, fractional = mantissa.partition(".")
        scaled = Fraction(int(whole + fractional, 16), 16 ** len(fractional))
        return (-scaled if spelling.startswith("-") else scaled) * Fraction(2) ** int(exponent or 0)
    return None


def atomic(value):
    numeric = number_value(value)
    if numeric is not None:
        return ("number", numeric)
    return (type(value).__name__, value)


def branches(value):
    """Return children with their identity, displayed label, raw label and value."""
    if isinstance(value, list):
        return "array", [(index, str(index), index, child) for index, child in enumerate(value, 1)]
    if isinstance(value, dict):
        if "$table" in value:
            children = []
            if table_array(value):
                children.append((("array",), "$array", "$array", table_array(value)))
            occurrences = Counter()
            for key, child in table_fields(value):
                identity = fingerprint(key, False)
                occurrences[identity] += 1
                position = occurrences[identity]
                label = display_key(key)
                rule_label = key if type(key) is int else label
                display_label = f"{label}#{position}" if position > 1 else label
                children.append(((identity, position), display_label, rule_label, child))
            return "table", children
        if "$number" not in value:
            keys = sorted(key for key in value if key != "line" or "$function" not in value)
            return "object", [(key, key, key, value[key]) for key in keys]
    return None, ()


def identity_field(kind, path):
    label = path[-1]
    return (isinstance(label, str) and (
        label in IDENTITY_FIELDS or label.startswith(("additionalStatSet", "additionalGrantedEffectId"))
    )) or any(path_matches(path, pattern) for pattern in IDENTITY_PATHS.get(kind, ()))


def layout_field(kind, path):
    if kind == "tree" and path[:1] == ("options",):
        path = path[3:] if path[1:2] == ("$array",) else path[2:]
    return len(path) == 1 and path[0] in LAYOUT_FIELDS[kind]


def fingerprint(value, mask_numbers: bool, *, kind="", path=()):
    family, children = branches(value)
    if family is None:
        tag, atom = atomic(value)
        return (tag, None if mask_numbers and tag == "number" else atom)
    if not mask_numbers:
        return family, tuple((identity, fingerprint(child, False)) for identity, _, _, child in children)
    signature = []
    for identity, _, label, child in children:
        if kind == "tree" and not path and label in TREE_LAYOUT:
            continue
        child_path = (*path, label)
        signature.append((identity, fingerprint(
            child, not identity_field(kind, child_path), kind=kind, path=child_path,
        )))
    return family, tuple(signature)


def reordered_numbers(old_children, new_children, family: str) -> bool:
    if family not in ("array", "table") or len(old_children) < 2:
        return False
    # An exact permutation preserves the multiset but changes which position has which value.
    old_values = [fingerprint(child, False) for _, _, _, child in old_children]
    new_values = [fingerprint(child, False) for _, _, _, child in new_children]
    return old_values != new_values and Counter(old_values) == Counter(new_values)


def changed_fields(old, new, path=(), *, kind="", rule_path=None, rules=(), stat_rules=None,
                   reviews=None, identity_value=False, layout_paths=None):
    if old is new:
        return {}
    if reviews is None:
        reviews = {}
    if rule_path is None:
        rule_path = path
    if stat_rules is None:
        stat_rules = STAT_RULES.get(kind, ())
    old_family, old_children = branches(old)
    new_family, new_children = branches(new)
    if old_family != new_family:
        return {path: "meaningChange"}
    if old_family is None:
        left = atomic(old)
        right = atomic(new)
        if left == right:
            return {}
        rule = None
        classification = "meaningChange"
        if not identity_value and left[0] == right[0] == "number":
            classification = "numericChange"
            numeric_path = rule_path
            if kind == "skills" and numeric_path[:2] == ("levels", "$array"):
                numeric_path = ("levels", *numeric_path[2:])
            rule = rule_at(numeric_path, rules)
            if rule == "spawnWeightZero" and (left[1] == 0) == (right[1] == 0):
                rule = None
        elif not identity_value and left[0] == right[0] == "str":
            stat_rule = rule_at(rule_path, stat_rules)
            if stat_rule == "passivePoints":
                before = PASSIVE_POINTS.fullmatch(" ".join(old.split()))
                after = PASSIVE_POINTS.fullmatch(" ".join(new.split()))
                # A count of one can also change the singular/plural spelling.
                if before and after and int(before[1]) != int(after[1]):
                    rule = stat_rule
            if stat_rule and comparison_stat_shape(old, kind) == comparison_stat_shape(new, kind):
                classification = "numericChange"
                if stat_rule not in ("numericChange", "passivePoints"):
                    rule = stat_rule
        if rule:
            reviews[path] = rule
            classification = "semanticReview"
        return {path: classification}
    changes = {}
    left = {key: (label, rule_label, value) for key, label, rule_label, value in old_children}
    right = {key: (label, rule_label, value) for key, label, rule_label, value in new_children}
    if [key for key in left if key in right] != [key for key in right if key in left]:
        changes[path] = "meaningChange"
    for key in dict.fromkeys((*left, *right)):
        label, rule_label, _ = left[key] if key in left else right[key]
        child_path = (*path, label)
        child_rule_path = (*rule_path, rule_label)
        if key not in left or key not in right:
            child_changes = {child_path: "meaningChange"}
        else:
            child_changes = changed_fields(
                left[key][2], right[key][2], child_path,
                kind=kind, rule_path=child_rule_path, rules=rules, stat_rules=stat_rules, reviews=reviews,
                identity_value=identity_value or identity_field(kind, child_rule_path), layout_paths=layout_paths,
            )
        changes.update(child_changes)
        if child_changes and layout_paths is not None and layout_field(kind, child_rule_path):
            layout_paths.update(child_changes)
    if changes and (kind, rule_path) not in POSITIONAL_VALUES and set(changes.values()) == {"numericChange"}:
        if reordered_numbers(old_children, new_children, old_family):
            changes = dict.fromkeys(changes, "meaningChange")
    return changes


def json_pointer(path: tuple) -> str:
    return "".join("/" + segment.replace("~", "~0").replace("/", "~1") for segment in path)


def display_key(key) -> str:
    if isinstance(key, str):
        return key
    return json.dumps(key, ensure_ascii=False, separators=(",", ":"))


def tree_value(node: dict) -> dict:
    # PoB 0.25 repeats the node name in stringId and defaults missing node
    # stats to {} in Classes/PassiveTree.lua. Keep distinct identifiers and
    # non-empty stats. Options can inherit their parent stats, so leave them alone.
    name = field(node, "name")
    fields = []
    for key, value in table_fields(node):
        if key == "connections":
            continue
        if key == "stringId" and isinstance(name, str) and value == name:
            continue
        if key == "stats" and value == {"$table": {"array": [], "fields": []}}:
            continue
        fields.append([key, value])
    connections = field(node, "connections")
    if connections is None:
        return {"$table": {"array": table_array(node), "fields": fields}}
    targets = {}
    orbits = defaultdict(dict)
    for connection in [*table_array(connections), *(value for _, value in table_fields(connections))]:
        if isinstance(connection, dict) and "$table" in connection:
            target = field(connection, "id")
            orbit = field(connection, "orbit")
        else:
            target, orbit = connection, None
        identity = fingerprint(target, False)
        targets[identity] = target
        orbits[identity][fingerprint(orbit, False)] = orbit
    if targets:
        ordered = sorted(targets, key=repr)
        fields.append(["connections", [targets[identity] for identity in ordered]])
        fields.append(["$connectionOrbits", [sorted(orbits[identity].values(), key=repr) for identity in ordered]])
    return {"$table": {"array": table_array(node), "fields": fields}}


def kind_entries(name: str, value):
    if name == "tree":
        return [(key, tree_value(node)) for key, node in table_fields(field(value, "nodes"))]
    if name == "essences":
        return table_fields(value)
    if name == "uniques":
        return [([row["name"], row["base"]], row["text"]) for row in value]
    if name == "questRewards":
        return [([required_field(row, key) for key in ("Act", "Area", "Info")], row)
                for row in numbered_values(value).values()]
    if name == "skills":
        # An older extractor could return the whole loader as data and report
        # all existing skills as deleted. Refuse such packs on either side.
        for path, result in value.get("fileReturns", {}).items():
            if isinstance(result, dict) and "$function" in result:
                raise ValueError(f"{path}: unparsed skill loader in skills.json; re-extract the raw pack")
        value = value["entries"]
    if name == "bases":
        return [(row["key"], {"$table": {"array": table_array(row["value"]), "fields": [
            *table_fields(row["value"]), ["$loaded", row["loaded"]],
        ]}}) for row in value]
    return [(row["key"], row["value"]) for row in value]


def required_field(value, key):
    result = field(value, key)
    if result is None:
        raise ValueError(f"missing {key!r} in Lua table")
    return result


def class_entries(value):
    classes, ascendancies = [], []
    raw_classes = field(value, "classes")
    if raw_classes is None:
        return classes, ascendancies
    for row in [*table_array(raw_classes), *(row for _, row in table_fields(raw_classes))]:
        name = required_field(row, "name")
        classes.append((name, {key: child for key, child in table_fields(row)
                               if key not in ("background", "ascendancies")}))
        raw_ascendancies = field(row, "ascendancies")
        if raw_ascendancies is None:
            continue
        for asc in [*table_array(raw_ascendancies), *(asc for _, asc in table_fields(raw_ascendancies))]:
            ascendancies.append((required_field(asc, "id"), {**dict(table_fields(asc)), "className": name}))
    return classes, ascendancies


def translations(value):
    translations = {}
    conflicts = set()
    files = value["files"]
    if not isinstance(files, dict):
        raise ValueError("ko.json files must be an object")
    for rows in files.values():
        if not isinstance(rows, list):
            raise ValueError("ko.json file rows must be an array")
        for row in rows:
            if not isinstance(row, list) or len(row) != 2 or not all(isinstance(text, str) for text in row):
                raise ValueError("ko.json must contain pairs of strings")
            original, translated = row
            if original in translations and translations[original] != translated:
                conflicts.add(original)
            translations[original] = translated
    return list(translations.items()), len(conflicts)


def index_entries(entries) -> dict:
    # The last declaration is the effective one. Earlier duplicates are numbered from the end.
    occurrences = Counter()
    indexed = {}
    for key, value in reversed(entries):
        identity = fingerprint(key, False)
        occurrences[identity] += 1
        indexed[(identity, occurrences[identity])] = (key, value)
    return dict(reversed(list(indexed.items())))


def item_key(indexed, identity) -> dict:
    key, _ = indexed[identity]
    result = {"key": key}
    if identity[1] > 1:
        result["occurrenceFromEnd"] = identity[1]
    return result


def base_names(index):
    names = defaultdict(list)
    for identity, (key, value) in index.items():
        if not isinstance(key, str):
            raise ValueError("base source key must be a string")
        name = key
        if key.startswith("Metadata/"):
            fields = [child for label, child in table_fields(value) if label == "name"]
            if len(fields) != 1 or not isinstance(fields[0], str) or not fields[0].strip():
                raise ValueError(f"{key}: expected one non-empty base name")
            name = fields[0]
        names[name].append(identity)
    return names


def align_base_keys(old, new):
    """Align the two PoB key formats in comparison indexes only, never in the source packs."""
    before, after = base_names(old), base_names(new)
    shared = old.keys() & new.keys()
    repeated = {key for index in (old, new) for key, occurrence in index if occurrence > 1}
    ambiguous = []
    for name, left in before.items():
        right = after.get(name, [])
        sources = [identity for identity in left if identity not in shared]
        targets = [identity for identity in right if identity not in shared]
        if not sources or not targets:
            continue
        # A name is not identity between two Metadata releases. Same-format
        # redefinitions continue to follow the normal last-declaration rule.
        formats = {index[i][0].startswith("Metadata/")
                   for index, keys in ((old, sources), (new, targets)) for i in keys}
        if len(formats) == 1:
            continue
        # Two declarations of one Metadata key can even have different names.
        if len(left) != 1 or len(right) != 1 or left[0][0] in repeated or right[0][0] in repeated:
            ambiguous.append({"name": name, "old": [item_key(old, i) for i in sources],
                              "new": [item_key(new, i) for i in targets]})
            for index, keys in ((old, sources), (new, targets)):
                for identity in keys:
                    del index[identity]
            continue

        # Only the key representation moved. Keep the original keys and
        # compare the remaining fields, including loader status, as usual.
        identity = sources[0]
        new[identity] = new.pop(targets[0])
        metadata, legacy = (old, new) if old[identity][0].startswith("Metadata/") else (new, old)
        key, value = metadata[identity]
        if not any(label == "name" for label, _ in table_fields(legacy[identity][1])):
            metadata[identity] = key, {"$table": {
                "array": table_array(value),
                "fields": [pair for pair in table_fields(value) if pair[0] != "name"],
            }}
    return ambiguous


def compare_entries(old, new, *, kind) -> dict:
    rule_kind = "mods" if kind.startswith("Mod") else kind
    stat_rules = STAT_RULES.get(rule_kind, ())
    if kind != rule_kind:
        stat_rules += STAT_RULES.get(kind, ())
    counts = dict.fromkeys(CLASSES, 0)
    items = []
    removed = defaultdict(list)
    added = defaultdict(list)
    for identity in dict.fromkeys((*old, *new)):
        changes = {}
        reviews = {}
        if identity not in old:
            classification = "added"
            key = item_key(new, identity)
            added[fingerprint(new[identity][1], True, kind=kind)].append(key)
        elif identity not in new:
            classification = "removed"
            key = item_key(old, identity)
            removed[fingerprint(old[identity][1], True, kind=kind)].append(key)
        else:
            key = item_key(old, identity)
            if kind == "bases" and key["key"] != new[identity][0]:
                new_key = new[identity][0]
                name = new_key if key["key"].startswith("Metadata/") else key["key"]
                key.update(newKey=new_key, name=name, matchBasis="displayName")
            scope = key["key"] if kind == "misc" else None
            rules = SEMANTIC_RULES.get((rule_kind, scope), ())
            layout_paths = set() if kind in LAYOUT_FIELDS else None
            changes = changed_fields(
                old[identity][1], new[identity][1], kind=rule_kind, rules=rules, stat_rules=stat_rules, reviews=reviews,
                layout_paths=layout_paths,
            )
            if layout_paths:
                changes.update(dict.fromkeys(layout_paths, "layoutChange"))
            classes = set(changes.values())
            classification = next((name for name in PRIORITY if name in classes), "unchanged")
        if kind == "bases" and "newKey" not in key and key["key"].startswith("Metadata/"):
            key["name"] = field((old if identity in old else new)[identity][1], "name")
            if identity in new and key["name"] != field(new[identity][1], "name"):
                key["newName"] = field(new[identity][1], "name")
        counts[classification] += 1
        item = {**key, "classification": classification, "changedFields": [json_pointer(path) for path in changes]}
        if reviews:
            item["semanticReview"] = [{"path": json_pointer(path), "rule": rule} for path, rule in reviews.items()]
        items.append(item)
    candidates = [{"removed": before, "added": after}
                  for signature, keys in removed.items()
                  for before in keys for after in added.get(signature, ())]
    return {"counts": counts, "items": items, "possibleRename": candidates}


CANDIDATE_FIELDS = {
    "bases": ("name",),
    "gems": ("name", "variantId", "gemFamily", "grantedEffectId", "nameStem"),
    "skills": ("name",),
    "tree": ("name",),
    "classes": ("name",),
    "ascendancies": ("name",),
    "mods": ("group",),
    "essences": ("name",),
}
EMPTY_EVIDENCE = {("NoneType", None), ("str", ""), ("array", ()), ("object", ()), ("table", ())}


def candidate_evidence(kind, value):
    signature = fingerprint(value, True, kind=kind)
    if signature not in EMPTY_EVIDENCE:
        yield "fingerprint", signature
    if not isinstance(value, dict):
        return
    rule_kind = "mods" if kind.startswith("Mod") else kind
    for name in CANDIDATE_FIELDS.get(rule_kind, ()):
        key = "name" if name == "nameStem" else name
        evidence = field(value, key) if "$table" in value else value.get(key)
        if name == "nameStem":
            evidence = name_stem(evidence)
        signature = fingerprint(evidence, False)
        if signature not in EMPTY_EVIDENCE:
            yield name, signature


def candidate_groups(kind, old, new):
    removed = {key for key in old.keys() - new.keys() if key[1] == 1}
    added = {key for key in new.keys() - old.keys() if key[1] == 1}
    if not old or not new or not (removed or added):
        return []
    changed_evidence = {
        evidence for indexed, changed in ((old, removed), (new, added))
        for key in changed for evidence in candidate_evidence(kind, indexed[key][1])
    }
    old_by_evidence = defaultdict(list)
    new_by_evidence = defaultdict(list)
    for indexed, buckets in ((old, old_by_evidence), (new, new_by_evidence)):
        for identity, (_, value) in indexed.items():
            if identity[1] == 1:
                for evidence in candidate_evidence(kind, value):
                    if evidence in changed_evidence:
                        buckets[evidence].append(identity)

    # Each matching bucket is connected through one vertex. No pairwise edges are needed.
    links = defaultdict(list)
    evidence_at = defaultdict(set)
    for evidence, before in old_by_evidence.items():
        after = new_by_evidence.get(evidence, ())
        # A kept key participates on a side only if it is that side's sole holder.
        sources = before if len(before) == 1 else [key for key in before if key in removed]
        destinations = after if len(after) == 1 else [key for key in after if key in added]
        if not sources or not destinations:
            continue
        anchor, *remaining = destinations
        evidence_at[anchor].add(evidence[0])
        for other in (*sources, *remaining):
            links[anchor].append(other)
            links[other].append(anchor)

    order = {identity: index for index, identity in enumerate(dict.fromkeys((*old, *new)))}
    visited = set()
    groups = []
    for identity in links:
        if identity in visited:
            continue
        pending = [identity]
        visited.add(identity)
        component = []
        evidence = set()
        while pending:
            current = pending.pop()
            component.append(current)
            evidence.update(evidence_at.get(current, ()))
            for other in links[current]:
                if other not in visited:
                    pending.append(other)
                    visited.add(other)
        component.sort(key=order.__getitem__)
        removed_keys = [old[key][0] for key in component if key not in new]
        kept_keys = [old[key][0] for key in component if key in old and key in new]
        added_keys = [new[key][0] for key in component if key in added]
        before = "1" if len(removed_keys) + len(kept_keys) == 1 else "N"
        after = "1" if len(added_keys) + len(kept_keys) == 1 else "N" if before == "1" else "M"
        groups.append({"kind": kind, "removed": removed_keys, "added": added_keys, "kept": kept_keys,
                       "shape": f"{before}:{after}", "evidence": sorted(evidence)})
    return groups


def read_json(path: Path):
    return json.loads(path.read_text(encoding="utf-8"))


def load_object(path: Path):
    value = read_json(path)
    if not isinstance(value, dict):
        raise ValueError(f"{path.name} must contain a JSON object")
    return value


def read_hashes(directory):
    path = directory / "meta.json"
    if not path.is_file():
        return None
    hashes = load_object(path)["sourceSha256"]
    if not isinstance(hashes, dict) or any(not isinstance(value, str) for value in hashes.values()):
        raise ValueError("meta.json sourceSha256 must map paths to hashes")
    return hashes


def hash_changes(old, new):
    shared = old.keys() & new.keys()
    changed = sorted(path for path in shared if old[path] != new[path])
    return {"changed": changed, "added": sorted(new.keys() - old.keys()),
            "removed": sorted(old.keys() - new.keys()), "unchangedCount": len(shared) - len(changed)}


def compare_sources(old, new):
    if old is None or new is None:
        return {"available": False}
    old_modules = {path: digest for path, digest in old.items() if path.startswith("Modules/")}
    new_modules = {path: digest for path, digest in new.items() if path.startswith("Modules/")}
    modules = hash_changes(old_modules, new_modules)
    return {"available": True, **hash_changes(old, new), "modules": modules,
            "reopen": {"P2": any(modules[change] for change in ("changed", "added", "removed"))}}


MILESTONES = {
    "misc": "P2", "tree": "P3", "classes": "P3", "ascendancies": "P3", "questRewards": "P3",
    "gems": "P4b", "skills": "P4b", "bases": "P5", "uniques": "P5", "essences": "P5", "ko": "UI",
}


def triage_changes(report):
    numeric, reopen = {}, {}
    for kind, group in report["kinds"].items():
        numeric_keys, review_keys = [], []
        for item in group["items"]:
            if item.get("occurrenceFromEnd", 1) > 1:
                continue
            status = item["classification"]
            if status in ("numericChange", "layoutChange"):
                numeric_keys.append(item["key"])
            elif status != "unchanged":
                review_keys.append(item["key"])
        if numeric_keys:
            numeric[kind] = numeric_keys
        if review_keys:
            milestone = "P5" if kind.startswith("Mod") else MILESTONES[kind]
            reopen.setdefault(milestone, {})[kind] = review_keys
        if ambiguous := group.get("ambiguousNames"):
            reopen.setdefault("P5", {})["ambiguousBaseNames"] = [row["name"] for row in ambiguous]
    if report["sources"].get("reopen", {}).get("P2"):
        modules = report["sources"]["modules"]
        reopen.setdefault("P2", {})["modules"] = sorted(
            modules["changed"] + modules["added"] + modules["removed"])

    adopted = report["adopted"]
    our_ids = {"meaning": [], "semanticReview": [], "removed": [], "selection": [], "newReferences": []}
    review_categories = {"meaningChange": "meaning", "semanticReview": "semanticReview", "removed": "removed"}
    for item in adopted["items"]:
        section = review_categories.get(item["classification"])
        if section:
            our_ids[section].append(item)
    our_ids["selection"] = [item for item in adopted["selection"]
                            if any(item.get(key) for key in ("addedKeys", "removedKeys", "selectedRemoved",
                                                             "statSetAdded", "statSetRemoved"))]
    our_ids["newReferences"] = [item for item in adopted["pendingReferences"] if item["inNew"]]
    if adopted.get("baseKeyReview"):
        our_ids["baseKeyReview"] = sorted({owner for group in adopted["baseKeyReview"]
                                           for owner in group["contentIds"]})
    return {"numericOnly": numeric, "reopen": reopen, "ourIds": our_ids}


def compare_folders(old: Path, new: Path, *, packs=None, selection=None, baseline=None) -> dict:
    old_hashes = read_hashes(old)
    new_hashes = read_hashes(new)
    report = {"kinds": {}, "sources": compare_sources(old_hashes, new_hashes), "missingFiles": [], "candidates": []}
    old_entries, new_entries = {}, {}

    def compare(kind, left, right):
        old_index = index_entries(left)
        new_index = index_entries(right)
        ambiguous = align_base_keys(old_index, new_index) if kind == "bases" else []
        report["kinds"][kind] = compare_entries(old_index, new_index, kind=kind)
        if ambiguous:
            report["kinds"][kind]["ambiguousNames"] = ambiguous
        report["candidates"].extend(candidate_groups(kind, old_index, new_index))
        if packs is not None:
            old_entries[kind], new_entries[kind] = left, right

    for name in (*KINDS, *OPTIONAL_KINDS):
        filename = f"{name}.json"
        old_file, new_file = old / filename, new / filename
        old_present, new_present = old_file.is_file(), new_file.is_file()
        if not old_present and not new_present:
            continue
        if old_present != new_present:
            if name not in OPTIONAL_KINDS:
                raise ValueError(f"{filename} is present in only one pack")
            report["missingFiles"].append({"file": filename, "presentIn": "old" if old_present else "new"})
            # Without both sources, the rows cannot be distinguished from file-level missing data.
            value = read_json(old_file if old_present else new_file)
            if name == "ko":
                translations(value)
            else:
                kind_entries(name, value)
            continue
        left, right = read_json(old_file), read_json(new_file)
        if name == "mods":
            for mod in dict.fromkeys((*left, *right)):
                before = table_fields(left[mod]) if mod in left else []
                after = table_fields(right[mod]) if mod in right else []
                compare(mod, before, after)
        elif name == "ko":
            before, old_conflicts = translations(left)
            after, new_conflicts = translations(right)
            compare(name, before, after)
            report["kinds"][name]["conflicts"] = {"old": old_conflicts, "new": new_conflicts}
        else:
            compare(name, kind_entries(name, left), kind_entries(name, right))
            if name == "tree":
                left_classes = class_entries(left)
                right_classes = class_entries(right)
                for kind, before, after in zip(("classes", "ascendancies"), left_classes, right_classes):
                    if before or after:
                        compare(kind, before, after)
    if not (report["kinds"] or report["missingFiles"] or report["sources"]["available"]):
        raise ValueError("no comparable raw pack files")
    if packs is not None:
        report["adopted"] = build_adopted(old_entries, new_entries, report["kinds"], report["candidates"],
                                          packs, selection, baseline, set(old_hashes or ()))
        report["triage"] = triage_changes(report)
        if baseline is not None:
            report["migrationInput"] = migration_input(baseline, report["triage"]["ourIds"], report["adopted"])
    return report


def markdown_keys(keys):
    return ", ".join("`" + re.sub(r"[\r\n`]", " ", display_key(key)) + "`" for key in keys)


def markdown_groups(lines, groups):
    for kind, keys in groups.items():
        lines.append(f"- {kind} {len(keys)}개 · {markdown_keys(keys[:10])}")
    if not groups:
        lines.append("- 없음")


def markdown_candidates(lines, candidates):
    counts = Counter(item["shape"] for item in candidates)
    lines.append("- " + (", ".join(f"{shape} {count}개" for shape, count in sorted(counts.items())) or "없음"))
    for item in candidates[:10]:
        parts = []
        for key, label in (("removed", "삭제"), ("kept", "유지"), ("added", "추가")):
            if item.get(key):
                parts.append(f"{label} {markdown_keys(item[key][:10])}")
        if item.get("evidence"):
            parts.append(", ".join(item["evidence"]))
        lines.append(f"- {item['kind']} {item['shape']} · " + " · ".join(parts))


def markdown(report: dict) -> str:
    headings = ("종류", *CLASSES, "possibleRename")
    lines = ["# PoE2 원천 팩 판 비교", "", "| " + " | ".join(headings) + " |",
             "| " + " | ".join("---" for _ in headings) + " |"]
    for kind, data in report["kinds"].items():
        cells = [kind, *(str(data["counts"][name]) for name in CLASSES), str(len(data["possibleRename"]))]
        lines.append("| " + " | ".join(cells) + " |")
    if "ko" in report["kinds"]:
        conflicts = report["kinds"]["ko"]["conflicts"]
        lines.extend(("", f"한국어 번역 충돌 원문 · 옛 팩 {conflicts['old']}개, 새 팩 {conflicts['new']}개"))

    bases = report["kinds"].get("bases", {})
    paired = [item for item in bases.get("items", []) if item.get("matchBasis") == "displayName"]
    ambiguous = bases.get("ambiguousNames", [])
    if paired or ambiguous:
        lines.extend(("", "## 베이스 원천 키 검토", "",
                      f"- 표시명으로만 연결한 {len(paired)}쌍은 값의 차이를 집계했습니다. ID 대응은 확인이 필요합니다.",
                      f"- 동명 {len(ambiguous)}그룹은 표에서 제외했습니다. "
                      f"옛 팩 {sum(len(row['old']) for row in ambiguous)}행, 새 팩 {sum(len(row['new']) for row in ambiguous)}행입니다."))
        for row in ambiguous[:10]:
            lines.append(f"- {markdown_keys([row['name']])} · 옛 팩 {len(row['old'])}행 · 새 팩 {len(row['new'])}행")
        owners = report.get("triage", {}).get("ourIds", {}).get("baseKeyReview", [])
        if owners:
            lines.append(f"- 검토할 채택 ID {len(owners)}개 · {markdown_keys(owners[:10])}")

    lines.extend(("", "## 원천 파일 해시와 계산 모듈", ""))
    sources = report["sources"]
    if sources["available"]:
        for label, changes in (("전체 원천", sources), ("계산 모듈", sources["modules"])):
            lines.append(f"- {label} · 동일 {changes['unchangedCount']}개")
            for change, change_label in (("changed", "변경"), ("added", "추가"), ("removed", "삭제")):
                paths = changes[change]
                preview = f" · {markdown_keys(paths[:10])}" if paths else ""
                lines.append(f"  - {change_label} {len(paths)}개{preview}")
        lines.append("- P2 재개 · " + ("대상" if sources["reopen"]["P2"] else "해당 없음"))
    else:
        lines.append("- 메타 파일 누락으로 해시 비교 미확인")

    lines.extend(("", "## 한쪽 팩에만 있는 파일", ""))
    for item in report["missingFiles"]:
        side = "옛 팩" if item["presentIn"] == "old" else "새 팩"
        lines.append(f"- {markdown_keys([item['file']])} · {side}")
    if not report["missingFiles"]:
        lines.append("- 없음")

    if "triage" in report:
        triage = report["triage"]
        lines.extend(("", "## 1.0 반영 절차 8장 4번", "", "### 수치만 바뀐 것", ""))
        markdown_groups(lines, triage["numericOnly"])
        lines.extend(("", "### 의미·그래프·행동이 바뀐 것", ""))
        for milestone, groups in triage["reopen"].items():
            lines.extend((f"#### {milestone}", ""))
            markdown_groups(lines, groups)
            lines.append("")
        if not triage["reopen"]:
            lines.append("- 없음")
        lines.extend(("", "### 우리 ID에 걸린 의미 변경", ""))
        for section, label in (("meaning", "의미 변경"), ("semanticReview", "의미 검토"),
                               ("removed", "삭제"), ("selection", "효과 선택"),
                               ("newReferences", "새 원천이 생긴 참조")):
            groups = defaultdict(list)
            for item in triage["ourIds"][section]:
                if section == "selection":
                    key = [item["grantedEffectId"], item["statSet"]]
                elif section == "newReferences":
                    key = item["ref"]
                else:
                    key = item["key"]
                groups[item.get("kind", "skills")].append((key, item))
            lines.extend((f"#### {label}", ""))
            for kind, items in groups.items():
                lines.append(f"- {kind} {len(items)}개")
                for key, item in items[:10]:
                    ids = [item["contentId"]] if section == "newReferences" else item["contentIds"]
                    parts = [markdown_keys([key]), markdown_keys(ids)]
                    paths = item.get("changedFields", [])
                    if paths:
                        parts.append(markdown_keys([path or "/" for path in paths[:3]]))
                    rules = list(dict.fromkeys(row["rule"] for row in item.get("semanticReview", [])))
                    if rules:
                        parts.append(markdown_keys(rules))
                    lines.append("  - " + " · ".join(parts))
            if not groups:
                lines.append("- 없음")
            lines.append("")

        adopted = report["adopted"]
        lines.extend(("## 채택 ID 대조", "", "### 해소된 원천 키", ""))
        for kind, count in adopted["resolved"].items():
            lines.append(f"- {kind} {count}개")
        if not adopted["resolved"]:
            lines.append("- 없음")
        lines.extend(("", f"### 미해소 {len(adopted['unresolved'])}개", ""))
        for item in adopted["unresolved"][:10]:
            lines.append(f"- {item['kind']} {markdown_keys([item['key']])} · {markdown_keys(item['contentIds'])}")
        lines.extend(("", f"### 미매핑 출처 {len(adopted['unmappedSources'])}개", ""))
        for item in adopted["unmappedSources"][:10]:
            lines.append(f"- {markdown_keys([item['file'], item['key']])} · {markdown_keys([item['contentId']])}")
        lines.extend(("", f"### 빌린 항목 {len(adopted['borrowed'])}개", ""))
        for item in adopted["borrowed"][:10]:
            preview = markdown_keys(item["newSourceCandidates"][:10]) or "없음"
            lines.append(f"- {markdown_keys([item['contentId']])} · {item['borrowedFrom']} · 새 원천 후보 {preview}")
        lines.extend(("", "### 기준선 대조", ""))
        for kind, check in adopted["baselineCheck"].items():
            lines.append(f"- {kind} · 팩 {check['packCount']}개, 기준선 {check['baselineCount']}개")
            for field_name, label in (("onlyInBaseline", "기준선에만"), ("onlyInPacks", "팩에만")):
                ids = check.get(field_name, [])
                if ids:
                    lines.append(f"  - {label} {len(ids)}개 · {markdown_keys(ids[:10])}")
        if not adopted["baselineCheck"]:
            lines.append("- 기준선 미제공")
        lines.extend(("", f"### 비교 범위 밖의 입력 {len(adopted['uncoveredInputs'])}개", ""))
        for path in adopted["uncoveredInputs"][:10]:
            lines.append(f"- {markdown_keys([path])}")
        lines.extend(("", "## 채택 ID의 대응 후보 (최대 10개)", ""))
        markdown_candidates(lines, adopted["candidates"])
    else:
        lines.extend(("", "## 의미 변경 (종류별 최대 10개)", ""))
        for kind, data in report["kinds"].items():
            changed = [item for item in data["items"] if item["classification"] in ("meaningChange", "semanticReview")]
            for item in changed[:10]:
                key = markdown_keys([item["key"]])
                paths = ", ".join(path or "/" for path in item["changedFields"])
                lines.append(f"- {kind} {key} · {paths}")

    lines.extend(("", "## 전체 대응 후보 (최대 10개)", ""))
    markdown_candidates(lines, report["candidates"])
    if "migrationInput" in report:
        migration = report["migrationInput"]
        lines.extend(("", "## 콘텐츠 세대 대응표 입력", "",
                      f"- 세대 {migration['fromGeneration']} → {migration['toGeneration']} · "
                      f"{markdown_keys([migration['file']])} · 스키마 {migration['schemaVersion']}"))
        for kind in migration["kinds"]:
            decisions = migration["needsDecision"].get(kind, [])
            preview = f" · {markdown_keys(decisions[:10])}" if decisions else ""
            lines.append(f"- {kind} · 출발 {migration['sourceIdCounts'][kind]}개, "
                         f"유지 후보 {migration['keepCandidates'][kind]}개, 결정 필요 {len(decisions)}개{preview}")
    return "\n".join(lines) + "\n"


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--old", required=True, type=Path)
    parser.add_argument("--new", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--md", type=Path)
    parser.add_argument("--packs", type=Path, action="append")
    parser.add_argument("--selection", type=Path)
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args(argv)
    if args.packs is None and (args.selection is not None or args.baseline is not None):
        parser.error("--selection and --baseline require --packs")
    try:
        if args.md is not None and args.out.resolve() == args.md.resolve():
            raise ValueError("--md and --out must be distinct")
        packs = None
        if args.packs is not None:
            paths = {}
            for path in args.packs:
                files = sorted(path.glob("*.json")) if path.is_dir() else [path]
                for file in files:
                    paths[file.resolve()] = None
            packs = [load_object(path) for path in paths]
        selection = load_object(args.selection) if args.selection is not None else None
        baseline = load_object(args.baseline) if args.baseline is not None else None
        report = compare_folders(args.old, args.new, packs=packs, selection=selection, baseline=baseline)
        write_atomic(args.out, json_bytes(report, indent=2))
        if args.md is not None:
            write_atomic(args.md, markdown(report).encode("utf-8", errors="backslashreplace"))
    except (OSError, ValueError, KeyError, TypeError, ArithmeticError) as exc:
        parser.exit(1, f"diffraw: {exc}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
