"""Compare the PoB and game inputs outside the raw pack's source hashes."""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import hashlib
from itertools import chain
import json
from pathlib import Path, PurePosixPath
import re
import sys

if __package__ in ("", None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from adopted import uncovered_source_hashes
from diffraw import load_object, read_hashes
from extract import json_bytes, write_atomic
from luadata import field, parse, table_array, table_fields
from stat_text import game_display_text


ROOT = Path(__file__).resolve().parents[2]
EXTRACT_MANIFEST = "extract-manifest.json"
EXTRACT_MANIFEST_FORMAT = 2
BALANCE = PurePosixPath("tables/data/balance")
TABLE_SUFFIX = ".datc64.json"
TABLE = r"[A-Za-z0-9_]+\.datc64\.json"
STAT_DESCRIPTIONS = PurePosixPath("Data/StatDescriptions")
SPECIFIC_DESCRIPTIONS = STAT_DESCRIPTIONS / "Specific_Skill_Stat_Descriptions"
# Rules and the two compilers recorded different prefixes for the same game files.
INPUT_ROUTES = (
    (r"(?:game/|ggpk/)?(stat_descriptions\.csd)", "game", PurePosixPath()),
    (rf"(?:game/korean/|ggpk/ko/)({TABLE})", "game", BALANCE / "korean"),
    (rf"(?:game/|ggpk/en/|data/balance/)({TABLE})", "game", BALANCE),
    (r"raw/(.+)", "raw", PurePosixPath()),
    (r"((?:Data|Modules|Classes|TreeData)/.+|manifest\.xml)", "pob", PurePosixPath()),
)
REBUILD = {
    "compile_gems_poe2": (
        'python -I tools/compiler/compile_gems_poe2.py --raw "<new raw>" --pob "<new PoB>"',
        "python -I tools/poe2/assemble_core.py",
    ),
    "compile_items_poe2": (
        'python -I tools/compiler/compile_items_poe2.py --raw "<new raw>" --pob "<new PoB>" '
        '--game-tables "<new game>/tables/data/balance" --stat-descriptions "<new game>/stat_descriptions.csd"',
    ),
    "compile_tree_poe2": (
        'python tools/compiler/rebuild_tree_poe2.py --pob "<new PoB>" --game "<new game>" '
        '--tests "<skyrimpoe_tests.exe>"',
    ),
    "build_rules": (
        'python -I tools/poe2/build_rules.py --pob "<new PoB>" --game-tables "<new game>/tables"',
    ),
}
CLASSIFICATIONS = ("unchanged", "changed", "missing", "absentInGgpk", "baselineMismatch", "unresolved")
EXAMPLE_LIMIT = 8
# Match the builders' table lookups. Characters and passiveskills join EN/KO
# by Id before the tree builder resolves the PoB integer or graph ID.
ROW_KEYS = {
    table: (("Id",),) for table in (
        "activeskills", "ascendancy", "baseitemtypes", "characters", "clientstrings",
        "keywordpopups", "mods", "passiveskills", "rarity",
    )
} | {
    table: (("BaseItemType", "Id"),) for table in (
        "armourtypes", "attributerequirements", "currencyitems", "tieredcurrency",
    )
} | {"words": (("Wordlist", "Id"), ("HASH32",))}


def validate_relative_path(logical: str) -> None:
    parts = logical.split("/")
    if (any(part in ("", ".", "..") or part.endswith((".", " ")) for part in parts)
            or any(character in logical for character in '\\:<>|?*"\0')):
        raise ValueError(f"unsafe logical input path: {logical!r}")


def route_input(logical: str) -> tuple[str, PurePosixPath] | None:
    validate_relative_path(logical)
    for pattern, root, prefix in INPUT_ROUTES:
        if match := re.fullmatch(pattern, logical):
            return root, prefix / match[1]
    return None


def resolve_input(root: Path, relative: PurePosixPath) -> Path:
    root = root.resolve()
    file = (root / relative).resolve()
    if not file.is_relative_to(root):
        raise ValueError(f"input path escapes its root: {relative}")
    return file


def sha256(path: Path) -> str:
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def table_virtual_path(relative: PurePosixPath) -> str:
    return relative.relative_to("tables").as_posix().removesuffix(".json")


def read_game_manifest(root: Path, required_paths: set[str], *, required: bool) -> dict | None:
    path = root / EXTRACT_MANIFEST
    if not required and not path.exists() and not path.is_symlink():
        return None
    manifest = load_object(resolve_input(root, PurePosixPath(path.name)))
    version = manifest.get("format")
    if type(version) is not int or version != EXTRACT_MANIFEST_FORMAT:
        raise ValueError(f"{path}: expected extract manifest format {EXTRACT_MANIFEST_FORMAT}, found {version!r}")
    files = manifest.get("files")
    missing = manifest.get("missingFiles")
    dat = manifest.get("datFiles")
    if (not isinstance(files, dict) or not isinstance(missing, list) or not isinstance(dat, dict)
            or any(not isinstance(name, str) for name in missing)):
        raise ValueError(f"{path}: expected files, missingFiles and datFiles")
    schema_errors = manifest.get("schemaErrors", {})
    if not isinstance(schema_errors, dict) or any(
        not isinstance(lines, list) or any(not isinstance(line, str) for line in lines)
        for lines in schema_errors.values()
    ):
        raise ValueError(f"{path}: expected schemaErrors by table")
    if files.keys() & set(missing) or len(set(missing)) != len(missing):
        raise ValueError(f"{path}: conflicting or repeated file status")
    for name in missing:
        validate_relative_path(name)
        if resolve_input(root, PurePosixPath(name)).exists():
            raise ValueError(f"{path}: missingFiles lists an existing input: {name}")
    if unlisted := required_paths.difference(files, missing):
        raise ValueError(f"{path}: game inputs unlisted in manifest: {', '.join(sorted(unlisted))}")
    expected = {table_virtual_path(PurePosixPath(name)) for name in files
                if name.startswith("tables/") and name.endswith(TABLE_SUFFIX)}
    if dat.keys() != expected:
        raise ValueError(f"{path}: datFiles must cover every extracted table")
    for entries, prefix in ((files, PurePosixPath()), (dat, PurePosixPath("dat"))):
        for name, digest in entries.items():
            validate_relative_path(name)
            if not isinstance(digest, str) or not re.fullmatch(r"[0-9a-f]{64}", digest):
                raise ValueError(f"{path}: invalid SHA-256 for {name}")
            file = resolve_input(root, prefix / name)
            if not file.is_file():
                raise ValueError(f"{path}: extracted file missing: {prefix / name}")
            if sha256(file) != digest:
                raise ValueError(f"{path}: SHA-256 mismatch for {prefix / name}")
    return manifest


def read_inputs(pack_paths: list[Path], old_raw: Path) -> tuple[dict, dict]:
    source_hashes = read_hashes(old_raw)
    if source_hashes is None:
        raise ValueError(f"raw input has no meta.json: {old_raw}")
    paths = {}
    for path in pack_paths:
        for file in sorted(path.glob("*.json")) if path.is_dir() else [path]:
            paths[file.resolve()] = None
    if not paths:
        raise ValueError("no compiled pack files")

    packs, inputs = {}, defaultdict(dict)
    for path in paths:
        label = (path.relative_to(ROOT) if path.is_relative_to(ROOT) else path).as_posix()
        pack = packs[label] = load_object(path)
        for logical, digest in uncovered_source_hashes(pack, source_hashes).items():
            route_input(logical)
            if not isinstance(digest, str) or not re.fullmatch(r"[0-9a-fA-F]{64}", digest):
                raise ValueError(f"{label}: invalid SHA-256 for {logical}")
            inputs[logical][label] = digest.lower()
    return packs, dict(sorted(inputs.items()))


def row_key(row, field_path):
    for field_name in field_path:
        row = row.get(field_name) if isinstance(row, dict) else None
    return row if type(row) in (str, int) and row != "" else None


def indexed_rows(table, before, after):
    fields = ROW_KEYS.get(table)
    reason = "no consumer key defined for this table"
    if fields:
        name = ", ".join(".".join(path) for path in fields)
        indexes, problems = [], []
        for side, rows in (("old", before), ("new", after)):
            index = {}
            missing = duplicates = 0
            for row in rows:
                parts = tuple(row_key(row, path) for path in fields)
                if None in parts:
                    missing += 1
                    continue
                key = parts[0] if len(fields) == 1 else parts
                if key in index:
                    duplicates += 1
                # The builders' keyed lookups keep the last declaration.
                index[key] = row
            if missing or duplicates:
                problems.append(f"{side}: {missing} missing, {duplicates} duplicate")
            indexes.append(index)
        reason = f"{name} ({'; '.join(problems)})" if problems else None
        return name, reason, *indexes
    return "ordinal", reason, {}, {}


def equal_json(left, right):
    if type(left) is not type(right):
        return False
    if isinstance(left, dict):
        return left.keys() == right.keys() and all(equal_json(value, right[key]) for key, value in left.items())
    if isinstance(left, list):
        return len(left) == len(right) and all(equal_json(a, b) for a, b in zip(left, right))
    return left == right


def korean_name_usage(table, pack, before, english):
    """Return the display column and old row identities that can be tied to pack content."""
    if table == "baseitemtypes":
        direct = {row.get("baseItemTypeId") for group in ("charms", "currencies") for row in pack.get(group, [])}
        names = {(row.get("nameEn"), row.get("nameKo")) for row in pack.get("bases", [])}
        korean_names = {ko for _, ko in names if ko}
        return "Name", {
            key for key, row in before.items() if row and (
                row.get("Id") in direct or
                (english.get(row.get("Id")), row.get("Name")) in names or
                (not english and row.get("Name") in korean_names)
            )
        }
    if table == "mods":
        affixes = {row.get("id") for row in pack.get("affixes", [])}
        return "Name", {key for key, row in before.items() if row and f"affix.{row.get('Id')}" in affixes}
    if table == "words":
        names = pack.get("names", {})
        words = {
            (wordlist, row.get("textEn"), row.get("textKo"))
            for wordlist, group in (("ITEM_PREFIX", "rarePrefixes"), ("ITEM_SUFFIX", "rareSuffixes"))
            for row in names.get(group, [])
        }
        return "Text2", {key for key, row in before.items()
                         if row and (row_key(row, ("Wordlist", "Id")), (row.get("Text") or "").strip(),
                                     (row.get("Text2") or "").strip()) in words}
    if table in ("activeskills", "clientstrings"):
        templates = [line.get("template", "") for group, lines in (("bases", "implicitLines"), ("affixes", "lines"))
                     for row in pack.get(group, []) for line in row.get(lines, [])]
        granted = [match.groups() for template in templates
                   if (match := re.fullmatch(r"Grants Skill: (Level # )?(.+)", template))]
        if table == "activeskills":
            skills = {name for _, name in granted}
            return "DisplayedName", {key for key, row in before.items() if row and english.get(row.get("Id")) in skills}
        strings = {"ItemDisplayGrantedSkill" if levelled else "ItemDisplayGrantedSkillNoScaling"
                   for levelled, _ in granted}
        if pack.get("names", {}).get("formats"):
            strings.update(("MagicNamePrefix", "MagicNameSuffix", "MagicNamePrefixSuffix", "RareNameFormat2Words"))
        return "Text", {key for key, row in before.items() if row and row.get("Id") in strings}
    if table == "characters":
        classes = {row.get("source", {}).get("integerId") for row in pack.get("classes", [])}
        return "Name", {key for key, row in before.items()
                        if row and english.get(row.get("Id"), row.get("IntegerId")) in classes}
    if table == "ascendancy":
        ids = {row.get("source", {}).get("internalId") for cls in pack.get("classes", [])
               for asc in cls.get("ascendancies", []) for row in (asc, *asc.get("replacements", []))}
        return "Name", {key for key, row in before.items() if row and row.get("Id") in ids}
    if table in ("passiveskills", "keywordpopups"):
        nodes = [row for node in pack.get("nodes", [])
                 for row in (node, *node.get("attrOptions", []), *node.get("variants", {}).values())]
        if table == "passiveskills":
            graph_ids = {row[field] for row in nodes for field in ("id", "sourceId") if field in row}
            return "Name", {key for key, row in before.items()
                            if row and english.get(row.get("Id"), row.get("PassiveSkillGraphId")) in graph_ids}
        stats = {game_display_text(line) for row in nodes for line in row.get("statsKo", [])}
        return "Definition", {key for key, row in before.items()
                              if row and game_display_text(row.get("Definition") or "") in stats}
    return None, set()


def used_affix_changes(packs, before, after):
    """Separate changes to selected affix rolls from table-wide schema churn."""
    ids = {row["id"] for pack in packs.values() for row in pack.get("affixes", [])
           if isinstance(row.get("id"), str) and row["id"].startswith("affix.")}
    fields = ("Level", "GenerationType", "Families", "SpawnWeight_Tags", "SpawnWeight_Values",
              *(f"Stat{i}{suffix}" for i in range(1, 9) for suffix in ("", "Value")))
    changes = []
    for owner in sorted(ids):
        key = owner.removeprefix("affix.")
        if key not in before or key not in after:
            changes.append({"id": owner, "absent": [side for side, rows in (("old", before), ("new", after))
                                                    if key not in rows]})
            continue
        old, new = before[key], after[key]
        changed = [name for name in fields if not equal_json(old.get(name), new.get(name))]
        if changed:
            changes.append({"id": owner, "fields": changed})
    return changes


def table_diff(before: bytes, after: bytes, relative: PurePosixPath, packs: dict, game: Path) -> dict:
    old, new = json.loads(before), json.loads(after)
    if any(not isinstance(rows, list) or any(row is not None and not isinstance(row, dict) for row in rows)
           for rows in (old, new)):
        raise ValueError("expected a game table array")
    table = relative.name.removesuffix(TABLE_SUFFIX)
    key_name, key_reason, old_by_key, new_by_key = indexed_rows(table, old, new)
    if key_reason:
        key_name = "ordinal"
        old, new = dict(enumerate(old, 1)), dict(enumerate(new, 1))
    else:
        old, new = old_by_key, new_by_key
    groups = {
        "added": [key for key in new if key not in old],
        "removed": [key for key in old if key not in new],
        "changed": [key for key in old if key in new and not equal_json(old[key], new[key])],
    }
    result = {"key": key_name, **{kind: len(keys) for kind, keys in groups.items()},
              "exampleKeys": {kind: keys[:EXAMPLE_LIMIT] for kind, keys in groups.items()}}
    if key_reason:
        result["keyReason"] = key_reason
    elif relative == BALANCE / "mods.datc64.json":
        if changes := used_affix_changes(packs, old_by_key, new_by_key):
            result["usedAffixChanges"] = changes
    if relative.parent == BALANCE / "korean":
        english = {}
        english_columns = {"baseitemtypes": "Name", "activeskills": "DisplayedName",
                           "characters": "IntegerId", "passiveskills": "PassiveSkillGraphId"}
        if column := english_columns.get(table):
            companion = resolve_input(game, BALANCE / relative.name)
            expected = {digest.lower() for pack in packs.values()
                        for path, digest in pack["meta"]["sourceSha256"].items()
                        if route_input(path) == ("game", BALANCE / relative.name)}
            if companion.is_file() and expected:
                contents = companion.read_bytes()
                if expected == {hashlib.sha256(contents).hexdigest()}:
                    english = {row["Id"]: row[column] for row in json.loads(contents)
                               if row and row.get("Id") and column in row}
        changes = []
        for label, pack in packs.items():
            column, used = korean_name_usage(table, pack, old_by_key, english)
            for key in old_by_key:
                if key in used:
                    left = old_by_key[key].get(column)
                    right = new_by_key.get(key, {}).get(column)
                    if not equal_json(left, right):
                        changes.append({"key": key, "field": column, "old": left, "new": right, "pack": label})
        result["usedKoreanNameChanges"] = changes
    return result


def text_lines(contents: bytes) -> list[str]:
    encoding = "utf-16" if contents.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig"
    return contents.decode(encoding).splitlines()


def csd_blocks(lines):
    blocks = defaultdict(list)
    block = []
    for line in chain(lines, ("description",)):
        line = line.strip()
        if line == "description":
            if block:
                count, *stat_ids = block[0].split()
                if count.isdigit() and int(count) == len(stat_ids):
                    blocks[tuple(stat_ids)].append(block[1:])
            block = []
        elif line:
            block.append(line)
    return blocks


def lua_description_blocks(lines, logical):
    statements = parse("\n".join(lines), logical)
    if len(statements) != 1 or statements[0].kind != "return":
        raise ValueError("expected a returned PoB stat description table")
    blocks = defaultdict(list)
    table = statements[0].value
    entries = [*table_array(table), *(value for key, value in table_fields(table) if isinstance(key, int))]
    for entry in entries:
        if stats := field(entry, "stats"):
            values = chain(table_array(stats), (value for _, value in table_fields(stats)))
            keys = tuple(value for value in values if isinstance(value, str))
            blocks[keys].append(entry)
    return blocks


def text_diff(before: bytes, after: bytes, logical: str) -> dict:
    old, new = text_lines(before), text_lines(after)
    old_counts, new_counts = Counter(old), Counter(new)
    result = {"added": (new_counts - old_counts).total(), "removed": (old_counts - new_counts).total()}
    try:
        if logical.endswith(".csd"):
            left, right = csd_blocks(old), csd_blocks(new)
        elif logical.startswith("Data/StatDescriptions/"):
            left, right = (lua_description_blocks(lines, logical) for lines in (old, new))
        else:
            return result
        ids = sorted({stat_id for keys in left.keys() | right.keys() if left.get(keys) != right.get(keys)
                      for stat_id in keys})
        result["statDescriptions"] = {"count": len(ids), "exampleIds": ids[:EXAMPLE_LIMIT]}
    except (TypeError, ValueError) as error:
        result["statDescriptionError"] = str(error)
    return result


def new_pob_files(paths: set[PurePosixPath], old_root: Path, new_root: Path) -> list[dict]:
    if old_root.resolve() == new_root.resolve():
        return []
    directories = {path.parent for path in paths}
    if any(path.is_relative_to(STAT_DESCRIPTIONS) for path in paths):
        directories = {path for path in directories if not path.is_relative_to(STAT_DESCRIPTIONS)}
        directories.add(STAT_DESCRIPTIONS)
    description_dir = PurePosixPath(STAT_DESCRIPTIONS.as_posix().casefold())
    specific_dir = PurePosixPath(SPECIFIC_DESCRIPTIONS.as_posix().casefold())
    shadows = {}
    for path in paths:
        folded = PurePosixPath(path.as_posix().casefold())
        if folded.suffix == ".lua" and folded.is_relative_to(description_dir) and not folded.is_relative_to(specific_dir):
            shadows[(specific_dir / folded.relative_to(description_dir)).as_posix()] = path
    added = []
    for directory in sorted(directories):
        new_dir = resolve_input(new_root, directory)
        if not new_dir.is_dir():
            continue
        files = new_dir.rglob("*") if directory == STAT_DESCRIPTIONS else new_dir.iterdir()
        for file in files:
            if not file.is_file():
                continue
            relative = directory / PurePosixPath(file.relative_to(new_dir).as_posix())
            resolve_input(new_root, relative)
            if resolve_input(old_root, relative).is_file():
                continue
            entry = {"path": relative.as_posix()}
            if shadowed := shadows.get(relative.as_posix().casefold()):
                entry["shadows"] = shadowed.as_posix()
            added.append(entry)
    return sorted(added, key=lambda entry: entry["path"])


def compare_inputs(pack_paths, old_roots, new_roots, *, game_only=False):
    packs, inputs = read_inputs(pack_paths, old_roots["raw"])
    routes = {logical: route_input(logical) for logical in inputs}
    game_paths = {relative.as_posix() for root, relative in filter(None, routes.values()) if root == "game"}
    new_game = read_game_manifest(new_roots["game"], game_paths, required=True)
    same_game_root = old_roots["game"].resolve() == new_roots["game"].resolve()
    old_game = new_game if same_game_root else read_game_manifest(old_roots["game"], game_paths, required=False)
    if not same_game_root and old_game is not None:
        if (tag := old_game.get("tag")) is not None and tag == new_game.get("tag"):
            raise ValueError(f"old and new snapshots have the same game tag: {tag}")
    game_manifests = (("old", old_game), ("new", new_game))
    items = []
    for logical, owners in inputs.items():
        route = routes[logical]
        if game_only and (route is None or route[0] != "game"):
            continue
        consumers = []
        for label, digest in owners.items():
            builder = packs[label]["meta"].get("extractorVersion", "").split("/")[0]
            consumers.append({"pack": label, "expectedSha256": digest, "rebuildCommands": REBUILD.get(builder, ())})
        item = {"path": logical, "packs": consumers}
        items.append(item)
        if route is None:
            item["classification"] = "unresolved"
            continue
        root, relative = route
        relative_name = relative.as_posix()
        item.update(root=root, relativePath=relative_name)
        is_table = root == "game" and relative.name.endswith(TABLE_SUFFIX)
        if is_table:
            table = relative.name.removesuffix(TABLE_SUFFIX).casefold()
            schema_errors = {side: errors for side, manifest in game_manifests
                             if manifest and (errors := manifest.get("schemaErrors", {}).get(table))}
            if schema_errors:
                item.update(schemaSuspect=True, schemaErrors=schema_errors)
        old = resolve_input(old_roots[root], relative)
        if root == "game" and old_game:
            old_sha = old_game["files"].get(relative_name)
        else:
            old_sha = sha256(old) if old.is_file() else None
        item["oldSha256"] = old_sha
        if {old_sha} != set(owners.values()):
            item["classification"] = "baselineMismatch"
            continue
        if root == "game":
            absent = [side for side, manifest in game_manifests
                      if manifest and relative_name in manifest["missingFiles"]]
            if absent:
                item.update(classification="absentInGgpk", absentSides=absent)
                continue
        dat_changed = False
        if is_table:
            virtual = table_virtual_path(relative)
            old_dat = old_game["datFiles"].get(virtual) if old_game else None
            new_dat = new_game["datFiles"].get(virtual)
            compare_dat = old_dat is not None and new_dat is not None
            dat_changed = compare_dat and old_dat != new_dat
            item.update(comparisonBasis="jsonAndDat" if compare_dat else "jsonOnly",
                        oldDatSha256=old_dat, newDatSha256=new_dat)
        elif root == "game":
            item["comparisonBasis"] = "text"
        new = resolve_input(new_roots[root], relative)
        if not new.is_file():
            if root == "game":
                raise ValueError(f"extracted file missing: {new}")
            item["classification"] = "missing"
            continue
        new_sha = (new_game["files"][relative_name] if root == "game"
                   else sha256(new) if new != old else old_sha)
        item["newSha256"] = new_sha
        if new_sha == old_sha:
            if dat_changed:
                item["schemaSuspect"] = True
            item["classification"] = "changed" if item.get("schemaSuspect") else "unchanged"
            continue
        item["classification"] = "changed"
        try:
            before, after = old.read_bytes(), new.read_bytes()
            if relative.name.endswith(TABLE_SUFFIX):
                item["rows"] = table_diff(before, after, relative, {label: packs[label] for label in owners},
                                          old_roots["game"])
            elif relative.suffix in (".csd", ".lua"):
                item["lines"] = text_diff(before, after, logical)
        except (ValueError, TypeError) as error:
            item["detailError"] = str(error)
    counts = Counter(item["classification"] for item in items)
    additions = []
    if not game_only:
        pob_paths = {relative for root, relative in filter(None, routes.values()) if root == "pob"}
        additions = new_pob_files(pob_paths, old_roots["pob"], new_roots["pob"])
    return {"total": len(items), "counts": {kind: counts[kind] for kind in CLASSIFICATIONS},
            "items": items, "newFiles": additions}


def markdown(report):
    lines = ["# PoE2 원천 팩 밖 입력 비교", "", f"입력 {report['total']}개", ""]
    lines.extend(f"- `{kind}` {count}개" for kind, count in report["counts"].items())
    json_only = [item["path"] for item in report["items"] if item.get("comparisonBasis") == "jsonOnly"]
    if json_only:
        lines.extend(("", f"## JSON만 비교한 게임 표 ({len(json_only)}개)", ""))
        lines.extend(f"- `{path}`" for path in json_only)
    if report["newFiles"]:
        lines.extend(("", "## PoB 새 파일", ""))
        for entry in report["newFiles"]:
            shadows = f" · 기존 입력 `{entry['shadows']}`보다 우선" if "shadows" in entry else ""
            lines.append(f"- `{entry['path']}`{shadows}")
    for item in report["items"]:
        classification = item["classification"]
        if classification == "unchanged":
            continue
        lines.extend(("", f"## `{item['path']}` · {classification}", ""))
        sides = {"old": "옛 GGPK", "new": "새 GGPK"}
        if schema_errors := item.get("schemaErrors"):
            for side, errors in schema_errors.items():
                lines.append(f"- {sides[side]} DAT 스키마 적용 오류 {len(errors)}건 · {errors[0]}")
        elif item.get("schemaSuspect"):
            lines.append("- 원본 DAT 해시가 바뀌고 JSON 해시가 같음. DAT 스키마 갱신 필요")
        if classification == "absentInGgpk":
            lines.append(f"- 없는 쪽 {', '.join(sides[side] for side in item['absentSides'])}")
        if rows := item.get("rows"):
            lines.extend((f"행 키 `{rows['key']}` · 추가 {rows['added']} · 삭제 {rows['removed']} · 변경 {rows['changed']}", ""))
            if reason := rows.get("keyReason"):
                lines.append(f"- 표 전체에 행 번호를 쓴 이유 {reason}")
            for kind, label in (("added", "추가"), ("removed", "삭제"), ("changed", "변경")):
                keys = rows["exampleKeys"][kind]
                if keys:
                    lines.append(f"- {label} 예시 {json.dumps(keys, ensure_ascii=False)}")
            for change in rows.get("usedKoreanNameChanges", []):
                lines.append(f"- `{change['key']}` 한국어 표시값 {change['old']!r} → {change['new']!r}")
            if affixes := rows.get("usedAffixChanges"):
                lines.append(f"- 채택 어픽스의 스탯·수치·가중치·등급 조건 변경 또는 누락 {len(affixes)}개")
                for affix in affixes:
                    detail = (", ".join(affix["fields"]) if "fields" in affix
                              else "누락 " + ", ".join(affix["absent"]))
                    lines.append(f"  - `{affix['id']}` · {detail}")
        if counts := item.get("lines"):
            lines.extend((f"줄 내용 추가 {counts['added']} · 삭제 {counts['removed']}", ""))
            if stats := counts.get("statDescriptions"):
                lines.append(f"- 스탯 설명 ID {stats['count']}개 · {', '.join(stats['exampleIds'])}")
            if error := counts.get("statDescriptionError"):
                lines.append(f"- 스탯 설명 ID 비교 실패 {error}")
        if error := item.get("detailError"):
            lines.append(f"- 세부 비교 실패 {error}")
        if classification == "baselineMismatch":
            lines.append(f"옛 파일 SHA-256 `{item['oldSha256'] or '파일 없음'}`")
        if lines[-1]:
            lines.append("")
        for consumer in item["packs"]:
            expected = f" · 기준 SHA-256 `{consumer['expectedSha256']}`" if classification == "baselineMismatch" else ""
            lines.append(f"- `{consumer['pack']}`{expected}")
            lines.extend(f"  - `{cmd}`" for cmd in consumer["rebuildCommands"])
    return "\n".join(lines) + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--old-raw", type=Path, required=True)
    parser.add_argument("--new-raw", type=Path)
    parser.add_argument("--old-pob", type=Path)
    parser.add_argument("--new-pob", type=Path)
    parser.add_argument("--old-game", type=Path, required=True)
    parser.add_argument("--new-game", type=Path, required=True)
    parser.add_argument("--game-only", action="store_true", help="Compare just the game tables and client stat text")
    parser.add_argument("--packs", type=Path, action="append", required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--md", type=Path)
    args = parser.parse_args(argv)
    if not args.game_only and None in (args.new_raw, args.old_pob, args.new_pob):
        parser.error("--old-pob, --new-pob and --new-raw are required unless --game-only is set")
    old = {"pob": args.old_pob, "game": args.old_game, "raw": args.old_raw}
    new = {"pob": args.new_pob, "game": args.new_game, "raw": args.new_raw}
    try:
        if args.md is not None and args.md.resolve() == args.out.resolve():
            raise ValueError("--md and --out must be distinct")
        report = compare_inputs(args.packs, old, new, game_only=args.game_only)
        write_atomic(args.out, json_bytes(report, indent=2))
        if args.md is not None:
            write_atomic(args.md, markdown(report).encode("utf-8", errors="backslashreplace"))
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"diffinputs: {error}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
