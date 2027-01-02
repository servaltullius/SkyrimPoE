"""Offline package boundaries, without relying on an installed Skyrim or local client."""
import hashlib
import json
import os
import re
import shutil
import struct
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


@pytest.mark.parametrize("custom", [False, True])
def test_private_trial_and_compilers_share_one_build_root(tmp_path, custom):
    # Re-import as the actual child processes do. Check the original defaults without writing there.
    env = os.environ.copy()
    env.pop("POE_PLUGIN_BUILD_ROOT", None)
    if custom:
        env["POE_PLUGIN_BUILD_ROOT"] = str(tmp_path / "별도 빌드")
    subprocess.run([sys.executable, "-B", "-c", """
import os
import re
from pathlib import Path
import dev10
import compile_gems_game10, compile_items_game10
root = Path(os.environ.get("POE_PLUGIN_BUILD_ROOT", "G:/skyrim-build/SkyrimPoE"))
assert dev10.BASE == root / "package"
assert dev10.BUILD == root / "build"
assert dev10.ids.TRIAL == dev10.client_trial.OUTPUT == dev10.BUILD / "client-trial.json"
assert dev10.ids.REPORT == dev10.BUILD / "trial-ids.json"
assert compile_gems_game10.OUTPUT == dev10.BUILD / "trial-gems.json"
assert compile_items_game10.OUTPUT == dev10.BUILD / "trial-items.json"
"""], cwd=Path(__file__).resolve().parent, env=env, check=True)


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
                           "effects": [{"color": 2, "grantedEffectId": "RainOfArrowsPlayer"}],
                           "source": {"grantedEffectId": "RainOfArrowsPlayer"}}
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
    # The prior 25 gems plus 64 gems, one global, one power, three actors, two projectiles and one new group.
    assert len(dev10.DEV_FORMS) == 89
    assert int.from_bytes(expanded[34:38], "little") == 433
    assert int.from_bytes(expanded[38:42], "little") == 0x9A8
    # Three blue gems from the original preview, four from the first batch and 18 here.
    assert expanded.count(b"Sapphire.nif") == expected.count(b"Sapphire.nif") + 25
    with pytest.raises(ValueError):
        dev10.add_development_forms(expanded)
    assert expected.count("보조 젬: 원소 관통".encode()) == 3
    assert expected.count(b"Sapphire.nif") == base.count(b"Sapphire.nif") + 2
    with pytest.raises(ValueError, match="source field"):
        dev10.rewrite_esp(expected, report)
    with pytest.raises(ValueError):
        dev10.rewrite_esp(base[:-1], report)


def test_totem_forms_are_isolated_and_match_the_development_ledger(tmp_path, monkeypatch):
    # Exercise the same path as a private package, using only the checked-in ESP and gem identities.
    monkeypatch.setattr(dev10, "BASE", dev10.ledger.DEFAULT_ESP.parent)
    gems = {row["contentId"]: {"contentId": row["contentId"], "nameKo": row["nameKo"], "source": {}}
            for row in dev10.ledger.read_json(dev10.ledger.DEFAULT_GEM_BUNDLE)}
    for key in ("sup.ColdPenetration", "sup.FirePenetration1", "sup.LightningPenetration"):
        gems[key].update(nameKo="원소 관통", source={"variantId": "ElementalPenetrationSupport"}, effects=[{"color": 3}])
    for key, (_, _, name, shape, effects, color) in dev10.ids.DEVELOPMENT_GEMS.items():
        gems[key] = dict(contentId=key, nameKo=name, shape=shape, ready=True,
                         source={"grantedEffectId": effects[0]}, effects=[{"color": color, "grantedEffectId": e} for e in effects])
    report = dev10.ids.gem_forms(gems, dev10.ledger.read_json(dev10.ledger.DEFAULT_LEDGER),
                                 dev10.ledger.read_json(dev10.ledger.DEFAULT_RECORDS))
    package = tmp_path / "package"
    package.mkdir()
    digest = dev10.compile_esp(tmp_path, package, report, dev10.sound_records())
    entries = dev10.ledger.read_json(tmp_path / "development-ledger.json")["entries"]
    batch = {r["contentId"]: r["decidedIn"] for r in entries if 0x953 <= int(r["formId"], 16) <= 0x963}
    assert len(batch) == 17
    expanded = {r["contentId"]: r["decidedIn"] for r in entries if 0x964 <= int(r["formId"], 16) <= 0x9A3}
    assert len(expanded) == 64
    assert expanded == {key: "개발판 빌드 젬 64종" for key, form, _ in dev10.DEV_FORMS
                        if 0x964 <= int(form["formId"], 16) <= 0x9A3}
    assert batch == {key: "개발판 젬 17종" for key, form, _ in dev10.DEV_FORMS if 0x953 <= int(form["formId"], 16) <= 0x963}
    raw = (package / dev10.ESP).read_bytes()
    assert hashlib.sha256(raw).hexdigest() == digest
    forms = dev10.ledger.read_esp(package / dev10.ESP)
    assert sorted((r.local_id, r.signature, r.editor_id, r.full_name) for r in forms.records if 0x951 <= r.local_id < 0xA00) == [
        (0x951, "SPEL", "SPOE_TotemPlacement", "토템 설치"), (0x952, "NPC_", "SPOE_TotemTurret", "토템 포대"),
        *((int(form["formId"], 16), "MISC", form["editorId"], ("보조 젬: " if key.startswith("sup.") else "스킬 젬: ") + name)
          for key, form, name in dev10.DEV_FORMS if int(form["formId"], 16) >= 0x953),
        (0x9A4, "NPC_", "SPOE_StormMage", "해골 폭풍 마법사"), (0x9A5, "NPC_", "SPOE_PounceWolf", "급습 늑대"),
        (0x9A6, "PROJ", "SPOE_Proj_FireballInfused", None), (0x9A7, "PROJ", "SPOE_Proj_Firebolt", None)]
    for path in (dev10.ledger.DEFAULT_ESP, dev10.ledger.DEFAULT_GEN0_ESP):
        assert not any(0x951 <= r.local_id <= 0x9A7 for r in dev10.ledger.read_esp(path).records)
    for path in (dev10.ledger.DEFAULT_LEDGER, dev10.ledger.DEFAULT_GEN0_LEDGER):
        assert not any(0x951 <= int(row["formId"], 16) <= 0x9A7 for row in dev10.ledger.read_json(path)["entries"])

    def fields(editor, signature, local):
        pos = raw.index(editor + b"\0") - 30
        tag, size, flags, fid, _, version, _ = struct.unpack_from("<4sIIIIHH", raw, pos)
        assert (tag, flags, fid, version) == (signature, 0, 0x01000000 | local, 44)
        parsed = list(dev10.ledger.subrecords(raw[pos + 24:pos + 24 + size]))
        assert len(parsed) == len(dict(parsed))
        return dict(parsed)

    models = {1: b"Ruby", 2: b"Emerald", 3: b"Sapphire", 4: b"Emerald"}
    for key in expanded:
        form, _, name, _, _, color = dev10.ids.DEVELOPMENT_GEMS[key]
        entry = fields(form["editorId"].encode(), b"MISC", int(form["formId"], 16))
        prefix = "보조 젬: " if key.startswith("sup.") else "스킬 젬: "
        assert entry[b"FULL"] == (prefix + name + "\0").encode(), key
        assert entry[b"MODL"] == b"Clutter\\Gemstones\\" + models[color] + b".nif\0", key

    power = fields(b"SPOE_TotemPlacement", b"SPEL", 0x951)
    template = fields(b"SPOE_ProxyPower_1", b"SPEL", 0x80B)
    assert power == {**template, b"EDID": b"SPOE_TotemPlacement\0", b"FULL": "토템 설치\0".encode()}
    assert struct.unpack("<9I", power[b"SPIT"]) == (0, 1, 3, 0, 1, 0, 0, 0, 0)
    assert struct.unpack("<I", power[b"EFID"]) == (0x01000801,)
    actor = fields(b"SPOE_TotemTurret", b"NPC_", 0x952)
    assert set(actor) == set(b"EDID OBND ACBS SNAM RNAM WNAM AIDT CNAM FULL DATA DNAM NAM5 NAM6 NAM7 NAM8".split())
    assert actor[b"SNAM"] == struct.pack("<Ib3x", 0xDB1, 0)
    assert struct.unpack("<I", actor[b"RNAM"]) == (0x131F3,)
    assert struct.unpack("<I", actor[b"WNAM"]) == (0x81C79,)
    assert struct.unpack("<Ihh6Hhh", actor[b"ACBS"]) == (0x10040, 0, 0, 1, 0, 0, 0, 35, 0, 30000, 0)
    assert len(actor[b"DNAM"]) == 52 and struct.unpack_from("<H", actor[b"DNAM"], 36) == (30150,)
    assert actor[b"AIDT"] == bytes([0, 4, 50]) + bytes(17)  # no aggression, assistance or aggro radius
    assert struct.unpack("<I", actor[b"CNAM"]) == (0x90359,)

    # The summoned bodies share the turret's faction and temper. Enemies pass over a ghost.
    link = lambda record, key: struct.unpack("<I", record[key])[0]
    for editor, local, race, skin, outfit in ((b"SPOE_StormMage", 0x9A4, 0x0B7998, 0x0B799A, 0x103B08),
                                              (b"SPOE_PounceWolf", 0x9A5, 0x01320A, 0x04E886, None)):
        body = fields(editor, b"NPC_", local)
        assert (link(body, b"RNAM"), link(body, b"WNAM")) == (race, skin)
        assert (link(body, b"DOFT") if outfit else body.get(b"DOFT")) == outfit
        assert body[b"SNAM"] == actor[b"SNAM"] and body[b"AIDT"] == actor[b"AIDT"]
        flags, *_, speed, _, template, _, _ = struct.unpack("<Ihh6Hhh", body[b"ACBS"])
        assert (flags, speed, template) == (0x20010040, 100, 0)
        assert not {b"SPLO", b"PKID", b"CNTO", b"TPLT", b"INAM", b"PRKR"} & set(body)

    # The other Fireball bodies fly like the first one. Only the small bolt is dark and silent.
    fireball = fields(b"SPOE_Proj_Fireball", b"PROJ", 0x8A8)
    light, sound = (struct.unpack_from("<I", fireball[b"DATA"], at)[0] for at in (16, 40))
    assert light and sound
    for editor, local, model, lit in ((b"SPOE_Proj_FireballInfused", 0x9A6, b"fireball_infused.nif", True),
                                      (b"SPOE_Proj_Firebolt", 0x9A7, b"firebolt_proj.nif", False)):
        shot = fields(editor, b"PROJ", local)
        data = bytearray(fireball[b"DATA"])
        if not lit:
            data[16:20] = data[40:44] = bytes(4)
        assert shot == {**fireball, b"EDID": editor + b"\0", b"MODL": b"SkyrimPoE\\vfx\\" + model + b"\0", b"DATA": bytes(data)}


def test_totem_rejects_a_different_power_effect_or_master():
    raw = dev10.ledger.DEFAULT_ESP.read_bytes()
    with pytest.raises(ValueError, match="LesserPower"):
        dev10.add_development_forms(raw.replace(b"EFID\x04\0\x01\x08\0\x01", b"EFID\x04\0\x00\x08\0\x01"))
    # An ordinary spell or voice power must never become an installation trigger.
    spit = b"SPIT" + struct.pack("<H9I", 36, 0, 1, 3, 0, 1, 0, 0, 0, 0)
    for kind in (0, 2, 11):
        with pytest.raises(ValueError, match="LesserPower"):
            dev10.add_development_forms(raw.replace(spit, b"SPIT" + struct.pack("<H9I", 36, 0, 1, kind, 0, 1, 0, 0, 0, 0)))
    with pytest.raises(ValueError, match="masters"):
        dev10.add_development_forms(raw.replace(b"Skyrim.esm\0", b"OtherX.esm\0"))
    with pytest.raises(ValueError, match="record group"):
        dev10.add_development_forms(raw.replace(struct.pack("<I", 0x0100080C), struct.pack("<I", 0x01000951)))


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
    # One group and two records follow the 433 earlier ones.
    assert int.from_bytes(built[34:38], "little") == 436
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
    assert [int(row["form"]["formId"], 16) for row in rows] == list(range(0xA00, 0xA81))
    built = dev10.add_sounds(dev10.add_development_forms((stamp.ROOT / "esp/SkyrimPoE.esp").read_bytes()), rows)
    assert built.count(b"ANAM") == sum(len(row["files"]) for row in rows)
    assert len({path for row in rows for path in row["files"]}) == 336
    # A Fireball leaves the hand with the recordings of the other fire spells, turned down.
    cast, quiet = (next(row for row in rows if row["id"] == name) for name in ("cast_fire", "fireball_cast"))
    assert quiet["files"] == cast["files"] and quiet["attenuationDb"] > cast.get("attenuationDb", 0)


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
    # So does every texture of our own that a model names. Without it the game draws the model purple.
    named = {name.decode().lower() for path in sources.values()
             for name in re.findall(rb"(?i)textures\\SkyrimPoE\\vfx\\([\w.]+)", path.read_bytes())}
    textures = {path.name: path for path in (package / "textures/SkyrimPoE/vfx").glob("*")}
    assert textures.keys() == named
    assert all(path.read_bytes() == (stamp.ROOT / "data/vfx" / name).read_bytes() for name, path in textures.items())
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
const roots = [
  ['asc.Tactician', [12054,37523,24696,4086]],
  ['asc.Tactician', [46522,44746]],
  ['asc.Stormweaver', [13673,61985]],
  ['asc.Chronomancer', [54194,10987]],
  ['asc.Amazon', [6109,63254]],
  ['asc.Witchhunter', [20830,37078]],
  ['asc.Oracle', [15275,52374]],
];
for (const [ascendancyId, path] of roots) {
  const {classId} = rules.ascById.get(ascendancyId);
  const classContentId = rules.classById.get(classId).contentId;
  const state = {loaded:true, generation:1, classSelected:true, classId, classContentId, ascendancyId,
    allocatedNodes:[], attributeSelections:{}, masterySelections:{}, choiceSelections:{},
    availableAscendancyPoints:path.length, availableNormalPoints:0};
  assert.ok(rules.ascendancySupport(ascendancyId).full > 0, ascendancyId);
  assert.deepEqual(rules.computeShortestPath(state, path.at(-1)), path);
  assert.equal(rules.planAllocation({...state, availableAscendancyPoints:path.length - 1}, path), null);
  const plan = rules.planAllocation(state, path);
  assert.deepEqual(plan.allocatedNodes, path.slice().sort((a,b) => a-b));
  assert.equal(rules.nodeSupport(rules.nodeById.get(path.at(-1)), {...state,...plan}), 'full');
}
for (const id of [33369,1718,39411,62609,23557,51820,5580]) {
  assert.equal(rules.nodeSupport(rules.nodeById.get(id), {allocatedNodes:[id]}), 'none');
}
for (const id of [3723,27049]) {
  assert.equal(rules.nodeSupport(rules.nodeById.get(id), {allocatedNodes:[id]}), 'partial');
}
for (const asc of ['asc.Assassin','asc.SpiritWalker','asc.MartialArtist']) {
  const support = rules.ascendancySupport(asc);
  assert.ok(support.total > 0 && support.none === support.total, asc);
}
const attr = tree.nodes.find(node => node.k === 7 && node.attrOptions?.length);
assert.deepEqual(rules.attributeOptions(attr, {allocatedNodes:[]}), attr.attrOptions);
const extra = rules.attributeOptions(attr, {allocatedNodes:[46454]}).slice(attr.attrOptions.length);
assert.deepEqual(extra.map(option => option.id), [65537,65538,65539]);
for (const option of extra) {
  const selected = {allocatedNodes:[46454,attr.id],attributeSelections:{[attr.id]:option.id}};
  assert.deepEqual(rules.resolveNode(attr, selected).stats, option.stats);
  assert.notDeepEqual(rules.resolveNode(attr, {...selected,allocatedNodes:[attr.id]}).stats, option.stats);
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
