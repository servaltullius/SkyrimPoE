"""세대 1 콘텐츠 ID의 의미 지문 기준선(data/poe2/id-baseline/gen1.json)을 읽고 쓴다.

한 파일에 종류별 주인이 있다(G1 계획 4.1 W1·W2·W5).
- 트리 생성기(compile_tree_poe2.py)는 cls·asc·node를 맡는다.
- 젬 생성기(compile_gems_poe2.py)는 gem·sup을 맡는다.
생성기는 자기 종류만 바꾸고 다른 종류는 그대로 둔다. 이미 있는 ID를 지우거나 뜻을 바꾸면 거부한다.
개발 중 의도한 의미 변경(결정 261)은 accepted-changes.json에 옛 지문·새 지문·결정·사유를 등록한 경우에만 허용한다.
"""
from __future__ import annotations

import json
from pathlib import Path
import re
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
BASELINE_PATH = ROOT / "data/poe2/id-baseline/gen1.json"
ACCEPTED_CHANGES_PATH = ROOT / "data/poe2/id-baseline/accepted-changes.json"
TREE_KINDS = ("cls", "asc", "node")
GEM_KINDS = ("gem", "sup")
KIND_ORDER = (*TREE_KINDS, *GEM_KINDS)
SHA256_HEX = re.compile(r"^[0-9a-f]{64}$")


def validate_accepted_changes(raw: Any) -> dict[tuple[str, str], str]:
    """허용된 의미 지문 변경 목록을 검증해 (id, from) -> to 대응표로 돌려준다."""
    if raw is None:
        return {}
    items = raw["changes"] if isinstance(raw, dict) and "changes" in raw else raw
    if not isinstance(items, list):
        raise ValueError("의미 지문 변경 허용 목록은 배열 또는 changes 배열을 담은 객체여야 합니다.")
    mapping: dict[tuple[str, str], str] = {}
    for index, entry in enumerate(items):
        if not isinstance(entry, dict):
            raise ValueError(f"accepted-changes 항목 #{index}가 객체가 아닙니다.")
        identifier = entry.get("id")
        old_digest = entry.get("from")
        new_digest = entry.get("to")
        decision = entry.get("decision")
        reason = entry.get("reason")
        if not isinstance(identifier, str) or not identifier.strip():
            raise ValueError(f"accepted-changes 항목 #{index}의 id가 비어 있습니다.")
        if not isinstance(old_digest, str) or not SHA256_HEX.fullmatch(old_digest):
            raise ValueError(f"accepted-changes 항목 {identifier}: from이 64자리 SHA-256 16진수가 아닙니다.")
        if not isinstance(new_digest, str) or not SHA256_HEX.fullmatch(new_digest):
            raise ValueError(f"accepted-changes 항목 {identifier}: to가 64자리 SHA-256 16진수가 아닙니다.")
        if old_digest == new_digest:
            raise ValueError(f"accepted-changes 항목 {identifier}: from과 to가 같습니다.")
        if (type(decision) is bool or
                not (isinstance(decision, int) and decision > 0) and
                not (isinstance(decision, str) and decision.strip())):
            raise ValueError(f"accepted-changes 항목 {identifier}: decision이 비어 있거나 올바르지 않습니다.")
        if not isinstance(reason, str) or not reason.strip():
            raise ValueError(f"accepted-changes 항목 {identifier}: reason이 비어 있습니다.")
        key = (identifier, old_digest)
        if key in mapping:
            raise ValueError(f"accepted-changes에 중복 항목이 있습니다: {identifier} ({old_digest})")
        mapping[key] = new_digest
    return mapping


def load_accepted_changes(path: Path = ACCEPTED_CHANGES_PATH) -> list[dict]:
    """accepted-changes.json을 읽고 검증한다. 파일이 없으면 빈 목록."""
    if not path.is_file():
        return []
    raw = json.loads(path.read_bytes())
    validate_accepted_changes(raw)
    return raw["changes"] if isinstance(raw, dict) and "changes" in raw else raw


def baseline_bytes(baseline: dict) -> bytes:
    """한 ID를 한 줄에 쓰는 고정 형식. 종류는 KIND_ORDER 순서, 종류 안의 ID는 들어온 순서를 지킨다."""
    entries = baseline["entries"]
    unknown = set(entries) - set(KIND_ORDER)
    if unknown:
        raise ValueError(f"의미 지문 기준선에 모르는 종류가 있습니다: {sorted(unknown)}")
    kinds = [kind for kind in KIND_ORDER if kind in entries]
    lines = ["{", f'  "contentGeneration": {json.dumps(baseline["contentGeneration"])},', '  "entries": {']
    for kind_index, kind in enumerate(kinds):
        lines.append(f"    {json.dumps(kind)}: {{")
        items = list(entries[kind].items())
        for index, (identifier, signature) in enumerate(items):
            comma = "," if index + 1 < len(items) else ""
            lines.append(f"      {json.dumps(identifier, ensure_ascii=False)}: "
                         f"{json.dumps(signature, ensure_ascii=False)}{comma}")
        lines.append("    }" + ("," if kind_index + 1 < len(kinds) else ""))
    lines.extend(["  }", "}", ""])
    return "\n".join(lines).encode("utf-8")


def merge_owned(
    baseline: dict,
    kinds: tuple[str, ...],
    rebuilt: dict[str, dict[str, list[str]]],
    accepted_changes: Any = None,
) -> dict:
    """baseline의 kinds 종류를 rebuilt로 바꾼 새 기준선. 있던 ID의 삭제·미등록 의미 변경은 거부한다."""
    if set(rebuilt) != set(kinds):
        raise ValueError(f"다시 만든 종류 {sorted(rebuilt)}가 맡은 종류 {sorted(kinds)}와 다릅니다.")
    accepted = validate_accepted_changes(accepted_changes)
    entries = baseline["entries"]
    for kind in kinds:
        for identifier, signature in entries.get(kind, {}).items():
            current = rebuilt[kind].get(identifier)
            if current is None:
                raise ValueError(f"세대 {baseline['contentGeneration']} {kind} ID {identifier}가 사라졌습니다. "
                                 "ID를 지키거나 다음 세대로 가는 대응표를 내야 합니다.")
            if current != signature:
                allowed_to = accepted.get((identifier, signature[1]))
                if allowed_to is not None and current[0] == signature[0] and current[1] == allowed_to:
                    continue
                raise ValueError(
                    f"세대 {baseline['contentGeneration']} {kind} ID {identifier}의 뜻이 바뀌었습니다 "
                    f"({signature[1]} -> {current[1]}). "
                    "ID를 지키거나 accepted-changes.json에 등록하거나 다음 세대로 가는 대응표를 내야 합니다."
                )
    merged = {kind: entries[kind] for kind in KIND_ORDER if kind in entries and kind not in kinds}
    merged.update(rebuilt)
    return {"contentGeneration": baseline["contentGeneration"],
            "entries": {kind: merged[kind] for kind in KIND_ORDER if kind in merged}}
