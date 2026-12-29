"""실제 패널의 선택·가방·연결 전환. 지급과 저장 판정은 별도 C++ 시험에서 다룬다."""
import pytest


def open_starter(page, query=""):
    origin, c, js, wait, _, _ = page
    c("Emulation.setDeviceMetricsOverride", width=1280, height=720, deviceScaleFactor=1, mobile=False)
    c("Page.navigate", url=origin + "/?game=poe2&panel=skills&starter=1" + query)
    wait("!!document.querySelector('.sk2-rows .sk2-row')")
    js("""window.q=s=>document.querySelector(s); window.hit=s=>q(s).click();
        window.act=()=>hit('.start-action'); window.send=poeCommand;
        const push=poeUpdatePanel;
        window.poeUpdatePanel=s=>{window.model=JSON.parse(s);model.uiScale={multiplier:1.5};push(JSON.stringify(model))};
        send('{"op":"refresh"}')""")
    return js


def test_first_choice_and_second_level(preview_page):
    js = open_starter(preview_page)
    assert js("model.starter.next===1 && !model.inventory.length && !model.slots.some(s=>s.occupied)")
    assert js("document.activeElement.matches('.start-gem') && q('.start-action').getBoundingClientRect().bottom<=innerHeight")
    assert js("document.querySelectorAll('.start-route').length") == 3
    js("hit('.start-all')")
    assert js("document.querySelectorAll('.start-route').length") == 4
    js("hit('.start-later')")
    assert js("!model.inventory.length && !q('.start-action') && q('#starter-entry').offsetWidth>0")
    js("hit('#starter-entry');hit('[data-gem=\"sup.Pierce1\"]');act()")
    assert js("model.starter.next===0 && model.inventory.length===1 && !model.slots.some(s=>s.occupied)")
    assert js("q('.start-action').textContent") == "빈 칸에 연결"
    js("act()")
    assert js("model.slots[0].gem.socketedGems[0].gemId") == "sup.Pierce1"
    assert js("!model.inventory.length && !q('#starter-entry').offsetWidth")
    js("hit('#starter-level-preview');hit('#starter-entry')")
    assert js("model.starter.next===2 && model.starter.options.every(o=>o.id!=='sup.Pierce1')")
    js("act()")
    assert js("q('.start-action').textContent") == "소켓에 추가"
    js("act();send('{\"op\":\"close\"}');poeOnPanelOpen();send('{\"op\":\"refresh\"}')")
    assert js("!q('.start-action') && !q('#starter-entry').offsetWidth && !model.inventory.length")
    assert js("model.slots[0].gem.socketedGems.length===2 && model.slots[0].nativeAttack.comparison.current===3")
    assert not preview_page[-1]


@pytest.mark.parametrize(("query", "gem", "expected"), [
    ("&weapon=sword", "sup.Aftershock1", "여진"),
    ("&weapon=staff", "sup.RapidCasting1", "시전 속도"),
    ("&weapon=staff&spells=0", "gem.Spark", "전기불꽃"),
])
def test_starter_routes(preview_page, query, gem, expected):
    js = open_starter(preview_page, query)
    assert js("q('.start-gem').dataset.gem") == gem
    js("act();act()")
    assert js("model.slots[0].occupied && model.starter.received.length===1")
    content = js("q('#tab-panel-skills2').innerText")
    assert expected in js("q('#sk2-board').innerText") and "undefined" not in content
    assert not preview_page[-1]


def test_deferred_and_stale_choices(preview_page):
    js = open_starter(preview_page, "&level=2")
    js("""window.requests=[]; window.poeCommand=s=>requests.push(JSON.parse(s));act();act()""")
    assert js("requests.length===1 && q('.start-action').disabled && !model.inventory.length")
    js("""poeToast(JSON.stringify({op:'linkStarter',reqId:requests[0].reqId,ok:false,message:'late'}))""")
    assert js("q('.start-action').disabled")
    js("""poeToast(JSON.stringify({...requests[0],ok:false,message:'다시 선택하세요.'}))""")
    assert js("!q('.start-action').disabled && q('.start-error').textContent==='다시 선택하세요.'")
    js("window.poeCommand=send;act();hit('.start-swap')")
    assert js("model.starter.next===2 && model.inventory.length===1")
    js("send(JSON.stringify({...requests[0],reqId:42}))")
    assert js("model.inventory.length===1 && model.starter.next===2")
    js("act()")
    assert js("model.inventory.length===2 && !model.starter.next && !model.slots.some(s=>s.occupied)")
    assert not preview_page[-1]


@pytest.mark.parametrize("query", ["&legacy=1", "&disabled=1"])
def test_no_starter_for_previous_grant_or_disabled_config(preview_page, query):
    js = open_starter(preview_page, query)
    assert js("!model.starter && !q('.start-action') && !q('#starter-entry').offsetWidth")
    assert not preview_page[-1]
