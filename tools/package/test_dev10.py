"""Offline package boundaries, without relying on an installed Skyrim or local client."""
import hashlib
import json
import os
import shutil
import subprocess
from pathlib import Path
import sys
import wave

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
    expanded = dev10.add_development_forms(expected)
    assert expanded.count("스킬 젬: 화살비".encode()) == 1
    assert expanded.count(b"SPOE_Gem_RainOfArrows") == 1
    assert expanded.count(b"SPOE_Gem_HailstormRounds") == 1
    assert expanded.count("스킬 젬: 우박폭풍 탄환".encode()) == 1
    assert expanded.count(b"SPOE_Gem_SiphonElements") == 1
    assert expanded.count("스킬 젬: 원소 착취".encode()) == 1
    assert expanded.count(b"SPOE_Gem_Snap") == 1
    assert expanded.count("스킬 젬: 돌발".encode()) == 1
    assert expanded.count(b"SPOE_RainMotion\0FNAM\x01\0sFLTV\x04\0" + bytes(4)) == 1
    for name, editor in (("전쟁 깃발", b"WarBanner"), ("저격수의 징표", b"SnipersMark"), ("영혼 공물", b"SoulOffering"),
                         ("파편 탄환", b"FragmentationRounds")):
        assert expanded.count(b"SPOE_Gem_" + editor) == expanded.count(("스킬 젬: " + name).encode()) == 1
    # Eight gems and one global follow the 336 shipped records.
    assert int.from_bytes(expanded[34:38], "little") == 345
    assert int.from_bytes(expanded[38:42], "little") == 0x951
    # The three blue gems copy a sapphire.
    assert expanded.count(b"Sapphire.nif") == expected.count(b"Sapphire.nif") + 3
    with pytest.raises(ValueError):
        dev10.add_development_forms(expanded)
    assert expected.count("보조 젬: 원소 관통".encode()) == 3
    assert expected.count(b"Sapphire.nif") == base.count(b"Sapphire.nif") + 2
    with pytest.raises(ValueError, match="source field"):
        dev10.rewrite_esp(expected, report)
    with pytest.raises(ValueError):
        dev10.rewrite_esp(base[:-1], report)


@pytest.mark.parametrize("key, form, name", dev10.DEV_FORMS)
def test_development_gems_do_not_inherit_the_age_of_their_template(key, form, name):
    row = dev10.development_entry(dev10.template_entry(dev10.DEV_TEMPLATES[key][0]), form, contentId=key)
    assert (row["formId"], row["contentId"], row["introducedGeneration"], row["legacyKey"]) == (form["formId"], key, 1, None)


def write_wav(path, rate=44100):
    with wave.open(str(path), "wb") as sound:
        sound.setnchannels(1)
        sound.setsampwidth(2)
        sound.setframerate(rate)
        sound.writeframes(bytes(200))


@pytest.fixture
def sound_source(tmp_path):
    source = tmp_path / "sound"
    source.mkdir()
    table = {"cues": [{"id": "cast_fire", "range": 3000, "pitchPct": 4, "attenuationDb": 2.5},
                      {"id": "ground_cold", "range": 1800, "loop": True, "slider": "effects"}]}
    (source / "cues.json").write_text(json.dumps(table), encoding="utf-8")
    for name in ("cast_fire_1", "cast_fire_2", "ground_cold_1"):
        write_wav(source / f"{name}.wav")
    return source


def test_sound_record_matches_the_encoding_of_the_game():
    # MAGFrostBiteFireLPMSD's layout in Skyrim.esm, with our editor ID, path and plain loop flag.
    body = dev10.sound_body("SPOE_Sfx_A", ["fx/a.wav"], True, 0x071E63, 0x10E425, 0, 1.32)
    assert body == (b"EDID\x0b\0SPOE_Sfx_A\0" b"CNAM\x04\0\nT\xef\x1e" b"GNAM\x04\0c\x1e\x07\0" b"ANAM\x09\0fx\\a.wav\0"
                    b"ONAM\x04\0%\xe4\x10\0" b"LNAM\x04\0\0\x08\0\0" b"BNAM\x06\0\0\0\x80\0\x84\0")


def test_development_sounds_follow_the_gems(sound_source, tmp_path):
    base = dev10.add_development_forms((stamp.ROOT / "esp/SkyrimPoE.esp").read_bytes())
    rows = dev10.sound_records(sound_source)
    built = dev10.add_sounds(base, rows)
    # One group and two records follow the 345 earlier ones.
    assert int.from_bytes(built[34:38], "little") == 348
    assert int.from_bytes(built[38:42], "little") == 0xA02
    path = tmp_path / dev10.ESP
    path.write_bytes(built)
    before = tmp_path / "before.esp"
    before.write_bytes(base)
    esp = dev10.ledger.read_esp(path)
    assert esp.records[:-2] == dev10.ledger.read_esp(before).records
    assert [(r.form_id, r.signature, r.editor_id) for r in esp.records[-2:]] == [
        (0x01000A00, "SNDR", "SPOE_Sfx_CastFire"), (0x01000A01, "SNDR", "SPOE_Sfx_GroundCold")]
    assert built.count(b"ANAM") == 3 and b"fx\\SkyrimPoE\\cast_fire_2.wav\0" in built
    # AudioCategoryMAG unless the cue follows the weapons' slider, AudioCategorySFX.
    magic, effects = (b"GNAM\x04\0" + category.to_bytes(4, "little") for category in (0x01A0BD, 0x0172A1))
    assert 0 < built.index(b"SPOE_Sfx_CastFire") < built.index(magic) < built.index(b"SPOE_Sfx_GroundCold") < built.index(effects)
    with pytest.raises(ValueError):
        dev10.add_sounds(built, rows)
    dev10.install_sounds(tmp_path, rows)
    assert {p.name for p in (tmp_path / "sound/fx/SkyrimPoE").iterdir()} == {p.name for p in sound_source.glob("*.wav")}


def test_repository_sounds_fill_every_form():
    rows = dev10.sound_records()
    assert [int(row["form"]["formId"], 16) for row in rows] == list(range(0xA00, 0xA39))
    built = dev10.add_sounds(dev10.add_development_forms((stamp.ROOT / "esp/SkyrimPoE.esp").read_bytes()), rows)
    assert built.count(b"ANAM") == sum(len(row["files"]) for row in rows) == 144


def test_sound_table_rejects_missing_extra_and_unplayable_files(sound_source):
    write_wav(sound_source / "stray_1.wav")
    with pytest.raises(ValueError, match="without a cue"):
        dev10.sound_records(sound_source)
    (sound_source / "stray_1.wav").unlink()
    write_wav(sound_source / "ground_cold_2.wav")
    with pytest.raises(ValueError, match="Wrong number"):
        dev10.sound_records(sound_source)
    (sound_source / "ground_cold_2.wav").unlink()
    write_wav(sound_source / "cast_fire_2.wav", rate=48000)
    with pytest.raises(ValueError, match="44.1"):
        dev10.sound_records(sound_source)
    (sound_source / "cast_fire_1.wav").unlink()
    (sound_source / "cast_fire_2.wav").unlink()
    with pytest.raises(ValueError, match="Wrong number"):
        dev10.sound_records(sound_source)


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
    # Every model the plugin names has to be in the package.
    sources = {path.name: path for path in (stamp.ROOT / "data/vfx").glob("*.nif")}
    shipped = {path.name: path for path in (package / "meshes/SkyrimPoE/vfx").glob("*.nif")}
    assert shipped.keys() == sources.keys()
    assert all(shipped[name].read_bytes() == sources[name].read_bytes() for name in sources)
    # So does every sound its records name.
    folder = package / "sound" / dev10.SOUND_FOLDER
    sounds = {path.name: path for row in dev10.sound_records() for path in row["files"]}
    assert {path.name for path in folder.iterdir()} == sounds.keys()
    assert all((folder / name).read_bytes() == path.read_bytes() for name, path in sounds.items())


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


def test_a_missing_or_stale_cyclone_pose_stops_the_build(tmp_path):
    clips = tmp_path / "clips"
    clips.mkdir()
    folders = tmp_path / "package/meshes/actors/character/animations/OpenAnimationReplacer/SkyrimPoE"
    for folder, (config, poses) in dev10.package_oar.SUBMODS.items():
        (folders / folder).mkdir(parents=True)
        (folders / folder / "config.json").write_bytes((stamp.ROOT / "assets/oar" / config).read_bytes())
        for pose, names in poses.items():
            for name in names:
                source = dev10.package_oar.source_clip(pose, name)
                for path in (clips / source, folders / folder / name):
                    path.write_bytes(source.encode())
    dev10.verify_cyclone_poses(tmp_path / "package", clips)
    (clips / "cyclone_dual.hkx").write_bytes(b"regenerated")
    with pytest.raises(ValueError, match="Cyclone Channeling Dual/"):
        dev10.verify_cyclone_poses(tmp_path / "package", clips)
    (clips / "cyclone_dual.hkx").unlink()
    with pytest.raises(ValueError, match="Cyclone Channeling Dual/"):
        dev10.verify_cyclone_poses(tmp_path / "package", clips)
