"""시작점에서 첫 노드로 가는 선과 첫 후보 강조를 실제 캔버스 픽셀로 확인한다."""

import pytest

PROBE = """
(() => {
Object.defineProperty(window, 'poeUpdatePanel', {
  set(render) { this.drawPanel = s => {
    window.panel = JSON.parse(s);
    if (window.noPoints) panel.tree.availableNormalPoints = 0;
    render(JSON.stringify(panel));
  }; },
  get() { return this.drawPanel; }
});
const clear = CanvasRenderingContext2D.prototype.clearRect, write = CanvasRenderingContext2D.prototype.fillText;
// 트리 캔버스의 마지막 프레임에 쓴 글자만 모은다.
const tree = (context) => context.canvas.id === 'tree-canvas';
CanvasRenderingContext2D.prototype.clearRect = function (...a) { if (tree(this)) { window.texts = []; window.boxes = []; } return clear.apply(this, a); };
CanvasRenderingContext2D.prototype.fillText = function (...a) {
  if (tree(this)) {
    const { a: scale, e: x, f: y } = this.getTransform(), half = this.measureText(a[0]).width / 2;
    texts.push(a[0]);
    boxes.push({ text: a[0], x: a[1] * scale + x, y: a[2] * scale + y, w: half * scale, h: parseFloat(this.font.match(/([\\d.]+)px/)[1]) * scale / 2 });
  }
  return write.apply(this, a);
};
window.send = (op, rest) => poeCommand(JSON.stringify({ op, ...rest }));
window.classOf = (id) => POE_TREE.classes.find((c) => (c.contentId || `cls.${c.name}`) === id);
// 클래스를 고르면 카메라가 시작점을 0.14배로 가운데 둔다. 가운데에서 휠을 돌리면 배율만 바뀐다.
window.zoom = 0.14;
window.place = (cls, id, along) => {
  const wrap = document.querySelector('#tree-canvas-wrap'), box = wrap.getBoundingClientRect();
  const at = (i) => POE_TREE.nodes.find((n) => n.id === i), start = at(cls.startNodeId), node = at(id);
  const px = zoom * box.width / wrap.offsetWidth;
  return { x: box.width / 2 + (node.x - start.x) * along * px, y: box.height / 2 + (node.y - start.y) * along * px,
    left: box.left, top: box.top };
};
// 시작점과 첫 노드 사이 선의 색: none(선 없음), plain(평소), pick(첫 후보), gold(할당), cyan(경로 미리보기)
window.line = (classId, id) => {
  const canvas = document.querySelector('#tree-canvas'), scale = Math.min(1, 1080 / innerHeight);
  const p = place(classOf(classId), id, 0.55);
  const d = canvas.getContext('2d').getImageData(Math.round(p.x * scale) - 1, Math.round(p.y * scale) - 1, 3, 3).data;
  let best = [0, 0, 0, 0];
  for (let i = 0; i < d.length; i += 4) if (d[i + 3] > best[3]) best = [...d.slice(i, i + 4)];
  if (best[3] < 30) return 'none';
  if (best[3] < 200) return 'plain';
  const colors = { pick: [255, 243, 214], gold: [242, 195, 90], cyan: [91, 226, 255] };
  const off = (c) => c.reduce((sum, v, i) => sum + Math.abs(v - best[i]), 0);
  return Object.keys(colors).sort((a, b) => off(colors[a]) - off(colors[b]))[0];
};
window.lines = (classId) => classOf(classId).startNeighbors.map((id) => line(classId, id)).join();
window.names = (classId) => classOf(classId).startNeighbors.map((id) => {
  const node = POE_TREE.nodes.find((n) => n.id === id), view = node.variants?.[classId] || node;
  return view.nameKo || view.name;
});
// 안내와 이름이 첫 후보의 원(반지름 8px)을 가리면 그 글자를 돌려준다.
window.covering = (classId) => {
  const scale = Math.min(1, 1080 / innerHeight), radius = 8;
  const spots = classOf(classId).startNeighbors.map((id) => place(classOf(classId), id, 1));
  return boxes.filter((b) => [PROMPT, ...names(classId)].includes(b.text) && spots.some((p) =>
    Math.abs(p.x * scale - b.x) < b.w + radius && Math.abs(p.y * scale - b.y) < b.h + radius)).map((b) => b.text).join();
};
// 이름표 가운데의 화면 좌표. 이름이 같은 후보가 있어 높이로 짝을 찾는다.
window.labelSpot = (classId, id) => {
  const canvas = document.querySelector('#tree-canvas'), box = canvas.getBoundingClientRect(), scale = Math.min(1, 1080 / innerHeight);
  const name = names(classId)[classOf(classId).startNeighbors.indexOf(id)], y = place(classOf(classId), id, 1).y;
  const label = boxes.filter((b) => b.text === name).sort((a, b) => Math.abs(a.y / scale - y) - Math.abs(b.y / scale - y))[0];
  return { x: box.left + label.x / scale, y: box.top + label.y / scale };
};
window.PROMPT = '첫 노드를 고르세요';
window.labelled = (classId) => [PROMPT, ...names(classId)].every((n) => texts.includes(n));
})();
"""


@pytest.fixture
def tree_page(preview_page):
    preview_page[1]("Page.addScriptToEvaluateOnNewDocument", source=PROBE)
    return preview_page


def open_tree(page, game, size):
    origin, c, js, wait, _, _ = page
    c("Emulation.setDeviceMetricsOverride", width=size[0], height=size[1], deviceScaleFactor=1, mobile=False)
    c("Page.navigate", url=f"{origin}/?game={game}&level=2&freeRefund=1")
    wait("!!(window.panel?.tree && window.texts)")
    return js("POE_TREE.classes.map(c => c.contentId || `cls.${c.name}`)")


@pytest.mark.parametrize("game", ["poe2", "poe1"])
def test_every_class_shows_its_first_picks(tree_page, game):
    _, _, js, wait, _, errors = tree_page
    for size in ((1920, 1080), (2560, 1440)):
        classes = open_tree(tree_page, game, size)
        assert len(classes) >= 7
        for name in classes:
            count = js(f"classOf('{name}').startNeighbors.length")
            assert count >= 2
            js(f"send('treeSelectClass', {{classContentId: '{name}'}})")
            wait(f"labelled('{name}') && lines('{name}') === '{','.join(['pick'] * count)}'")
            assert js(f"covering('{name}')") == "", name
    assert not errors


@pytest.mark.parametrize(("game", "size"), [("poe2", (1920, 1080)), ("poe2", (2560, 1440)), ("poe1", (1920, 1080))])
def test_clicking_a_name_allocates_only_that_node(tree_page, game, size):
    _, c, js, wait, _, errors = tree_page
    for name in open_tree(tree_page, game, size):
        for node in js(f"classOf('{name}').startNeighbors"):
            js(f"send('treeSelectClass', {{classContentId: '{name}'}})")
            wait(f"labelled('{name}') && lines('{name}').startsWith('pick,pick')")
            spot = js(f"labelSpot('{name}', {node})")
            # 두 번 눌러도 이름표가 사라진 자리의 다른 노드로 가지 않는다.
            c("Input.dispatchMouseEvent", type="mouseMoved", x=spot["x"], y=spot["y"])
            for _ in range(2):
                c("Input.dispatchMouseEvent", type="mousePressed", x=spot["x"], y=spot["y"], button="left", clickCount=1)
                c("Input.dispatchMouseEvent", type="mouseReleased", x=spot["x"], y=spot["y"], button="left", clickCount=1)
                js("drawn = false; requestAnimationFrame(() => requestAnimationFrame(() => { drawn = true; }))")
                wait("drawn")
            assert js("panel.tree.allocatedNodes") == [node], name
            js("send('treeRefundAll', {ascendancyOnly: false, expectedRegretCost: 0})")
            c("Input.dispatchMouseEvent", type="mouseMoved", x=1, y=1)
            js("guard = performance.now() + 500")
            wait("performance.now() > guard")
    assert not errors


def test_prompt_and_names_stay_clear_of_the_picks_when_zoomed_out(tree_page):
    _, c, js, wait, _, errors = tree_page
    for name in open_tree(tree_page, "poe1", (1920, 1080)):
        js(f"zoom = 0.14; send('treeSelectClass', {{classContentId: '{name}'}})")
        wait(f"labelled('{name}') && lines('{name}').startsWith('pick,pick')")
        js("""(() => { const r = document.querySelector('#tree-canvas').getBoundingClientRect();
            document.querySelector('#tree-canvas').dispatchEvent(new WheelEvent('wheel',
              { deltaY: 120, clientX: r.left + r.width / 2, clientY: r.top + r.height / 2, cancelable: true }));
            zoom /= 1.18; })()""")
        wait(f"labelled('{name}') && lines('{name}').startsWith('pick,pick')")
        assert js(f"covering('{name}')") == "", name
    assert not errors


def test_shared_node_uses_the_selected_class_name(tree_page):
    _, _, js, wait, _, errors = tree_page
    open_tree(tree_page, "poe2", (1920, 1080))
    shared = js("names('cls.Ranger').filter(n => !names('cls.Huntress').includes(n))")
    assert shared and js("classOf('cls.Ranger').startNodeId === classOf('cls.Huntress').startNodeId")
    js("send('treeSelectClass', {classContentId: 'cls.Huntress'})")
    wait("labelled('cls.Huntress') && lines('cls.Huntress') === 'pick,pick'")
    assert not js(f"texts.includes({shared[0]!r})")
    assert not errors


def test_highlight_only_before_the_first_allocation(tree_page):
    _, c, js, wait, _, errors = tree_page
    open_tree(tree_page, "poe2", (1920, 1080))
    first, second = js("classOf('cls.Ranger').startNeighbors")
    any_name = "[PROMPT, ...names('cls.Ranger')].some(n => texts.includes(n))"

    assert not js("panel.tree.classSelected") and not js(any_name)

    js("window.noPoints = true; send('treeSelectClass', {classContentId: 'cls.Ranger'})")
    wait("lines('cls.Ranger') === 'plain,plain'")
    assert not js(any_name)

    js("window.noPoints = false; send('refresh')")
    wait("lines('cls.Ranger') === 'pick,pick'")
    assert js("labelled('cls.Ranger')")

    spot = js(f"place(classOf('cls.Ranger'), {first}, 1)")
    c("Input.dispatchMouseEvent", type="mouseMoved", x=spot["left"] + spot["x"], y=spot["top"] + spot["y"])
    wait("lines('cls.Ranger') === 'cyan,pick'")
    c("Input.dispatchMouseEvent", type="mouseMoved", x=spot["left"] + 60, y=spot["top"] + 60)
    wait("lines('cls.Ranger') === 'pick,pick'")

    js(f"send('treeAllocatePath', {{nodes: [{first}]}})")
    wait("lines('cls.Ranger') === 'gold,plain'")
    assert not js(any_name)

    js(f"send('treeAllocatePath', {{nodes: [{second}]}})")
    wait("lines('cls.Ranger') === 'gold,gold'")
    assert not errors


def test_ascendancy_nodes_do_not_hide_the_first_picks(tree_page):
    _, _, js, wait, _, errors = tree_page
    open_tree(tree_page, "poe2", (1920, 1080))
    js("send('treeSelectClass', {classContentId: 'cls.Ranger'})")
    wait("labelled('cls.Ranger') && lines('cls.Ranger') === 'pick,pick'")
    js("ascendancy = classOf('cls.Ranger').ascendancies.find(a => a.startNodeId)")
    js("send('treeSelectAscendancy', {ascendancyId: ascendancy.id})")
    wait("panel.tree.ascendancyId === ascendancy.id")
    js("""send('treeAllocatePath', {nodes: [POE_TREE.nodes.find(n =>
        n.asc === ascendancy.id && (n.adj || []).includes(ascendancy.startNodeId)).id]})""")
    wait("panel.tree.allocatedNodes.length === 1")
    js("drawn = false; requestAnimationFrame(() => requestAnimationFrame(() => { drawn = true; }))")
    wait("drawn")
    assert js("labelled('cls.Ranger') && lines('cls.Ranger') === 'pick,pick'")
    assert not errors
