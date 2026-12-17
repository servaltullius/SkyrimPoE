"""Build a private, version-isolated 1.0 development package. Never deploy."""
import argparse
import json
from pathlib import Path
import shutil
import struct
import subprocess
from tempfile import TemporaryDirectory

import stamp
import check_client_ids as ids
import client_trial
import formid_ledger as ledger
import gen_gem_tables

BUILD = client_trial.BUILD
BASE = BUILD.parent / "package"
ESP = "SkyrimPoE.esp"
WRAPPER = stamp.UI_DIR + "/tree-data.js"
FIELDS = {"Name": b"FULL", "Model.File": b"MODL"}


def require_ok(problems):
    if problems:
        raise ValueError("\n".join(problems))


def rewrite_esp(raw, report):
    """Preserve all fields except exact expected FULL/MODL values in three MISC records."""
    edits = {}
    for key, changes in report["recordChanges"].items():
        form = report["forms"][key]
        edits[form["editorId"]] = (int(form["formId"], 16), changes)
    if len(edits) != 3 or sum(len(changes) for _, changes in edits.values()) != 5:
        raise ValueError("Review changed ESP edit set")

    def walk(pos, end):
        result = bytearray()
        while pos < end:
            if end - pos < 24:
                raise ValueError("Truncated record")
            header = bytearray(raw[pos:pos + 24])
            tag, size, flags, form_id = struct.unpack_from("<4sIII", header)
            start = pos + 24
            stop = pos + size if tag == b"GRUP" else start + size
            if not start <= stop <= end:
                raise ValueError("Invalid record size")
            body = raw[start:stop]
            if tag == b"GRUP":
                body = walk(start, stop)
                struct.pack_into("<I", header, 4, 24 + len(body))
            elif tag == b"MISC":
                if flags & 0x40000:
                    raise ValueError("Compressed MISC")
                fields = list(ledger.subrecords(body))
                editor = next(v.rstrip(b"\0").decode() for k, v in fields if k == b"EDID")
                if editor in edits:
                    local, changes = edits.pop(editor)
                    if form_id & 0xFFFFFF != local:
                        raise ValueError(f"Wrong FormID: {editor}")
                    for name, change in changes.items():
                        field = FIELDS[name]
                        before = change["before"].encode() + b"\0"
                        after = change["after"].encode() + b"\0"
                        if [v for k, v in fields if k == field] != [before]:
                            raise ValueError(f"Unverified source field: {editor}/{name}")
                        old = struct.pack("<4sH", field, len(before)) + before
                        new = struct.pack("<4sH", field, len(after)) + after
                        if body.count(old) != 1:
                            raise ValueError("Ambiguous ESP field")
                        body = body.replace(old, new)
                    check = dict(ledger.subrecords(body))
                    if (check[b"FULL"] != "보조 젬: 원소 관통".encode() + b"\0"
                            or check[b"MODL"] != b"Clutter\\Gemstones\\Sapphire.nif\0"):
                        raise ValueError("Bad output name or model")
                    struct.pack_into("<I", header, 4, len(body))
            result += header + body
            pos = stop
        return bytes(result)

    result = walk(0, len(raw))
    if edits:
        raise ValueError("Missing ESP editor")
    return result


DEV_FORMS = ((ids.RAIN, ids.RAIN_FORM, "화살비"), (ids.HAIL, ids.HAIL_FORM, "우박폭풍 탄환"))


def add_rain_form(raw):
    for i, (_, form, name) in enumerate(DEV_FORMS):
        raw = append_form(raw, form, name, 336 + i)
    return raw


MOTION_GATE = {"formId": "0x00094A", "editorId": "SPOE_RainMotion"}


def add_motion_gate(raw):
    return append_form(raw, MOTION_GATE, None, 338)


def append_form(raw, form, name, expected_count):
    """Append one development record to the private copy. Preserve all old records."""
    gate = form == MOTION_GATE
    signature = b"GLOB" if gate else b"MISC"
    template = 0x010008E2 if gate else 0x0100093E
    editor = b"SPOE_ContentGeneration" if gate else b"SPOE_Gem_StormcallerArrow"
    if raw[:4] != b"TES4" or raw[24:30] != b"HEDR\x0c\x00":
        raise ValueError("Unexpected TES4 header")
    count, next_id = struct.unpack_from("<II", raw, 34)
    local = int(form["formId"], 16)
    if next_id != local or count != expected_count or local > 0xFFF:
        raise ValueError("Review development FormID allocation")
    output = bytearray(raw)
    offset = 24 + struct.unpack_from("<I", raw, 4)[0]
    groups = []
    while offset < len(raw):
        tag, size, label = struct.unpack_from("<4sI4s", raw, offset)
        if tag != b"GRUP" or size < 24 or offset + size > len(raw):
            raise ValueError("Malformed group")
        if label == signature:
            groups.append((offset, size))
        offset += size
    if len(groups) != 1:
        raise ValueError("Expected exactly one matching group")
    start, size = groups[0]
    offset = start + 24
    end = start + size
    added = []
    while offset < end:
        tag, length, flags, fid = struct.unpack_from("<4sIII", raw, offset)
        stop = offset + 24 + length
        if tag != signature or stop > end or fid & 0xFFFFFF == local:
            raise ValueError("Invalid development record group")
        if fid == template:
            if flags:
                raise ValueError("Unexpected template flags")
            fields = list(ledger.subrecords(raw[offset+24:stop]))
            if dict(fields)[b"EDID"] != editor + bytes(1):
                raise ValueError("Unexpected template")
            if gate and fields[1:] != [(b"FNAM", b"s"), (b"FLTV", struct.pack("<f", 1.0))]:
                raise ValueError("Unexpected global format")
            body = bytearray()
            for key, value in fields:
                if key == b"EDID":
                    value = form["editorId"].encode() + bytes(1)
                elif gate and key == b"FLTV":
                    value = bytes(4)
                elif key == b"FULL":
                    value = ("스킬 젬: " + name).encode() + bytes(1)
                body += struct.pack("<4sH", key, len(value)) + value
            header = bytearray(raw[offset:offset+24])
            struct.pack_into("<I", header, 4, len(body))
            struct.pack_into("<I", header, 12, 0x01000000 | local)
            added.append(header + body)
        offset = stop
    if len(added) != 1:
        raise ValueError("Missing or repeated template")
    struct.pack_into("<II", output, 34, count + 1, local + 1)
    struct.pack_into("<I", output, start + 4, size + len(added[0]))
    output[end:end] = added[0]
    return bytes(output)


def compile_esp(work, package, report):
    records = ledger.read_json(ledger.DEFAULT_RECORDS)
    bundle = ledger.read_json(ledger.DEFAULT_GEM_BUNDLE)
    if len(bundle) != 54 or len(report["forms"]) != 56 or any(report["forms"].get(k) != form for k, form, _ in DEV_FORMS):
        raise ValueError("Unexpected gem roster")
    by_editor = {r["editorid"]: r for r in records}
    for row in bundle:
        key = row["contentId"]
        if changes := report["recordChanges"].get(key):
            row["nameKo"] = "원소 관통"
            for op in by_editor[report["forms"][key]["editorId"]]["ops"]:
                if change := changes.get(op["field_path"]):
                    op["value"] = change["after"]
    dev_ledger = ledger.read_json(ledger.DEFAULT_LEDGER)
    template = next(e for e in dev_ledger["entries"] if e["contentId"] == "gem.StormcallerArrow")
    for key, form, name in DEV_FORMS:
        dev_ledger["entries"].append(dict(template, **form, contentId=key,
                                          decidedIn="개발판 498" if key == ids.RAIN else "개발판 499"))
        records.append({"record_type": "MiscItem", "editorid": form["editorId"],
                        "ops": [dict(op, value="스킬 젬: " + name) if op["field_path"] == "Name" else op
                                for op in by_editor["SPOE_Gem_StormcallerArrow"]["ops"]]})
        bundle.append({"contentId": key, "nameKo": name, "form": dict(form, plan="new"),
                       "ready": True, "shape": "S7", "defaultInput": "bowRelease"})
    marker = next(e for e in dev_ledger["entries"] if e["editorId"] == "SPOE_ContentGeneration")
    dev_ledger["entries"].append(dict(marker, **MOTION_GATE, decidedIn="개발판 500"))
    records.append({"record_type": "GlobalShort", "editorid": MOTION_GATE["editorId"],
                    "ops": [{"field_path": "Data", "value": "0"}]})
    ledger_path = work / "development-ledger.json"
    ledger_path.write_text(json.dumps(dev_ledger, ensure_ascii=False), encoding="utf-8")
    record_path, bundle_path = work / "records.json", work / "gem-bundle.json"
    for path, data in ((record_path, records), (bundle_path, bundle)):
        path.write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
    output = add_motion_gate(add_rain_form(rewrite_esp((BASE / ESP).read_bytes(), report)))
    (package / ESP).write_bytes(output)
    def inventory(path):
        esp = ledger.read_esp(path)
        return (esp.flags, esp.masters, [(r.form_id, r.signature, r.editor_id, r.flags) for r in esp.records])

    flags, masters, rows = inventory(package / ESP)
    extra = {(0x01000000 | int(form["formId"], 16), "MISC", form["editorId"], 0) for _, form, _ in DEV_FORMS}
    extra.add((0x0100094A, "GLOB", MOTION_GATE["editorId"], 0))
    if any(rows.count(e) != 1 for e in extra) or (flags, masters, [r for r in rows if r not in extra]) != inventory(BASE / ESP):
        raise ValueError("ESP identity or masters changed")
    require_ok(ledger.check(ledger_path, package / ESP, record_path, gem_bundle_path=bundle_path))
    rendered = gen_gem_tables.render(ledger_path, bundle_path)
    original = gen_gem_tables.OUTPUT.read_bytes()
    expected = original.replace(b"GemForm, 73>", b"GemForm, 75>").replace(b"ContentGemKey, 54>", b"ContentGemKey, 56>")
    for label in (b"kPhysicalForms", b"kContentKeys"):
        pos = expected.index(b"    }};", expected.index(label))
        lines = [row for row in rendered.splitlines(keepends=True)
                 if any(form["formId"].encode() in row for _, form, _ in DEV_FORMS)
                 and (b"GemFormStatus" in row) == (label == b"kPhysicalForms")]
        if len(lines) != len(DEV_FORMS):
            raise ValueError("Missing development gem form")
        expected = expected[:pos] + b"".join(lines) + expected[pos:]
    if rendered != expected:
        raise ValueError("Gem form table changed")
    if stamp.esp_generation(package / ESP) != 1:
        raise ValueError("Bad generation marker")
    return ids.sha(output)


def verify_binaries(package, tests):
    dll = tests.with_name("SkyrimPoE.dll").read_bytes()
    if (package / stamp.DLL_PATH).read_bytes() != dll or b"1.0-dev" not in dll:
        raise ValueError("Rebuild the gen1 package and development DLL together")
    for ui in (stamp.ROOT / "ui").iterdir():
        if ui.is_file() and ui.suffix in (".js", ".html", ".css"):
            if (package / stamp.UI_DIR / ui.name).read_bytes() != ui.read_bytes():
                raise ValueError(f"Stale panel: {ui.name}")


RELEASE_CLIPS = {
    "bow_release.hkx": "5ceca034de820464ce5d29567124fe4dd41bedcd33b41970a2000e9405148ade",
    "dlc01/crossbow_release.hkx": "7483112195e8186884c20d28cc0408dbe462a6e611c5e590631400adcb9aadd1",
    "dlc01/crossbow_releasedwarven.hkx": "6e6361395932b3de6f4ff1e13a2fc00b8864e0df034074cd80fe812e23a5e1b3",
    "dlc01/sneakcrossbow_release.hkx": "71c954f595eda3f177b0ea2f25ea98601758b8847372fcfc85a9992839ab4995",
    "dlc01/sneakcrossbow_releasedwarven.hkx": "e154ee7bfe8323de6f100a7736f1f72112595d866e80c2b5d27e4ca83de65d45",
    "sneakbow_release.hkx": "9bebc5b483cd764dc797b0192ebbcf4fd042c64fb550dde36b50c6f24a6636c9"
}


def install_rain_assets(package):
    oar = package / "meshes/actors/character/animations/OpenAnimationReplacer/SkyrimPoE"
    if not (oar / "config.json").is_file():
        raise ValueError("Missing SkyrimPoE animation root")
    for index, name in enumerate(("Rain of Arrows", "Hailstorm Rounds"), 1):
        folder = oar / name
        folder.mkdir()
        shutil.copyfile(stamp.ROOT / f"assets/oar/rain-{index}.json", folder / "config.json")
        for clip, digest in RELEASE_CLIPS.items():
            if clip.startswith("dlc01/") != (index == 2):
                continue
            data = (BUILD / "rain-motion/clips" / clip).read_bytes()
            if ids.sha(data) != digest:
                raise ValueError(f"Unverified release clip: {clip}")
            target = folder / clip
            target.parent.mkdir(exist_ok=True)
            target.write_bytes(data)
    for name in ("arrow_rain.nif", "hailstorm.nif"):
        shutil.copyfile(stamp.ROOT / "data/vfx" / name, package / "meshes/SkyrimPoE/vfx" / name)


def materialize(work, tests, raw):
    trial = json.loads(raw)
    report = ids.audit(raw)
    if report != json.loads(ids.REPORT.read_bytes()):
        raise ValueError("Stale ID report")
    package = work / "package"
    # Copy ordinary files only. Never stamp through a link into the base package.
    for name, path in stamp.list_files(BASE).items():
        if name not in (*stamp.PACK_PATHS, WRAPPER, ESP):
            if path.is_symlink():
                raise ValueError(f"Unexpected link: {name}")
            dest = package / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, dest)
    verify_binaries(package, tests)
    install_rain_assets(package)
    esp_sha = compile_esp(work, package, report["gemForms"])
    for kind, path in zip(stamp.PACK_KINDS, stamp.PACK_PATHS, strict=True):
        data = trial[kind]
        meta = data["meta"]
        if meta["playable"] is not False or meta["gameVersion"] != client_trial.VERSION or "buildId" in meta:
            raise ValueError("Not a verified trial")
        if kind == "tree":
            if meta["schema"] != "skyrimpoe.treePreview" or data["poeVersion"] != client_trial.VERSION:
                raise ValueError("Wrong tree")
            meta["schema"] = "skyrimpoe.tree"
            data["poeVersion"] = stamp.DEV_VERSION
        meta.update(gameVersion=stamp.DEV_VERSION, playable=True, developmentOnly=True,
                    devSource=report["trialSha256"], devEspSha256=esp_sha)
        target = package / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(stamp.pack_bytes(path, data))
    require_ok(stamp.stamp(package, ESP, dev=True))
    require_ok(stamp.wrap_tree(package, dev=True))
    require_ok(stamp.write_manifest(package, dev=True))
    require_ok(stamp.verify(package, dev=True))
    if not stamp.verify(package, release=True):
        raise ValueError("Release gate accepted development content")
    subprocess.run([tests, "--check-dev-package", package], check=True)
    return package


def compare(reference, output):
    require_ok(stamp.verify(output, dev=True))
    if (reference / stamp.MANIFEST).read_bytes() != (output / stamp.MANIFEST).read_bytes():
        raise ValueError("Package differs from regenerated sources")


def build(tests, check):
    original = (BASE / stamp.MANIFEST).read_bytes()
    require_ok(stamp.verify(BASE))
    require_ok(stamp.check_sources(BASE))
    if stamp.read_manifest(BASE / stamp.MANIFEST)[0]["gameVersion"] != "0.5":
        raise ValueError("Build the gen1 package first")
    raw = client_trial.OUTPUT.read_bytes()
    client_trial.build(tests, True)
    if client_trial.OUTPUT.read_bytes() != raw:
        raise ValueError("Trial changed")
    with TemporaryDirectory(dir=BUILD) as temp:
        package = materialize(Path(temp), tests, raw)
        require_ok(stamp.verify(BASE))
        if original != (BASE / stamp.MANIFEST).read_bytes() or client_trial.OUTPUT.read_bytes() != raw:
            raise ValueError("Source package or trial changed while building")
        build_id = stamp.read_manifest(package / stamp.MANIFEST)[0]["buildId"]
        output = BUILD / ("package-1.0-dev-" + build_id)
        if output.resolve() != BUILD.resolve() / output.name:
            raise ValueError("Redirected output")
        if output.exists() or check:
            compare(package, output)
        else:
            package.rename(output)
        print("Verified", output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tests", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    build(args.tests.resolve(), args.check)
