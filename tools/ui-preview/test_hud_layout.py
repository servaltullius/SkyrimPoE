"""게임 중 표시와 화면 배치(결정 555·556). 실제 화면 코드에 예시 값을 넣어 확인한다."""

import json
import time

ROOT_JS = """window.piece=id=>document.querySelector('#hud-root [data-piece="'+id+'"]:not(.hidden)');
    window.shown=()=>Array.from(document.querySelectorAll('#hud-root .hud-piece:not(.hidden)'),n=>n.dataset.piece).sort();
    window.base={session:1,exileLevel:10,exileXp:100,exileReqXp:1000,unallocatedPoints:0,esCurrent:50,esMax:50,
      charges:[0,0,0],infusions:[0,0,0,0],hhStacks:0,bowShot:null,charms:[],mapActive:false,mapInCell:false};
    window.send=(patch={})=>poeUpdateHud(JSON.stringify(window.last={...window.last||base,...patch}));
    window.arrange=(when={},extra={})=>{const l=JSON.parse(JSON.stringify(POE_HUD_LAYOUT));
      l.pieces.forEach(p=>{p.when=when[p.id]||when.all||p.home.when});
      poeSetHudLayout(JSON.stringify({...l,keyLabels:{tree:'L'},...extra}))};"""


def open_hud(preview_page, width=1920, height=1080):
    origin, c, js, wait, shot, errors = preview_page
    c("Emulation.setDeviceMetricsOverride", width=width, height=height, deviceScaleFactor=1, mobile=False)
    c("Page.navigate", url=origin + "/hud.html")
    wait("typeof window.poePreviewHud==='object'")
    js(ROOT_JS + "arrange();send();0")
    return c, js, wait, errors


def test_nothing_shows_until_it_is_needed(preview_page):
    c, js, wait, errors = open_hud(preview_page)
    js("window.now=1e6;Date.now=()=>now;0")
    assert js("shown()") == []

    # 충전은 가진 동안 나오고, 처음 얻은 종류만 3초 동안 이름을 붙인다.
    assert js("send({charges:[2,0,0]});piece('charge').textContent") == "인내2"
    assert js("now+=3100;send({charges:[3,1,0]});piece('charge').textContent") == "3격분1"
    assert js("now+=3100;send({charges:[0,0,0]});shown()") == []
    assert js("send({charges:[1,0,0]});piece('charge').textContent") == "1"
    js("send({charges:[0,0,0]});0")

    # 실드는 줄어든 동안과 다 찬 뒤 1초. 용암 방패는 둘째 줄이다.
    assert js("send({esCurrent:20});shown()") == ["shield"]
    assert js("piece('shield').querySelector('u').style.width") == "40%"
    assert js("send({guardShield:30,guardMax:60});piece('shield').querySelectorAll('.hp-line').length") == 2
    assert js("send({guardShield:0,esCurrent:50});shown()") == ["shield"]
    assert js("now+=1100;send();shown()") == []

    # 레벨은 오른 뒤 4초. 받은 포인트가 있으면 트리를 여는 키도 알린다.
    assert js("send({exileLevel:11,exileXp:0,unallocatedPoints:2});piece('level').textContent") == "유배자 11패시브 2점L"
    assert js("now+=4100;send();shown()") == []

    # 지도는 들어갈 때와 바뀔 때 4초. 나올 때는 띄우지 않는다.
    js("send({mapActive:true,mapInCell:true,mapTier:4,mapUsesRevives:true,mapRevivesRemaining:3});0")
    assert js("piece('map').textContent") == "지도 4단계보스 남음, 부활 3번"
    assert js("now+=4100;send();shown()") == []
    assert js("send({mapInCell:false});shown()") == []
    assert js("send({mapInCell:true,mapBossKilled:true});piece('map').textContent") == "지도 4단계보스 처치"
    assert not errors, errors


def test_loading_a_save_is_not_a_gain(preview_page):
    c, js, wait, errors = open_hud(preview_page)
    js("arrange({all:'need'});0")
    assert js("send({session:2,exileLevel:40,exileXp:5,bowShot:{id:3,primary:1,extra:0,pierces:0,hits:1}});shown()") == []
    assert js("send({exileXp:6});shown()") == ["xp"]
    assert not errors, errors


def test_pieces_leave_by_themselves(preview_page):
    c, js, wait, errors = open_hud(preview_page)
    js("arrange({shot:'need'});send({bowShot:{id:1,primary:1,extra:4,pierces:0,hits:0}});0")
    assert js("piece('shot').textContent") == "5발 발사"
    assert js("send({bowShot:{id:1,primary:1,extra:4,pierces:0,hits:4}});piece('shot').textContent") == "5발 중 4발 적중"
    # 관통하면 적중이 발수보다 많을 수 있다.
    assert js("send({bowShot:{id:2,primary:1,extra:0,pierces:2,hits:3}});piece('shot').textContent") == "1발, 적중 3번"
    time.sleep(2.3)
    assert js("shown()") == []
    # 결과가 앞 발사와 같아도 새 발사다.
    assert js("send({bowShot:{id:3,primary:1,extra:0,pierces:2,hits:3}});shown()") == ["shot"]
    # "늘"은 마지막 발사를 계속 보인다.
    js("arrange({shot:'on'});0")
    time.sleep(2.3)
    assert js("shown()") == ["shot"]
    assert not errors, errors


def test_enemy_shield_and_always_and_off(preview_page):
    c, js, wait, errors = open_hud(preview_page)
    js("""window.foe=patch=>poeUpdateEnemyEs(JSON.stringify({visible:true,fighting:true,name:'<b>적</b>',rarity:2,fillPermille:250,...patch}));0""")
    assert js("foe({});piece('foe').textContent") == "<b>적</b>"
    assert js("!!piece('foe').querySelector('.rarity-rare') && piece('foe').querySelector('u').style.width") == "25%"
    assert js("foe({fighting:false});shown()") == []
    assert js("arrange({all:'on'});shown()") == ["charge", "foe", "level", "shield", "xp"]
    assert js("piece('charge').querySelectorAll('.hp-pip').length") == 3
    js("""send({charms:[{occupied:true,koName:'해동 호신부',charges:40,maxCharges:80,active:false},{occupied:false}]});0""")
    assert js("piece('charm').textContent") == "40/80해동 호신부"
    assert js("arrange();shown()") == []
    # 같은 호신부 두 개가 발동 중이어도 효과는 한 줄이고, 칸에서 빼도 끝날 때까지 남는다.
    js("last.charms=[last.charms[0],last.charms[0]].map(c=>({...c,active:true}));send({charmEffects:[{text:'빙결 면역',secondsLeft:3}]});0")
    assert js("piece('charm').textContent") == "3초빙결 면역"
    assert js("arrange({charm:'on'});piece('charm').textContent") == "3초빙결 면역"
    assert js("arrange();send({charms:[]});piece('charm').textContent") == "3초빙결 면역"
    assert js("send({charmEffects:[]});shown()") == []
    assert js("arrange({all:'off'});foe({});shown()") == []
    assert not errors, errors


def test_places_follow_the_screen_and_stay_inside(preview_page):
    for width, height, scale in ((1280, 720, 1), (3840, 2160, 2), (3440, 1440, 1.33)):
        c, js, wait, errors = open_hud(preview_page, width, height)
        js("arrange({all:'on'});send({charges:[2,1,0],mapActive:true,mapTier:4,bowShot:{id:1,primary:1,extra:0,pierces:0,hits:1}});0")
        boxes = js("""Object.fromEntries(shown().map(id=>{const r=piece(id).getBoundingClientRect();
            return [id,[r.left,r.top,r.right,r.bottom,r.width/piece(id).offsetWidth]]}))""")
        for left, top, right, bottom, drawn in boxes.values():
            assert left >= 0 and top >= 0 and right <= width and bottom <= height
            assert abs(drawn - scale) < 0.02
        left, top, right, bottom, _ = boxes["charge"]
        assert abs((left + right) / 2 - width / 2) <= 1
        assert abs((top + bottom) / 2 - height * 964 / 1080) <= 1
        assert not errors, errors


def near(actual, expected):
    """조각은 화면 픽셀에 맞춰 놓이므로 가운데가 반 칸까지 어긋날 수 있다."""
    return all(abs(a - e) <= 1 for a, e in zip(actual, expected, strict=True))


def open_layout(preview_page, width=1920, height=1080):
    origin, c, js, wait, shot, errors = preview_page
    c("Emulation.setDeviceMetricsOverride", width=width, height=height, deviceScaleFactor=1, mobile=False)
    c("Page.navigate", url=origin + "/?game=poe2&panel=skills")
    wait("!!document.querySelector('.sk2-row')")
    js("""window.q=s=>document.querySelector(s);window.sent=[];window.bridge=poeCommand;
        window.poeCommand=s=>{sent.push(JSON.parse(s));bridge(s)};
        window.at=id=>{const r=q('#layout-root [data-piece="'+id+'"]').getBoundingClientRect();return [r.left+r.width/2,r.top+r.height/2]};
        window.click=text=>Array.from(document.querySelectorAll('.layout-desk button')).find(b=>b.textContent===text).click();
        window.isOpen=()=>!q('#layout-root').classList.contains('hidden');0""")

    def mouse(kind, x, y, **extra):
        c("Input.dispatchMouseEvent", type=kind, x=x, y=y, button="left", **extra)

    def drag(piece, dx, dy):
        x, y = js(f"at('{piece}')")
        mouse("mousePressed", x, y, clickCount=1)
        mouse("mouseMoved", x + dx / 2, y + dy / 2, buttons=1)
        mouse("mouseMoved", x + dx, y + dy, buttons=1)
        mouse("mouseReleased", x + dx, y + dy, clickCount=1)

    def key(name, modifiers=0):
        c("Input.dispatchKeyEvent", type="keyDown", key=name, code=name, modifiers=modifiers)
        c("Input.dispatchKeyEvent", type="keyUp", key=name, code=name, modifiers=modifiers)

    return c, js, drag, key, errors


def test_drag_resize_and_save(preview_page):
    c, js, drag, key, errors = open_layout(preview_page)
    js("q('#btn-layout').click();0")
    assert js("isOpen() && getComputedStyle(q('.panel-shell')).visibility") == "hidden"
    drag("charge", -500, -300)
    assert near(js("at('charge')"), [460, 664])
    # 화면 가운데에 가까우면 붙는다.
    drag("shot", -126, 30)
    assert near(js("at('shot')"), [960, 610])
    # 화면 밖으로는 나가지 않는다.
    drag("map", 900, -400)
    assert js("(()=>{const r=q('#layout-root [data-piece=map]').getBoundingClientRect();return r.right<=1920.5&&r.top>=-0.5})()")
    x, y = js("at('charge')")
    c("Input.dispatchMouseEvent", type="mouseWheel", x=x, y=y, deltaX=0, deltaY=-100)
    assert js("q('.layout-size b').textContent") == "110%"
    key("ArrowRight")
    key("ArrowDown", modifiers=8)
    js("click('저장');0")
    assert not js("isOpen()")
    assert js("getComputedStyle(q('.panel-shell')).visibility") == "visible"
    saved = js("sent.find(m=>m.op==='saveHudLayout').pieces")
    assert saved["charge"] == {"x": 461, "y": 674, "scale": 1.1, "when": "need"}
    assert saved["shot"]["x"] == 960 and len(saved) == 8
    # 다시 열면 저장한 자리다.
    js("q('#btn-layout').click();0")
    assert near(js("at('charge')"), [461, 674])
    assert not errors, errors


def test_presets_home_and_cancel(preview_page):
    c, js, drag, key, errors = open_layout(preview_page)
    js("q('#btn-layout').click();window.pressed=()=>Array.from(document.querySelectorAll('.layout-seg.is-wide [aria-pressed=true]'),b=>b.textContent);0")
    assert js("pressed()") == ["최소"]
    assert js("click('모두');pressed()") == ["모두"]
    js("document.querySelectorAll('.layout-row')[2].querySelector('.layout-seg button').click();0")
    assert js("pressed()") == []
    assert js("q('.layout-row.is-picked b').textContent + q('.layout-row.is-picked small').textContent") == "적의 에너지 보호막보이지 않습니다"
    drag("foe", 200, 200)
    js("click('처음 자리로');0")
    assert near(js("at('foe')"), [960, 134])
    js("click('모두 처음대로');0")
    assert js("pressed()") == ["최소"]
    # Esc는 배치만 취소하고 패널은 남긴다.
    drag("charge", -300, 0)
    key("Escape")
    assert not js("isOpen()") and js("sent.length") == 0
    js("q('#btn-layout').click();0")
    assert near(js("at('charge')"), [960, 964])
    assert not errors, errors


def test_saving_twice_keeps_the_first_change(preview_page):
    c, js, drag, key, errors = open_layout(preview_page)
    # 게임이 아직 답하지 않은 동안 다시 열어 고친다.
    js("""window.poeCommand=s=>sent.push(JSON.parse(s));
        window.sized=()=>q('.layout-size b').textContent;
        q('#btn-layout').click();click('＋');click('저장');q('#btn-layout').click();0""")
    assert js("sized()") == "110%"
    js("click('보통');click('저장');0")
    assert js("sent.filter(m=>m.op==='saveHudLayout').map(m=>[m.pieces.charge.scale,m.pieces.xp.when])") == [[1.1, "off"], [1.1, "need"]]
    # 설정 메뉴에서 고른 105%는 키웠다 줄이면 그대로다.
    js("poePreviewHud.layout.pieces[0].scale=1.05;poeUpdatePanel(JSON.stringify({...poePreviewHud.panel(),slots:[],inventory:[],stats:{}}));"
       "q('#btn-layout').click();0")
    assert js("sized()") == "105%"
    assert js("click('＋');sized()") == "115%"
    assert js("click('−');sized()") == "105%"
    assert not errors, errors


def test_opened_by_hotkey_closes_the_panel(preview_page):
    c, js, drag, key, errors = open_layout(preview_page)
    js("poeOnPanelClose();poeUpdatePanel(JSON.stringify({...poePreviewHud.panel(),slots:[],inventory:[],stats:{}}));0")
    js("poeOnPanelOpen(JSON.stringify({tab:'skills',layout:true}));0")
    assert js("isOpen()")
    # 배치 중에는 탭 단축키가 먹지 않는다.
    c("Input.dispatchKeyEvent", type="keyDown", key="k", code="KeyK")
    assert js("isOpen() && sent.length===0")
    js("click('저장');0")
    assert js("sent.map(m=>m.op).join()") == "saveHudLayout,close"
    assert js("q('#panel-backdrop').classList.contains('hidden') && !isOpen()")
    assert not errors, errors


def test_layout_fits_every_screen(preview_page):
    for width, height, multiplier in ((1280, 720, 1), (1920, 1080, 3), (3840, 2160, 1), (1024, 768, 1)):
        c, js, drag, key, errors = open_layout(preview_page, width, height)
        js(f"poePreviewHud.layout.uiScale.multiplier={multiplier};poePreviewHud.command({{op:'saveHudLayout',pieces:{{}}}});"
           "poeCommand(JSON.stringify({op:'refresh'}));q('#btn-layout').click();0")
        for side in ("오른쪽", "왼쪽"):
            box = js("(()=>{const r=q('.layout-desk').getBoundingClientRect();return [r.left,r.top,r.right,r.bottom]})()")
            assert box[0] >= 0 and box[1] >= 0 and box[2] <= width and box[3] <= height, (width, height, box)
            js(f"(Array.from(document.querySelectorAll('.layout-end button')).find(b=>b.textContent.includes('옮기기'))).click();0")
        assert not errors, errors


def test_panel_shows_the_current_keys(preview_page):
    c, js, drag, key, errors = open_layout(preview_page, 1280, 720)
    assert js("Array.from(document.querySelectorAll('.tab-key'),n=>n.textContent).slice(0,4).join('')") == "KLOU"
    labels = json.dumps({"skills": "F7", "tree": "", "gear": "O", "maps": "U"})
    js(f"poePreviewHud.layout.keyLabels={labels};poeCommand(JSON.stringify({{op:'refresh'}}));0")
    assert js("q('#tab-btn-skills .tab-key').textContent") == "F7"
    assert js("q('#tab-btn-tree .tab-key').offsetWidth") == 0
    js("q('#btn-settings').click();0")
    assert "SKSE Menu Framework" in js("q('#settings-where').textContent")
    assert js("q('.panel-header').scrollWidth<=q('.panel-header').clientWidth+1")
    assert not errors, errors
