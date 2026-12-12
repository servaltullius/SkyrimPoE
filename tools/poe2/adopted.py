"""Map compiled content IDs and their dependencies to raw PoE2 entries."""

from __future__ import annotations

from collections import Counter, defaultdict
import json
import re

from luadata import field, table_array, table_fields


CONTENT_ID = re.compile(r"(?:cls|asc|gem|sup|affix|unique|base|essence|charm|node)\.[A-Za-z0-9._]+")
MOD_FILE = re.compile(r"Data/(Mod[^/]+)\.lua")
FULL_KINDS = frozenset(("tree", "classes", "ascendancies"))
GEM_PREFIXES = ("gem.", "sup.")


def name_stem(name):
    if isinstance(name, str):
        return re.sub(r" (?:I|II|III|IV|V)\Z", "", name)
    return None


def content_id(value):
    return value if isinstance(value, str) and CONTENT_ID.fullmatch(value) else None


def source_kind(filename, owner):
    if kind := {"Data/Gems.lua": "gems", "Data/Misc.lua": "misc",
                "Data/QuestRewards.lua": "questRewards"}.get(filename):
        return kind
    if filename.startswith("TreeData/"):
        return {"cls": "classes", "asc": "ascendancies"}.get(owner.split(".", 1)[0])
    if mod := MOD_FILE.fullmatch(filename):
        return mod[1]
    for prefix, kind in (
        ("Data/Skills/", "skills"), ("Data/Uniques/", "uniques"),
        ("Data/Bases/", "bases"), ("Data/Essence", "essences"),
    ):
        if filename.startswith(prefix):
            return kind
    return None


def key_token(key):
    # Uniques and some Lua table keys are structured JSON values.
    return json.dumps(key, sort_keys=True, ensure_ascii=False)


def records(value, owner=None):
    """Yield compiled objects with their nearest enclosing content ID."""
    if isinstance(value, dict):
        owner = content_id(value.get("contentId")) or content_id(value.get("id")) or owner
        if owner is not None:
            yield owner, value
        for key, child in value.items():
            if isinstance(child, (dict, list)):
                yield from records(child, content_id(key) or owner)
    elif isinstance(value, list):
        for child in value:
            yield from records(child, owner)


def numbered_values(table):
    """Read Lua array slots and explicit integer fields, with fields taking precedence."""
    values = dict(enumerate(table_array(table), 1))
    values.update((index, value) for index, value in table_fields(table) if type(index) is int)
    return values


def pack_links(packs, *, legacy_bases=False):
    links = defaultdict(set)
    granted_references = defaultdict(set)
    pending_references = set()
    ids = set()
    borrowed = {}
    unmapped = {}
    for pack in packs:
        if not isinstance(pack, dict):
            raise ValueError("compiled pack must be an object")
        for node in pack.get("nodes", []):
            key = node["id"]
            if type(key) is not int:
                raise ValueError("compiled tree node id must be an integer")
            owner = f"node.{key}"
            ids.add(owner)
            links[("tree", key_token(key))].add(owner)
        for owner, record in records(pack):
            ids.add(owner)
            source = record.get("source")
            # The 0.5 items pack stored the original PoB display key as nameEn.
            # Do not derive an ID from the name or guess a new Metadata path.
            if (legacy_bases and source is None and owner.startswith("base.") and
                    record.get("id") == owner and isinstance(record.get("nameEn"), str)):
                links[("bases", key_token(record["nameEn"]))].add(owner)
            if isinstance(source, dict) and {"file", "key"} <= source.keys():
                filename, key = source["file"], source["key"]
                if not isinstance(filename, str):
                    raise ValueError("compiled source file must be a string")
                if kind := source_kind(filename, owner):
                    links[(kind, key_token(key))].add(owner)
                else:
                    unmapped[(owner, filename, key_token(key))] = {
                        "contentId": owner, "file": filename, "key": key,
                    }
            if not owner.startswith(GEM_PREFIXES):
                continue
            if "borrowedFrom" in record:
                origin, name = record["borrowedFrom"], record["name"]
                if not isinstance(origin, str) or not isinstance(name, str):
                    raise ValueError("borrowedFrom and the borrowed gem name must be strings")
                source_key = source.get("key") if isinstance(source, dict) else None
                borrowed[owner] = (origin, name, source_key)
            for reference in record.get("references", []):
                if "grantedEffectId" in reference:
                    granted_references[("skills", key_token(reference["grantedEffectId"]))].add(owner)
                elif "ref" in reference:
                    pending_references.add((owner, reference["ref"]))
    return links, ids, borrowed, list(unmapped.values()), granted_references, pending_references


def borrowed_items(borrowed, new_gems):
    by_name = defaultdict(list)
    for key, gem in new_gems.values():
        by_name[field(gem, "name")].append(key)
    items = []
    for owner, (origin, name, source_key) in sorted(borrowed.items()):
        expected_key = source_key
        if expected_key is None:
            expected_key = "Metadata/Items/Gems/SkillGem" + "".join(name.split())
        matches = set(by_name[name])
        if key_token(expected_key) in new_gems:
            matches.add(expected_key)
        items.append({"contentId": owner, "borrowedFrom": origin, "newSourceCandidates": sorted(matches)})
    return items


def baseline_key(owner):
    kind, _, suffix = owner.partition(".")
    return kind, suffix if kind == "node" else owner


def baseline_check(ids, baseline):
    pack_ids = defaultdict(set)
    for owner in ids:
        kind, key = baseline_key(owner)
        pack_ids[kind].add(key)
    entries = baseline["entries"]
    if not isinstance(entries, dict) or any(not isinstance(keys, dict) for keys in entries.values()):
        raise ValueError("baseline entries must map kinds to ID objects")
    result = {}
    for kind in sorted(entries.keys() | pack_ids.keys()):
        expected = set(entries.get(kind, {}))
        found = pack_ids[kind]
        result[kind] = {
            "packCount": len(found), "baselineCount": len(expected),
            "onlyInBaseline": sorted(expected - found), "onlyInPacks": sorted(found - expected),
        }
    return result


def stat_sets(skill):
    source = field(skill, "statSets") if skill is not None else None
    if source is None:
        return {}
    sets = {}
    for index, row in numbered_values(source).items():
        stats = field(row, "stats")
        constants = field(row, "constantStats")
        flags = field(row, "baseFlags")
        keys = set(numbered_values(stats).values()) if stats is not None else set()
        if flags is not None:
            keys.update(key for key, enabled in dict(table_fields(flags)).items() if enabled is True)
        if constants is not None:
            for pair in numbered_values(constants).values():
                values = numbered_values(pair)
                if 1 not in values:
                    raise ValueError("constantStats entry is missing its stat key")
                keys.add(values[1])
        sets[index] = keys
    return sets


def selection_changes(resolved, old_skills, new_skills, selection):
    if not isinstance(selection["keys"], dict):
        raise ValueError("selection keys must be an object")
    if not all(isinstance(selection[name], list) for name in ("statSets", "effects")):
        raise ValueError("selection statSets and effects must be arrays")
    set_rules = {(rule["contentId"], rule["grantedEffectId"], rule["statSet"])
                 for rule in selection["statSets"]}
    effect_rules = defaultdict(set)
    for rule in selection["effects"]:
        # A ref rule describes an effect missing from the old raw skill catalog.
        if "ref" not in rule:
            target = (rule["contentId"], rule["grantedEffectId"], rule["statSet"])
            effect_rules[target].add(rule["key"])
    keys_with_rules = selection["keys"].keys()
    changes = []
    for (kind, token), owners in resolved.items():
        if kind != "skills":
            continue
        skill_id, old_skill = old_skills[token]
        new_skill = new_skills[token][1] if token in new_skills else None
        old_sets, new_sets = stat_sets(old_skill), stat_sets(new_skill)
        for index in sorted(old_sets.keys() | new_sets.keys()):
            old_keys, new_keys = old_sets.get(index, set()), new_sets.get(index, set())
            added, removed = new_keys - old_keys, old_keys - new_keys
            set_added, set_removed = index not in old_sets, index not in new_sets
            if not (added or removed or set_added or set_removed):
                continue
            targets = [(owner, skill_id, index) for owner in owners]
            selected_removed = sorted(removed.intersection(
                key for target in targets for key in effect_rules.get(target, ())
            ))
            if set_removed and any(target in set_rules for target in targets):
                selected_removed.append(index)
            row = {
                "contentIds": sorted(owners), "grantedEffectId": skill_id, "statSet": index,
                "addedKeys": sorted(added - keys_with_rules), "removedKeys": sorted(removed),
                "selectedRemoved": selected_removed,
            }
            if added_with_rule := added & keys_with_rules:
                row["addedKeysWithRule"] = sorted(added_with_rule)
            if set_added:
                row["statSetAdded"] = True
            if set_removed:
                row["statSetRemoved"] = True
            changes.append(row)
    return changes


def gem_family(value):
    return name_stem(field(value, "name")), field(value, "gemFamily")


def adopted_candidates(candidates, resolved, changes, old_gems, new_gems):
    included = []
    covered_additions = set()
    for candidate in candidates:
        kind = candidate["kind"]
        removed_keys = {(kind, key_token(key)) for key in candidate["removed"]}
        kept_keys = {(kind, key_token(key)) for key in candidate["kept"]}
        if (removed_keys & changes["removed"]) or (kept_keys & resolved.keys()):
            included.append(candidate)
            covered_additions.update((kind, key_token(key)) for key in candidate["added"])
    families = {gem_family(old_gems[token][1]) for kind, token in resolved if kind == "gems"}
    families = {family for family in families if all(family)}
    for kind, token in sorted(changes["added"] - covered_additions):
        if kind in FULL_KINDS or (kind == "gems" and gem_family(new_gems[token][1]) in families):
            included.append({"kind": kind, "added": [json.loads(token)], "shape": "new"})
    return included


def uncovered_source_hashes(pack, source_paths):
    meta = pack.get("meta", {})
    if not isinstance(meta, dict) or not isinstance(meta.get("sourceSha256", {}), dict):
        raise ValueError("compiled pack metadata and sourceSha256 must be objects")
    return {path: digest for path, digest in meta.get("sourceSha256", {}).items()
            if path not in source_paths and not path.startswith(("data/packs/", "data/poe2/"))}


def build_adopted(old_entries, new_entries, kinds, candidates, packs, selection, baseline, source_paths):
    old = {kind: {key_token(key): (key, value) for key, value in entries}
           for kind, entries in old_entries.items()}
    new = {kind: {key_token(key): (key, value) for key, value in entries}
           for kind, entries in new_entries.items()}
    old_skills, new_skills = old.get("skills", {}), new.get("skills", {})
    legacy_bases = (any(not key.startswith("Metadata/") for key, _ in old_entries.get("bases", ())) and
                    any(key.startswith("Metadata/") for key, _ in new_entries.get("bases", ())))
    links, ids, borrowed, unmapped, granted_references, pending_references = pack_links(
        packs, legacy_bases=legacy_bases)
    resolved = {}
    unresolved = []
    for kind, token in dict.fromkeys((*links, *granted_references)):
        source = kind, token
        owners = links[source] - borrowed.keys()
        reference_owners = granted_references[source]
        if token in old.get(kind, {}):
            owners.update(reference_owners - borrowed.keys())
            if owners:
                resolved[source] = owners
        else:
            owners.update(reference_owners)
            if owners:
                unresolved.append({"kind": kind, "key": json.loads(token), "contentIds": sorted(owners)})
    items = []
    base_key_review = []
    changes = {"added": set(), "removed": set()}
    for kind, group in kinds.items():
        for collision in group.get("ambiguousNames", []):
            owners = {owner for row in collision["old"]
                      for owner in resolved.get((kind, key_token(row["key"])), ())}
            if owners:
                base_key_review.append({**collision, "contentIds": sorted(owners), "ambiguous": True})
        for item in group["items"]:
            classification = item["classification"]
            if item.get("matchBasis") == "displayName":
                owners = resolved.get((kind, key_token(item["key"])))
                if owners:
                    base_key_review.append({"name": item["name"], "old": [{"key": item["key"]}],
                                            "new": [{"key": item["newKey"]}], "contentIds": sorted(owners),
                                            "ambiguous": False})
            if classification == "unchanged" or item.get("occurrenceFromEnd", 1) > 1:
                continue
            source = (kind, key_token(item["key"]))
            if classification == "added":
                changes["added"].add(source)
            if source in resolved:
                if classification == "removed":
                    changes["removed"].add(source)
                items.append({"contentIds": sorted(resolved[source]), "kind": kind, **item})
    uncovered = {path for pack in packs for path in uncovered_source_hashes(pack, source_paths)}
    old_gems, new_gems = old.get("gems", {}), new.get("gems", {})
    return {
        "resolved": dict(Counter(kind for kind, _ in resolved)),
        "unresolved": unresolved,
        "borrowed": borrowed_items(borrowed, new_gems) if borrowed else [],
        "unmappedSources": unmapped,
        "pendingReferences": [
            {"contentId": owner, "ref": ref, "inNew": key_token(ref) in new_skills}
            for owner, ref in sorted(pending_references)
        ],
        "baselineCheck": baseline_check(ids, baseline) if baseline is not None else {},
        "uncoveredInputs": sorted(uncovered),
        "items": items,
        **({"baseKeyReview": base_key_review} if base_key_review else {}),
        "candidates": adopted_candidates(candidates, resolved, changes, old_gems, new_gems),
        "selection": selection_changes(resolved, old_skills, new_skills, selection)
        if selection is not None else [],
    }


def migration_input(baseline, our_ids, adopted):
    entries = baseline["entries"]
    generation = baseline["contentGeneration"]
    if type(generation) is not int or generation < 0:
        raise ValueError("baseline contentGeneration must be an unsigned integer")
    reasons = {kind: defaultdict(list) for kind in entries}

    def mark(owner, reason):
        kind, key = baseline_key(owner)
        if key in entries.get(kind, {}) and reason not in reasons[kind][key]:
            reasons[kind][key].append(reason)

    for reason in ("meaning", "semanticReview", "removed", "selection"):
        for item in our_ids[reason]:
            for owner in item["contentIds"]:
                mark(owner, reason)
    for owner in our_ids.get("baseKeyReview", []):
        mark(owner, "baseKeyReview")
    for item in adopted["borrowed"]:
        mark(item["contentId"], "borrowed")
    for item in adopted["unresolved"]:
        for owner in item["contentIds"]:
            mark(owner, "unresolved")
    for kind, check in adopted["baselineCheck"].items():
        for key in check["onlyInBaseline"]:
            reasons[kind][key].append("missingFromPacks")
    for item in our_ids["newReferences"]:
        mark(item["contentId"], "newReference")

    needs_decision = {kind: sorted(keys) for kind, keys in reasons.items()}
    return {
        "format": "data/migrations/README.md",
        "schemaVersion": 1,
        "fromGeneration": generation,
        "toGeneration": generation + 1,
        "file": f"data/migrations/gen{generation}-to-gen{generation + 1}.json",
        "kinds": list(entries),
        "sourceIdCounts": {kind: len(keys) for kind, keys in entries.items()},
        "needsDecision": needs_decision,
        "needsDecisionReasons": {kind: dict(keys) for kind, keys in reasons.items()},
        "keepCandidates": {kind: len(keys) - len(needs_decision[kind]) for kind, keys in entries.items()},
    }
