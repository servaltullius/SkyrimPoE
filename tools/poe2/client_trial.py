"""Build and verify a non-installable 1.0 trial with the actual native consumers."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

import assemble_core
import combat_answers
from client_version import CLIENT_VERSION
from extract import json_bytes, write_atomic

ROOT = assemble_core.ROOT
BUILD = Path("G:/skyrim-build/SkyrimPoE/build")
OUTPUT = BUILD / "client-trial.json"
TREE = ROOT / "data/poe2/raw/tree-1.0-preview-pob-0.25.0/source.json"
VERSION = "1.0-preview"


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def check_trial(pack, schema, version):
    assemble_core.check_meta(pack, schema, schema="skyrimpoe." + schema, schemaVersion=version,
                             game="poe2", contentGeneration=1, gameVersion=VERSION, playable=False)
    if "buildId" in pack["meta"]:
        raise ValueError("A stamped pack cannot be used as a trial")


def make_rules(raw, answer):
    rules = json.loads(raw)
    assemble_core.check_meta(rules, "rules", schema="skyrimpoe.rules", schemaVersion=1)
    rules["meta"].update(schemaVersion=2, game="poe2", contentGeneration=1, gameVersion=VERSION,
                         playable=False, baselineSha256=digest(raw), keywordSha256=answer["keywordSha256"])
    values = answer["values"]
    for section in ("armour", "poison", "ignite"):
        for field, value in values[section].items():
            if field not in rules[section]:
                raise ValueError(f"Unknown combat rule {section}.{field}")
            rules[section][field] = value
    bleed = values["bleed"]
    rules["bleed"].update(damagePercentPerMinute=bleed["damagePercentPerMinute"],
                          durationSeconds=bleed["enemySeconds"], playerDurationSeconds=bleed["playerSeconds"])
    return rules


def assemble(inputs, answer):
    if answer != json.loads(combat_answers.ANSWER.read_bytes()):
        raise ValueError("Unexpected 1.0 combat answers")
    gems, items = (json.loads(inputs[name]) for name in ("gems", "items"))
    tree = json.loads(inputs["tree"])["tree"]
    assemble_core.check_meta(tree, "tree", gameVersion=VERSION, gameDataVersion=CLIENT_VERSION)
    if tree.get("poeVersion") != VERSION or "playable" in tree["meta"]:
        raise ValueError("Expected a 1.0 preview source tree")
    tree["meta"]["playable"] = False
    check_trial(tree, "treePreview", 2)
    check_trial(gems, "gems", 1)
    check_trial(items, "items", 5)
    baseline = assemble_core.assemble_core(ROOT)
    if baseline != (ROOT / assemble_core.OUTPUT).read_bytes():
        raise ValueError("Stale baseline core")
    core = json.loads(baseline)
    if (gems["meta"]["baselinePackSha256"] != digest((ROOT / assemble_core.GEMS).read_bytes())
            or gems["gems"].keys() != core["gems"].keys() | {
                "gem.RainOfArrows", "gem.HailstormRounds", "gem.SiphonElements", "gem.Snap",
                "gem.WarBanner", "gem.SnipersMark", "gem.SoulOffering", "gem.FragmentationRounds"}
            or items["meta"]["sourceSha256"]["baseline/items.json"] !=
            digest((ROOT / "data/packs/gen1/items.json").read_bytes())):
        raise ValueError("Mismatched generation-one baseline")
    core["meta"].update(gameVersion=VERSION, playable=False, extractorVersion="client_trial/1",
                        baselineCoreSha256=digest(baseline), gemSource=gems["meta"])
    core["meta"]["sourceSha256"].pop(assemble_core.GEMS)
    core["meta"]["sourceSha256"]["trial-gems.json"] = digest(inputs["gems"])
    core["meta"]["sourceSha256"].pop(assemble_core.DEFENSE)
    core["meta"]["sourceSha256"]["trial-items.json"] = digest(inputs["items"])
    core["tables"]["expectedDefense"] = items["meta"]["trial"]["expectedDefense"]
    core["gems"] = gems["gems"]
    rules = make_rules(inputs["rules"], answer)
    return {"schema": "skyrimpoe.clientTrial/1", "playable": False,
            "sourceSha256": {key: digest(raw) for key, raw in inputs.items()},
            "baseline": ["0.5 defence roster and required levels", "project constants", "rules outside the combat answers"],
            "core": core, "tree": tree, "items": items, "rules": rules}


def build(tests, check):
    paths = {"tree": TREE, "items": BUILD / "trial-items.json", "gems": BUILD / "trial-gems.json",
             "rules": ROOT / "data/packs/rules.json"}
    inputs = {key: path.read_bytes() for key, path in paths.items()}
    for name in ("compile_gems_game10", "compile_items_game10", "preview_tree_poe2"):
        command = [sys.executable, "-B", str(ROOT / f"tools/compiler/{name}.py"), "--check"]
        if name == "preview_tree_poe2":
            command.extend(["--tests", str(tests)])
        subprocess.run(command, check=True)
    if any(path.read_bytes() != inputs[key] for key, path in paths.items()):
        raise ValueError("Inputs changed during regeneration")
    data = json_bytes(assemble(inputs, combat_answers.build(combat_answers.GAME)))
    if check and OUTPUT.read_bytes() != data:
        raise ValueError("Trial differs from the regenerated candidate")
    with TemporaryDirectory(dir=BUILD) as directory:
        candidate = Path(directory) / "trial.json"
        candidate.write_bytes(data)
        subprocess.run([tests, "--check-client-trial", candidate], check=True)
    if not check:
        if OUTPUT.resolve() != BUILD.resolve() / OUTPUT.name:
            raise ValueError("Refusing redirected trial output")
        write_atomic(OUTPUT, data)
    print("Verified" if check else "Wrote", OUTPUT, digest(data))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tests", required=True, type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    build(args.tests.resolve(), args.check)
