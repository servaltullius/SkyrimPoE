"""Write the stat lines of a passive from the client's stat descriptions."""

from __future__ import annotations

import re

from stat_text import game_display_text


_ROW = re.compile(r'([^"]+?)\s*"((?:[^"\\]|\\.)*)"\s*(.*)')
_FIELD = re.compile(r"\{(\d*)(:[+\-]?d?)?\}")
# Directives that only affect links or tooltips, with the number of arguments each takes.
_DISPLAY_ONLY = {"canonical_line": 0, "canonical_stat": 1, "reminderstring": 1}


class UnsupportedDescription(ValueError):
    """The description needs a conversion this module does not implement."""


def _matches(condition: str, value: int) -> bool:
    inverted = condition.startswith("!")
    low, _, high = condition.removeprefix("!").partition("|")
    if high:
        inside = (low == "#" or value >= int(low)) and (high == "#" or value <= int(high))
    else:
        inside = low == "#" or value == int(low)
    return inside != inverted


def _render(rows: list[str], values: list[int]) -> list[str]:
    for row in rows:
        match = _ROW.fullmatch(row)
        if not match:
            raise ValueError(f"Invalid stat description row: {row}")
        conditions, template, directives = match.groups()
        conditions = conditions.split()
        if len(conditions) != len(values) or not all(map(_matches, conditions, values)):
            continue
        shown, words = list(values), iter(directives.split())
        for word in words:
            if word == "negate":
                shown[int(next(words)) - 1] *= -1
            elif word in _DISPLAY_ONLY:
                for _ in range(_DISPLAY_ONLY[word]):
                    next(words)
            else:
                raise UnsupportedDescription(f"Unsupported stat description directive: {word}")
        position = iter(range(len(shown)))

        def field(found):
            value = shown[int(found[1]) if found[1] else next(position)]
            return f"{value:+d}" if "+" in (found[2] or "") else str(value)

        text = _FIELD.sub(field, template).replace(r"\n", "\n")
        return [game_display_text(line) for line in text.splitlines() if line.strip()]
    return []


class StatDescriptions:
    """The passive descriptions override the general ones, and a later block overrides an earlier one."""

    def __init__(self, general: str, passive: str):
        self.blocks, self.owner = [], {}
        for source in (general, passive):
            for section in re.split(r"(?m)^description[ \t]*\r?\n", source)[1:]:
                lines = [line.strip() for line in section.splitlines() if line.strip()]
                count, *stats = lines[0].split()
                if not count.isdigit() or int(count) != len(stats):
                    continue
                self.owner.update(dict.fromkeys(stats, len(self.blocks)))
                self.blocks.append((stats, lines))

    def source(self, stat: str) -> list[str] | None:
        """The English rows of a stat as the client stores them, for telling whether its wording changed."""
        if stat not in self.owner:
            return None
        _, lines = self.blocks[self.owner[stat]]
        return lines[:2 + int(lines[1])]

    def lines(self, values: dict[str, int], language: str | None = None) -> list[str]:
        """One list entry for each displayed line, in the order the client shows them."""
        missing = values.keys() - self.owner.keys()
        if missing:
            raise UnsupportedDescription(f"No stat description for {sorted(missing)}")
        result = []
        for index in sorted({self.owner[stat] for stat in values}):
            stats, lines = self.blocks[index]
            start = 1
            if language:
                heading = f'lang "{language}"'
                if heading not in lines:
                    raise UnsupportedDescription(f"No {language} description for {stats}")
                start = lines.index(heading) + 1
            rows = lines[start + 1:start + 1 + int(lines[start])]
            result += _render(rows, [values.get(stat, 0) for stat in stats])
        return result
