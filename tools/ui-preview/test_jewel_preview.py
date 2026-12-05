"""Exercise the generation-one jewel UI against the local preview server in Edge."""

import base64
import itertools
import json
import os
from pathlib import Path
import subprocess
import sys
import time
import urllib.request

import pytest


@pytest.fixture
def preview_browser(tmp_path):
    websocket = pytest.importorskip("websocket")
    edge = (
        Path(os.environ.get("ProgramFiles(x86)", ""))
        / "Microsoft/Edge/Application/msedge.exe"
    )
    if not edge.is_file():
        pytest.skip("Headless Edge is unavailable")
    profile = tmp_path / "profile"
    env = dict(os.environ, TEMP=str(tmp_path), TMP=str(tmp_path))
    server = subprocess.Popen(
        [
            sys.executable,
            "-B",
            str(Path(__file__).with_name("serve.py")),
            "--port",
            "0",
        ],
        stdout=subprocess.PIPE,
        text=True,
        env=env,
    )
    try:
        url = (
            server.stdout.readline().strip().split("/?")[0]
            + "/?game=poe2&panel=gear&jewels=1"
        )
        browser = subprocess.Popen(
            [
                str(edge),
                "--headless=new",
                "--disable-gpu",
                "--disable-extensions",
                "--no-first-run",
                "--disable-background-networking",
                "--disable-crash-reporter",
                "--window-size=1400,950",
                "--remote-debugging-port=0",
                f"--user-data-dir={profile}",
                "about:blank",
            ],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            env=env,
        )
        try:
            endpoint = profile / "DevToolsActivePort"
            for _ in range(150):
                if endpoint.is_file():
                    port = endpoint.read_text().splitlines()[0]
                    with urllib.request.urlopen(
                        f"http://127.0.0.1:{port}/json/list", timeout=2
                    ) as response:
                        tabs = json.load(response)
                    pages = [tab for tab in tabs if tab["type"] == "page"]
                    if pages:
                        break
                time.sleep(0.1)
            else:
                pytest.fail("Headless Edge startup timed out")
            ws = websocket.create_connection(
                pages[0]["webSocketDebuggerUrl"], suppress_origin=True, timeout=15
            )
            try:
                yield url, ws
            finally:
                ws.close()
        finally:
            browser.terminate()
            browser.wait(timeout=15)
    finally:
        server.terminate()
        server.wait(timeout=15)


def test_identify_replace_recover_and_incompatible_jewel(preview_browser, tmp_path):
    url, ws = preview_browser
    errors = []
    ids = itertools.count(1)

    def c(method, **params):
        n = next(ids)
        ws.send(json.dumps(dict(id=n, method=method, params=params)))
        while True:
            r = json.loads(ws.recv())
            if r.get("method") == "Runtime.exceptionThrown":
                errors.append(r["params"]["exceptionDetails"])
            if (
                r.get("method") == "Runtime.consoleAPICalled"
                and r["params"]["type"] == "error"
            ):
                errors.append(r["params"]["args"])
            if r.get("id") == n:
                assert "error" not in r, r
                return r.get("result")

    def js(code):
        res = c("Runtime.evaluate", expression=code, returnByValue=True)
        assert "exceptionDetails" not in res, res
        return res["result"].get("value")

    def wait(code):
        for _ in range(75):
            if js(code):
                return
            time.sleep(0.12)
        raise AssertionError(
            (
                code,
                errors[:1],
                js("document.querySelector('#panel-toast')?.textContent"),
            )
        )

    def shot(name):
        (tmp_path / name).write_bytes(
            base64.b64decode(c("Page.captureScreenshot", format="png")["data"])
        )

    c("Page.enable")
    c("Runtime.enable")
    c(
        "Page.addScriptToEvaluateOnNewDocument",
        source="Object.defineProperty(window,'poeUpdatePanel',{set(f){this.renderTestPanel=s=>{window.testPanel=JSON.parse(s);f(s)};this._jewelPush=s=>{if(!window.pausePreview)this.renderTestPanel(s)}},get(){return this._jewelPush}})",
    )
    c("Page.navigate", url=url)
    wait("window.testPanel?.gen1Gear?.bagItems.some(b=>b.isJewel)")
    before_count = js("testPanel.gen1Gear.wisdomCount")
    shot("jewel-identify.png")
    js(
        "[...document.querySelectorAll('#g2-tokens .g2-token')].find(r=>r.textContent.includes('미감정 사파이어')).querySelector('button').click()"
    )
    wait("testPanel.gen1Gear.bagItems.filter(b=>b.isJewel).length===4")
    assert js("testPanel.gen1Gear.wisdomCount") == before_count - 1
    assert (
        js(
            "testPanel.gen1Gear.tokens.find(t=>t.displayName.includes('미감정 사파이어')).count"
        )
        == 1
    )
    js(
        "[...document.querySelectorAll('#g2-bag button')].find(b=>b.textContent.includes('루비')).click()"
    )
    js(
        "[...document.querySelectorAll('#g2-currency button')].find(b=>b.textContent.includes('제왕')).click()"
    )
    wait("!!document.querySelector('#g2-craft-result.is-ok button')")
    assert js("document.querySelector('.g2-item-name').textContent") == "루비"
    shot("jewel-gear.png")
    js("document.querySelector('#g2-craft-result.is-ok button').click()")
    wait(
        "testPanel.gen1Gear.bagItems.find(b=>b.item?.name==='루비')?.item.rarity==='rare'"
    )
    assert js("testPanel.gen1Gear.currencies.find(c=>c.action==='regal').count") == 0
    assert (
        js(
            "testPanel.gen1Gear.bagItems.find(b=>b.item?.name==='루비').item.affixes.length"
        )
        == 2
    )
    js("document.querySelector('#tab-btn-tree').click()")
    wait("testPanel.activeTab==='tree'")

    def open_socket():
        js(
            """(()=>{let id=testPanel.tree.allocatedNodes.at(-1),i=document.querySelector('#tree-search-input');i.value='#'+id;i.dispatchEvent(new Event('input'));document.querySelector('#btn-tree-search-next').click()})()"""
        )
        time.sleep(0.35)
        point = js(
            "(()=>{let r=document.querySelector('#tree-canvas').getBoundingClientRect();return {x:r.x+r.width/2,y:r.y+r.height/2}})()"
        )
        for event in ("mouseMoved", "mousePressed", "mouseReleased"):
            c(
                "Input.dispatchMouseEvent",
                type=event,
                button="left",
                clickCount=1,
                **point,
            )
        wait(
            "!document.querySelector('#tree-jewel-modal').classList.contains('hidden')"
        )

    open_socket()
    assert js("document.querySelectorAll('#tree-jewel-bag-list button').length") == 4
    assert js(
        "testPanel.gen1Gear.bagItems.filter(b=>b.isJewel).every(b=>document.querySelector('#tree-jewel-bag-list').textContent.includes(b.item.affixes[0].textKo))"
    )
    assert js(
        "(()=>{const el=document.querySelector('#tree-jewel-modal .tree-modal-card');return el.scrollWidth<=el.clientWidth+1})()"
    )
    shot("jewel-tree.png")
    js("document.querySelector('#tree-jewel-bag-list button').click()")
    wait("Object.keys(testPanel.tree.socketedJewels).length===1")
    time.sleep(0.9)
    open_socket()
    assert js("document.querySelectorAll('#tree-jewel-bag-list button').length") == 3
    js(
        "window.testOldSocket=Object.values(testPanel.tree.socketedJewels)[0].title;document.querySelector('#tree-jewel-bag-list button').click()"
    )
    wait(
        "Object.values(testPanel.tree.socketedJewels)[0]?.title!==testOldSocket && testPanel.gen1Gear.bagItems.some(b=>b.item?.name===testOldSocket)"
    )
    time.sleep(0.9)
    open_socket()
    assert js("document.querySelectorAll('#tree-jewel-bag-list button').length") == 3
    js("document.querySelector('#tree-jewel-current button').click()")
    wait("Object.keys(testPanel.tree.socketedJewels).length===0")
    time.sleep(0.9)
    open_socket()
    js(
        "(()=>{const send=window.poeSendCommand;window.poeSendCommand=c=>{window.poeSendCommand=send;send({...c,uniqueId:0})};document.querySelector('#tree-jewel-bag-list button').click()})()"
    )
    wait("!!document.querySelector('#tree-jewel-bag-list .tree-jewel-error')")
    shot("jewel-refusal.png")
    # Identical UIDs on different bases must keep the error on the requested row.
    js("""(()=>{window.pausePreview=true;const rows=testPanel.gen1Gear.bagItems.filter(b=>b.isJewel);
      rows[1].uniqueId=rows[0].uniqueId;window.renderTestPanel(JSON.stringify(testPanel))})()""")
    js("""(()=>{const list=document.querySelector('#tree-jewel-bag-list');
      window.poeSendCommand=c=>window.poeToast(JSON.stringify({...c,ok:false,message:''}));
      list.querySelectorAll('button')[1].click()})()""")
    wait(
        "document.querySelector('#tree-jewel-bag-list button:nth-of-type(2)').nextElementSibling?.className==='tree-jewel-error'"
    )
    assert js("document.querySelector('.tree-jewel-error').textContent")
    js("""window.firstButton=document.querySelector('#tree-jewel-bag-list button');
      testPanel.gen1Gear.bagItems.push({isJewel:false,displayName:'방패'});renderTestPanel(JSON.stringify(testPanel))""")
    assert js("firstButton===document.querySelector('#tree-jewel-bag-list button')")
    js(
        """testPanel.gen1Gear.bagItems.filter(b=>b.isJewel)[1].item.name+=' 변경';renderTestPanel(JSON.stringify(testPanel))"""
    )
    assert not js("!!document.querySelector('.tree-jewel-error')")
    js(
        "window.poeSendCommand=()=>{};document.querySelector('#tree-jewel-bag-list button').click()"
    )
    wait("document.querySelector('.tree-jewel-error')?.textContent.includes('시간')")
    # Generation zero closes on send even when no reply arrives.
    js("""testPanel.tree.generation=0;
      testPanel.gear.bagItems=[{isJewel:true,baseFormId:1,uniqueId:1,displayName:'진홍색 주얼'}];
      renderTestPanel(JSON.stringify(testPanel));
      window.poeSendCommand=c=>window.lastLegacyCommand=c;
      document.querySelector('#tree-jewel-bag-list button').click()""")
    assert js(
        "lastLegacyCommand.op==='treeSocketJewel' && document.querySelector('#tree-jewel-modal').classList.contains('hidden')"
    )
    c("Page.navigate", url=url + "&incompatible=1")
    wait("window.testPanel?.tree?.allocatedNodes?.length > 0")
    js("document.querySelector('#tab-btn-tree').click()")
    wait("testPanel.activeTab==='tree'")
    open_socket()
    assert "이 팩과 맞지 않는 주얼" in js(
        "document.querySelector('#tree-jewel-current').textContent"
    )
    assert js("document.querySelector('#tree-jewel-current button').disabled")
    shot("jewel-incompatible.png")
    for mode, expected in [("empty", "주얼이 없습니다"), ("missing", "불러오는 중")]:
        c("Page.navigate", url=url + "&gear=" + mode)
        wait("window.testPanel?.tree?.allocatedNodes?.length > 0")
        js("document.querySelector('#tab-btn-tree').click()")
        wait("testPanel.activeTab==='tree'")
        open_socket()
        assert expected in js(
            "document.querySelector('#tree-jewel-bag-list').textContent"
        )
    c("Page.navigate", url=url + "&craft=1")
    wait(
        "window.testPanel?.gen1Gear?.bagItems.some(b=>b.isJewel && b.item.rarity==='normal')"
    )
    js("""window.previewReplies=[];const toast=poeToast;window.poeToast=s=>{previewReplies.push(JSON.parse(s));toast(s)};
      window.normalJewel=testPanel.gen1Gear.bagItems.find(b=>b.isJewel && b.item.rarity==='normal');
      window.craftJewel=id=>poeSendCommand({op:'gearApplyGen1Currency',reqId:poeNextReqId(),
        currencyId:'currency.'+id,baseFormId:normalJewel.baseFormId,uniqueId:normalJewel.uniqueId})""")
    js("craftJewel('Transmutation')")
    wait(
        "previewReplies.length===1 && testPanel.gen1Gear.bagItems.find(b=>b.uniqueId===normalJewel.uniqueId)?.item.rarity==='magic'"
    )
    js("craftJewel('Annulment')")
    wait(
        "previewReplies.length===2 && testPanel.gen1Gear.bagItems.find(b=>b.uniqueId===normalJewel.uniqueId)?.item.affixes.length===0"
    )
    js("craftJewel('Divine')")
    wait("previewReplies.length===3")
    assert not js("previewReplies.at(-1).ok")
    assert "다시 굴릴" in js("previewReplies.at(-1).message")
    assert js("testPanel.gen1Gear.currencies.find(c=>c.action==='divine').count===1")
    assert not errors, errors
