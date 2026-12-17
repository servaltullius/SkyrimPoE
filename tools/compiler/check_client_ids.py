"""Audit the 1.0 trial against the saved generation-one IDs without changing their baseline."""
import argparse
import hashlib
import json
from pathlib import Path

from compile_tree_poe2 import BASELINE_PATH, ROOT, make_id_baseline
from extract import write_atomic

BUILD = Path("G:/skyrim-build/SkyrimPoE/build")
TRIAL = BUILD / "client-trial.json"
REPORT = BUILD / "trial-ids.json"


def sha(raw):
    return hashlib.sha256(raw).hexdigest()


def index(rows):
    result = {}
    for row in rows:
        key = row["id"]
        if not key or key in result:
            raise ValueError(f"Duplicate or empty ID: {key}")
        result[key] = row
    return result


def compare(old, current):
    return {"added": sorted(current.keys() - old.keys()), "removed": sorted(old.keys() - current.keys()),
            "changed": sorted(key for key in old.keys() & current.keys() if old[key] != current[key])}


def choice_links(tree):
    links = {}
    effects = tree["choiceSkillData"]["effects"]
    for key, effect in effects.items():
        for stat_set in effect["statSets"]:
            if stat_set not in tree["choiceSkillData"]["statSets"]:
                raise ValueError(f"Missing stat set: {key}/{stat_set}")
    for node in tree["nodes"]:
        for option in node.get("choiceEffects", []):
            pair = (node["id"], option["effectId"])
            if pair in links:
                raise ValueError(f"Duplicate choice: {pair}")
            links[pair] = option
        for entry in (node, *node.get("choiceEffects", [])):
            if grant := entry.get("grantSkill"):
                if grant["id"] not in effects or effects[grant["id"]]["active"] != grant["active"]:
                    raise ValueError(f"Broken skill grant: {grant['id']}")
    for node in tree["nodes"]:
        for gate in node.get("requiresChoice", []):
            if (gate["nodeId"], gate["effectId"]) not in links:
                raise ValueError(f"Broken branch: {node['id']}")
    return [{"node": node, "effect": effect, "deferred": bool(option.get("deferred")),
             "grant": option.get("grantSkill", {}).get("id")}
            for (node, effect), option in sorted(links.items())]


HAIL = "gem.HailstormRounds"
HAIL_FORM = {"formId": "0x000949", "editorId": "SPOE_Gem_HailstormRounds"}
RAIN = "gem.RainOfArrows"
RAIN_FORM = {"formId": "0x000948", "editorId": "SPOE_Gem_RainOfArrows"}


def gem_forms(gems, ledger, records):
    """Describe only the changes to gen1 records needed by the isolated trial."""
    by_editor = {}
    for record in records:
        if record["record_type"] == "MiscItem":
            editor = record["editorid"]
            if editor in by_editor:
                raise ValueError(f"Duplicate gem editor: {editor}")
            by_editor[editor] = record
    forms, changes, used = {}, {}, set()
    for entry in ledger["entries"]:
        key = entry["contentId"]
        if key not in gems:
            continue
        editor, local = entry["editorId"], entry["formId"]
        if (key in forms or local in used or editor not in by_editor or entry["type"] != "MISC"
                or entry["category"] != "gem" or entry["status"] != "active" or gems[key]["contentId"] != key):
            raise ValueError(f"Invalid gem form: {key}")
        fields = {}
        for op in by_editor[editor]["ops"]:
            field = op["field_path"]
            if field in ("Name", "Model.File"):
                if field in fields:
                    raise ValueError(f"Duplicate gem field: {key}/{field}")
                fields[field] = op["value"]
        if not fields.get("Name") or not fields.get("Model.File"):
            raise ValueError(f"Incomplete gem form: {key}")
        used.add(local)
        forms[key] = {"formId": local, "editorId": editor}
        gem = gems[key]
        if gem["source"].get("variantId") == "ElementalPenetrationSupport":
            if gem["effects"][0]["color"] != 3:
                raise ValueError(f"Unexpected penetration colour: {key}")
            desired = {"Name": "보조 젬: " + gem["nameKo"], "Model.File": r"Clutter\Gemstones\Sapphire.nif"}
            delta = {k: {"before": fields[k], "after": v} for k, v in desired.items() if fields[k] != v}
            if delta:
                changes[key] = delta
        elif gem["nameKo"] not in fields["Name"]:
            raise ValueError(f"Review changed gem name: {key}")
    if RAIN in gems:
        rain = gems[RAIN]
        if (RAIN_FORM["formId"] in {e["formId"] for e in ledger["entries"]} or RAIN_FORM["editorId"] in by_editor
                or rain.get("contentId") != RAIN or rain.get("nameKo") != "화살비" or rain.get("shape") != "S7" or rain.get("ready") is not True
                or rain["source"]["grantedEffectId"] != "RainOfArrowsPlayer" or rain["effects"][0]["color"] != 2):
            raise ValueError("Invalid development Rain of Arrows identity")
        forms[RAIN] = RAIN_FORM.copy()
    if HAIL in gems:
        hail = gems[HAIL]
        if (HAIL_FORM["formId"] in {e["formId"] for e in ledger["entries"]} or HAIL_FORM["editorId"] in by_editor
                or hail.get("contentId") != HAIL or hail.get("nameKo") != "우박폭풍 탄환" or hail.get("shape") != "S7"
                or hail.get("ready") is not True or hail["source"]["grantedEffectId"] != "HailstormRoundsAmmoPlayer"
                or hail["effects"][0]["color"] != 4 or len(hail["effects"]) != 2):
            raise ValueError("Invalid development Hailstorm Rounds identity")
        forms[HAIL] = HAIL_FORM.copy()
    if forms.keys() != gems.keys():
        raise ValueError("Missing gem form")
    return {"forms": forms, "recordChanges": changes}


def audit(raw):
    candidate = json.loads(raw)
    if candidate["schema"] != "skyrimpoe.clientTrial/1" or candidate["playable"] is not False:
        raise ValueError("Expected an isolated trial")
    baseline = BASELINE_PATH.read_bytes()
    old = json.loads(baseline)["entries"]
    tree = candidate["tree"]
    fingerprints = make_id_baseline(tree)["entries"]
    tree_delta = {kind: compare(old[kind], rows) for kind, rows in fingerprints.items()}
    gems = candidate["core"]["gems"]
    if set(gems) != old["gem"].keys() | old["sup"].keys() | {RAIN, HAIL}:
        raise ValueError("Gem or support roster changed")
    for key, gem in gems.items():
        if key != gem["contentId"] or gem["effects"][0]["support"] != (key in old["sup"]):
            raise ValueError(f"Gem identity changed: {key}")
    previous = json.loads((ROOT / "data/packs/gen1/items.json").read_bytes())
    delta = {}
    for section in ("bases", "affixes", "currencies", "charms"):
        before, after = index(previous[section]), index(candidate["items"][section])
        if before.keys() != after.keys():
            raise ValueError(f"Changed roster: {section}")
        delta[section] = sorted(key for key, row in after.items() if row != before[key] and
                                {k: v for k, v in row.items() if k != "clientItemClass"} != before[key])
    return {"playable": False, "trialSha256": sha(raw), "baselineSha256": sha(baseline),
            "scope": "Tree fingerprint changes include edges. Item changes include names and ranges. No save migration.",
            "tree": tree_delta, "choices": choice_links(tree), "items": delta,
            "gemForms": gem_forms(candidate["core"]["gems"], json.loads((ROOT / "esp/formid-ledger.json").read_bytes()),
                                  json.loads((ROOT / "esp/records.json").read_bytes())),
            "gemData": sorted(candidate["core"]["meta"]["gemSource"]["trialApplied"])}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = audit(TRIAL.read_bytes())
    raw = (json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True) + chr(10)).encode()
    if args.check:
        if REPORT.read_bytes() != raw:
            raise SystemExit("Stale trial ID report")
    else:
        if REPORT.resolve() != BUILD.resolve() / REPORT.name:
            raise SystemExit("Refusing redirected output")
        write_atomic(REPORT, raw)
    print("Tree", {kind: {k: len(v) for k, v in delta.items()} for kind, delta in report["tree"].items()})
    print("Choices", len(report["choices"]), "items", {k: len(v) for k, v in report["items"].items()})
