"""The exported tree must follow the pinned client without losing what it already checked."""

from collections import Counter
import struct

import pytest

import preview_tree_poe2 as preview
import tree_update10 as update
from client_version import CLIENT_VERSION, POB_CLIENT_GAME, POB_CLIENT_VERSION
from stat_render import StatDescriptions, UnsupportedDescription
from tree_game10 import stat_values


def graph_bytes(groups, version=3, starts=(1,)):
    data = struct.pack("<H", version) + bytes(11) + struct.pack(f"<I{len(starts)}Q", len(starts), *starts)
    data += struct.pack("<I", len(groups))
    for (x, y), nodes in groups:
        data += struct.pack("<ffiiBi", x, y, 0, 0, 0, len(nodes))
        for node, orbit, index, links in nodes:
            data += struct.pack("<iiii", node, orbit, index, len(links))
            data += b"".join(struct.pack("<ii", *link) for link in links)
    return data


BASE = [((10.0, 20.0), [(1, 0, 0, [(2, 0)])]), ((30.0, 40.0), [(2, 2, 3, [])])]


def test_graph_reader_rejects_other_layouts():
    graph = update.read_graph(graph_bytes(BASE, starts=(1, 2)))
    assert graph[1] == {"group": 1, "x": 10.0, "y": 20.0, "orbit": 0, "orbitIndex": 0, "links": [(2, 0)]}
    assert graph[2]["group"] == 2 and graph[2]["orbitIndex"] == 3
    with pytest.raises(ValueError, match="version"):
        update.read_graph(graph_bytes(BASE, version=4))
    with pytest.raises(ValueError, match="Unexpected data"):
        update.read_graph(graph_bytes(BASE) + b"\0")
    with pytest.raises(ValueError, match="twice"):
        update.read_graph(graph_bytes([BASE[0], BASE[0]]))


def passive(name, **values):
    return {"Name": name, "Ascendancy": None, "IsMultipleChoiceOption": False, "IsKeystone": False, "IsNotable": False,
            "IsJewelSocket": False, "IsJustIcon": False, **values}


def exported_tree():
    def node(key, group, orbit, index, *links):
        return {"skill": key, "name": str(key), "stats": {}, "group": group, "orbit": orbit, "orbitIndex": index,
                "connections": {i: {"id": other, "orbit": 0} for i, other in enumerate(links, 1)}}

    return {"classes": {}, "groups": {7: {"x": 10.0, "y": 20.0}, 9: {"x": 30.0, "y": 40.0}},
            "nodes": {"root": {}, 1: node(1, 7, 0, 0, 2), 2: node(2, 9, 2, 3)}}


def place(groups, rows=None, tree=None):
    tree = tree or exported_tree()
    rows = {key: passive(str(key)) for key in (1, 2)} | (rows or {})
    return tree, update.place_nodes(tree, update.read_graph(graph_bytes(groups)), rows)


def test_same_graph_changes_nothing():
    tree, report = place(BASE)
    assert tree == exported_tree() and not any(report.values())


def test_nodes_are_added_moved_removed_and_reconnected():
    added = ((50.0, 60.0), [(3, 1, 4, [(1, 5)]), (4, 0, 0, [(3, 0)])])
    tree, report = place([((11.0, 20.0), [(1, 0, 0, [])]), added],
                         {3: passive("Large", IsNotable=True), 4: passive("[DNT] Hidden")})
    assert report == {"added": [3], "removed": [2], "moved": [1], "relinked": [1]}
    assert tree["groups"][7] == {"x": 11.0, "y": 20.0} and tree["groups"][10] == {"x": 50.0, "y": 60.0}
    assert tree["nodes"][3] == {"skill": 3, "name": "Large", "stats": {}, "isNotable": True, "group": 10,
                                "orbit": 1, "orbitIndex": 4, "connections": {1: {"id": 1, "orbit": 5}}}
    assert tree["nodes"].keys() == {"root", 1, 3} and not tree["nodes"][1]["connections"]


def test_isolated_client_records_are_not_added():
    _, report = place([*BASE, ((0.0, 0.0), [(5, 0, 0, [])])], {5: passive("Quest reward")})
    assert report["added"] == []


def test_only_changed_lines_are_replaced():
    entry = {"stats": {1: "10% increased Damage", 2: "Grants Skill: Leylines"}}
    with pytest.raises(ValueError, match="differs from its client"):
        update.replace_display(entry, 1, ["10% increased Damage"], ["a", "b"])
    update.replace_display(entry, 1, ["10% increased Damage"], ["12% increased Damage"])
    assert list(entry["stats"].values()) == ["12% increased Damage", "Grants Skill: Leylines"]
    with pytest.raises(ValueError):
        update.replace_display(entry, 1, ["10% increased Damage"], ["15% increased Damage"])


def test_text_that_cannot_be_rendered_must_not_have_changed():
    def update_with(wording):
        texts = [StatDescriptions(f'description\n1 speed\n1\n# "{line}" per_minute_to_per_second 1\n', "")
                 for line in ("{0} Life per second", wording)]
        row = {1: {"Name": "a", "Stats": {"Ids": ["speed"]}, "Stat1Value": 60}}
        return update.update_displays({"nodes": {1: {"stats": {1: "1 Life per second"}}}}, row, row, *texts, set())

    assert update_with("{0} Life per second") == ({}, [])
    with pytest.raises(UnsupportedDescription):
        update_with("{0} Mana per second")


def test_the_plugin_expects_the_same_client_version():
    header = (preview.compiler.ROOT / "plugin/src/core/TreeVersion.h").read_text(encoding="utf-8")
    assert f'kClientDataVersion = "{CLIENT_VERSION}"' in header


def test_unreviewed_column_stops_the_update():
    old, new = ({1: passive("a", MasteryGroup=value)} for value in (None, "x"))
    with pytest.raises(ValueError, match="MasteryGroup"):
        update.check_columns({"nodes": {1: {}}}, new, old, [])
    update.check_columns({"nodes": {1: {}}}, {1: passive("b", MasteryGroup=None)}, old, [])


@pytest.fixture(scope="module")
def export():
    if not (preview.DEFAULT_POB / "TreeData/1_0/tree.lua").is_file() or not (
            POB_CLIENT_GAME / "extract-manifest.json").is_file():
        pytest.skip("Local PoB 0.25.0 and its client tables unavailable")
    tree, _, _ = preview.load_inputs(preview.DEFAULT_POB, preview.DEFAULT_GAME)
    return tree, *update.read_export(POB_CLIENT_GAME, POB_CLIENT_GAME.with_name(f"{POB_CLIENT_GAME.name}-tree"), {})


def test_rendered_lines_match_the_displays_that_pob_exported(export):
    """This is what allows the later client's lines to be written without PoB."""
    tree, rows, text = export
    result, reordered = Counter(), []
    for key, node in tree["nodes"].items():
        if key == "root" or node.get("isOnlyImage") or node.get("options") or not rows[key]["Stats"]:
            continue
        try:
            lines = update.unbulleted(text.lines(stat_values(rows[key])))
        except UnsupportedDescription:
            result["unsupported"] += 1
            continue
        shown = update.unbulleted(node.get("stats", {}).values())
        same = lines == shown or " ".join(lines) == " ".join(shown)
        result["same" if same else "different"] += 1
        if not same and sorted(lines) == sorted(shown):
            reordered.append(key)
    assert not reordered
    # The rest are lines PoB adds, such as granted skills, or words it kept from an older client.
    assert result == {"same": 4231, "different": 21, "unsupported": 100}


def test_the_client_update_is_the_reviewed_one(export):
    if not (preview.DEFAULT_GAME / "extract-manifest.json").is_file() or not preview.DEFAULT_EXTRA.is_dir():
        pytest.skip("Local 1.0 client tables unavailable")
    source = preview.compile_preview(preview.DEFAULT_POB, preview.DEFAULT_GAME)
    report = source["preview"]["clientUpdate"]
    assert (report["clientVersion"], report["exportVersion"]) == (CLIENT_VERSION, POB_CLIENT_VERSION)
    assert len(report["added"]) == 18 and report["removed"] == [18849] and report["moved"] == [27779, 39640]
    assert report["choiceHubs"] == {16433: [12795, 57253]}
    nodes = {node["id"]: node for node in source["tree"]["nodes"]}
    assert nodes[39640]["name"] == "Shaper of Storms" and 18849 not in nodes
    assert nodes[16395]["stats"] == ["+1% to all Maximum Elemental Resistances", "25% increased Exposure Effect"]
    texts = {**nodes, **{option["effectId"]: option for node in nodes.values() for option in node.get("choiceEffects", [])}}
    for key in report["displays"]:
        entry = texts[key]
        assert len(entry["stats"]) == len(entry["statsKo"])
        assert not set(entry["stats"]) & set(entry["statsKo"]), key
