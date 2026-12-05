"""Match English stat lines from PoB to the Korean stat descriptions of the game client."""

from __future__ import annotations

from collections import defaultdict
from collections.abc import Iterator
from functools import lru_cache
import re

_GAME_LINK = re.compile(r"\[([^\[\]|]+)(?:\|([^\[\]]+))?\]")
_CSD_ROW = re.compile(r'([^"]+) "((?:[^"\\]|\\.)*)"(?: (.*))?')
_CSD_FIELD = re.compile(r"\{([0-9]*)(:[+\-]?d?)?\}")
_CSD_VALUE = re.compile(r"[+-]?(?:[0-9]+(?:\.[0-9]+)?|\.[0-9]+)")
_CSD_LITERAL_NUMBER = re.compile(r"(?<![\w.])[+-]?[0-9]+(?:\.[0-9]+)?")
_CSD_DISPLAY_FLAGS = re.compile(r"(?:^|\s)(?:canonical_line|canonical_stat(?: \d+)?)(?=\s|$)")
_CSD_NUMBER_WORDS = ("zero", "one", "two", "three", "four", "five", "six",
                     "seven", "eight", "nine", "ten", "eleven", "twelve")
_CSD_NUMBER_WITH_UNIT = re.compile(
    rf"\b({'|'.join(_CSD_NUMBER_WORDS)})(?= seconds?\b| metres?\b)", re.IGNORECASE)


def game_display_text(text: str) -> str:
    text = _GAME_LINK.sub(lambda match: match[2] or match[1], text)
    return " ".join(text.split())


@lru_cache(maxsize=4096)
def _csd_fields(template: str) -> tuple[tuple[int, str], ...]:
    return tuple((int(match[1]) if match[1] else order, match[2] or "")
                 for order, match in enumerate(_CSD_FIELD.finditer(template)))


def _csd_shape(line: str) -> str:
    return _CSD_VALUE.sub("#", line).casefold()


def _csd_read_rows(rows: list[str]) -> dict[tuple, list[str]]:
    groups = defaultdict(list)
    for row in rows:
        match = _CSD_ROW.fullmatch(row)
        if not match:
            continue
        conditions, template, directives = match.groups()
        directives = " ".join(_CSD_DISPLAY_FLAGS.sub("", directives or "").split())
        template = template.replace(r"\n", " ").replace(r'\"', '"').replace(r"\'", "'")
        groups[tuple(conditions.split()), directives].append(template)
    return groups


def _csd_constants(template: str, shared_links: set[str]) -> list[str]:
    # Glossary terms can spell out an implicit game constant in one locale,
    # such as [Recently] / [Recently|최근 4초 이내].
    literal = _CSD_FIELD.sub("", template)
    literal = _GAME_LINK.sub(lambda match: " " if match[1] in shared_links else match[2] or match[1],
                             literal)
    literal = _CSD_NUMBER_WITH_UNIT.sub(
        lambda match: str(_CSD_NUMBER_WORDS.index(match[1].casefold())), literal)
    # "One" and "per second" can be implicit in translation.
    return sorted(value for value in _CSD_LITERAL_NUMBER.findall(literal) if value != "1")


def csd_templates(data: bytes) -> dict[str, list[tuple]]:
    encoding = "utf-16" if data.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig"
    text = data.decode(encoding).replace("\r\n", "\n")
    translations = defaultdict(list)
    for block in re.split(r"(?m)^description\s*$", text):
        lines = [line.strip() for line in block.splitlines() if line.strip()]
        if len(lines) < 3 or not lines[1].isdigit() or 'lang "Korean"' not in lines:
            continue
        header = lines[0].split()
        stat_ids = frozenset(header[1:])
        if not header[0].isdigit() or int(header[0]) != len(header) - 1:
            continue
        english_rows = _csd_read_rows(lines[2:2 + int(lines[1])])
        ko_start = lines.index('lang "Korean"') + 1
        korean_rows = _csd_read_rows(lines[ko_start + 1:ko_start + 1 + int(lines[ko_start])])
        for key, english in english_rows.items():
            korean = korean_rows.get(key, [])
            if len(english) != 1 or len(korean) != 1:
                continue
            en, ko = english[0], korean[0]
            if {index for index, _ in _csd_fields(en)} != {index for index, _ in _csd_fields(ko)}:
                continue
            # Reject stat text whose values differ between the two locale sections.
            glossary = {match[1] for match in _GAME_LINK.finditer(en)}
            glossary &= {match[1] for match in _GAME_LINK.finditer(ko)}
            if _csd_constants(en, glossary) != _csd_constants(ko, glossary):
                continue
            en, ko = game_display_text(en), game_display_text(ko)
            translations[_csd_shape(_CSD_FIELD.sub("#", en))].append((stat_ids, en, ko))
    return translations


@lru_cache(maxsize=4096)
def _csd_pattern(template: str) -> re.Pattern:
    position = 0
    parts = []
    for match in _CSD_FIELD.finditer(template):
        parts.append(re.escape(template[position:match.start()]))
        sign = r"[+-]" if match[2] in (":+d", ":+") else r"[+-]?"
        parts.append(f"({sign}(?:[0-9]+(?:\\.[0-9]+)?|\\.[0-9]+))")
        position = match.end()
    parts.append(re.escape(template[position:]))
    return re.compile("".join(parts), re.IGNORECASE)


def _csd_substitute(line: str, english: str, korean: str) -> str | None:
    match = _csd_pattern(english).fullmatch(line)
    if not match:
        return None
    values = {}
    for (index, _), value in zip(_csd_fields(english), match.groups(), strict=True):
        if values.setdefault(index, value) != value:
            return None

    replacements = []
    for index, fmt in _csd_fields(korean):
        value = values[index]
        # CSD number transforms ran before substitution in PoB. Even a d
        # placeholder can display a fraction, as on Melee Strike Range.
        if fmt in (":+d", ":+") and value[0] not in "+-":
            value = "+" + value
        if fmt in ("", ":d", ":-d"):
            value = value.removeprefix("+")
        replacements.append(value)
    count = iter(replacements)
    return _CSD_FIELD.sub(lambda _match: next(count), korean)


def korean_candidates(line: str, translations: dict[str, list[tuple]]) -> Iterator[tuple[frozenset, str]]:
    """Yield the stat IDs and Korean text of every description that produces the English line."""
    for stat_ids, english, korean in translations.get(_csd_shape(line), []):
        if (candidate := _csd_substitute(line, english, korean)) is not None:
            yield stat_ids, candidate


def korean_template(template: str, translations: dict[str, list[tuple]]) -> str | None:
    """Translate a line whose rolled values are written as #. The Korean text numbers them {0}, {1}, ..."""
    parts = template.split("#")
    # Distinct numbers that no description contains mark where each value lands.
    probes = [str(7103 + 104 * index) for index in range(len(parts) - 1)]
    line = game_display_text("".join(part + probe for part, probe in zip(parts, probes + [""], strict=True)))
    candidates = {korean for _, korean in korean_candidates(line, translations)}
    if len(candidates) != 1:
        return None
    korean = candidates.pop()
    for index, probe in enumerate(probes):
        korean = korean.replace(probe, f"{{{index}}}")
    return korean
