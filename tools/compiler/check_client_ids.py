"""Audit the 1.0 trial against the saved generation-one IDs without changing their baseline."""
import argparse
import hashlib
import json

from compile_tree_poe2 import BASELINE_PATH, ROOT, make_id_baseline
from client_version import TRIAL_BUILD
from extract import write_atomic
from popular_catalog_game10 import development_forms

BUILD = TRIAL_BUILD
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
SIPHON = "gem.SiphonElements"
SIPHON_FORM = {"formId": "0x00094B", "editorId": "SPOE_Gem_SiphonElements"}
SNAP = "gem.Snap"
SNAP_FORM = {"formId": "0x00094C", "editorId": "SPOE_Gem_Snap"}
BANNER = "gem.WarBanner"
BANNER_FORM = {"formId": "0x00094D", "editorId": "SPOE_Gem_WarBanner"}
MARK = "gem.SnipersMark"
MARK_FORM = {"formId": "0x00094E", "editorId": "SPOE_Gem_SnipersMark"}
OFFERING = "gem.SoulOffering"
OFFERING_FORM = {"formId": "0x00094F", "editorId": "SPOE_Gem_SoulOffering"}
FRAGMENTS = "gem.FragmentationRounds"
FRAGMENTS_FORM = {"formId": "0x000950", "editorId": "SPOE_Gem_FragmentationRounds"}
# key: (form, English name, Korean name, shape, granted effects, colour)
DEVELOPMENT_GEMS = {
    RAIN: (RAIN_FORM, "Rain of Arrows", "화살비", "S7", ["RainOfArrowsPlayer"], 2),
    HAIL: (HAIL_FORM, "Hailstorm Rounds", "우박폭풍 탄환", "S7", ["HailstormRoundsAmmoPlayer", "HailstormRoundsPlayer"], 4),
    SIPHON: (SIPHON_FORM, "Siphon Elements", "원소 착취", "S8", ["SiphonElementsPlayer"], 3),
    SNAP: (SNAP_FORM, "Snap", "돌발", "S3", ["SnapPlayer"], 3),
    BANNER: (BANNER_FORM, "War Banner", "전쟁 깃발", "S8", ["WarBannerReservationPlayer", "WarBannerPlayer"], 4),
    MARK: (MARK_FORM, "Sniper's Mark", "저격수의 징표", "S13", ["SnipersMarkPlayer"], 2),
    OFFERING: (OFFERING_FORM, "Soul Offering", "영혼 공물", "S13", ["SoulOfferingPlayer"], 3),
    FRAGMENTS: (FRAGMENTS_FORM, "Fragmentation Rounds", "파편 탄환", "S7",
                ["FragmentationRoundsAmmoPlayer", "FragmentationRoundsPlayer"], 4),
    "gem.FreezingMark": ({"formId": "0x000953", "editorId": "SPOE_Gem_FreezingMark"},
        "Freezing Mark", "동결의 징표", "S13", ["FreezingMarkPlayer"], 4),
    "gem.Snipe": ({"formId": "0x000954", "editorId": "SPOE_Gem_Snipe"},
        "Snipe", "저격", "S7", ["SnipePlayer"], 2),
    "gem.Engage": ({"formId": "0x000955", "editorId": "SPOE_Gem_Engage"},
        "Engage", "교전", "S4", ["EngagePlayer"], 4),
    "gem.Eviscerate": ({"formId": "0x000956", "editorId": "SPOE_Gem_Eviscerate"},
        "Eviscerate", "내장 적출", "S5", ["EvisceratePlayer"], 4),
    "gem.Sandblast": ({"formId": "0x000957", "editorId": "SPOE_Gem_Sandblast"},
        "Sandblast", "모래돌풍", "S13", ["SandblastPlayer"], 4),
    "gem.FrostBomb": ({"formId": "0x000958", "editorId": "SPOE_Gem_FrostBomb"},
        "Frost Bomb", "서리 폭탄", "S3", ["FrostBombPlayer"], 3),
    "gem.ElementalWeakness": ({"formId": "0x000959", "editorId": "SPOE_Gem_ElementalWeakness"},
        "Elemental Weakness", "원소 약화", "S3", ["ElementalWeaknessPlayer"], 3),
    "gem.WindDancer": ({"formId": "0x00095A", "editorId": "SPOE_Gem_WindDancer"},
        "Wind Dancer", "바람의 무희", "S8", ["WindDancerPlayer", "TriggeredWindDancerPlayer"], 2),
    "gem.GhostDance": ({"formId": "0x00095B", "editorId": "SPOE_Gem_GhostDance"},
        "Ghost Dance", "혼의 춤", "S8", ["GhostDancePlayer"], 4),
    "gem.InfernalCry": ({"formId": "0x00095C", "editorId": "SPOE_Gem_InfernalCry"},
        "Infernal Cry", "지옥불 함성", "S13", ["InfernalCryPlayer", "InfernalCryCorpseExplosionPlayer"], 1),
    "gem.WhispersOfTheDamned": ({"formId": "0x00095D", "editorId": "SPOE_Gem_WhispersOfTheDamned"},
        "Whispers of the Damned", "저주받은 자의 속삭임", "S13", ["WhispersOfTheDamnedPlayer"], 4),
    "sup.MagnifiedArea2": ({"formId": "0x00095E", "editorId": "SPOE_Gem_SupMagnifiedArea2"},
        "Magnified Area II", "범위 확대 II", "S11", ["SupportMagnifiedAreaPlayerTwo"], 3),
    "sup.ProlongedDuration2": ({"formId": "0x00095F", "editorId": "SPOE_Gem_SupProlongedDuration2"},
        "Prolonged Duration II", "지속시간 연장 II", "S11", ["ProlongedDurationSupportPlayerTwo"], 1),
    "sup.CooldownRecovery2": ({"formId": "0x000960", "editorId": "SPOE_Gem_SupCooldownRecovery2"},
        "Cooldown Recovery II", "재사용 대기시간 회복 II", "S11", ["SupportCooldownRecoveryPlayerTwo"], 2),
    "sup.RapidAttacks2": ({"formId": "0x000961", "editorId": "SPOE_Gem_SupRapidAttacks2"},
        "Rapid Attacks II", "빠른 공격 II", "S11", ["SupportRapidAttacksPlayerTwo"], 2),
    "sup.ElementalArmament2": ({"formId": "0x000962", "editorId": "SPOE_Gem_SupElementalArmament2"},
        "Elemental Armament II", "원소 병기 II", "S11", ["SupportElementalArmamentPlayerTwo"], 1),
    "sup.CloseCombat2": ({"formId": "0x000963", "editorId": "SPOE_Gem_SupCloseCombat2"},
        "Close Combat II", "근접 전투 II", "S11", ["SupportCloseCombatPlayerTwo"], 2),
    **development_forms(),
}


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
    occupied = {entry["formId"] for entry in ledger["entries"]}
    editors = set(by_editor)
    for key, (form, name, name_ko, shape, effects, colour) in DEVELOPMENT_GEMS.items():
        if key not in gems:
            continue
        gem = gems[key]
        if (form["formId"] in occupied or form["editorId"] in editors
                or gem.get("contentId") != key or gem.get("nameKo") != name_ko or gem.get("shape") != shape
                or gem.get("ready") is not True or gem["source"]["grantedEffectId"] != effects[0]
                or [row.get("grantedEffectId") for row in gem["effects"]] != effects
                or gem["effects"][0]["color"] != colour or (shape == "S11") != key.startswith("sup.")):
            raise ValueError(f"Invalid development {name} identity")
        occupied.add(form["formId"])
        editors.add(form["editorId"])
        forms[key] = form.copy()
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
    if set(gems) != old["gem"].keys() | old["sup"].keys() | DEVELOPMENT_GEMS.keys():
        raise ValueError("Gem or support roster changed")
    for key, gem in gems.items():
        if key != gem["contentId"] or gem["effects"][0]["support"] != key.startswith("sup."):
            raise ValueError(f"Gem identity changed: {key}")
    previous = json.loads((ROOT / "data/packs/gen1/items.json").read_bytes())
    delta = {}
    for section in ("bases", "affixes", "currencies", "charms"):
        before, after = index(previous[section]), index(candidate["items"][section])
        # A saved ID must never vanish. Only the affixes that the compiler reports as new in 1.0 may come on top.
        added = set(candidate["items"]["meta"]["trial"]["addedAffixes"]) if section == "affixes" else set()
        if added & before.keys() or before.keys() | added != after.keys():
            raise ValueError(f"Changed roster: {section}")
        delta[section] = sorted(key for key, row in after.items() if key not in added and row != before[key] and
                                {k: v for k, v in row.items() if k != "clientItemClass"} != before[key])
    return {"playable": False, "trialSha256": sha(raw), "baselineSha256": sha(baseline),
            "scope": "Tree fingerprint changes include edges. Item changes include names and ranges. No save migration.",
            "addedAffixes": candidate["items"]["meta"]["trial"]["addedAffixes"],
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
