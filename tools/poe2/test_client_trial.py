"""Check isolation even on machines without the local client exports."""
import json
import os
from pathlib import Path
import subprocess

import pytest

import client_trial as trial


def test_trial_rules_share_one_target_aware_pack():
    raw = (trial.ROOT / "data/packs/rules.json").read_bytes()
    rules = trial.make_rules(raw, json.loads(trial.combat_answers.ANSWER.read_bytes()))
    trial.check_trial(rules, "rules", 2)
    assert rules["bleed"]["durationSeconds"] == 8
    assert rules["bleed"]["playerDurationSeconds"] == 5
    assert rules["bleed"]["damagePercentPerMinute"] == 1800
    assert rules["poison"]["durationSeconds"] == 4 and rules["ignite"]["durationSeconds"] == 5
    assert rules["armour"]["brokenEnemyHitDamageTakenPercent"] == 25
    assert json.loads(raw)["bleed"]["durationSeconds"] == 5


@pytest.mark.parametrize("overrides", [
    {"gameVersion": "0.5"}, {"gameVersion": "1.0.0"}, {"playable": True},
    {"playable": 0}, {"contentGeneration": True}, {"buildId": "1234567890abcdef"},
])
def test_reject_stamped_or_mixed_inputs(overrides):
    meta = dict(schema="skyrimpoe.items", schemaVersion=5, game="poe2",
                contentGeneration=1, gameVersion="1.0-preview", playable=False)
    with pytest.raises(ValueError):
        trial.check_trial({"meta": {**meta, **overrides}}, "items", 5)


def test_native_mixed_trial_rejected(tmp_path):
    exe = os.getenv("POE_PLUGIN_TEST_EXE")
    if not exe or not trial.OUTPUT.is_file():
        pytest.skip("Local integrated 1.0 trial and native test executable required")
    path = tmp_path / "trial.json"
    command = [Path(exe), "--check-client-trial", path]
    raw = trial.OUTPUT.read_bytes()
    path.write_bytes(raw)
    subprocess.run(command, check=True)
    old_bases = ("base.Lumen_Mace", "base.Colosseum_Plate", "base.Artillery_Bow", "base.Obliterator_Bow",
                 "base.Bleak_Crossbow", "base.Engraved_Crossbow", "base.Varnished_Crossbow",
                 "base.Dyad_Crossbow", "base.Gemini_Crossbow", "base.Twin_Crossbow",
                 "base.Blackfire_Crossbow", "base.Champion_Cuirass",
                 "base.Execratus_Hammer", "base.Dedalian_Crossbow", "base.Crown_Mace", "base.Marching_Mace", "base.Plated_Mace", "base.Morning_Star",
                 "base.Brigand_Mace", "base.Marauding_Mace", "base.Conqueror_Plate", "base.Construct_Hammer", "base.Fortified_Hammer",
                 "base.Corvus_Mantle", "base.Devout_Garb", "base.Elegant_Crossbow", "base.Piercing_Crossbow",
                 "base.Enlightened_Robe", "base.Heroic_Armour", "base.Revered_Vestments",
                 "base.Alloy_Crossbow", "base.Exquisite_Vest")
    for field in (*old_bases, "missingArmourPenalty", "missingRain", "missingHail", "missingSiphon", "missingSnap", "wrongHailMana", "missingReload", "rainCount", "missingCrossbowImplicit", "items", "tree", "rules", "core", "playable", "fireball", "defence", "bleed", "stamp",
                  "duplicateCraft", "ashIgnite", "penetration", "oldChain", "legacyRobe", "legacyVest", "legacyImpact", "legacyBrutality", "legacyTribal", "missingRate", "zeroRate", "badRate"):
        data = json.loads(raw)
        if field == "missingRain":
            del data["core"]["gems"]["gem.RainOfArrows"]
        elif field == "missingHail":
            del data["core"]["gems"]["gem.HailstormRounds"]
        elif field == "missingSiphon":
            del data["core"]["gems"]["gem.SiphonElements"]
        elif field == "missingSnap":
            del data["core"]["gems"]["gem.Snap"]
        elif field == "wrongHailMana":
            data["core"]["gems"]["gem.HailstormRounds"]["effects"][1]["levels"]["20"]["cost"]["Mana"] = 0
        elif field == "missingReload":
            del next(row for row in data["items"]["bases"] if row["id"] == "base.Bleak_Crossbow")["reloadMs"]
        elif field == "missingArmourPenalty":
            del next(row for row in data["items"]["bases"] if row["id"] == "base.Aureate_Targe")["armourMovementPenaltyPct"]
        elif field == "rainCount":
            data["core"]["gems"]["gem.RainOfArrows"]["effects"][0]["statSets"][0]["levels"]["20"]["values"][0] = 1
        elif field == "missingCrossbowImplicit":
            bases = data["items"]["bases"]
            next(row for row in bases if row["id"] == "base.Dyad_Crossbow")["implicitLines"].clear()
        elif field in ("items", "tree", "core"):
            data[field] = json.loads((trial.ROOT / f"data/packs/gen1/{field}.json").read_bytes())
        elif field == "rules":
            data[field] = json.loads((trial.ROOT / "data/packs/rules.json").read_bytes())
        elif field == "playable":
            data[field] = True
        elif field == "fireball":
            data["core"]["gems"]["gem.Fireball"]["effects"][0]["statSets"][0]["levels"]["1"]["values"][1] = 15
        elif field == "duplicateCraft":
            data["core"]["gems"]["sup.LightningPenetration"]["source"]["Tier"] = 2
        elif field == "ashIgnite":
            data["core"]["gems"]["gem.HeraldOfAsh"]["effects"][0]["statSets"][1]["stats"].remove("always_ignite")
        elif field == "penetration":
            data["core"]["gems"]["sup.ColdPenetration"]["effects"][0]["statSets"][0]["constantStats"][0][1] = 60
        elif field in ("missingRate", "zeroRate", "badRate"):
            cost = data["core"]["gems"]["gem.Cyclone"]["effects"][0]["levels"]["1"]["cost"]
            if field == "missingRate":
                del cost["ManaPerMinute"]
            else:
                cost["ManaPerMinute"] = 0 if field == "zeroRate" else 439
        elif field == "oldChain":
            chain = data["core"]["gems"]["sup.Chain1"]["effects"][0]["statSets"][0]["constantStats"]
            next(pair for pair in chain if pair[0].endswith("_after_chaining"))[0] = "support_chain_hit_damage_+%_final"
        elif field in ("legacyImpact", "legacyBrutality"):
            old = json.loads((trial.ROOT / "data/packs/gen1/core.json").read_bytes())
            key = "sup.EnduringImpact1" if field == "legacyImpact" else "sup.Brutality1"
            data["core"]["gems"][key] = old["gems"][key]
        elif field in (*old_bases, "legacyRobe", "legacyVest", "legacyTribal"):
            old = json.loads((trial.ROOT / "data/packs/gen1/items.json").read_bytes())
            base_id = {"legacyRobe": "base.Arcane_Raiment", "legacyVest": "base.Armoured_Vest",
                       "legacyTribal": "base.Tribal_Bow"}.get(field, field)

            def base(pack):
                return next(row for row in pack["bases"] if row["id"] == base_id)

            base(data["items"])["implicitLines"] = base(old)["implicitLines"]
        elif field == "defence":
            data["core"]["tables"]["expectedDefense"][79]["bestArmour"] = 1436
        elif field == "bleed":
            data["rules"]["bleed"]["playerDurationSeconds"] = 8
        else:
            data["items"]["meta"]["buildId"] = "1234567890abcdef"
        path.write_bytes(json.dumps(data, ensure_ascii=False).encode())
        result = subprocess.run(command, capture_output=True)
        assert result.returncode == 1 and b"[FAIL]" in result.stderr, field
