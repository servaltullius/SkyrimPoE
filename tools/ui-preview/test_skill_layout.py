"""세대 1 스킬 탭: 왼쪽 스킬, 가운데 소켓, 오른쪽 가방이 한 화면에 들어가는지와 고르고 끼우는 흐름(결정 557)."""
import json
import time
from pathlib import Path

import pytest

SETUP = """
window.q=s=>document.querySelector(s);
window.all=s=>Array.from(document.querySelectorAll(s)).filter(n=>n.offsetHeight>0);
window.row=i=>all('.sk2-name')[i].click();
window.press=text=>all('#tab-panel-skills2 button').find(b=>b.textContent.includes(text)).click();
window.pick=name=>all('.sk2-pick').find(b=>b.querySelector('strong').textContent===name);
window.gain=name=>Array.from(pick(name).querySelectorAll('.sk2-pick-gain b'),b=>b.textContent);
window.figures=()=>Object.fromEntries(all('.sk2-figure').map(f=>[f.children[0].textContent,f.children[1].textContent]));
window.model=null;
{ const push=poeUpdatePanel;
  window.poeUpdatePanel=s=>{ model=JSON.parse(s); model.uiScale={multiplier:SCALE}; push(JSON.stringify(model)); }; }
poeCommand(JSON.stringify({op:'refresh'}));0
"""

# 칸 밖으로 나간 것, 예고 없이 잘린 글, 서로 겹친 이름표를 찾는다. 스크롤해도 되는 곳은 자세히 보기와 활 비교 표뿐이다.
FAULTS = """(()=>{
const bad=[], root=q('#tab-panel-skills2'), box=root.getBoundingClientRect();
const mayScroll='.sk2-detail,.bow-content,.sk2-side-scroll,.sk2-uncut';
const name=n=>n.className+' "'+n.textContent.slice(0,20)+'"';
for(const n of root.querySelectorAll('*')){
  const r=n.getBoundingClientRect();
  if(!r.width||!r.height||n.closest('svg')||n.closest(mayScroll))continue;
  if(r.right>box.right+1||r.bottom>box.bottom+1||r.left<box.left-1||r.top<box.top-1)bad.push('밖 '+name(n));
  const style=getComputedStyle(n), clamped=style.webkitLineClamp!=='none';
  if(style.overflowY!=='visible'&&!clamped&&n.scrollHeight>n.clientHeight+2)bad.push('세로 '+name(n));
  if(style.overflowX!=='visible'&&!clamped&&style.textOverflow!=='ellipsis'&&n.scrollWidth>n.clientWidth+1)bad.push('가로 '+name(n));
}
const texts=all('.sk2-node-name,.sk2-node-note,.sk2-board-hint,.sk2-board-title').map(n=>{
  const range=document.createRange(); range.selectNodeContents(n);
  const a=range.getBoundingClientRect(), b=n.getBoundingClientRect();
  return [n,{left:Math.max(a.left,b.left),right:Math.min(a.right,b.right),top:Math.max(a.top,b.top),bottom:Math.min(a.bottom,b.bottom)}];
});
const rounds=all('.sk2-socket,.sk2-hub,.sk2-board-top button').map(n=>[n,n.getBoundingClientRect()]);
texts.forEach(([n,a],i)=>{for(const [m,b] of texts.slice(i+1).concat(rounds)){
  if(Math.min(a.right,b.right)-Math.max(a.left,b.left)>1&&Math.min(a.bottom,b.bottom)-Math.max(a.top,b.top)>1)bad.push('겹침 '+name(n)+' × '+name(m));
}});
return bad;})()"""


def open_skills(page, query="", size=(1920, 1080), scale=1):
    origin, c, js, wait, _, _ = page
    c("Emulation.setDeviceMetricsOverride", width=size[0], height=size[1], deviceScaleFactor=1, mobile=False)
    c("Page.navigate", url=origin + "/?game=poe2&panel=skills" + query)
    wait("typeof poeUpdatePanel==='function' && !!document.querySelector('.sk2-row')")
    js(SETUP.replace("SCALE", str(scale)))
    return js


@pytest.mark.parametrize(("size", "scale"), [
    ((2560, 1440), 1), ((1920, 1080), 1), ((1600, 900), 1), ((1280, 720), 1), ((1280, 720), 1.25), ((1280, 720), 1.5),
])
def test_everything_fits_without_scrolling(preview_page, size, scale):
    for query, steps in [
        ("", ["", "row(1)", "row(5)", "row(5);press('원본 주문')", "press('가방 전체')", "press('전체 능력치')"]),
        ("&full=1", ["", "press('다음')"]),
        ("&full=1&sockets=4", [""]),
        ("&bow=1", ["row(1)"]),
        ("&empty=1", [""]),
    ]:
        js = open_skills(preview_page, query, size, scale)
        for step in steps:
            js(step + ";0")
            assert js("all('.sk2-row').length") == 9
            assert js(FAULTS) == [], (query, step)
    assert not preview_page[-1]


@pytest.mark.parametrize(("size", "scale"), [((1920, 1080), 1), ((1280, 720), 1), ((1280, 720), 1.25), ((1280, 720), 1.5)])
def test_nine_slots_stay_visible_beside_the_starter_gem_and_ascendancy_skills(preview_page, size, scale):
    for query in ("&grants=4", "&starter=1", "&starter=1&grants=4"):
        js = open_skills(preview_page, query, size, scale)
        if js("!!q('.mode-starter')"):
            js("press('나중에')")
        assert js(FAULTS) == [], query
        assert js("(b=>all('.sk2-row').length===9 && all('.sk2-row').every(r=>r.getBoundingClientRect().bottom<=b+1))"
                  "(q('#sk2-rows').getBoundingClientRect().bottom)"), query
        if "starter" in query:
            assert js("q('#starter-entry').offsetHeight") > 0
        if "grants" not in query:
            continue
        # 낮은 창에서는 전직 스킬 목록을 오른쪽에 연다. 어느 크기든 네 개를 모두 고를 수 있다.
        if js("q('#sk2-grants-open').offsetHeight"):
            js("q('#sk2-grants-open').click()")
        assert js("all('.sk2-grant-row').length") == 4
        js("all('.sk2-grant-row')[0].click()")
        assert js("q('.sk2-grant-detail').textContent.includes('현재 상태 · 켜짐')") and js(FAULTS) == []
        js("document.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}))")
        assert js("!q('.sk2-grant-detail') && !!q('.mode-pick')")
    js("q('#starter-entry').click()")
    assert js("(b=>b.scrollWidth<=b.clientWidth && b.offsetWidth>40)(q('.start-later'))")
    assert not preview_page[-1]


@pytest.mark.parametrize(("size", "scale"), [((1920, 1080), 1), ((1280, 720), 1), ((1280, 720), 1.25), ((1280, 720), 1.5)])
def test_every_skill_name_fits_its_row(preview_page, size, scale):
    """긴 이름은 app.js가 행에 표시해 글자를 줄인다. 켜는 스위치가 있는 행이 가장 좁다."""
    gems = json.loads((Path(__file__).resolve().parents[2] / "data/packs/gen1/gems.json").read_bytes())["gems"].values()
    switched = {"S8", "S9", "S10"}
    names = [(gem["nameKo"], gem["shape"] in switched) for gem in gems if gem["shape"] != "S11"]
    names.append(("원소 상태 이상 시 시전", True))  # 1.0 개발판의 가장 긴 이름
    js = open_skills(preview_page, "", size, scale)
    cut = js("""%s.filter(([name,switched])=>{
        const slot=model.slots[switched?1:0]; slot.gem.name=name; poeUpdatePanel(JSON.stringify(model));
        const text=all('.sk2-name-text')[switched?1:0]; return text.scrollWidth>text.clientWidth;})""" % json.dumps(names))
    assert names and cut == []


def test_a_slot_moves_between_its_button_and_the_shout_combos(preview_page):
    """결정 595·596. 한 칸은 조합 하나에만 있고, 좁은 화면에서도 세 버튼이 밖으로 나가지 않는다."""
    for size, scale in (((1920, 1080), 1), ((1280, 720), 1), ((1280, 720), 1.5)):
        js = open_skills(preview_page, size=size, scale=scale)
        js("window.combo=()=>all('.sk2-combo button').map(b=>[b.textContent,b.getAttribute('aria-pressed')]);0")
        row = js("model.slots.find(s=>s.combo!==undefined).slotIndex")
        js(f"row({row});0")
        labels = [text for text, _ in js("combo()")]
        assert labels[1:] == ["포효 + 왼손", "포효 + 오른손"]
        for index in (1, 2, 0):
            js(f"all('.sk2-combo button')[{index}].click();0")
            assert [on for _, on in js("combo()")] == ["true" if i == index else "false" for i in range(3)]
            assert js(FAULTS) == []
            # 어느 버튼인지 왼쪽 목록에도 보인다.
            assert js(f"all('.sk2-sub')[{row}].textContent").startswith(labels[index])


def test_socketing_delivers_the_promised_figures(preview_page):
    js = open_skills(preview_page)
    assert js("figures()['마나']") == "18"
    promised = js("gain('주문 메아리')")
    assert "마나 18 → 27" in promised
    assert "공격 스킬" in js("pick('포악함 I').textContent")
    assert js("pick('포악함 I').classList.contains('is-idle') && !gain('포악함 I').length")
    js("pick('주문 메아리').click()")
    assert js("figures()['마나']") == "27"
    status = js("q('[data-sk2-status]').textContent")
    assert "주문 메아리를 끼웠습니다" in status and all(change in status for change in promised)
    assert js("model.slots[0].gem.socketedGems.length") == 2
    # 소켓이 모두 차면 목록은 남기되 장착 약속은 하지 않는다.
    assert js("!all('.sk2-pick-gain').length && all('.sk2-pick').every(b=>b.classList.contains('is-idle'))")
    js("all('.sk2-socket.is-filled')[1].click()")
    assert js("figures()['마나']") == "18"
    assert js("gain('주문 메아리')") == promised
    assert not preview_page[-1]


def test_pressing_twice_before_the_answer_removes_one_gem(preview_page):
    js = open_skills(preview_page)
    js("pick('주문 메아리').click()")
    names = "model.slots[0].gem.socketedGems.map(g=>g.name)"
    first, second = js(names)
    # 게임은 답이 늦다. 답이 오기 전에 누른 것을 모아 뒀다가 한꺼번에 처리한다.
    js("""window.answer=poeCommand;window.sent=[];window.poeCommand=m=>sent.push(m);
        all('.sk2-socket.is-filled')[0].click();all('.sk2-socket.is-filled')[0].click()""")
    assert js("sent.length") == 1
    js("sent.forEach(m=>{answer(m);answer(m)})")  # 같은 요청이 두 번 닿아도 그 젬만 빠진다
    assert js(names) == [second] and first != second
    # 답이 오지 않아도 단추가 영영 막히지는 않는다.
    js("sent=[];all('.sk2-socket.is-filled')[0].click()")
    time.sleep(1.1)
    js("all('.sk2-socket.is-filled')[0].click()")
    assert js("sent.length") == 2
    assert not preview_page[-1]


def test_native_spell_tells_what_a_support_cannot_do(preview_page):
    js = open_skills(preview_page, "&full=1")
    spell = js("(()=>{const s=model.slots.findIndex(s=>!s.occupied);return s})()")
    js(f"poeCommand(JSON.stringify({{op:'bindNativeSpell',slot:{spell},bindingId:'native:fireball'}}));row({spell})")
    size_only, both = js("pick('범위 확대 I')?.textContent"), js("pick('범위 집중').textContent")
    assert "끼워도 효과 없음 · 범위 크기는 원본 주문에 적용되지 않습니다." in size_only
    assert "범위 크기는 원본 주문에 적용되지 않습니다." in both and "끼워도 효과 없음" not in both
    # 한 주문은 칸 하나에만 연결된다. 다른 빈 칸에서는 이유를 보이고 누를 수 없다.
    js("press('칸 비우기')")
    js(f"poeCommand(JSON.stringify({{op:'bindNativeSpell',slot:{spell},bindingId:'native:fireball'}}))")
    empty = js("model.slots.findIndex(s=>!s.occupied)")
    if empty >= 0:
        js(f"row({empty});press('원본 주문')")
        assert js("pick('화염구').classList.contains('is-idle')") and f"칸 {spell + 1}" in js("pick('화염구').textContent")
    assert not preview_page[-1]


def test_pages_hold_every_gem_once(preview_page):
    js = open_skills(preview_page, "&full=1", (1280, 720))
    total = js("q('.sk2-pick-list').children.length")
    seen = []
    while True:
        page = js("all('.sk2-pick').map(b=>b.dataset.focus)")
        assert page and len(set(page)) == len(page)
        seen += page
        if js("all('.sk2-pages button')[1].disabled"):
            break
        js("press('다음')")
    assert len(seen) == len(set(seen)) == total
    # 끼울 수 있는 젬이 앞에 온다.
    states = js("Array.from(q('.sk2-pick-list').children,b=>!b.classList.contains('is-blocked'))")
    assert states == sorted(states, reverse=True)
    assert not preview_page[-1]


def test_same_support_gems_share_a_row_without_a_level(preview_page):
    # 한 번 끼웠던 보조 젬(tracked)과 새것이 섞여 있어도 한 줄이고, 하나뿐인 레벨은 적지 않는다.
    js = open_skills(preview_page, "&full=1")
    kinds = js("[...new Set(model.inventory.filter(g=>g.gemId==='sup.Brutality1').map(g=>g.tracked))].length")
    count = js("model.inventory.filter(g=>g.gemId==='sup.Brutality1').reduce((n,g)=>n+(g.count||1),0)")
    assert kinds == 2 and count > 2
    js("press('가방 전체')")
    rows = js("Array.from(document.querySelectorAll('.sk2-pick'),b=>b.textContent).filter(t=>t.startsWith('포악함'))")
    assert len(rows) == 1 and f"×{count}" in rows[0] and "Lv." not in rows[0]
    # 1.0에서 이름과 효과가 같아진 원소 관통 셋도 한 줄이다.
    js("""for(const g of model.inventory)if(/Penetration/.test(g.gemId))Object.assign(g,{name:'원소 관통',effect:'원소 저항 30% 관통'});
        poeUpdatePanel(JSON.stringify(model))""")
    three = js("model.inventory.filter(g=>/Penetration/.test(g.gemId)).length")
    rows = js("Array.from(document.querySelectorAll('.sk2-pick'),b=>b.textContent).filter(t=>t.startsWith('원소 관통'))")
    assert three >= 3 and len(rows) == 1 and f"×{three}" in rows[0]


def test_area_support_shows_the_blast_it_strengthens(preview_page):
    js = open_skills(preview_page)
    js("row(5);pick('화염구').click()")
    before = js("figures()")
    assert before["폭발 피해"] == "120"
    promised = js("gain('범위 집중')")
    assert "폭발 피해 120 → 168" in promised and "반경 ×1 → ×0.71" in promised and not any(c.startswith("피해") for c in promised)
    js("pick('범위 집중').click()")
    assert js("figures()")["폭발 피해"] == "168" and js("figures()")["피해"] == before["피해"]


def test_wheel_turns_the_page(preview_page):
    js = open_skills(preview_page, "&full=1", (1280, 720))
    label = "q('.sk2-pages span').textContent"
    first = js(label)
    spot = js("(({left,top,width,height})=>[left+width/2,top+height/2])(q('.sk2-pick-list').getBoundingClientRect())")
    wheel = lambda dy: (preview_page[1]("Input.dispatchMouseEvent", type="mouseWheel", x=spot[0], y=spot[1], deltaX=0, deltaY=dy), time.sleep(0.25))
    wheel(100)
    assert js(label) != first
    wheel(-100)
    assert js(label) == first
    wheel(-100)
    assert js(label) == first


def test_short_rows_tell_the_whole_effect_on_hover(preview_page):
    js = open_skills(preview_page, "&full=1", (1280, 720))
    before = js("q('[data-sk2-status]').textContent")
    js("pick('촉발').dispatchEvent(new MouseEvent('mouseenter'))")
    assert "비용 ×1.5" in js("q('[data-sk2-status]').textContent")
    assert js(FAULTS) == []
    js("pick('촉발').dispatchEvent(new MouseEvent('mouseleave'))")
    assert js("q('[data-sk2-status]').textContent") == before


def test_empty_slot_takes_gems_spells_and_attacks(preview_page):
    js = open_skills(preview_page)
    js("row(5);pick('전기불꽃').click()")
    assert js("model.slots[5].gem.gemId") == "gem.Spark"
    assert js("q('.sk2-board-title').textContent.includes('전기불꽃') && all('.sk2-socket').length===2")
    js("row(7);press('원본 주문');pick('화염구').click()")
    assert js("model.slots[7].gem.gemId") == "native:fireball"
    js("row(8);press('원본 공격');pick('강공격').click()")
    assert js("model.slots[8].gem.gemId") == "attack:MeleeSlam"
    js("press('칸 비우기')")
    assert js("!model.slots[8].occupied && q('.sk2-board-title').textContent==='비어 있는 칸'")
    # 메타 젬은 담을 주문부터 보인다.
    js("press('치명타 시 시전');press('담을 주문')")
    js("pick('얼음 가시').click()")
    assert js("model.slots[1].gem.socketedGems.map(g=>g.gemId).includes('native:icespike')")
    # 같은 주문을 둘 담으면 발동할 때 둘 다 나간다. 이미 담긴 주문에는 몇 개인지 적는다.
    js("press('담을 주문')")
    held = "pick('얼음 가시').querySelector('.sk2-pick-tag').textContent"
    assert js(held) == "이 젬에 1개 담김"
    assert not preview_page[-1]


def test_switch_previews_and_spends_spirit(preview_page):
    js = open_skills(preview_page)
    spirit = "q('#sk2-spirit-text').textContent"
    assert js(spirit) == "45 예약 · 55 남음"
    js("q('[data-focus=\"switch:3\"]').dispatchEvent(new MouseEvent('mouseenter'))")
    assert "75" in js(spirit)
    js("q('[data-focus=\"switch:3\"]').dispatchEvent(new MouseEvent('mouseleave'))")
    assert js(spirit) == "45 예약 · 55 남음"
    js("q('[data-focus=\"switch:3\"]').click()")
    assert js(spirit) == "75 예약 · 25 남음"
    assert js("q('[data-focus=\"switch:3\"]').getAttribute('aria-checked')") == "true"
    # 게임은 정신력이 모자라면 켜지 않고, 켜 달라는 요청도 남기지 않는다.
    js("q('[data-focus=\"switch:6\"]').dispatchEvent(new MouseEvent('mouseenter'))")
    assert "부족" in js(spirit)
    js("q('[data-focus=\"switch:6\"]').click()")
    assert js("!model.slots[6].auraRequested && !model.slots[6].auraActive")
    js("row(6)")
    assert "정신력이 부족합니다" in js("q('[data-sk2-status]').textContent")
    # 켜 둔 뒤에 최대 정신력이 줄면 요청은 남고 꺼진다.
    js("model.slots[6].auraRequested=true;delete model.slots[6].ifOn;poeUpdatePanel(JSON.stringify(model));0")
    assert js("q('[data-focus=\"switch:6\"]').classList.contains('is-blocked')")
    # 행에는 이유만, 가운데에는 필요한 수치까지 나온다.
    reason = js("q('.sk2-row-error').textContent")
    assert "정신력" in reason and "(" not in reason
    js("row(6)")
    assert "(" in js("q('[data-sk2-status]').textContent")
    assert not preview_page[-1]


def test_runtime_ticks_and_escape_keep_the_place(preview_page):
    js = open_skills(preview_page)
    # 250ms마다 오는 다음 미리보기 값이 끼어들기 전에 같은 호출에서 갱신과 두 표기를 확인한다.
    observed = js("""row(1);press('담을 주문');
        window.kept=[q('.sk2-board-title'),pick('화염구'),all('.sk2-name')[1]];pick('화염구').focus();
        window.readEnergy=()=>({kept:kept.every(n=>n.isConnected) && document.activeElement===kept[1],
            figure:figures()['에너지'], row:all('.sk2-row')[1].textContent});
        poeUpdateSkillRuntime(JSON.stringify({slots:[{slotIndex:1,meta:{...model.slots[1].meta,energy:99}}]}));
        readEnergy()""")
    assert observed["kept"]
    assert observed["figure"] == "99 / 100"
    assert "99 / 100" in observed["row"]
    # 실제 자동 갱신도 초점을 옮기지 않고 두 곳을 같은 값으로 바꿔야 한다.
    wait = preview_page[3]
    wait("(window.observedTick=readEnergy()).figure !== '99 / 100'")
    tick = js("observedTick")
    assert tick["kept"]
    assert tick["figure"].endswith(" / 100") and tick["figure"] != "99 / 100"
    assert tick["figure"] in tick["row"]
    # 새 자료가 오면 화면을 다시 그리지만 고른 칸과 초점은 남는다.
    js("poeCommand(JSON.stringify({op:'refresh'}))")
    assert js("document.activeElement===pick('화염구') && q('.sk2-board-title').textContent.includes('치명타 시 시전')")
    js("""press('가방 전체');press('자세히');window.closes=0;window.poeOnPanelClose=()=>closes++;
        window.esc=()=>document.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}))""")
    assert js("!!q('.mode-bag') && !!q('.sk2-detail')")
    js("esc()")
    assert js("!q('.mode-bag') && !!q('.sk2-detail') && !closes")
    js("esc()")
    assert js("!q('.sk2-detail') && !!q('.sk2-ring') && !closes")
    js("esc()")
    assert js("closes") == 1
    assert not preview_page[-1]
