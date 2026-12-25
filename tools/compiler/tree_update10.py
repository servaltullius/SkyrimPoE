"""Bring the PoB 0.25.0 passive tree, exported from client 1.0.0, up to the pinned client.

Each change comes from the client itself: the skill graph places and connects the
nodes, and the difference between both client tables selects the displays to replace.
Displays that did not change keep the PoB text that the parser was checked against.
"""

from __future__ import annotations

from collections import defaultdict
import hashlib
import json
from pathlib import Path
import struct

from client_version import CLIENT_VERSION, POB_CLIENT_GAME, POB_CLIENT_VERSION
from stat_render import StatDescriptions, UnsupportedDescription
from stat_text import game_display_text
from tree_game10 import rid, stat_values


# What the export was made from. The stat descriptions are part of the display comparison.
EXPORT_INPUTS = {
    "tables/data/balance/passiveskills.datc64.json": "cd43e89e1faa59444c8edcb16d8028cc33607ab246ecadf5572131011663c060",
    "stat_descriptions.csd": "4fc5f442e56a9a9686e0e33589e383e8ec52860a22798ab279d7bfa82f2350c7",
}
EXPORT_PASSIVE_CSD = "df74f9d720d71c2efa5def38f8467c442710fdd481096647dd6aacbd9025b291"
GRAPH = "passiveskillgraph.psg"
# PoB writes coordinates with six significant digits.
ROUNDING = 0.06
# Reviewed columns: the graph, the display or the choice check below reads their new values.
REVIEWED = {"Name", "Stats", "VariantType", "IsMultipleChoice", *(f"Stat{i}Value" for i in range(1, 7))}


def read_graph(data: bytes) -> dict[int, dict]:
    """Return {node: group, x, y, orbit, orbitIndex, links}, with links as (node, orbit)."""
    offset = 0

    def read(layout):
        nonlocal offset
        values = struct.unpack_from("<" + layout, data, offset)
        offset += struct.calcsize("<" + layout)
        return values

    if read("H") != (3,):
        raise ValueError("Unsupported passive skill graph version")
    offset += 11
    starts, = read("I")
    offset += 8 * starts
    nodes = {}
    for group in range(1, read("I")[0] + 1):
        x, y, _, _, _ = read("ffiiB")
        for _ in range(read("i")[0]):
            node, orbit, position = read("iii")
            if node in nodes:
                raise ValueError(f"Passive {node} is placed twice")
            nodes[node] = {"group": group, "x": x, "y": y, "orbit": orbit, "orbitIndex": position,
                           "links": [read("ii") for _ in range(read("i")[0])]}
    if offset != len(data):
        raise ValueError("Unexpected data after the passive skill graph")
    return nodes


def read_export(game: Path, extra: Path, hashes: dict) -> tuple[dict, StatDescriptions]:
    """The client tables that PoB 0.25.0 read, for telling what a later client changed."""
    contents = {}
    for root, name, expected in (
            *((game, name, digest) for name, digest in EXPORT_INPUTS.items()),
            (extra, "passive_skill_stat_descriptions.csd", EXPORT_PASSIVE_CSD)):
        data = (root / name).read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        if digest != expected:
            raise ValueError(f"Expected the {POB_CLIENT_VERSION} client input that PoB exported: {name}")
        hashes[f"treeExport/{name}"] = digest
        contents[name] = data
    rows = json.loads(contents["tables/data/balance/passiveskills.datc64.json"])
    return ({row["PassiveSkillGraphId"]: row for row in rows},
            StatDescriptions(contents["stat_descriptions.csd"].decode("utf-16"),
                             contents["passive_skill_stat_descriptions.csd"].decode("utf-16")))


def unbulleted(lines):
    return [game_display_text(line.replace("•", "")) for line in lines]


def place_nodes(tree, graph, passive):
    """Add, remove, move and reconnect nodes as the client graph does."""
    nodes, groups = tree["nodes"], tree["groups"]
    known = {key for key in nodes if key != "root"}
    released = {asc["internalId"] for klass in tree["classes"].values() for asc in klass["ascendancies"].values()}
    asc_names = {asc["internalId"]: asc["id"] for klass in tree["classes"].values()
                 for asc in klass["ascendancies"].values()}

    def released_node(key):
        row = passive.get(key)
        return bool(row and row["Name"] and "[DNT" not in row["Name"] and not row["IsMultipleChoiceOption"]
                    and (not row["Ascendancy"] or row["Ascendancy"]["Id"] in released))

    neighbours = defaultdict(set)
    for key, place in graph.items():
        for other, _ in place["links"]:
            neighbours[key].add(other)
            neighbours[other].add(key)
    removed = sorted(known - graph.keys())
    kept = known & graph.keys()
    # The client also keeps isolated records, such as quest rewards, that are not part of the tree.
    reached, pending = set(kept), list(kept)
    while pending:
        for other in neighbours[pending.pop()]:
            if other in graph and other not in reached and released_node(other):
                reached.add(other)
                pending.append(other)
    added = sorted(reached - kept)

    members = defaultdict(set)
    for key in reached:
        members[graph[key]["group"]].add(key)
    offsets = {}
    for key in kept:
        if name := nodes[key].get("ascendancyName"):
            group = groups[nodes[key]["group"]]
            delta = group["x"] - graph[key]["x"], group["y"] - graph[key]["y"]
            first = offsets.setdefault(name, delta)
            if max(abs(delta[0] - first[0]), abs(delta[1] - first[1])) > 2 * ROUNDING:
                raise ValueError(f"PoB moved the parts of {name} by different distances")

    for key in removed:
        del nodes[key]
    for key in added:
        row = passive[key]
        nodes[key] = {"skill": key, "name": row["Name"], "stats": {}, "connections": {}}
        for flag, column in (("isKeystone", "IsKeystone"), ("isNotable", "IsNotable"),
                             ("isJewelSocket", "IsJewelSocket"), ("isOnlyImage", "IsJustIcon")):
            if row[column]:
                nodes[key][flag] = True
        if row["Ascendancy"]:
            nodes[key]["ascendancyName"] = asc_names[row["Ascendancy"]["Id"]]

    moved = []
    for group_id, keys in members.items():
        old = {nodes[key]["group"] for key in keys if "group" in nodes[key]}
        if len(old) > 1:
            raise ValueError(f"The client merged PoB groups {sorted(old)}")
        target = old.pop() if old else max(groups) + 1
        sample = graph[next(iter(keys))]
        names = {nodes[key].get("ascendancyName") for key in keys}
        if len(names) != 1:
            raise ValueError(f"A graph group mixes trees: {sorted(map(str, names))}")
        dx, dy = offsets.get(names.pop(), (0.0, 0.0))
        x, y = round(sample["x"] + dx, 2), round(sample["y"] + dy, 2)
        group = groups.setdefault(target, {"x": x, "y": y})
        if max(abs(group["x"] - x), abs(group["y"] - y)) > 2 * ROUNDING:
            group.update(x=x, y=y)
            moved += keys
        for key in keys:
            node, place = nodes[key], graph[key]
            position = {"orbit": place["orbit"], "orbitIndex": place["orbitIndex"]}
            if key in kept and any(node[name] != value for name, value in position.items()):
                moved.append(key)
            node.update(position, group=target)

    relinked = []
    for key in sorted(reached):
        links = [(other, orbit) for other, orbit in graph[key]["links"] if other in reached]
        if sorted(links) != sorted((link["id"], link["orbit"]) for link in nodes[key]["connections"].values()):
            nodes[key]["connections"] = {i: {"id": other, "orbit": orbit}
                                         for i, (other, orbit) in enumerate(links, 1)}
            if key in kept:
                relinked.append(key)
    return {"added": added, "removed": removed, "moved": sorted(moved), "relinked": relinked}


def replace_display(entry, key, old, new):
    """Replace the lines the client changed. Lines PoB adds, such as granted skills, stay."""
    lines = [game_display_text(line) for line in entry["stats"].values()]
    old, new = unbulleted(old), unbulleted(new)
    if lines == old or " ".join(lines) == " ".join(old):
        lines = new
    elif len(old) == len(new):
        for before, after in zip(old, new, strict=True):
            if before != after:
                lines[lines.index(before)] = after
    else:
        raise ValueError(f"PoB display differs from its client at {key}: {lines}")
    entry["stats"] = dict(enumerate(lines, 1))


def update_displays(tree, passive, before, export_text, client_text, added):
    """Return the Korean lines of every display that had to be replaced."""
    entries = []
    for key, node in tree["nodes"].items():
        if key == "root" or node.get("isOnlyImage"):
            continue
        entries.append((key, node))
        if node.get("isMultipleChoiceVariant"):
            entries += [(option["effectId"], option) for option in node["options"].values() if "stats" in option]
        elif node.get("isAttribute"):
            entries += [(option["id"], option) for option in node["options"].values()]
    changed, renamed = {}, []
    for key, entry in entries:
        row = passive[key]
        values = stat_values(row)
        if key in added:
            old = []
        else:
            previous = before[key]
            if row["Name"] != previous["Name"]:
                entry["name"] = row["Name"]
                renamed.append(key)
            old_values = stat_values(previous)
            try:
                old = export_text.lines(old_values)
            except UnsupportedDescription:
                # These keep the PoB text, which is right only while the client says the same.
                if values != old_values or any(export_text.source(stat) != client_text.source(stat) for stat in values):
                    raise
                continue
        new = client_text.lines(values)
        if old == new:
            continue
        if key in added:
            entry["stats"] = dict(enumerate(unbulleted(new), 1))
        else:
            replace_display(entry, key, old, new)
        changed[key] = unbulleted(client_text.lines(values, "Korean"))
    return changed, renamed


def check_columns(tree, passive, before, added):
    """A later client may also change what a passive is. Stop at anything this module does not apply."""
    for key in tree["nodes"].keys() - {"root"} - set(added):
        row, previous = passive[key], before[key]
        different = {name for name in row.keys() & previous.keys()
                     if row[name] != previous[name] and not name.startswith("unknown_")} - REVIEWED
        if different:
            raise ValueError(f"Review the client change of {sorted(different)} at {key}")


def choice_hubs(tree, graph, passive, before):
    """1.0.1 turned the variants of Path Seeker into connected options, as Traditions of Combat always was.
    Both forms take one point and exclude the other options, so the pack keeps the exported form."""
    hubs = {}
    for key, node in tree["nodes"].items():
        if key == "root" or node.get("isMultipleChoice") or not passive[key]["IsMultipleChoice"]:
            continue
        options = [option["effectId"] for option in node.get("options", {}).values()]
        linked = {other for other, _ in graph[key]["links"]
                  if passive.get(other, {}).get("IsMultipleChoiceOption")}
        if (set(options) != linked or len(options) != len(linked)
                or any(not before[option]["IsNotable"] for option in options)):
            raise ValueError(f"Review the choices connected to {key}")
        hubs[key] = options
    return hubs


def update_tree(tree, passive, tables, client_text, export=POB_CLIENT_GAME) -> dict:
    before, export_text = read_export(export, export.with_name(f"{export.name}-tree"), tables.hashes)
    graph = read_graph(tables.read(GRAPH, extra=True))
    report = place_nodes(tree, graph, passive)
    check_columns(tree, passive, before, report["added"])
    korean, renamed = update_displays(tree, passive, before, export_text, client_text, set(report["added"]))
    report.update(clientVersion=CLIENT_VERSION, exportVersion=POB_CLIENT_VERSION, renamed=sorted(renamed),
                  displays=sorted(korean), choiceHubs=choice_hubs(tree, graph, passive, before))
    return {"report": report, "korean": korean}
