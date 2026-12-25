#!/usr/bin/env python3
"""Compare adopted equipment and first-roll candidates without building a playable pack."""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import sys

if __package__ in ("", None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))

import compile_items_poe2 as items
from client_version import CLIENT_VERSION, POB_CLIENT_GAME, POB_CLIENT_VERSION
from diffinputs import read_game_manifest, used_affix_changes
from extract import InputFiles, RAW_ROOT, base_entries, json_bytes, write_atomic
from extract_tree_game10 import DEFAULT_GAME
from preview_tree_poe2 import DEFAULT_POB, POB_VERSION

PREVIEW = RAW_ROOT / f"1.0-preview-pob-{POB_VERSION}"
OUTPUT = RAW_ROOT / f"items-1.0-preview-pob-{POB_VERSION}" / "review.json"
OLD_GAME = DEFAULT_GAME.with_name("out-0.5.5h")
CLIENT_OUTPUT = RAW_ROOT / "items-1.0-client" / "review.json"
RING_IMPLICIT = "ItemCanAlsoRollRingMods"
IMPLICIT_FIELDS = ("Name", "Tags", "GrantedEffectsPerLevel",
                   *(f"Stat{i}{suffix}" for i in range(1, 9) for suffix in ("", "Value")))


def read(path):
    return json.loads(path.read_bytes())


def game_manifest(game, version):
    manifest = read_game_manifest(game, set(), required=True)
    if manifest["tag"] != f"poe2_production/tags/{version}" or manifest["missingFiles"] or manifest.get("schemaErrors"):
        raise ValueError(f"Expected a complete {version} snapshot")
    return manifest


def snapshot(raw, pob, game, version, pob_version):
    manifest = game_manifest(game, version)
    files = InputFiles(pob)
    entries = base_entries(files, files.lua(Path("Modules/Data.lua")))
    meta = read(raw / "meta.json")
    if (meta["pobVersion"] != pob_version or any(meta["sourceSha256"].get(k) != v for k, v in files.sha256.items())
            or entries != read(raw / "bases.json")):
        raise ValueError(f"Unverified PoB {pob_version} bases")
    source = items.Sources(pob, game / "tables/data/balance")
    source.pob = files
    return [items.Base(r["file"], r["key"], r["loaded"], items.lua_fields(r["value"])) for r in entries], source, manifest


def verified_hashes(source, manifest):
    for logical, digest in source.hashes.items():
        path = "tables/data/balance/" + logical.removeprefix("game/")
        if manifest["files"].get(path) != digest:
            raise ValueError(f"Unverified game input: {path}")
    return dict(sorted(source.hashes.items()))


def tags(row):
    return set((row["Tags"] or {}).get("Ids", []))


def implicit_ids(row):
    return (row["Implicit_Mods"] or {}).get("Ids", [])


def fixed_roll_tags(base, mods):
    # Only the known ring-enabling implicit has verified first-roll tag semantics.
    if RING_IMPLICIT not in implicit_ids(base):
        return set()
    mod = mods[RING_IMPLICIT]
    if ((mod["Stat1"] or {}).get("Id") != "display_item_can_also_roll_ring_mods" or "ring" not in tags(mod)):
        raise ValueError(f"Review fixed roll tags: {RING_IMPLICIT}")
    return {"ring"}


def weights(mod):
    if mod.get("GenerationWeight_Values"):
        raise ValueError(f"Review generation weights: {mod['Id']}")
    keys = mod["SpawnWeight_Tags"]["Ids"]
    return list(zip(keys, mod["SpawnWeight_Values"], strict=True))


def adopted_affixes(pack, previous, current):
    changed = {r["id"]: r for r in used_affix_changes({"items": pack}, previous, current)}
    if any("absent" in row for row in changed.values()):
        raise ValueError("An adopted affix ID has disappeared")
    adopted = [a for a in pack["affixes"] if a["rollable"]]
    if len({a["id"] for a in adopted}) != len(adopted):
        raise ValueError("Duplicate rollable affix ID")
    rolls = []
    for affix in adopted:
        key = affix["id"].removeprefix("affix.")
        old, new = previous[key], current[key]
        if (old["Level"] != affix["level"] or old["GenerationType"]["Id"].lower() != affix["type"]
                or any(old[k] != new[k] for k in ("Domain", "Level", "GenerationType", "Families"))):
            raise ValueError(f"Review level, side, domain or family: {key}")
        rolls.append((affix, weights(old), weights(new)))
    return changed, rolls


def compare_weights(pack, variants, previous, current):
    # Gen1ItemRoll.cpp GetGen1AffixCandidates. A fresh item has no excluded groups or added tags.
    # Each row records the minimum affix level rather than assuming a particular player level.
    changed, adopted = adopted_affixes(pack, previous, current)
    results = {}
    totals = Counter()
    owners, bases = {}, {}
    for affix, before, after in adopted:
        identifier = affix["id"]
        key = identifier.removeprefix("affix.")
        old, new = previous[key], current[key]
        packed = list(zip(affix["weightKey"], affix["weightVal"], strict=True))
        impacts = {}
        for base_id, (domain, original, pob_tags, client_tags) in variants.items():
            if affix["domain"] != domain:
                continue
            value = items.first_weight(packed, original)
            if value != items.first_weight(before, original):
                raise ValueError(f"Playable first weight differs from 0.5: {base_id}, {key}")
            comparisons = {name: items.first_weight(after, population) for name, population in (
                ("weightsOnly", original), ("pobTags", pob_tags), ("clientTagDelta", client_tags))}
            if any(weight != value for weight in comparisons.values()):
                impacts[base_id] = {"before": value, **comparisons}
                for name, weight in comparisons.items():
                    if weight != value:
                        owners.setdefault(name, set()).add(identifier)
                        bases.setdefault(name, set()).add(base_id)
                        direction = "added" if value == 0 else "removed" if weight == 0 else "reweighted"
                        totals[f"{name}.{direction}"] += 1
        if impacts or identifier in changed:
            fields = changed.get(identifier, {}).get("fields", [])
            results[identifier] = {"minAffixLevel": affix["level"], "side": affix["type"],
                                   "changedFields": fields,
                                   "statChanges": {f: [old.get(f), new.get(f)] for f in fields if f.startswith("Stat")},
                                   "firstRoll": impacts}
    affected = {k for k, v in results.items() if v["firstRoll"]}
    return {"adopted": len(pack["affixes"]), "rollable": len(adopted), "changed": len(changed),
            "rollableChanged": sum(a["id"] in changed for a, _, _ in adopted),
            "firstRollChanged": len(affected), "pairCounts": dict(sorted(totals.items())),
            "byScenario": {k: {"affixes": len(owners[k]), "bases": len(bases[k])} for k in sorted(owners)}}, results


def old_baseline(old_bases, old, pack):
    previous = items.GameBases(old)
    compiled, _, sources = items.compile_bases(old_bases, previous)
    for field in ("id", "nameEn", "nameKo", "tags", "family", "dropLevel"):
        if [r[field] for r in compiled] != [r[field] for r in pack["bases"]]:
            raise ValueError(f"Playable {field} differs from recompiled 0.5 bases")
    return previous, compiled, sources


def indexed(source, name):
    values = source.table(name)
    result = {r["Id"]: r for r in values}
    if len(result) != len(values):
        raise ValueError(f"Duplicate game key in {name}")
    return result


def build_review(old_pob=items.DEFAULT_POB, new_pob=DEFAULT_POB, old_game=OLD_GAME, game=POB_CLIENT_GAME):
    old_bases, old, old_manifest = snapshot(items.DEFAULT_RAW, old_pob, old_game, "0.5.5h", "0.23.1")
    new_bases, new, new_manifest = snapshot(PREVIEW, new_pob, game, POB_CLIENT_VERSION, POB_VERSION)
    pack = read(items.DEFAULT_OUT)
    previous, compiled, sources = old_baseline(old_bases, old, pack)

    client = indexed(new, "baseitemtypes")
    localized = indexed(new, "korean/baseitemtypes")
    pob = {b.name: b for b in new_bases}
    if len(pob) != len(new_bases):
        raise ValueError("Duplicate PoB base key")
    changes, variants, seen = {}, {}, set()
    # Keep client and PoB hypotheses separate, especially for the 1.0 shield subclasses.
    for row in compiled:
        base_id = row["id"]
        before = previous.match(sources[base_id])
        key = before["Id"]
        if key in seen or pob[key].values["name"] != before["Name"]:
            raise ValueError(f"Ambiguous 0.5 to 1.0 mapping: {key}")
        seen.add(key)
        after = client[key]
        fields = [f for f in ("Name", "DropLevel", "ItemClass", "Implicit_Mods") if before[f] != after[f]]
        if previous.korean[key] != localized[key]["Name"]:
            fields.append("NameKo")
        original = frozenset(row["tags"])
        preview = items.remove_genesis(pob[key].tags)
        # Client base rows do not carry inherited class tags. Preserve the old inherited tags.
        delta = (original - (tags(before) - tags(after))) | (tags(after) - tags(before))
        if fields or preview != original or delta != original:
            changes[base_id] = {"gameId": key, "fields": fields, "family": row["family"],
                                "clientClass": after["ItemClass"]["Id"],
                                "fieldChanges": {f: [before[f], after[f]] if f != "NameKo" else
                                                 [previous.korean[key], localized[key]["Name"]] for f in fields},
                                "pobAdded": sorted(preview - original), "pobRemoved": sorted(original - preview),
                                "clientAdded": sorted(delta - original), "clientRemoved": sorted(original - delta)}
        domain = "jewel" if row["family"] == "Jewel" else "equipment"
        variants[base_id] = (domain, original, preview, delta)
    summary, affixes = compare_weights(pack, variants, previous.mods, indexed(new, "mods"))
    return {"schema": "skyrimpoe.firstRollReview", "pobVersion": POB_VERSION, "playable": False,
            "summary": {"bases": len(compiled), "baseFieldsChanged": sum(bool(x["fields"]) for x in changes.values()),
                        **summary}, "bases": changes, "affixes": affixes,
            "sourceSha256": {"before": verified_hashes(old, old_manifest), "after": verified_hashes(new, new_manifest)}}


def compare_client_rolls(pack, variants, previous, current):
    changed, adopted = adopted_affixes(pack, previous, current)
    name_changes = {}
    for affix in pack["affixes"]:
        identifier = affix["id"]
        key = identifier.removeprefix("affix.")
        old_name, new_name = previous[key].get("Name"), current[key].get("Name")
        if old_name != new_name:
            name_changes[identifier] = [old_name, new_name]
    counts = {key: Counter() for key in variants}
    totals = Counter()
    impacts = defaultdict(dict)
    for affix, before, after in adopted:
        packed = list(zip(affix["weightKey"], affix["weightVal"], strict=True))
        for base_id, (domain, direct_before, direct_after, fixed_before, fixed_after) in variants.items():
            if affix["domain"] != domain:
                continue
            old_direct = items.first_weight(before, direct_before)
            if old_direct != items.first_weight(packed, direct_before):
                raise ValueError(f"Playable first weight differs from 0.5: {base_id}, {affix['id']}")
            new_direct = items.first_weight(after, direct_after)
            old = items.first_weight(before, direct_before | fixed_before) if fixed_before else old_direct
            new = items.first_weight(after, direct_after | fixed_after) if fixed_after else new_direct
            counts[base_id].update({"directBefore": old_direct > 0, "directAfter": new_direct > 0,
                                    "before": old > 0, "after": new > 0})
            if old != new:
                totals["added" if old == 0 else "removed" if new == 0 else "reweighted"] += 1
                impacts[affix["id"]][base_id] = [old, new]

    rows = {}
    for identifier in sorted(changed.keys() | impacts.keys() | name_changes.keys()):
        key = identifier.removeprefix("affix.")
        before, after = previous[key], current[key]
        fields = changed.get(identifier, {}).get("fields", [])
        rows[identifier] = {"minAffixLevel": before["Level"], "side": before["GenerationType"]["Id"].lower(),
                            "changedFields": fields, "firstRoll": impacts.get(identifier, {}),
                            "fieldChanges": {field: [before.get(field), after.get(field)] for field in fields}}
        if identifier in name_changes:
            rows[identifier]["nameEnChange"] = name_changes[identifier]
    return {"adoptedAffixes": len(pack["affixes"]), "rollableAffixes": len(adopted),
            "changedAffixes": len(changed), "firstRollAffixes": len(impacts),
            "changedAffixNamesEn": len(name_changes),
            "firstRollPairCounts": dict(sorted(totals.items()))}, rows, counts


def build_client_review(old_pob=items.DEFAULT_POB, old_game=OLD_GAME, game=DEFAULT_GAME):
    old_bases, old, old_manifest = snapshot(items.DEFAULT_RAW, old_pob, old_game, "0.5.5h", "0.23.1")
    new_manifest = game_manifest(game, CLIENT_VERSION)
    new = items.Sources(old_pob, game / "tables/data/balance")
    pack_contents = items.DEFAULT_OUT.read_bytes()
    pack = json.loads(pack_contents)
    previous, compiled, sources = old_baseline(old_bases, old, pack)
    client = indexed(new, "baseitemtypes")
    localized = indexed(new, "korean/baseitemtypes")
    mods = indexed(new, "mods")

    pairs = {}
    seen = set()
    owners = defaultdict(list)
    for row in compiled:
        before = previous.match(sources[row["id"]])
        key = before["Id"]
        if key in seen:
            raise ValueError(f"Duplicate adopted game base: {key}")
        seen.add(key)
        after = client[key]
        owners[row["family"], after["Name"]].append(key)
        pairs[row["id"]] = before, after

    bases, variants, fixed = {}, {}, {}
    reported = set()
    transitions = Counter()
    for row in compiled:
        base_id = row["id"]
        before, after = pairs[base_id]
        key = before["Id"]
        family = row["family"]
        old_class, new_class = (base["ItemClass"]["Id"] for base in (before, after))
        old_implicit, new_implicit = implicit_ids(before), implicit_ids(after)
        columns = {"Name": [before["Name"], after["Name"]], "ItemClass": [old_class, new_class],
                   "NameKo": [previous.korean[key], localized[key]["Name"]],
                   "DropLevel": [before["DropLevel"], after["DropLevel"]],
                   "Implicit_Mods": [old_implicit, new_implicit]}
        changes = {field: values for field, values in columns.items() if values[0] != values[1]}
        if old_class != new_class:
            transitions[f"{old_class} -> {new_class}"] += 1

        implicit_changes = {}
        for mod_id in sorted(set(old_implicit) | set(new_implicit)):
            left = previous.mods[mod_id] if mod_id in old_implicit else None
            right = mods[mod_id] if mod_id in new_implicit else None
            if left is None or right is None:
                implicit_changes[mod_id] = "added" if left is None else "removed"
                continue
            fields = {field: [left.get(field), right.get(field)] for field in IMPLICIT_FIELDS
                      if left.get(field) != right.get(field)}
            if fields:
                implicit_changes[mod_id] = "updated"
                fixed[mod_id] = fields

        added, removed = tags(after) - tags(before), tags(before) - tags(after)
        # The extracts do not include class-tag inheritance. Retain the 0.5 pack's
        # base tags and apply the direct client delta and the known fixed modifier.
        original = frozenset(row["tags"])
        old_fixed, new_fixed = fixed_roll_tags(before, previous.mods), fixed_roll_tags(after, mods)
        domain = "jewel" if family == "Jewel" else "equipment"
        variants[base_id] = domain, original, (original - removed) | added, old_fixed, new_fixed
        bases[base_id] = {"gameId": key, "family": family, "fieldChanges": changes,
                          "tagDelta": {"added": sorted(added), "removed": sorted(removed)},
                          "fixedRollTags": [sorted(old_fixed), sorted(new_fixed)],
                          "implicitChanges": implicit_changes}
        if changes or added or removed or old_fixed or new_fixed or implicit_changes:
            reported.add(base_id)
        if "Name" in changes:
            bases[base_id]["oldNameAtNewGameIds"] = sorted(owners[family, before["Name"]])

    summary, affixes, counts = compare_client_rolls(pack, variants, previous.mods, mods)
    roll_bases = {base_id for affix in affixes.values() for base_id in affix["firstRoll"]}
    reported.update(roll_bases)
    bases = {base_id: base for base_id, base in bases.items() if base_id in reported}
    for base_id, base in bases.items():
        base["firstRollCandidates"] = dict(counts[base_id])
    return {"schema": "skyrimpoe.clientItemReview", "playable": False,
            "gameVersions": ["0.5.5h", CLIENT_VERSION], "baselinePoBVersion": "0.23.1",
            "nameLookupScope": {"oldNameAtNewGameIds": {"population": "adoptedBases", "sameFamily": True}},
            "firstRollScope": {
                "affixes": "adopted rollable pool, with the minimum item level met for each affix",
                "tags": "0.5 pack tags plus direct client tag changes and the verified ring implicit",
                "excluded": ["unverified class-tag inheritance", "new affixes", "subsequent rolls", "roll probabilities"],
            },
            "summary": {"bases": len(compiled), "reportedBases": len(bases), "firstRollBases": len(roll_bases),
                        "baseFieldsChanged": sum(bool(base["fieldChanges"]) for base in bases.values()),
                        "classTransitions": dict(sorted(transitions.items())), **summary},
            "bases": bases, "affixes": affixes, "implicitChanges": fixed,
            "fixedRollEvidence": {"implicitId": RING_IMPLICIT,
                                  "statId": "display_item_can_also_roll_ring_mods", "tag": "ring"},
            "sourceSha256": {"before": verified_hashes(old, old_manifest), "after": verified_hashes(new, new_manifest),
                             "baselinePoB": dict(sorted(old.pob.sha256.items())),
                             "baselinePack": hashlib.sha256(pack_contents).hexdigest()}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--old-pob", type=Path, default=items.DEFAULT_POB)
    parser.add_argument("--pob", type=Path, default=DEFAULT_POB)
    parser.add_argument("--old-game", type=Path, default=OLD_GAME)
    parser.add_argument("--game", type=Path, help="client tables. By default, the pinned client, or for PoB the client it exported")
    parser.add_argument("--client", action="store_true", help="compare client tables by stable game base ID")
    output_mode = parser.add_mutually_exclusive_group()
    output_mode.add_argument("--check", action="store_true")
    output_mode.add_argument("--stdout", action="store_true", help="emit JSON without writing a file")
    args = parser.parse_args()
    try:
        if args.client:
            report = build_client_review(args.old_pob, args.old_game, args.game or DEFAULT_GAME)
            output = CLIENT_OUTPUT
        else:
            report = build_review(args.old_pob, args.pob, args.old_game, args.game or POB_CLIENT_GAME)
            output = OUTPUT
        contents = json_bytes(report, indent=2)
        if args.stdout:
            sys.stdout.buffer.write(contents)
            return
        if not output.resolve().is_relative_to(RAW_ROOT.resolve()):
            raise ValueError("Item review must remain in the local raw directory")
        if args.check:
            if contents != output.read_bytes():
                raise ValueError("Item review differs from saved comparison")
        else:
            write_atomic(output, contents)
        print("Verified" if args.check else "Wrote", output.relative_to(items.ROOT), report["summary"])
    except (OSError, ValueError, KeyError) as exc:
        raise SystemExit(f"Item review failed: {exc}") from exc


if __name__ == "__main__":
    main()
