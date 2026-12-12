"""PoB 0.25 tree export differences against the previous raw format."""

import pytest

from diffraw import compare_entries, index_entries, tree_value
from luadata import parse


def node_index(fields):
    node = parse("return {" + fields + "}")[0].value
    return index_entries([(17, tree_value(node))])


@pytest.mark.parametrize("before, after, category", [
    ('name="A", stats={}', 'name="A", stringId="A"', "unchanged"),
    ('name="A", icon="a.dds"', 'name="A", stringId="A", icon="a.png"', "layoutChange"),
    ('name="A"', 'name="A", stringId="other"', "meaningChange"),
    ('name="A", stats={[1]="+5 to Strength"}', 'name="A", stringId="A"', "meaningChange"),
    ('name="A", stats={[1]="+5 to Strength"}',
     'name="A", stringId="A", stats={[1]="+6 to Strength"}', "numericChange"),
    ('options={[1]={effectId=12}}', 'options={[1]={effectId=13}}', "meaningChange"),
    ('options={{effectId=12}}', 'options={{effectId=13}}', "meaningChange"),
    ('options={{stats={}}}', 'options={{}}', "meaningChange"),
])
def test_tree_export_changes(before, after, category):
    for left, right in ((before, after), (after, before)):
        report = compare_entries(node_index(left), node_index(right), kind="tree")
        assert report["items"][0]["classification"] == category
