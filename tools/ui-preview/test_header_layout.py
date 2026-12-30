"""머리줄의 제목, 탭, 오른쪽 레벨 표시와 단추가 좁은 화면에서도 겹치지 않는지 네 탭에서 확인한다.

패널이 1110px보다 좁을 때 머리줄을 줄이는 규칙(.sk-narrow)은 스킬 탭에만 있어 그 폭은 스킬 탭만 본다.
"""

import json

SCALE = """
{ const model = JSON.parse(window.lastPanel); model.uiScale = { multiplier: SCALE_VALUE }; poeUpdatePanel(JSON.stringify(model)); } 0
"""
HEADER = """
(() => {
const box = (q) => document.querySelector(q).getBoundingClientRect();
const measure = () => {
  const header = box('.panel-header'), right = box('.panel-header-right'), title = document.querySelector('.panel-title');
  const text = document.createRange(); text.selectNodeContents(title);
  const words = text.getBoundingClientRect(), shown = title.offsetWidth > 0;
  const tabs = [...document.querySelectorAll('.panel-tabs .tab-btn')].map((e) => e.getBoundingClientRect());
  const unit = header.width / document.querySelector('.panel-header').offsetWidth, apart = right.top < tabs[tabs.length - 1].bottom - 1;
  return {
    narrow: document.querySelector('.panel-shell').classList.contains('sk-narrow'),
    lines: shown ? new Set([...text.getClientRects()].map((r) => Math.round(r.top))).size : 0,
    titleToTabs: shown ? (tabs[0].left - words.right) / unit : null,
    tabsToRight: apart ? (right.left - Math.max(...tabs.map((r) => r.right))) / unit : null,
    inside: (!shown || (words.top >= header.top && words.bottom <= header.bottom)) && right.right <= header.right,
    bar: document.querySelector('.pm-xp-track').offsetWidth,
    cut: (() => { const line = document.querySelector('.pm-sub'); return line.offsetWidth > 0 && line.scrollWidth > line.clientWidth; })(),
  };
};
const out = {};
for (const tab of ['tree', 'gear', 'maps', 'skills']) { document.querySelector(`#tab-btn-${tab}`).click(); out[tab] = measure(); }
return JSON.stringify(out);
})()
"""


def test_title_tabs_and_level_do_not_overlap(preview_page):
    origin, c, js, wait, _, errors = preview_page
    c("Page.addScriptToEvaluateOnNewDocument", source="""
      let draw; Object.defineProperty(window, 'poeUpdatePanel', { configurable: true, get: () => draw && ((s) => { window.lastPanel = s; draw(s); }), set: (f) => { draw = f; } });""")
    c("Page.navigate", url=origin + "/?game=poe2&panel=skills")
    wait("!!window.lastPanel && !!document.querySelector('.sk2-row')")
    faults, lines = [], {}
    for size, scales in {(2560, 1440): (1, 1.5), (1920, 1080): (1, 1.25), (1366, 768): (1, 1.25), (1280, 720): (1, 1.02, 1.04, 1.05, 1.07, 1.1, 1.25, 1.5)}.items():
        c("Emulation.setDeviceMetricsOverride", width=size[0], height=size[1], deviceScaleFactor=1, mobile=False)
        for scale in scales:
            js(SCALE.replace("SCALE_VALUE", str(scale)))
            for tab, header in json.loads(js(HEADER)).items():
                if header["narrow"] and tab != "skills":
                    continue
                lines[size, scale, tab] = header["lines"]
                # 제목이 접히고도 모자랄 때만 경험치 막대를 줄인다.
                assert header["bar"] == 96 or header["lines"] != 1 or header["narrow"], (size, scale, tab, header)
                gaps = [gap for gap in (header["titleToTabs"], header["tabsToRight"]) if gap is not None]
                if not header["inside"] or header["cut"] or min(gaps, default=99) < 11:
                    faults.append((size, scale, tab, header))
    # 경험치 숫자가 길어도 탭을 덮지 않는다.
    c("Emulation.setDeviceMetricsOverride", width=1280, height=720, deviceScaleFactor=1, mobile=False)
    for scale in (1, 1.1):
        js(SCALE.replace("SCALE_VALUE", str(scale)))
        js("document.querySelector('#pm-xp').textContent = '1234567890 / 4250334444'; 0")
        faults += [("긴 경험치", scale, tab, header) for tab, header in json.loads(js(HEADER)).items() if not header["inside"] or header["tabsToRight"] < 11]
    assert not faults, "\n".join(map(str, faults))
    # 넓은 창에서는 한 줄이고, 자리가 모자랄 때만 두 줄로 접힌다.
    assert lines[(1920, 1080), 1, "skills"] == 1 and lines[(1280, 720), 1, "skills"] == 2, lines
    assert not errors
