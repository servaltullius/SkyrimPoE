"""Tree rule tests in Node and optional offline Chromium input tests.

For the browser test, set PWDIR to playwright-core and SHELLBIN to a Chromium
executable. No downloads, package generation, game process or live bridge.
"""

from contextlib import closing, contextmanager
from http.client import HTTPConnection
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from urllib.parse import urlsplit

import pytest


ROOT = Path(__file__).resolve().parents[2]
PREVIEW = os.environ.get("POE_TREE_PREVIEW", "data/poe2/raw/tree-1.0-preview-pob-0.25.0/source.json")
NODE = shutil.which("node")
browser_test = pytest.mark.skipif(not (os.getenv("PWDIR") and os.getenv("SHELLBIN")),
                                  reason="Offline Chromium not configured")


def run_node(script, *, preview=False, url=""):
    if not NODE:
        pytest.skip("Node.js unavailable")
    if preview and not (ROOT / PREVIEW).is_file():
        pytest.skip("Local 1.0 preview unavailable")
    subprocess.run([NODE, "-", PREVIEW, url], input=PRELUDE + (SETUP if preview else "") + script,
                   encoding="utf-8", cwd=ROOT, timeout=100, check=True)


@contextmanager
def preview_server(source):
    cmd = [sys.executable, "-B", "tools/ui-preview/serve.py", "--port", "0", "--preview-tree", str(source)]
    with subprocess.Popen(cmd, stdout=subprocess.PIPE, text=True, cwd=ROOT) as server:
        try:
            address = urlsplit(server.stdout.readline().strip())
            assert address.hostname == "127.0.0.1" and address.port
            yield address
        finally:
            server.terminate()


def fetch(address, path, method="GET", expected=200):
    with closing(HTTPConnection(address.hostname, address.port, timeout=10)) as connection:
        connection.request(method, path)
        response = connection.getresponse()
        assert response.status == expected
        assert response.getheader("Cache-Control") == "no-store"
        return response.read()


@pytest.mark.parametrize("source, status", [("missing-preview/source.json", 404), ("data/packs/gen1/tree.json", 422)])
def test_missing_or_wrong_preview_does_not_break_release_routes(source, status):
    with preview_server(source) as server:
        for path in ("/", "/index.html", "/tree-data.js"):
            error = fetch(server, path + "?game=poe2-preview", expected=status)
            assert "1.0 트리 비교본" in error.decode() and b"--preview-tree" in error
        for query, generation in [("", 1), ("?game=poe1", 0), ("?game=poe2", 1)]:
            html = fetch(server, "/" + query)
            assert f'tree-data.js?game=poe{generation + 1}"'.encode() in html
            expected = (ROOT / f"data/packs/gen{generation}/tree.json").read_bytes()
            assert fetch(server, "/tree-data.js" + query) == b"window.POE_TREE = " + expected + b";\n"


def test_preview_serves_only_the_comparison_tree():
    if not (ROOT / PREVIEW).is_file():
        pytest.skip("Local 1.0 preview unavailable")
    with preview_server(PREVIEW) as server:
        html = fetch(server, "/?game=poe2-preview")
        assert b'tree-data.js?game=poe2-preview"' in html and b'gear-preview.js' not in html
        url = "/tree-data.js?game=poe2-preview"
        assert fetch(server, url, "HEAD") == b""
        body = fetch(server, url)
        assert json.loads(body.removeprefix(b"window.POE_TREE = ").removesuffix(b";\n")) == (
            json.loads((ROOT / PREVIEW).read_bytes())["tree"])


@browser_test
def test_served_preview_bridge_allocates_refunds_and_clears_choices():
    if not (ROOT / PREVIEW).is_file():
        pytest.skip("Local 1.0 preview unavailable")
    with preview_server(PREVIEW) as server:
        run_node(r"""
(async () => {
  const browser = await require(process.env.PWDIR).chromium.launch({ executablePath: process.env.SHELLBIN,
    headless: true, args: ["--disable-background-networking", "--no-first-run"] });
  try {
    const page = await browser.newPage({ viewport: { width: 1920, height: 1080 } });
    const origin = process.argv[3], errors = [];
    page.on("pageerror", e => errors.push(e.message));
    page.setDefaultTimeout(5000);
    await page.route(/^https?:/, r => new URL(r.request().url()).origin === origin ? r.continue() : r.abort());
    for (const [query, version] of [["?game=poe1","3.30"], ["","0.5"], ["?game=poe2-preview","1.0-preview"]]) {
      await page.goto(origin + "/" + query);
      await page.locator("#tree-class-modal").waitFor();
      assert.equal(await page.evaluate(() => POE_TREE.meta.gameVersion), version);
    }
    assert.match(await page.title(), /1\.0/);
    // Observe real messages after preview.js has installed its in-memory bridge.
    await page.evaluate(() => {
      const update = window.poeUpdatePanel;
      window.poeUpdatePanel = json => { window.latest = JSON.parse(json).tree; update(json); };
      window.poeSendCommand({ op: "refresh" });
    });
    const state = () => page.evaluate(() => latest);
    const chooseClass = name => page.locator(".class-card").filter({ hasText: name }).click();
    const asc = page.locator("#tree-asc-select");
    const find = async (id, expected="1/1") => {
      const input = page.locator("#tree-search-input");
      await input.fill("#" + id);
      await input.press("Enter");
      assert.equal(await page.locator("#tree-search-count").innerText(), expected, "#" + id);
    };
    const canvas = page.locator("#tree-canvas");
    const allocate = async (id, ...effects) => {
      await find(id);
      await canvas.click();
      if (effects.length) {
        for (const effect of effects) await page.locator('#tree-attribute-list input[value="' + effect + '"]').check();
        await page.locator("#btn-attribute-apply").click();
      }
    };
    const refund = async id => {
      await find(id);
      await canvas.click({ button: "right" });
      await canvas.click({ button: "right" });
    };
    const request = cmd => page.evaluate(command => poeSendCommand(command), cmd);
    await chooseClass("(Duelist)");
    await asc.selectOption("asc.MasteratArms");
    const empty = await state();
    const red = { nodeId: 635, effectId: 19007 };
    for (const choices of [[], [red, red], [null], null, [{ nodeId: 635, effectId: 12795 }]]) {
      await request({ op: "treeAllocatePath", nodes: [42459,635], choices });
      assert.deepEqual(await state(), empty);
    }
    await allocate(19007, 19007);
    const selected = await state();
    assert.deepEqual(selected.choiceSelections, {635: 19007});
    assert.equal(selected.availableAscendancyPoints, 6);
    await request({ op: "treeSelectAscendancy", ascendancyId: "asc.MasteratArms" });
    await request({ op: "treeClearAscendancy" });
    await request({ op: "treeSelectClass", classContentId: "cls.Ranger" });
    await request({ op: "treeAllocatePath", nodes: [40578] });
    assert.deepEqual(await state(), selected);
    await find(40578, "0건");
    await allocate(52449);
    const child = await state();
    assert.deepEqual(child.refundNodeCosts[635].blockedBy, [52449]);
    await refund(635);
    assert.deepEqual(await state(), child);
    await refund(52449);
    assert.deepEqual((await state()).choiceSelections, {635: 19007});
    await refund(635);
    const removed = await state();
    assert.deepEqual(removed.choiceSelections, {});
    assert.equal(removed.regretOrbCount, empty.regretOrbCount - 10);
    await find(36093);
    await allocate(19993, 19993);
    await find(52449, "0건");
    await find(40578);
    await page.locator("#btn-tree-refund-asc").dblclick();
    const cleared = await state();
    assert.deepEqual(cleared.choiceSelections, {});
    assert.equal(cleared.ascendancyId, "");
    await asc.selectOption("asc.Knight");
    await allocate(52121, 20710, 48839);
    assert.deepEqual((await state()).choiceSelections, {36189: 20710, 52121: 48839});
    await page.locator("#btn-tree-refund-all").dblclick();
    await page.locator("#btn-tree-change-class").click();
    await chooseClass("(Ranger)");
    await asc.selectOption("asc.Pathfinder");
    assert.deepEqual((await state()).choiceSelections, {});
    await allocate(12795, 12795);
    assert.equal((await state()).grantedPassivePoints, 5);
    await allocate(4739);
    const dependent = await state();
    assert.ok(dependent.allocatedNodes.includes(4739));
    assert.deepEqual(dependent.refundNodeCosts[16433].blockedBy, [4739]);
    await refund(16433);
    assert.match(await page.locator("#panel-toast").innerText(), /먼저 회수할 노드 .*#4739/);
    assert.deepEqual(await state(), dependent);
    await page.locator("#btn-tree-refund-all").dblclick();
    assert.deepEqual((await state()).choiceSelections, {});
    assert.equal((await state()).grantedPassivePoints, 0);
    assert.deepEqual(errors, []);
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
""", url=f"http://{server.netloc}")


@browser_test
def test_ascendancy_list_scales_with_the_panel_and_refuses_blank_choices():
    if not (ROOT / PREVIEW).is_file():
        pytest.skip("Local 1.0 preview unavailable")
    with preview_server(PREVIEW) as server:
        run_node(r"""
(async () => {
  const browser = await require(process.env.PWDIR).chromium.launch({ executablePath: process.env.SHELLBIN,
    headless: true, args: ["--disable-background-networking", "--no-first-run"] });
  try {
    const origin = process.argv[3], errors = [], widths = [];
    for (const viewport of [{ width: 1920, height: 1080 }, { width: 3840, height: 2160 }]) {
      const page = await browser.newPage({ viewport });
      page.on("pageerror", e => errors.push(e.message));
      page.setDefaultTimeout(5000);
      await page.route(/^https?:/, r => new URL(r.request().url()).origin === origin ? r.continue() : r.abort());
      await page.goto(origin + "/?game=poe2-preview");
      await page.locator(".class-card").filter({ hasText: "(Huntress)" }).click();
      const asc = page.locator("#tree-asc-select"), list = page.locator(".select-list");
      const row = name => list.locator(".select-list-row").filter({ hasText: name });
      const value = () => asc.inputValue();
      await asc.click();
      const box = await list.boundingBox(), select = await asc.boundingBox();
      const shell = await page.locator(".panel-shell").boundingBox();
      widths.push(box.width);
      assert(box.width >= select.width && box.y >= select.y + select.height);
      assert(box.x >= shell.x && box.x + box.width <= shell.x + shell.width);
      // Every label fits on one line of the list.
      assert(await list.evaluate(e => e.scrollWidth <= e.clientWidth && e.scrollHeight <= e.clientHeight));
      assert.deepEqual(await list.locator(".select-list-row").allInnerTexts(), await asc.locator("option").allInnerTexts());
      assert.match(await row("Amazon").innerText(), /노드 9개 중 1개 작동$/);
      assert.doesNotMatch(await row("Amazon").getAttribute("class"), /is-disabled/);
      assert.match(await row("Spirit Walker").innerText(), /준비 중$/);
      assert.match(await row("Ritualist").innerText(), /노드 8개 중 1개만 일부 작동$/);
      assert.match(await row("Spirit Walker").getAttribute("class"), /is-disabled/);
      await row("Spirit Walker").click();
      assert.equal(await value(), "");
      assert.equal(await list.count(), 1);
      await page.keyboard.press("Escape");
      assert.equal(await list.count(), 0);
      assert(await page.locator("#panel-backdrop").isVisible());
      await asc.click();
      await asc.click();
      assert.equal(await list.count(), 0);
      await asc.click();
      await page.locator(".panel-title").click();
      assert.equal(await list.count(), 0);
      // The arrow keys pass over the blank ascendancies.
      await asc.focus();
      await page.keyboard.press("Enter");
      await page.keyboard.press("ArrowDown");
      await page.keyboard.press("Enter");
      const byKey = await value();
      assert.equal(byKey, "asc.Amazon");
      assert.equal(await asc.locator("option:checked").evaluate(o => o.disabled), false);
      assert.equal(await list.count(), 0);
      // The prompt cannot blank the box while the ascendancy stays chosen.
      await asc.click();
      await list.locator(".select-list-row").first().click();
      assert.equal(await value(), byKey);
      await row("Ritualist").click();
      assert.equal(await value(), "asc.Ritualist");
      await page.close();
    }
    assert(Math.abs(widths[1] / widths[0] - 2) < 0.02, widths.join(" "));
    assert.deepEqual(errors, []);
  } finally { await browser.close(); }
})().catch(e => { console.error(e); process.exit(1); });
""", preview=True, url=f"http://{server.netloc}")


@browser_test
def test_granted_skills_follow_live_sources_and_only_ready_persistent_skills_can_toggle():
    if not (ROOT / PREVIEW).is_file():
        pytest.skip("Local 1.0 preview unavailable")
    with preview_server(PREVIEW) as server:
        run_node(r"""
(async () => {
  const browser = await require(process.env.PWDIR).chromium.launch({ executablePath: process.env.SHELLBIN,
    headless: true, args: ["--disable-background-networking", "--no-first-run"] });
  try {
    const page = await browser.newPage({ viewport: { width: 1280, height: 720 } });
    const origin = process.argv[3], errors = [];
    page.on("pageerror", e => errors.push(e.message));
    page.setDefaultTimeout(5000);
    await page.route(/^https?:/, r => new URL(r.request().url()).origin === origin ? r.continue() : r.abort());
    for (const generation of [0,1]) {
      await page.goto(origin + "/?game=poe2&panel=skills&gen=" + generation);
      await page.locator(generation ? "#tab-panel-skills2" : "#tab-panel-skills").waitFor();
      assert.ok(await page.locator("#sk2-grants").isHidden());
      assert.equal(await page.locator(".sk2-grant-row").count(), 0);
    }
    await page.goto(origin + "/?game=poe2-preview&freeRefund=1");
    await page.evaluate(() => {
      const update = window.poeUpdatePanel, send = window.poeSendCommand;
      window.commands = [];
      window.poeUpdatePanel = json => { window.panel = JSON.parse(json); update(json); };
      window.poeSendCommand = cmd => { commands.push(cmd.op); send(cmd); };
    });
    const clickClass = name => page.locator(".class-card").filter({ hasText: name }).click();
    const tab = id => page.locator("#tab-btn-" + id).click();
    const select = async id => {
      const input = page.locator("#tree-search-input");
      await input.fill("#" + id);
      await input.press("Enter");
      assert.equal(await page.locator("#tree-search-count").innerText(), "1/1");
      await page.locator("#tree-canvas").click();
      await page.locator('#tree-attribute-list input[value="' + id + '"]').check();
      await page.locator("#btn-attribute-apply").click();
    };
    const rows = page.locator("#sk2-grant-list .sk2-grant-row");
    const side = page.locator(".sk2-grant-detail");
    const verifyLayout = async (selectors = [".sk2-grant-detail", ".mode-grant .sk2-side-head"]) => {
      for (const selector of selectors)
        assert.ok(await page.locator(selector).evaluate(e => e.clientWidth > 0 && e.scrollWidth <= e.clientWidth),
          "horizontal overflow: " + selector);
    };
    const openGrant = async (name = "") => {
      const open = page.locator("#sk2-grants-open");
      const short = await open.isVisible();
      if (short) await open.click();
      const list = short ? ".mode-grants .sk2-grant-list" : "#sk2-grant-list";
      await verifyLayout([list]);
      const visible = page.locator(list + " .sk2-grant-row");
      assert.equal(await visible.count(), await rows.count());
      await visible.filter({ hasText: name }).click();
    };
    await clickClass("(Shadow)");
    await page.locator("#tree-asc-select").selectOption("asc.Infiltrator");
    for (const [id, name, mode, value] of [[53147,"지맥","지속","룬 수호를 피해 보너스로"], [51605,"칼구르의 잔류물","지속","움직이지 못하게"],
      [9043,"전도성 룬","수동","룬 수호 41"], [53928,"과거의 조각","수동","룬 수호 30"]]) {
      await select(id);
      await tab("skills");
      assert.equal(await rows.count(), 1);
      assert.equal(await page.locator("#sk2-rows .sk2-row").count(), 9);
      assert.equal(await page.locator("#sk2-rows .sk2-grant-row").count(), 0);
      assert.equal(await rows.locator(".sk2-grant-name").innerText(), name);
      assert.equal(await rows.locator(".sk2-grant-type").innerText(), mode);
      await page.evaluate(() => commands.length = 0);
      await openGrant();
      const text = await side.innerText();
      for (const part of ["Lv.20","준비 중","발동하지 않습니다","5개 · 장착 미지원",value,"#15622","#" + id])
        assert.ok(text.includes(part), part);
      assert.doesNotMatch(text, /정신력 예약/);
      assert.ok(!text.includes("[Ward|"));
      assert.equal(await side.locator("button, input, .sk2-socket").count(), 0);
      assert.deepEqual(await page.evaluate(() => commands), []);
      await verifyLayout();
      if (id === 9043) {
        await tab("tree");
        await select(42117);
        await tab("skills");
        assert.equal(await rows.count(), 2);
        await openGrant("이자로의 프로토타입");
        assert.match(await side.innerText(), /#42117/);
        await page.setViewportSize({ width: 900, height: 600 });
        await openGrant("이자로의 프로토타입");
        await verifyLayout();
        await page.setViewportSize({ width: 1280, height: 720 });
      }
      await tab("tree");
      if (id === 9043) {
        await page.locator("#btn-tree-refund-asc").click();
        await page.locator("#tree-asc-select").selectOption("asc.Infiltrator");
      } else {
        await page.locator("#tree-canvas").click({ button: "right" });
      }
      assert.equal(await rows.count(), 0);
      assert.equal(await side.count(), 0);
    }
    await page.locator("#btn-tree-refund-all").click();
    for (const [cls, asc, effect, expected] of [
      ["(Ranger)", "asc.Pathfinder", 38004, "마나 플라스크 충전 5"],
      ["(Duelist)", "asc.MasteratArms", 52303, "자동"]]) {
      await page.locator("#btn-tree-change-class").click();
      await clickClass(cls);
      await page.locator("#tree-asc-select").selectOption(asc);
      await select(effect);
      await tab("skills");
      await openGrant();
      assert.ok((await side.innerText()).includes(expected));
      assert.match(await side.innerText(), /준비 중/);
      await tab("tree");
      await page.locator("#btn-tree-refund-all").click();
    }
    await page.locator("#btn-tree-change-class").click();
    await clickClass("(Witch)");
    await page.locator("#tree-asc-select").selectOption("asc.Infernalist");
    await select(60556);
    await tab("skills");
    await openGrant();
    for (const part of ["마나 25%", "초당 비용", "마나 5%", "30초", "1회"])
      assert.ok((await side.innerText()).includes(part), part);
    // The local bridge cannot activate a skill. Exercise ready/refresh messages separately.
    await page.evaluate(() => {
      const grant = panel.grantedSkills[0];
      Object.assign(grant, { ready: true, reason: "", activation: "builtIn",
        description: "[Test|한글] <em>문자 그대로</em>" });
      poeUpdatePanel(JSON.stringify(panel));
    });
    assert.equal(await rows.locator(".sk2-grant-type").innerText(), "자동");
    assert.doesNotMatch(await side.innerText(), /준비 중/);
    assert.match(await side.innerText(), /한글 <em>문자 그대로<\/em>/);
    assert.equal(await side.locator("em, button").count(), 0);
    // Feed authoritative on/off snapshots. The browser mock itself never activates skills.
    await page.evaluate(() => {
      const send = window.poeSendCommand;
      window.toggles = [];
      window.poeSendCommand = cmd => {
        if (cmd.op === "treeToggleGrantedSkill") toggles.push(cmd);
        else send(cmd);
      };
      panel.grantedSkills = [{ id: "WeaponmasterBloodLossReservationPlayer", name: "투기장의 피",
        description: "지속 효과", activation: "persistent", reservation: 0, ready: true, enabled: false,
        level: 20, sockets: 5, sources: [{ nodeId: 30726, effectId: 49529 }], costs: [] }];
      window.toggleTemplate = panel.grantedSkills[0];
      poeUpdatePanel(JSON.stringify(panel));
    });
    await openGrant();
    const toggle = page.locator(".sk2-grant-toggle");
    for (const override of [{ ready: false }, { activation: "builtIn" }, { activation: "manual" },
      { reservation: 10 }, { enabled: null }, { sources: [] }]) {
      await page.evaluate(patch => poeUpdatePanel(JSON.stringify({ ...panel,
        grantedSkills: [{ ...toggleTemplate, ...patch }] })), override);
      assert.equal(await toggle.count(), 0);
    }
    for (const enabled of [false, true]) {
      await page.evaluate(enabled => {
        panel.grantedSkills = [{ ...toggleTemplate, enabled }];
        poeUpdatePanel(JSON.stringify(panel));
      }, enabled);
      const command = enabled ? "끄기" : "켜기";
      const status = enabled ? "켜짐" : "꺼짐";
      assert.equal(await toggle.getAttribute("aria-label"), "투기장의 피 " + command);
      assert.equal(await toggle.innerText(), command);
      assert.match(await rows.textContent(), new RegExp(status));
      assert.match(await side.innerText(), new RegExp(status));
      await toggle.press("Enter");
      assert.ok(await toggle.isDisabled());
      assert.match(await side.innerText(), new RegExp(status));
      const requests = await page.evaluate(() => toggles.splice(0));
      assert.equal(requests.length, 1);
      const { reqId, ...payload } = requests[0];
      assert.ok(Number.isInteger(reqId) && reqId > 0);
      assert.deepEqual(payload, { op: "treeToggleGrantedSkill", nodeId: 30726, effectId: 49529,
        enabled: !enabled, expectedEnabled: enabled });
    }
    await page.evaluate(() => poeUpdatePanel(JSON.stringify({ ...panel, grantedSkills: [] })));
    assert.ok(await page.locator("#sk2-grants").isHidden());
    assert.equal(await side.count(), 0);
    assert.deepEqual(errors, []);
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
""", url=f"http://{server.netloc}")


@browser_test
def test_trial_script_with_async_bridge_and_lost_reply():
    """Exercise test-only DOM automation with async callbacks, not an actual game save or reload."""
    if not (ROOT / PREVIEW).is_file():
        pytest.skip("Local 1.0 preview unavailable")
    with preview_server(PREVIEW) as server:
        run_node(r"""
(async () => {
  const browser = await require(process.env.PWDIR).chromium.launch({ executablePath: process.env.SHELLBIN,
    headless: true, args: ["--disable-background-networking", "--no-first-run"] });
  try {
    const page = await browser.newPage({ viewport: { width: 1280, height: 720 } });
    const origin = process.argv[3], errors = [];
    page.on("pageerror", e => errors.push(e.message));
    page.setDefaultTimeout(14000);
    await page.route(/^https?:/, async route => {
      const url = new URL(route.request().url());
      if (url.origin !== origin) return route.abort();
      if (url.pathname === "/test-choice-ingame.js")
        return route.fulfill({ contentType: "text/javascript", body: read("tools/ui-preview/test-choice-ingame.js") });
      if (url.pathname !== "/") return route.continue();
      const response = await route.fetch();
      const raw = await response.text();
      assert.ok(!raw.includes("test-choice-ingame.js"));
      const trial = raw.replace('<script src="app.js">', '<script>window.POE_TREE.meta.buildId = "test-choices";' +
        '</script><script src="app.js">').replace("</body>", '<script src="test-choice-ingame.js"></script></body>');
      await route.fulfill({ response, body: trial });
    });
    const open = async loseReply => {
      await page.goto(origin + "/?game=poe2-preview&freeRefund=1");
      await page.evaluate(lose => {
        window.commands = [];
        window.results = [];
        let enabled = false;
        const update = window.poeUpdatePanel, toast = window.poeToast;
        window.poeUpdatePanel = json => {
          const data = JSON.parse(json);
          data.exileLevel = 90;
          for (const skill of data.grantedSkills) {
            if (["SandDiskPlayer", "WeaponmasterTriggeredBladePillarPlayer"].includes(skill.id))
              Object.assign(skill, { ready: true, enabled: true, reason: "" });
            if (["WeaponmasterBloodLossReservationPlayer", "AscendancyLeylinesPlayer",
                 "AscendancyMetaRemnantsOfKalguurPlayer", "IntoTheBreachPlayer"].includes(skill.id))
              Object.assign(skill, { ready: true, enabled, reason: "" });
          }
          setTimeout(() => {
            update(JSON.stringify(data));
            window.latest = data;
          }, 10);
        };
        window.poeToast = json => {
          const reply = JSON.parse(json);
          if (lose && reply.op === "treeSelectClass") reply.reqId += 1000;
          setTimeout(() => toast(JSON.stringify(reply)), 15);
        };
        window.magelight = { send(name, body) {
          const cmd = JSON.parse(body);
          if (name !== "poeCommand" || cmd.buildId !== "test-choices" || !cmd.uiProtocol)
            throw new Error("Missing bridge protocol");
          if (cmd.op === "choiceTrialResult") results.push(cmd);
          else {
            commands.push(cmd);
            if (cmd.op === "treeToggleGrantedSkill") {
              const direct = cmd.nodeId === 50098 && cmd.effectId === 50098 && latest.tree.allocatedNodes.includes(50098);
              if (enabled !== cmd.expectedEnabled || cmd.enabled === enabled ||
                  (!direct && (![49529, 53147, 51605].includes(cmd.effectId) ||
                  latest.tree.choiceSelections[cmd.nodeId] !== cmd.effectId)))
                throw new Error("Invalid toggle command");
              enabled = cmd.enabled;
              window.poeToast(JSON.stringify({ op: cmd.op, reqId: cmd.reqId, ok: true }));
              setTimeout(() => window.poeCommand(JSON.stringify({ op: "refresh" })), 10);
            } else {
              if (cmd.op === "treeRefundAll" || (cmd.op === "treeRefundNode" && [15622, 30726].includes(cmd.nodeId)))
                enabled = false;
              setTimeout(() => window.poeCommand(body), 10);
            }
          }
        }};
        window.poeSendCommand({ op: "refresh" });
      }, loseReply);
      await page.waitForFunction(() => window.latest && latest.exileLevel === 90);
    };
    const run = async stage => {
      await page.evaluate(s => { for (let i = 0; i < 3; i++) window.poeTestChoices(s); }, stage);
      await page.waitForFunction(s => results.some(r => r.stage === s), stage);
      const result = await page.evaluate(s => results.filter(r => r.stage === s), stage);
      assert.equal(result.length, 1);
      return result[0];
    };
    await open(false);
    const before = await run("before");
    assert.ok(before.ok, before.detail);
    assert.equal(await page.evaluate(() => latest.tree.choiceSelections[30726]), 49529);
    assert.equal(await page.evaluate(() => latest.grantedSkills[0].enabled), true);
    // Close and reopen the panel with the previous mock state still present.
    await page.evaluate(() => {
      poeOnPanelClose();
      poeOnPanelOpen(JSON.stringify({ tab: "tree" }));
      poeSendCommand({ op: "refresh" });
    });
    const sand = await run("sand");
    assert.ok(sand.ok, sand.detail);
    assert.equal(await page.evaluate(() => latest.tree.choiceSelections[30726]), 52303);
    await page.evaluate(() => {
      poeOnPanelClose();
      poeOnPanelOpen(JSON.stringify({ tab: "tree" }));
      poeSendCommand({ op: "refresh" });
    });
    const blades = await run("blades");
    assert.ok(blades.ok, blades.detail);
    assert.equal(await page.evaluate(() => latest.tree.choiceSelections[30726]), 19496);
    await page.evaluate(() => {
      poeOnPanelClose();
      poeOnPanelOpen(JSON.stringify({ tab: "tree" }));
      poeSendCommand({ op: "refresh" });
    });
    for (const [stage, expected] of [["restraint", 60964], ["abundance", 14514], ["feint", 25284]]) {
      const probe = await run(stage);
      assert.ok(probe.ok, probe.detail);
      assert.deepEqual(await page.evaluate(() => latest.tree.choiceSelections), {30726: 19496, 57008: expected});
      await page.evaluate(() => {
        poeOnPanelClose();
        poeOnPanelOpen(JSON.stringify({ tab: "tree" }));
        poeSendCommand({ op: "refresh" });
      });
    }
    for (const [stage, expected] of [["pathfinder", 0], ["leylines", 53147], ["remnants", 51605],
                                      ["withdrawWard", 0], ["breach", 664]]) {
      const probe = await run(stage);
      assert.ok(probe.ok, probe.detail);
      assert.deepEqual(await page.evaluate(() => latest.tree.choiceSelections),
        expected === 664 ? {52395: expected} : expected ? {15622: expected} : {});
      if (expected) assert.equal(await page.evaluate(() => latest.grantedSkills[0].enabled), true);
      await page.evaluate(() => {
        poeOnPanelClose();
        poeOnPanelOpen(JSON.stringify({ tab: "tree" }));
        poeSendCommand({ op: "refresh" });
      });
    }
    const after = await run("after");
    assert.ok(after.ok, after.detail);
    assert.deepEqual(await page.evaluate(() => latest.tree.choiceSelections), {});
    assert.equal(await page.evaluate(() => commands.filter(c => c.nodes?.includes(40578)).length), 1);
    await page.evaluate(() => { poeTestChoices("before"); poeTestChoices("after"); });
    assert.equal(await page.evaluate(() => results.length), 12);
    for (const stage of ["keystones", "implants", "withdrawImplants", "mixed", "withdrawMixed",
                         "sweepA", "sweepB", "sweepC"]) {
      await page.evaluate(() => {
        poeOnPanelClose();
        poeOnPanelOpen(JSON.stringify({ tab: "tree" }));
        poeSendCommand({ op: "refresh" });
      });
      const probe = await run(stage);
      assert.ok(probe.ok, probe.detail);
      const state = await page.evaluate(() => latest.tree);
      if (stage === "keystones") {
        assert.ok([517, 16498, 55048, 59451].every(id => state.allocatedNodes.includes(id)));
        assert.ok(Object.values(state.attributeSelections).length > 0);
        assert.ok(Object.values(state.attributeSelections).every(id => id === 57022));
      } else if (stage === "mixed") {
        assert.ok([40904, 24387, 25619, 3608, 44299].every(id => state.allocatedNodes.includes(id)));
      } else if (stage === "implants") {
        assert.deepEqual(state.choiceSelections, {60287: 37397});
        assert.deepEqual(state.attributeSelections, {});
      } else assert.deepEqual(state.allocatedNodes, []);
    }
    assert.equal(await page.evaluate(() => results.length), 20);
    const sweep = await page.evaluate(() => {
      const start = commands.findLastIndex(c => c.op === "treeRefundAll" && !c.ascendancyOnly);
      return commands.slice(start + 1).filter(c => c.op === "treeAllocatePath")
        .map(c => c.choices?.at(-1)).map(x => x.nodeId + "/" + x.effectId);
    });
    const wanted = await page.evaluate(() => POE_TREE.nodes.flatMap(n =>
      (n.choiceEffects || []).map(e => n.id + "/" + e.effectId)));
    assert.equal(wanted.length, 47);
    assert.deepEqual(sweep.sort(), wanted.sort());
    await open(true);
    const failure = await run("before");
    assert.equal(failure.ok, false);
    assert.match(failure.detail, /treeSelectClass.*응답 누락/);
    assert.equal(await page.evaluate(() => commands.filter(c => c.op === "treeSelectClass").length), 1);
    assert.deepEqual(errors, []);
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
""", url=f"http://{server.netloc}")


PRELUDE = r"""
const assert = require("node:assert/strict");
const read = file => require("node:fs").readFileSync(file, "utf8");
const { createTreeRules } = require("./ui/tree.js");
const settings = { freeRefund: true, ascendancyRefundCost: 5, regretOrbCount: 0 };
const base = { loaded: true, generation: 1, classSelected: true, allocatedNodes: [],
  attributeSelections: {}, masterySelections: {}, availableNormalPoints: 0, availableAscendancyPoints: 8,
  spentNormalPoints: 0, spentAscendancyPoints: 0, earnedAscendancyPoints: 8, ascendancyMilestonesBitmask: 15 };
"""

SETUP = r"""
const tree = JSON.parse(read(process.argv[2])).tree;
const rules = createTreeRules(tree);
const node = id => rules.nodeById.get(id);
const answers = JSON.parse(read("data/poe2/answers/p3-choices-1.0.json"));
const parentsById = new Map(answers.parents.map(p => [p.nodeId, p]));
const { hints, effects: warbands } = parentsById.get(635);
const branches = new Map(warbands.map(e => [e.effectId, e.unlocks]));
const children = [...branches.values()].flat();
function start(id) {
  const asc = rules.ascById.get(node(id).asc);
  return { ...base, classId: asc.classId, classContentId: rules.classById.get(asc.classId).contentId,
    ascendancyId: asc.id, choiceSelections: {} };
}
function choices(path) {
  return path.filter(id => node(id).choiceEffects).map(nodeId =>
    ({ nodeId, effectId: node(nodeId).choiceEffects[0].effectId }));
}
function allocate(id, effectId) {
  const s = start(id), path = rules.computeShortestPath(s, id), pairs = choices(path);
  if (effectId) pairs.find(p => p.nodeId === id).effectId = effectId;
  const plan = rules.planAllocation(s, path, new Map(), pairs);
  assert.ok(plan);
  const next = { ...s, ...plan }, usage = rules.pointUsage(next);
  return { ...next, availableNormalPoints: usage.granted, availableAscendancyPoints: 8 - usage.ascendancy };
}
"""


def test_legacy_and_combined_requirements():
    run_node(r"""
for (const generation of [0, 1]) {
  const tree = JSON.parse(read("data/packs/gen" + generation + "/tree.json"));
  const rules = createTreeRules(tree), cls = tree.classes[0], id = cls.startNeighbors[0];
  const state = { ...base, generation, classId: cls.id, classContentId: cls.contentId, availableNormalPoints: 1 };
  assert.deepEqual(rules.computeShortestPath(state, id), [id]);
  const plan = rules.planAllocation(state, [id], new Map());
  assert.deepEqual(plan, { allocatedNodes: [id], attributeSelections: {} });
  assert.deepEqual(rules.planRefund({ ...state, ...plan }, id, settings).allocatedNodes, []);
}
const nodes = [1,2,3,4,5].map(id => ({ id, k: id === 1 ? 6 : 1, asc: "A", adj: [id-1,id+1] }));
nodes[1].choiceEffects = [{ effectId: 20, name: "First", stats: [], deferred: false }, { effectId: 21 }];
nodes[1].stats = ["parent"];
nodes[1].statsKo = ["old"];
nodes[1].deferred = true;
nodes[2].choiceEffects = [{ effectId: 30 }, { effectId: 31 }];
const pairs = [{ nodeId: 2, effectId: 20 }, { nodeId: 3, effectId: 30 }];
Object.assign(nodes[3], { requiresChoice: pairs, unlock: [2], unlockAscendancy: "A" });
Object.assign(nodes[4], { k: 7, attrOptions: [{ id: 50 }] });
const rules = createTreeRules({ meta: { contentGeneration: 1 }, nodes,
  classes: [{ id: 0, ascendancies: [{ id: "A", startNodeId: 1 }] }] });
const state = { ...base, classId: 0, ascendancyId: "A" };
const path = [2,3,4,5], attr = new Map([[5, 50]]);
const plan = rules.planAllocation(state, path, attr, pairs);
assert.deepEqual(plan, { allocatedNodes: path, attributeSelections: { 5: 50 }, choiceSelections: { 2: 20, 3: 30 } });
const next = { ...state, ...plan }, allocated = new Set(path);
const selected = rules.resolveNode(nodes[1], next);
assert.deepEqual(selected.stats, []);
assert.equal(selected.statsKo, undefined);
assert.equal(selected.deferred, false);
assert.deepEqual(rules.resolveNode(nodes[1], { ...next, choiceSelections: { 2: 21 } }).stats, ["parent"]);
assert.ok(rules.requirementsMet(nodes[3], allocated, next));
assert.ok(!rules.requirementsMet(nodes[3], allocated, { ...next, ascendancyId: "B" }));
for (const choiceSelections of [{ 2: 21, 3: 30 }, { 2: 20, 3: 31 }, { 2: 20 }, { 3: 30 }])
  assert.ok(!rules.isVisible(nodes[3], { ...next, choiceSelections }, allocated));
assert.equal(rules.planAllocation(state, path, new Map(), pairs), null);
assert.equal(rules.planAllocation(state, path, new Map([...attr, [2, 50]]), pairs), null);
assert.equal(rules.planAllocation(state, path, attr, [{ nodeId: 2, effectId: 21 }, pairs[1]]), null);
assert.ok(rules.isConnected(next, allocated));
assert.ok(!rules.isConnected({ ...next, choiceSelections: { 2: 20, 3: 30, 4: 40 } }, allocated));
nodes[1].unlock = [4]; // The route to its prerequisite passes through this very node.
assert.ok(!rules.isConnected(next, allocated));
""")


def test_support_levels_follow_the_selected_effect_and_ascendancy():
    run_node(r"""
const half = [{ status: "full" }, { status: "unsupported" }], state = { ...base, classId: 0, ascendancyId: "A" };
const nodes = [
  { id: 1, k: 6, asc: "A" }, { id: 2, k: 1, asc: "A" }, { id: 3, k: 1, asc: "A", statSupport: half },
  { id: 4, k: 1, asc: "A", deferred: true }, { id: 5, k: 1, asc: "A", displayDeferred: true, statSupport: half },
  { id: 6, k: 1, asc: "A", choiceEffects: [{ effectId: 60, deferred: false }, { effectId: 61, deferred: true }] },
  { id: 7, k: 0, asc: "A" }, { id: 8, k: 6, asc: "B" }, { id: 9, k: 1, asc: "B", deferred: true }, { id: 10, k: 0, asc: "B" },
].map(n => ({ adj: [], stats: [], ...n }));
const rules = createTreeRules({ meta: { contentGeneration: 1 }, nodes,
  classes: [{ id: 0, ascendancies: [{ id: "A", startNodeId: 1 }, { id: "B", startNodeId: 8 }] }] });
const level = (id, choice) => rules.nodeSupport(rules.nodeById.get(id),
  { ...state, allocatedNodes: choice ? [id] : [], choiceSelections: choice ? { [id]: choice } : {} });
assert.deepEqual([2,3,4,5,6].map(id => level(id)), ["full", "partial", "none", "none", "partial"]);
assert.deepEqual([60,61].map(choice => level(6, choice)), ["full", "none"]);
assert.deepEqual(rules.ascendancySupport("A"), { full: 1, partial: 2, none: 2, total: 5 });
// Working small nodes do not make an ascendancy ready.
assert.deepEqual(rules.ascendancySupport("B"), { full: 0, partial: 0, none: 1, total: 1 });
// A 0.5 hub works through its options: Path Seeker grants start points, Brew Concoction does nothing yet.
const old = createTreeRules(JSON.parse(read("data/packs/gen1/tree.json")));
const hub = (id, allocatedNodes = []) => old.nodeSupport(old.nodeById.get(id), { ...base, allocatedNodes });
assert.deepEqual([16433, 57141].map(id => hub(id)), ["full", "none"]);
assert.equal(hub(16433, [12795]), "full");
assert(old.ascendancySupport("asc.Pathfinder").full >= 1);
const relic = createTreeRules({ meta: { contentGeneration: 1 }, classes: [], nodes: [
  { id: 1, k: 1, mc: true, displayDeferred: true }, { id: 2, k: 0, mco: true, mcParent: 1, statSupport: half },
  { id: 3, k: 0, mco: true, mcParent: 1, displayDeferred: true }].map(n => ({ adj: [], stats: [], ...n })) });
assert.deepEqual([[], [2], [3]].map(allocatedNodes => relic.nodeSupport(relic.nodeById.get(1), { ...base, allocatedNodes })),
  ["partial", "partial", "none"]);
""")


@browser_test
def test_partial_and_inactive_nodes_look_different_when_locked_allocated_or_on_the_hovered_path():
    run_node(r"""
(async () => {
  const browser = await require(process.env.PWDIR).chromium.launch({ executablePath: process.env.SHELLBIN,
    headless: true, args: ["--disable-background-networking", "--no-first-run"] });
  try {
    const page = await browser.newPage({ viewport: { width: 1920, height: 1080 } });
    page.setDefaultTimeout(4500);
    await page.route(/^https?:/, route => route.abort());
    await page.setContent(read("ui/index.html").replace(/<script[^>]*>[\s\S]*?<\/script>|<link[^>]*>/gi, ""));
    await page.addStyleTag({ content: read("ui/style.css") });
    const state = { ...base, classId: 0, classContentId: tree.classes[0].contentId };
    const locked = {}, open = {};
    for (const n of rules.nodeById.values()) {
      if (n.asc || n.k !== 1 || n.variants || !rules.isAllocatable(n) || !rules.isVisible(n, state, new Set())) continue;
      const support = rules.nodeSupport(n, state);
      if (!rules.requirementsMet(n, new Set(), state)) locked[support] ??= n;
      else if (!n.choiceEffects) open[support] ??= n;
    }
    const picked = { ...Object.fromEntries(Object.entries(locked).map(([k, n]) => ["locked " + k, n])),
      ...Object.fromEntries(Object.entries(open).map(([k, n]) => ["allocated " + k, n])) };
    assert.equal(Object.keys(picked).length, 6);
    // Every node of a hovered path is highlighted. Look at the node one step before the hovered one.
    const allocatedNodes = Object.values(open).map(n => n.id).sort((a, b) => a - b), hovered = {};
    for (const target of rules.nodeById.values()) {
      if (target.asc || target.variants || Object.keys(hovered).length === 3) continue;
      const step = rules.nodeById.get(rules.computeShortestPath({ ...state, allocatedNodes }, target.id).at(-2));
      if (!step || step.variants || step.choiceEffects) continue;
      const support = "path " + rules.nodeSupport(step, state);
      if (hovered[support]) continue;
      hovered[support] = target;
      picked[support] = step;
    }
    assert.equal(Object.keys(picked).length, 9);
    await page.evaluate(tree => {
      document.querySelector("#panel-backdrop").classList.remove("hidden");
      document.querySelector("#tab-panel-skills").classList.add("hidden");
      document.querySelector("#tab-panel-tree").classList.remove("hidden");
      window.POE_TREE = tree;
      window.poeSendCommand = window.poeShowToast = () => {};
      window.poeNextReqId = () => 1;
      const arc = CanvasRenderingContext2D.prototype.arc;
      CanvasRenderingContext2D.prototype.arc = function (x, y, r, ...args) {
        if (window.spot && this.canvas.id === "tree-canvas" && x === spot.x && y === spot.y) {
          const m = this.getTransform();
          spot.at = { x: m.a * x + m.e, y: m.d * y + m.f, r: Math.max(spot.at?.r || 0, m.a * r), scale: m.a };
        }
        return arc.call(this, x, y, r, ...args);
      };
    }, tree);
    await page.addScriptTag({ content: read("ui/tree.js") });
    await page.evaluate(state => { poeTreeModule.updateState({ tree: state, exileLevel: 1 }); poeTreeModule.setActive(true); },
      { ...state, allocatedNodes });
    await page.mouse.move(2, 2);
    const look = {};
    for (const [name, n] of Object.entries(picked)) {
      const input = page.locator("#tree-search-input"), target = hovered[name];
      await page.mouse.move(2, 2);
      await page.evaluate(({ x, y }) => { window.spot = { x, y }; }, n);
      await input.fill("#" + n.id);
      await input.press("Enter");
      if (target) {
        await page.waitForFunction(() => spot.at);
        const at = await page.evaluate(({ x, y }) => {
          const canvas = document.querySelector("#tree-canvas"), box = canvas.getBoundingClientRect(), { at } = spot;
          return [box.x + (at.x + (x - spot.x) * at.scale) * box.width / canvas.width,
            box.y + (at.y + (y - spot.y) * at.scale) * box.height / canvas.height];
        }, target);
        await page.mouse.move(...at);
      }
      await input.fill("");
      await page.evaluate(({ x, y }) => { window.spot = { x, y }; poeTreeModule.setActive(true); }, n);
      await page.waitForFunction(() => spot.at);
      // Brightness around the rim: whole when working, half when partly working, dark when inactive.
      look[name] = await page.evaluate(async () => {
        await new Promise(done => requestAnimationFrame(() => requestAnimationFrame(done)));
        const ctx = document.querySelector("#tree-canvas").getContext("2d"), { x, y, r } = spot.at;
        return Array.from({ length: 72 }, (_, i) => i * 5).map(deg => {
          let best = 0;
          for (let d = -1; d <= 1; d += 0.5) {
            const p = ctx.getImageData(Math.round(x + (r + d) * Math.cos(deg * Math.PI / 180)),
              Math.round(y + (r + d) * Math.sin(deg * Math.PI / 180)), 1, 1).data;
            best = Math.max(best, p[0] + p[1] + p[2]);
          }
          return best;
        });
      });
    }
    for (const kind of ["locked", "allocated", "path"]) {
      const [full, partial, none] = ["full", "partial", "none"].map(k => look[kind + " " + k]);
      const rim = full.toSorted((a, b) => a - b)[36], drawn = ring => ring.filter(v => v > rim * 0.8).length / ring.length;
      const text = kind + " " + JSON.stringify({ full: drawn(full), partial: drawn(partial), none: drawn(none) });
      assert.ok(drawn(full) > 0.9, text);
      assert.ok(drawn(partial) > 0.4 && drawn(partial) < 0.6, text);
      assert.ok(drawn(none) < 0.1, text);
    }
  } finally { await browser.close(); }
})().catch(e => { console.error(e); process.exit(1); });
""", preview=True)


def test_three_preview_starter_paths():
    run_node(r"""
for (const [classContentId, path] of [
  ["cls.Warrior", [3936,46325,33556]], ["cls.Ranger", [56651,35234,6789]],
  ["cls.Sorceress", [4739,18845,1755]],
]) {
  const cls = tree.classes.find(c => c.contentId === classContentId);
  const initial = { ...base, classId: cls.id, classContentId, availableNormalPoints: 2 };
  assert.deepEqual(rules.computeShortestPath(initial, path.at(-1)), path);
  assert.equal(rules.planAllocation(initial, path), null);
  let state = { ...initial, availableNormalPoints: 3 };
  for (const id of path) {
    const plan = rules.planAllocation(state, [id]);
    assert.ok(plan);
    state = { ...state, ...plan, availableNormalPoints: state.availableNormalPoints - 1 };
    const view = rules.resolveNode(node(id), state);
    assert.ok(!view.deferred && !view.displayDeferred);
    assert.ok((view.statSupport || []).every(line => line.status === "full"));
  }
  assert.equal(rules.pointUsage(state).normal, 3);
  assert.equal(rules.planRefund(state, path[0], settings), null);
  for (const id of [...path].reverse()) {
    const refund = rules.planRefund(state, id, settings);
    assert.ok(refund);
    state = { ...state, ...refund, availableNormalPoints: state.availableNormalPoints + 1 };
  }
  assert.deepEqual(state.allocatedNodes, []);
}
""", preview=True)


def test_all_preview_effects_and_atomic_paths():
    run_node(r"""
const parents = tree.nodes.filter(n => n.choiceEffects), effects = answers.parents.flatMap(n => n.effects);
assert.equal(parents.length, 15);
assert.equal(effects.length, 47);
let accepted = 0;
for (const parent of parents) {
  const answer = parentsById.get(parent.id);
  assert.equal(parent.asc, answer.asc);
  assert.equal(parent.choiceEffects.length, answer.effects.length);
  const s = start(parent.id), original = JSON.stringify(s), path = rules.computeShortestPath(s, parent.id);
  assert.equal(path.at(-1), parent.id);
  const pairs = choices(path), other = pairs.slice(0, -1);
  const plan = (list, attrs = new Map()) => rules.planAllocation(s, path, attrs, list);
  assert.equal(plan(other), null);
  assert.equal(plan([...pairs, pairs.at(-1)]), null);
  assert.equal(plan([...pairs, { nodeId: path[0], effectId: 1 }]), null);
  assert.equal(plan(pairs, new Map([[parent.id, pairs.at(-1).effectId]])), null);
  assert.equal(rules.planAllocation(s, [...path, parent.id], new Map(), pairs), null);
  assert.equal(rules.planAllocation({ ...s, availableAscendancyPoints: 1 }, path, new Map(), pairs), null);
  for (const { effectId } of effects) {
    const result = plan([...other, { nodeId: parent.id, effectId }]);
    const expected = answer.effects.find(e => e.effectId === effectId);
    assert.equal(Boolean(result), Boolean(expected), parent.id + "/" + effectId);
    if (!result) continue;
    accepted++;
    assert.equal(result.choiceSelections[parent.id], effectId);
    const next = { ...s, ...result };
    const selected = parent.choiceEffects.find(e => e.effectId === effectId);
    assert.deepEqual(selected.statValues, expected.statValues);
    assert.equal(selected.grantSkill?.id, expected.grantSkill);
    assert.equal(selected.grantStartClass, expected.grantStartClass);
    assert.equal(selected.grantPts, expected.grantPts);
    assert.deepEqual(rules.resolveNode(parent, next).stats, selected.stats);
    assert.equal(rules.pointUsage(next).ascendancy, path.length);
  }
  assert.equal(JSON.stringify(s), original);
}
assert.equal(accepted, 47);
for (const path of [[3731,36189,30474,52121], [45394,30726,1276,57008]]) {
  const s = start(path.at(-1)), pairs = choices(path);
  assert.deepEqual(rules.computeShortestPath(s, path.at(-1)), path);
  assert.equal(pairs.length, 2);
  const first = allocate(path[1]);
  assert.equal(rules.planAllocation(first, path, new Map(), pairs.slice(1)), null);
  assert.equal(rules.planAllocation(first, path.slice(2), new Map(), pairs), null);
  assert.ok(rules.planAllocation(first, path.slice(2), new Map(), pairs.slice(1)));
}
for (const id of [37,1718,49874]) {
  const s = start(id), path = rules.computeShortestPath(s, id);
  assert.equal(rules.planAllocation(s, [34566, 34566, ...path], new Map(), choices(path)), null);
  const next = allocate(id);
  assert.ok(!next.allocatedNodes.includes(34566));
  for (const sibling of [37,1718,49874].filter(other => other !== id))
    assert.equal(rules.planAllocation(next, [sibling]), null);
}
""", preview=True)


def test_warband_visibility_connectivity_and_refund():
    run_node(r"""
const initial = start(635);
for (const id of hints) {
  assert.equal(node(id).choiceHintFor, 635);
  assert.ok(rules.isVisible(node(id), initial));
  assert.ok(!rules.isAllocatable(node(id)));
}
for (const id of [...hints, ...children]) assert.deepEqual(rules.computeShortestPath(initial, id), []);
let singles = 0, connected = 0;
for (const [effect, visible] of branches) {
  const s = allocate(635, effect);
  for (const id of [...hints, ...children]) {
    const allowed = visible.includes(id), plan = rules.planAllocation(s, [id]);
    assert.equal(rules.isVisible(node(id), s), allowed);
    assert.deepEqual(rules.computeShortestPath(s, id), allowed ? [id] : []);
    assert.equal(Boolean(plan), allowed);
    if (!plan) continue;
    singles++;
    const next = { ...s, ...plan };
    assert.deepEqual(rules.refundDependents(next, 635), [id]);
    assert.equal(rules.planRefund(next, 635, settings), null);
    assert.deepEqual(rules.planRefundAll(next, true, settings).choiceSelections, {});
  }
  for (let mask = 0; mask < 4096; ++mask) {
    const subset = children.filter((_, i) => mask & (1 << i));
    const ok = rules.isConnected(s, new Set([...s.allocatedNodes, ...subset]));
    assert.equal(ok, subset.every(id => visible.includes(id)));
    if (ok) connected++;
  }
  assert.deepEqual(rules.planRefund(s, 635, settings).choiceSelections, {});
}
assert.equal(singles, 12);
assert.equal(connected, 48);
""", preview=True)


def test_path_seeker_points_and_disconnected_starts():
    run_node(r"""
for (const [effect, seeds] of [[12795, [4739,44871]], [57253, [3936,38646]]]) {
  const s = allocate(16433, effect);
  assert.deepEqual(rules.pointUsage(s), { normal: 0, ascendancy: 2, granted: 5 });
  for (const id of [4739,44871,3936,38646]) {
    const plan = rules.planAllocation(s, [id]);
    assert.equal(Boolean(plan), seeds.includes(id));
    if (!plan) continue;
    assert.deepEqual(rules.computeShortestPath(s, id), [id]);
    const linked = { ...s, ...plan, availableNormalPoints: 10 };
    assert.deepEqual(rules.refundDependents(linked, 16433), [id]);
    assert.equal(rules.planRefund(linked, 16433, settings), null);
    assert.equal(rules.planRefundAll(linked, true, settings), null);
    assert.deepEqual(rules.planRefundAll(linked, false, settings).choiceSelections, {});
  }
  // Use the actual connected route from the original class. The bonus start
  // should cease to be a prerequisite once both sides meet, for either grant.
  for (const target of seeds) {
    const startOnly = { ...start(16433), availableNormalPoints: 100 };
    const route = rules.computeShortestPath(startOnly, target);
    assert.ok(route.length > 2 && route.at(-1) === target);
    const options = new Map(route.filter(id => node(id).attrOptions?.length)
      .map(id => [id, node(id).attrOptions[0].id]));
    const linked = rules.planAllocation(s, [target]);
    const viaBonus = { ...s, ...linked, availableNormalPoints: startOnly.availableNormalPoints };
    const rest = route.slice(0, -1);
    const joined = rules.planAllocation(viaBonus, rest, options);
    assert.ok(joined);
    const whole = { ...viaBonus, ...joined };
    assert.deepEqual(rules.refundDependents(whole, 16433), []);
    const paid = { freeRefund: false, ascendancyRefundCost: 7, regretOrbCount: 6 };
    const original = JSON.stringify(whole);
    assert.equal(rules.planRefund(whole, 16433, paid), null);
    const refund = rules.planRefund(whole, 16433, { ...paid, regretOrbCount: 7 });
    assert.equal(refund.cost, 7);
    assert.deepEqual(refund.choiceSelections, {});
    assert.ok(route.every(id => refund.allocatedNodes.includes(id)));
    assert.equal(JSON.stringify(whole), original);
  }
  for (const availableNormalPoints of [3,4,5]) {
    const test = { ...s, availableNormalPoints };
    assert.equal(Boolean(rules.planRefund(test, 16433, settings)), availableNormalPoints >= 4);
    assert.equal(Boolean(rules.planRefundAll(test, true, settings)), availableNormalPoints >= 5);
  }
}
""", preview=True)


@browser_test
def test_canvas_choices_and_modal_commands():
    run_node(r"""
(async () => {
  const browser = await require(process.env.PWDIR).chromium.launch({ executablePath: process.env.SHELLBIN,
    headless: true, args: ["--disable-background-networking", "--no-first-run"] });
  try {
    const page = await browser.newPage({ viewport: { width: 1920, height: 1080 } });
    page.setDefaultTimeout(4500);
    const errors = [];
    page.on("pageerror", e => errors.push(e.message));
    await page.route(/^https?:/, route => route.abort());
    await page.setContent(read("ui/index.html").replace(/<script[^>]*>[\s\S]*?<\/script>|<link[^>]*>/gi, ""));
    await page.addStyleTag({ content: read("ui/style.css") });
    await page.evaluate(tree => {
      document.querySelector("#panel-backdrop").classList.remove("hidden");
      document.querySelector("#tab-panel-skills").classList.add("hidden");
      document.querySelector("#tab-panel-tree").classList.remove("hidden");
      window.POE_TREE = tree;
      window.commands = [];
      window.notices = [];
      window.poeSendCommand = cmd => commands.push(cmd);
      window.poeShowToast = (_, text) => notices.push(text);
      let req = 0;
      window.poeNextReqId = () => ++req;
      // Observe both the static tile and overlay calls without changing the graph or camera.
      const arcs = new Map();
      for (const n of tree.nodes.filter(n => n.choiceHintFor || n.requiresChoice))
        arcs.set(n.x + "," + n.y, n.id);
      for (const [a,b,asc,x,y] of tree.visualEdges) {
        const id = tree.nodes[a].id === 635 ? tree.nodes[b].id : tree.nodes[b].id === 635 ? tree.nodes[a].id : 0;
        if (id && id !== 42459) arcs.set(x + "," + y, -id);
      }
      window.paint = new Set();
      const arc = CanvasRenderingContext2D.prototype.arc;
      CanvasRenderingContext2D.prototype.arc = function (x,y,...args) {
        const id = arcs.get(x + "," + y);
        if (id) paint.add(id);
        return arc.call(this, x, y, ...args);
      };
    }, tree);
    await page.addScriptTag({ content: read("ui/tree.js") });
    const update = tree => page.evaluate(tree => {
      paint.clear();
      poeTreeModule.updateState({ tree, exileLevel: 1 });
    }, tree);
    await update(start(635));
    await page.evaluate(() => poeTreeModule.setActive(true));
    const area = await page.locator("#tree-canvas").boundingBox();
    const click = (dx=0, dy=0, button="left") =>
      page.mouse.click(area.x + area.width/2 + dx, area.y + area.height/2 + dy, {button});
    const locate = async (id, expected="1/1") => {
      const input = page.locator("#tree-search-input");
      await input.fill("#" + id);
      await input.press("Enter");
      assert.equal(await page.locator("#tree-search-count").innerText(), expected, "#" + id);
    };
    const take = () => page.evaluate(() => commands.splice(0).filter(c => c.op !== "treeSearchFocus"));
    const modal = page.locator("#tree-attribute-modal");
    const apply = page.locator("#btn-attribute-apply");
    const cancel = page.locator("#btn-attribute-close");
    const tooltip = page.locator("#tree-tooltip");
    let clicks = 0;
    for (const [effect, visible] of [[0, hints], ...branches]) {
      if (effect) await update(allocate(635, effect));
      await locate(635);
      await page.waitForFunction(() => paint.size >= 8);
      assert.deepEqual(new Set(await page.evaluate(() => [...paint])), new Set([...visible, ...visible.map(id => -id)]));
      for (const id of [...hints, ...children]) {
        if (!visible.includes(id)) { await locate(id, "0건"); continue; }
        await locate(id);
        for (const dx of [-1,0,1]) for (const dy of [-1,0,1]) {
          await click(dx,dy);
          const commands = await take();
          if (effect) {
            assert.equal(commands.length, 1);
            assert.equal(commands[0].op, "treeAllocatePath");
            assert.deepEqual(commands[0].nodes, [id]);
            clicks++;
          } else {
            assert.deepEqual(commands, []);
            assert.match(await tooltip.innerText(), /안내 전용/);
          }
        }
      }
    }
    assert.equal(clicks, 108);
    await locate(62321);
    await click();
    await take();
    await update(start(635));
    assert.equal(await page.locator("#tree-search-count").innerText(), "0건");
    assert.ok(await tooltip.isHidden());
    for (const id of [19007,19993,20051,12795]) await locate(id);
    await locate(19007);
    await click();
    assert.match(await modal.innerText(), /적검단.*검색 일치/);
    assert.match(await modal.innerText(), /녹아내린 신의 용광로/);
    assert.ok(await apply.isDisabled());
    await cancel.click();
    for (const id of [52121,57008]) {
      const initial = start(id), path = rules.computeShortestPath(initial, id), pairs = choices(path);
      await update(initial);
      await locate(id);
      await click();
      const groups = modal.locator("fieldset");
      assert.equal(await groups.count(), 2);
      if (id === 52121) assert.match(await groups.last().innerText(), /영광을 요구하는 스킬이 없습니다/);
      if (id === 57008) {
        const help = await groups.first().innerText();
        assert.match(help, /자동 발동/);
        assert.match(help, /스킬 탭에서/);
        assert.doesNotMatch(help, /추후 적용/);
      }
      assert.equal(await modal.locator("input:checked").count(), 0);
      await groups.first().locator("input").first().check();
      assert.ok(await apply.isDisabled());
      await cancel.click();
      assert.deepEqual(await take(), []);
      await click();
      await groups.last().locator("input").first().check();
      await groups.first().locator("input").first().check();
      await update({ ...initial, availableAscendancyPoints: 3 });
      assert.ok(await modal.isHidden());
      assert.deepEqual(await take(), []);
      await update(initial);
      await click();
      await groups.last().locator("input").first().check();
      await update(initial);
      await groups.first().locator("input").first().check();
      await apply.click();
      const result = await take();
      assert.equal(result.length, 1);
      assert.equal(result[0].op, "treeAllocatePath");
      assert.deepEqual(result[0].nodes, path);
      assert.deepEqual(result[0].choices, pairs);
      assert.deepEqual(result[0].attributeChoices, []);
    }
    for (const id of [16433,60287,15622,42151]) {
      await update(start(id));
      await locate(id);
      await click();
      const text = await modal.innerText();
      for (const e of node(id).choiceEffects) {
        assert.ok(text.includes("#" + e.effectId));
        if (e.deferred) assert.ok(e.deferredReason && text.includes(e.deferredReason));
      }
      assert.equal(text.includes("추후 적용"), id === 15622 || id === 42151);
      await cancel.click();
    }
    await update({ ...allocate(635, 19007), allocatedNodes: [42459,635,52449], refundNodeCosts: {635: 0} });
    await locate(635);
    await click();
    assert.ok(await modal.isHidden());
    assert.match(await tooltip.innerText(), /적검단/);
    assert.ok((await tooltip.innerText()).includes(node(635).choiceEffects.find(e => e.effectId === 19007).deferredReason));
    await click(0,0,"right");
    assert.deepEqual(await take(), []);
    assert.match(await page.evaluate(() => notices.at(-1)), /#52449/);
    // The same parser report drives both the keystone badge and per-line notices.
    await update(start(635));
    const stones = tree.nodes.filter(n => n.k === 2);
    assert.equal(stones.filter(n => n.displayDeferred).length, 22); // 선대의 유대 활성, 바알의 계약 보류
    const center = { x: area.x + area.width / 2, y: area.y + area.height / 2 };
    for (const [id, inactive] of [[14793,true],[45202,false],[33369,true],[55048,false],[16498,false],[59451,false],[14793,true],
        ...[19802,2511,27999,45777,11410,61487,28371,60560,29527,52630,61800,21380,28441,58183,43720,5284,22532,53823,52684,42714,45013,27290,59263,12276,52800,45193,31172,5766,4627,41753,21070,22864,58939,64321].map(id => [id, false])]) {
      await locate(id);
      await page.mouse.move(center.x - 2, center.y);
      await page.mouse.move(center.x, center.y);
      await tooltip.waitFor({ state: "visible" });
      assert.equal(await tooltip.locator(".tt-title").innerText(), node(id).nameKo);
      assert.equal(await tooltip.locator(".tt-deferred").count(), inactive ? 1 : 0);
      assert.equal(await tooltip.locator(".tt-stat-inactive").count(), inactive ? node(id).stats.length : 0);
      if ([2511,27999,45777,11410,61487,28371,60560,29527,52630,61800,21380,28441,58183,43720,5284,22532,53823,52684,42714,45013,27290,59263].includes(id)) {
        assert.deepEqual(await tooltip.locator(".tt-stat").allInnerTexts(), node(id).statsKo);
      }
    }
    // Traveller's Wisdom makes the same new alternatives available to search, the
    // chooser, saved selections, and both refund paths. Exercise an actual Ranger route.
    const noWisdom = { ...start(46454), availableNormalPoints: 10 };
    const withWisdom = { ...allocate(46454), availableNormalPoints: 10 };
    const attribute = 1140, shortPath = [13828,attribute];
    const normalIds = [26297,14927,57022], travellerIds = [65537,65538,65539];
    const before = async () => {
      await update(noWisdom);
      await locate(attribute); await click();
      assert.deepEqual(await modal.locator("input").evaluateAll(list=>list.map(i=>Number(i.value))), normalIds);
      await cancel.click();
    };
    await before();
    const input = page.locator("#tree-search-input");
    await input.fill("소모 효율 5% 증가");
    const matchCount = async () => parseInt(await page.locator("#tree-search-count").innerText(),10);
    const ordinaryCount = await matchCount();
    await update(withWisdom);
    assert.equal(await matchCount(), ordinaryCount + tree.nodes.filter(n=>n.k===7).length);
    await update(noWisdom);
    assert.equal(await matchCount(), ordinaryCount);
    await update(withWisdom);
    await take();
    for (const optionId of travellerIds) {
      await locate(attribute); await click();
      assert.deepEqual(await modal.locator("input").evaluateAll(list=>list.map(i=>Number(i.value))), normalIds.concat(travellerIds));
      assert.match(await modal.innerText(), /방어도·회피·에너지 보호막 각 5% 증가/);
      assert.ok(await modal.locator("fieldset").evaluate(e=>e.scrollWidth<=e.clientWidth+1));
      await modal.locator('input[value="'+optionId+'"]').check();
      await apply.click();
      const commands = await take();
      assert.equal(commands.length,1);
      assert.deepEqual(commands[0].nodes,shortPath);
      assert.deepEqual(commands[0].attributeChoices,[{nodeId:attribute,optionId}]);
      const chosen=rules.planAllocation(withWisdom,shortPath,new Map([[attribute,optionId]]));
      const saved={...withWisdom,...chosen};
      assert.equal(rules.resolveNode(node(attribute),saved).id,optionId);
      assert.equal(rules.planRefund(saved,46454,settings),null);
      assert.equal(rules.planRefundAll(saved,true,settings),null);
      await update(saved);
      await locate(46454); await click(0,0,"right");
      assert.deepEqual(await take(),[]);
      assert.match(await page.evaluate(()=>notices.at(-1)),/#1140/);
      await locate(attribute); await click();
      assert.equal(await modal.locator("input:checked").inputValue(),String(optionId));
      await modal.locator('input[value="26297"]').check();
      await apply.click();
      assert.deepEqual((await take()).map(c=>[c.op,c.nodeId,c.optionId]),[["treeSetAttribute",attribute,26297]]);
      const reset = {...saved,...rules.planAttributeChange(saved,attribute,26297,settings)};
      assert.ok(rules.planRefund(reset,46454,settings) && rules.planRefundAll(reset,true,settings));
      await update(withWisdom);
    }
    await before();
    // An ascendancy without a single working notable cannot be picked, but a save that has it keeps it.
    const shadow = tree.classes.find(c => c.contentId === "cls.Shadow");
    const blank = { ...base, classId: shadow.id, classContentId: shadow.contentId, ascendancyId: "" };
    const option = id => page.locator('#tree-asc-select option[value="' + id + '"]');
    await update(blank);
    await take();
    assert.match(await option("asc.Assassin").textContent(), /준비 중$/);
    assert.equal(await option("asc.Assassin").evaluate(o => o.disabled), true);
    assert.match(await option("asc.Infiltrator").textContent(), /노드 8개 중 3개 작동\(그중 2개는 일부\)$/);
    assert.equal(await option("asc.Infiltrator").evaluate(o => o.disabled), false);
    const pick = id => page.locator("#tree-asc-select").evaluate((select, value) => {
      select.value = value;
      select.dispatchEvent(new Event("change"));
      return select.value;
    }, id);
    assert.equal(await pick("asc.Assassin"), "");
    assert.deepEqual(await take(), []);
    await pick("asc.Infiltrator");
    assert.deepEqual((await take()).map(c => [c.op, c.ascendancyId]), [["treeSelectAscendancy", "asc.Infiltrator"]]);
    await update({ ...blank, ascendancyId: "asc.Assassin" });
    assert.equal(await option("asc.Assassin").evaluate(o => o.disabled), false);
    assert.equal(await page.locator("#tree-asc-select").inputValue(), "asc.Assassin");
    // One graph position has class-specific names, stats and support.
    for (const classContentId of ["cls.Duelist", "cls.Mercenary"]) {
      const cls = tree.classes.find(c => c.contentId === classContentId);
      await update({ ...base, classId: cls.id, classContentId });
      await locate(41210);
      await page.mouse.move(center.x - 2, center.y);
      await page.mouse.move(center.x, center.y);
      const variant = node(41210).variants[classContentId];
      await tooltip.waitFor({ state: "visible" });
      assert.equal(await tooltip.locator(".tt-title").innerText(), variant.nameKo);
      assert.equal(await tooltip.locator(".tt-stat-inactive").count(), classContentId === "cls.Duelist" ? 0 : 1);
      const active = await tooltip.locator(".tt-stat:not(.tt-stat-inactive)").allInnerTexts();
      assert.deepEqual(active, classContentId === "cls.Duelist" ? variant.statsKo : variant.statsKo.slice(0, 1));
    }
    for (const classContentId of ["cls.Shadow", "cls.Monk"]) {
      const cls = tree.classes.find(c => c.contentId === classContentId);
      await update({ ...base, classId: cls.id, classContentId });
      await locate(7344);
      await page.mouse.move(center.x - 2, center.y);
      await page.mouse.move(center.x, center.y);
      await tooltip.waitFor({ state: "visible" });
      const variant = node(7344).variants[classContentId];
      assert.equal(await tooltip.locator(".tt-title").innerText(), variant.nameKo);
      assert.deepEqual(await tooltip.locator(".tt-stat:not(.tt-stat-inactive)").allInnerTexts(), variant.statsKo);
    }
    await update(start(635));
    // Only the second line works.
    for (const id of [1466,61601]) {
      await locate(id);
      await page.mouse.move(center.x - 2, center.y);
      await page.mouse.move(center.x, center.y);
      await tooltip.waitFor({ state: "visible" });
      assert.equal(await tooltip.locator(".tt-title").innerText(), node(id).nameKo);
      assert.equal(await tooltip.locator(".tt-deferred").count(), 0);
      assert.equal(await tooltip.locator(".tt-stat-inactive").count(), 1);
      assert.ok((await tooltip.locator(".tt-stat-inactive").innerText()).includes(node(id).statsKo[0]));
      assert.equal(await tooltip.locator(".tt-stat:not(.tt-stat-inactive)").innerText(), node(id).statsKo[1]);
    }
    assert.deepEqual(errors, []);
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
""", preview=True)
