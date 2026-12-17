"""Offline package boundaries, without relying on an installed Skyrim or local client."""
import hashlib
import json
import os
import shutil
import subprocess
from pathlib import Path
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import dev10
import stamp


def fixture(tmp_path):
    esp = tmp_path / dev10.ESP
    esp.write_bytes((stamp.ROOT / "esp/SkyrimPoE.esp").read_bytes())
    for kind, name in zip(stamp.PACK_KINDS, stamp.PACK_PATHS, strict=True):
        schema, version = stamp.DEV_SCHEMAS[kind]
        pack = {"meta": dict(schema=schema, schemaVersion=version, game="poe2",
                             contentGeneration=1, gameVersion=stamp.DEV_VERSION, playable=True,
                             developmentOnly=True, devSource="b" * 64,
                             devEspSha256=hashlib.sha256(esp.read_bytes()).hexdigest())}
        if kind == "rules":
            pack["bleed"] = dict(durationSeconds=8, playerDurationSeconds=5)
        path = tmp_path / name
        path.parent.mkdir(exist_ok=True, parents=True)
        path.write_bytes(stamp.pack_bytes(name, pack))
    return tmp_path


def test_dev_only_can_neither_release_nor_clean_target(tmp_path):
    package = fixture(tmp_path)
    assert stamp.stamp(package, dev10.ESP)
    assert not stamp.stamp(package, dev10.ESP, dev=True)
    assert not stamp.wrap_tree(package, dev=True)
    assert not stamp.write_manifest(package, dev=True)
    assert not stamp.verify(package, dev=True)
    assert stamp.verify(package, release=True)
    assert stamp.verify(package, dev=True, release=True)
    assert stamp.check_sources(package)
    assert stamp.deploy_clean(package, package)
    meta = json.loads((package / stamp.RULES_PACK).read_bytes())["meta"]
    assert meta["gameVersion"] == stamp.DEV_VERSION and meta["schemaVersion"] == 2


@pytest.mark.parametrize("path", stamp.PACK_PATHS)
@pytest.mark.parametrize("change", [{"devSource": "c"*64}, {"developmentOnly": False},
                                    {"playable": False}, {"gameVersion": "0.5"},
                                    {"gameVersion": "1.0-preview"}, {"schemaVersion": 1}])
def test_dev_stamp_rejects_relabelled_packs_before_writing(tmp_path, path, change):
    package = fixture(tmp_path)
    target = package / path
    data = json.loads(target.read_bytes())
    data["meta"].update(change)
    target.write_bytes(stamp.pack_bytes(path, data))
    before = [(package / name).read_bytes() for name in stamp.PACK_PATHS]
    assert stamp.stamp(package, dev10.ESP, dev=True)
    assert before == [(package / name).read_bytes() for name in stamp.PACK_PATHS]


def test_dev_esp_uses_exact_names_and_models():
    keys = ["sup.ColdPenetration", "sup.FirePenetration1", "sup.LightningPenetration"]
    gems = {key: {"contentId": key, "nameKo": "원소 관통", "effects": [{"color": 3}],
                  "source": {"variantId": "ElementalPenetrationSupport"}} for key in keys}
    gems[dev10.ids.RAIN] = {"contentId": dev10.ids.RAIN, "nameKo": "화살비", "shape": "S7", "ready": True,
                           "effects": [{"color": 2}], "source": {"grantedEffectId": "RainOfArrowsPlayer"}}
    report = dev10.ids.gem_forms(gems, dev10.ledger.read_json(dev10.ledger.DEFAULT_LEDGER),
                                 dev10.ledger.read_json(dev10.ledger.DEFAULT_RECORDS))
    base = (stamp.ROOT / "esp/SkyrimPoE.esp").read_bytes()
    expected = dev10.rewrite_esp(base, report)
    expanded = dev10.add_rain_form(expected)
    assert expanded.count("스킬 젬: 화살비".encode()) == 1
    assert expanded.count(b"SPOE_Gem_RainOfArrows") == 1
    assert expanded.count(b"SPOE_Gem_HailstormRounds") == 1
    assert expanded.count("스킬 젬: 우박폭풍 탄환".encode()) == 1
    assert int.from_bytes(expanded[34:38], "little") == 338
    assert int.from_bytes(expanded[38:42], "little") == 0x94A
    gated = dev10.add_motion_gate(expanded)
    assert int.from_bytes(gated[34:38], "little") == 339
    assert int.from_bytes(gated[38:42], "little") == 0x94B
    assert gated.count(b"SPOE_RainMotion\0FNAM\x01\0sFLTV\x04\0" + bytes(4)) == 1
    with pytest.raises(ValueError):
        dev10.add_motion_gate(gated)
    with pytest.raises(ValueError):
        dev10.add_rain_form(expanded)
    assert expected.count("보조 젬: 원소 관통".encode()) == 3
    assert expected.count(b"Sapphire.nif") == base.count(b"Sapphire.nif") + 2
    with pytest.raises(ValueError, match="source field"):
        dev10.rewrite_esp(expected, report)
    with pytest.raises(ValueError):
        dev10.rewrite_esp(base[:-1], report)


@pytest.fixture(scope="module")
def development_package():
    if not os.getenv("POE_DEV_PACKAGE"):
        pytest.skip("Use the isolated package after building gen1")
    path = Path(os.environ["POE_DEV_PACKAGE"])
    assert not stamp.verify(path, dev=True)
    return path


def test_rain_assets_and_player_gate(development_package):
    package = development_package
    root = package / "meshes/actors/character/animations/OpenAnimationReplacer/SkyrimPoE"
    for mode, name, weapon in ((1, "Rain of Arrows", 7), (2, "Hailstorm Rounds", 9)):
        directory = root / name
        config = json.loads((directory / "config.json").read_bytes())
        actor, held, gate = config["conditions"]
        assert not config["interruptible"]
        assert actor["Actor base"] == {"pluginName": "Skyrim.esm", "formID": "7"}
        assert held["Type"]["value"] == weapon and not held["Left hand"]
        assert gate["Value A"]["form"] == {"pluginName": dev10.ESP, "formID": "94A"}
        assert gate["Comparison"] == "==" and gate["Value B"]["value"] == mode
        clips = {p.relative_to(directory).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                 for p in directory.rglob("*.hkx")}
        assert len(clips) == mode * 2
        assert clips == {k: v for k, v in dev10.RELEASE_CLIPS.items() if k.startswith("dlc01/") == (mode == 2)}
    for name in ("arrow_rain.nif", "hailstorm.nif"):
        assert (package / "meshes/SkyrimPoE/vfx" / name).read_bytes() == (stamp.ROOT / "data/vfx" / name).read_bytes()


def test_packaged_tree_uses_the_same_data_and_three_starter_paths(development_package):
    subprocess.run(["node", "-", str(development_package / stamp.TREE_PACK)],
                   cwd=development_package / stamp.UI_DIR, check=True, timeout=30, text=True, input=r"""
const assert = require('node:assert/strict');
const {createTreeRules} = require('./tree.js');
global.window = {};
require('./tree-data.js');
const tree = window.POE_TREE;
assert.deepEqual(tree, JSON.parse(require('node:fs').readFileSync(process.argv[2], 'utf8')));
assert.equal(tree.meta.gameVersion, '1.0-dev');
const rules = createTreeRules(tree);
for (const [classContentId, path] of [
    ['cls.Warrior', [3936,46325,33556]], ['cls.Ranger', [56651,35234,6789]],
    ['cls.Sorceress', [4739,18845,1755]]]) {
  const cls = tree.classes.find(c => c.contentId === classContentId);
  const state = {loaded:true, generation:1, classSelected:true, allocatedNodes:[],
    classId:cls.id, classContentId, availableNormalPoints:2, availableAscendancyPoints:0,
    attributeSelections:{}, masterySelections:{}, choiceSelections:{}};
  assert.deepEqual(rules.computeShortestPath(state, path.at(-1)), path);
  assert.equal(rules.planAllocation(state, path), null);
  assert.ok(rules.planAllocation({...state,availableNormalPoints:3}, path));
}
""")


def test_rehashed_package_with_foreign_files_is_rejected(development_package, tmp_path):
    # Mutate only an isolated copy, including its manifest. Do not use hard links.
    copy = shutil.copytree(development_package, tmp_path / "dev")
    for name in (*stamp.PACK_PATHS, dev10.ESP, stamp.DLL_PATH, dev10.WRAPPER, stamp.UI_DIR + "/tree.js"):
        path = copy / name
        original = path.read_bytes()
        replacement = (dev10.BASE / name).read_bytes()
        path.write_bytes(replacement if replacement != original else original + b" ")
        manifest = json.loads((copy / stamp.MANIFEST).read_bytes())
        entry = next(row for row in manifest["files"] if row["path"] == name)
        entry.update(stamp.file_entry(name, path))
        (copy / stamp.MANIFEST).write_text(json.dumps(manifest), encoding="utf-8")
        with pytest.raises(ValueError):
            dev10.compare(development_package, copy)
        path.write_bytes(original)
        shutil.copyfile(development_package / stamp.MANIFEST, copy / stamp.MANIFEST)
    dev10.compare(development_package, copy)
