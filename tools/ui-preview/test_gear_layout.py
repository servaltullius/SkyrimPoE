"""세대 1 장비 탭: 인형, 가방, 고른 장비, 오브가 한 화면에 들어가는지와 고르고 쓰는 흐름(결정 571)."""
import time

import pytest

SETUP = """
window.q=s=>document.querySelector(s);
window.all=s=>Array.from(document.querySelectorAll(s)).filter(n=>n.offsetHeight>0);
window.slot=area=>q('.g2-slot[data-slot='+area+']');
window.tile=name=>all('.g2-tile').find(b=>b.getAttribute('aria-label').startsWith(name));
window.orb=name=>all('.g2-orb').find(b=>b.querySelector('span').textContent===name);
window.press=text=>all('#tab-panel-gear2 button').find(b=>b.textContent.includes(text)).click();
window.itemName=()=>q('.g2-item-name').textContent;
window.options=()=>all('.g2-opt:not(.is-open)').map(n=>n.textContent);
window.model=null;
{ const push=poeUpdatePanel;
  window.poeUpdatePanel=s=>{ model=JSON.parse(s); model.uiScale={multiplier:SCALE}; push(JSON.stringify(model)); }; }
poeCommand(JSON.stringify({op:'refresh'}));0
"""

# 칸 밖으로 나간 것, 예고 없이 잘린 글, 불러오지 못한 그림을 찾는다. 스크롤은 1280×720에서 배율을 키우고
# 옵션이 긴 장비를 볼 때만 생기고(SCROLL_OK), 그때 스크롤 안의 세로 넘침은 잘린 것이 아니다.
FAULTS = """(()=>{
const bad=[], root=q('#tab-panel-gear2'), box=root.getBoundingClientRect();
const long=q('.g2-item.is-scroll');
if(long&&!SCROLL_OK)bad.push('스크롤 '+long.scrollHeight+'>'+long.clientHeight);
const name=n=>(n.className||n.tagName)+' "'+n.textContent.slice(0,20)+'"';
for(const n of root.querySelectorAll('*')){
  const r=n.getBoundingClientRect();
  if(!r.width||!r.height||n.closest('svg'))continue;
  if(n.tagName==='IMG'){ if(n.complete&&!n.naturalWidth)bad.push('그림 '+n.src); continue; }
  if(long&&(n===long||long.contains(n))&&n.scrollWidth<=n.clientWidth+1&&r.right<=long.getBoundingClientRect().right+1)continue;
  if(r.right>box.right+1||r.bottom>box.bottom+1||r.left<box.left-1||r.top<box.top-1)bad.push('밖 '+name(n));
  const style=getComputedStyle(n), cut=style.textOverflow==='ellipsis';
  if(style.overflowY!=='visible'&&!cut&&n.scrollHeight>n.clientHeight+2)bad.push('세로 '+name(n)+' '+n.scrollHeight+'>'+n.clientHeight);
  if(style.overflowX!=='visible'&&!cut&&n.scrollWidth>n.clientWidth+1)bad.push('가로 '+name(n)+' '+n.scrollWidth+'>'+n.clientWidth);
}
// 이웃한 구역끼리 겹치지 않는다. 글이 칸을 넘치면 여기서 걸린다.
for(const parent of ['.g2-left','.g2-mid','.g2-craft','.g2-item','.g2-hero-body','.g2-use','.g2-use-top','.g2-figures','.g2-head','#g2-strip']){
  for(const p of all(parent)){
    const kids=Array.from(p.children).filter(n=>n.offsetHeight>0).map(n=>[n,n.getBoundingClientRect()]);
    kids.forEach(([n,a],i)=>{for(const [m,b] of kids.slice(i+1)){
      if(Math.min(a.right,b.right)-Math.max(a.left,b.left)>1&&Math.min(a.bottom,b.bottom)-Math.max(a.top,b.top)>1)bad.push('겹침 '+name(n)+' × '+name(m));
    }});
  }
}
for(const n of all('.g2-figure,.g2-figure b,.g2-orb,.g2-btn,.g2-tier,.g2-title,.g2-note,.g2-hero-body'))
  if(n.scrollWidth>n.clientWidth+1&&getComputedStyle(n).display!=='inline')bad.push('넘침 '+name(n));
return bad;})()"""

SIZES = [((2560, 1440), 1), ((1920, 1080), 1), ((2560, 1080), 1), ((1600, 900), 1), ((1280, 720), 1), ((1280, 720), 1.25), ((1280, 720), 1.5)]


def faults(js, scale=1, query=""):
    return js(FAULTS.replace("SCROLL_OK", "true" if scale == 1.5 or (scale > 1 and "full" in query) else "false"))


def open_gear(page, query="", size=(1920, 1080), scale=1):
    origin, c, js, wait, _, _ = page
    c("Emulation.setDeviceMetricsOverride", width=size[0], height=size[1], deviceScaleFactor=1, mobile=False)
    c("Page.navigate", url=origin + "/?game=poe2&panel=gear" + query)
    wait("typeof poeUpdatePanel==='function' && !!document.querySelector('.g2-slot')")
    js(SETUP.replace("SCALE", str(scale)))
    wait("!!model && Array.from(document.images).every(i=>i.complete)")
    return js, wait


@pytest.mark.parametrize(("size", "scale"), SIZES)
def test_everything_fits_without_scrolling(preview_page, size, scale):
    for query, steps in [
        ("&full=1", ["", "slot('off').click()", "slot('body').click()", "slot('ring2').click()", "slot('belt').click()",
                     "all('.g2-charm')[0].click()", "all('.g2-charm')[2].click()", "all('.g2-tile')[0].click()",
                     "slot('main').click();press('쥬얼러')", "all('.g2-gem')[1].click()", "press('장비 화폐')"]),
        ("&craft=1", ["", "slot('helm').click()", "slot('ring1').click()", "all('.g2-tile')[1].click()"]),
        ("&slots=1", ["slot('belt').click()", "slot('ring2').click()", "all('.g2-charm')[0].click()", "tile('금 반지').click()"]),
        ("", [""]),
        ("&jewels=1", ["", "tile('루비').click()"]),
        ("&gear=empty&craft=1", [""]),
        ("&gear=missing", [""]),
    ]:
        js, _ = open_gear(preview_page, query, size, scale)
        for step in steps:
            js(step + ";0")
            assert js("all('.g2-slot').length") == 10
            assert faults(js, scale, query) == [], (query, step)
    assert not preview_page[-1]


@pytest.mark.parametrize(("size", "scale"), SIZES)
def test_the_longest_craft_result_fits(preview_page, size, scale):
    js, wait = open_gear(preview_page, "&full=1", size, scale)
    js("orb('엑잘티드 오브').click()")
    assert js("all('.g2-tier').map(b=>b.textContent)") == ["일반 1", "상위 12", "완벽 0"]
    assert faults(js, scale, "full") == []
    js("press('상위 12')")
    wait("!q('#g2-craft-use').disabled || !!q('#g2-craft-result.is-err')")
    assert "레벨 35 이상의 옵션만" in js("q('#g2-craft-message').textContent") or js("!!q('#g2-craft-result.is-err')")
    assert faults(js, scale, "full") == []
    js("orb('신성한 오브').click()")
    wait("!q('#g2-craft-use').disabled")
    js("q('#g2-craft-use').click()")
    wait("all('#g2-result-lines p:not(.is-none)').length>0")
    assert faults(js, scale, "full") == []


# 표시(badge) 밑에 깔린 그림의 불투명한 정도(0~1). 그림은 칸에 맞춰 줄어들므로 실제로 그려진 자리에서 잰다.
COVERED = """window.covered=(badge,img)=>{
  const b=badge.getBoundingClientRect(), box=img.getBoundingClientRect(), k=Math.min(box.width/img.naturalWidth,box.height/img.naturalHeight);
  const left=box.left+(box.width-img.naturalWidth*k)/2, top=box.top+(box.height-img.naturalHeight*k)/2;
  const c=document.createElement('canvas'); c.width=img.naturalWidth; c.height=img.naturalHeight;
  const g=c.getContext('2d'); g.drawImage(img,0,0);
  const x0=Math.max(0,Math.floor((b.left-left)/k)), y0=Math.max(0,Math.floor((b.top-top)/k));
  const x1=Math.min(c.width,Math.ceil((b.right-left)/k)), y1=Math.min(c.height,Math.ceil((b.bottom-top)/k));
  if(x1<=x0||y1<=y0)return 0;
  const a=g.getImageData(x0,y0,x1-x0,y1-y0).data; let sum=0;
  for(let i=3;i<a.length;i+=4)sum+=a[i];
  return sum/255/(a.length/4);};0"""


@pytest.mark.parametrize(("size", "scale"), [SIZES[1], SIZES[4], SIZES[6]])
def test_marks_do_not_cover_the_weapon(preview_page, size, scale):
    js, wait = open_gear(preview_page, "&craft=1", size, scale)
    js(COVERED)
    for name in ("sword", "dagger", "axe", "mace", "staff", "greatsword", "battleaxe", "warhammer", "bow", "crossbow"):
        js(f"""{{ const tile=all('.g2-tile')[0], main=slot('main');
          tile.querySelectorAll('.g2-count,.g2-low').forEach(n=>n.remove()); main.querySelectorAll('.g2-flag').forEach(n=>n.remove());
          const mark=(to,tag,name,text)=>{{const n=document.createElement(tag);n.className=name;n.textContent=text;to.appendChild(n)}};
          mark(tile,'span','g2-count','2'); mark(tile,'b','g2-low','!'); mark(main,'span','g2-flag','옵션 없음');
          tile.querySelector('img').src='img/gear/s/{name}.png'; main.querySelector('img').src='img/gear/{name}.png'; }}0""")
        wait("[all('.g2-tile')[0],slot('main')].every(n=>{const i=n.querySelector('img');return i.complete&&i.naturalWidth>0})")
        hidden = js("(()=>{const t=all('.g2-tile')[0],m=slot('main'),i=t.querySelector('img');"
                    "return [covered(t.querySelector('.g2-count'),i),covered(t.querySelector('.g2-low'),i),covered(m.querySelector('.g2-flag'),m.querySelector('img'))]})()")
        assert max(hidden) < 0.25, (name, hidden)


def test_using_an_orb_shows_what_changed_and_keeps_the_orb(preview_page):
    js, wait = open_gear(preview_page, "&craft=1")
    assert js("itemName()") == "전쟁 곡괭이"
    # 희귀 장비라 일반·매직 전용 오브는 흐리다. 흐려도 누르면 게임의 거절 이유를 보여 준다.
    assert js("orb('진화의 오브').classList.contains('is-off') && !orb('카오스 오브').classList.contains('is-off')")
    js("orb('진화의 오브').click()")
    wait("!!q('#g2-craft-result.is-err')")
    assert js("q('#g2-craft-message').textContent") == "이 희귀도의 장비에는 쓸 수 없습니다."
    before = js("options()")
    js("orb('카오스 오브').click()")
    wait("!q('#g2-craft-use').disabled")
    assert js("q('#g2-craft-use').textContent") == "전쟁 곡괭이에 사용"
    js("q('#g2-craft-use').click()")
    wait("all('.g2-opt.is-new').length===1 && !q('#g2-craft-use').disabled")
    after = js("options()")
    lines = js("all('#g2-result-lines p').map(p=>p.className+':'+p.textContent)")
    assert set(after) - set(before) == {js("q('.g2-opt.is-new').textContent")}
    assert any(line.startswith("is-new:") for line in lines) and any(line.startswith("is-gone:") for line in lines)
    assert js("all('.g2-figure small').some(n=>n.textContent.startsWith('이전 '))")
    # 같은 오브를 바로 다시 쓸 수 있고, 다른 장비를 고르면 선택과 강조가 풀린다.
    assert js("orb('카오스 오브').classList.contains('is-selected') && orb('카오스 오브').querySelector('i').textContent==='2'")
    js("slot('off').click()")
    assert js("!q('.g2-orb.is-selected') && !q('.g2-opt.is-new') && q('#g2-craft-use').disabled")
    assert not preview_page[-1]


def test_an_orb_the_player_does_not_have_only_explains_itself(preview_page):
    js, _ = open_gear(preview_page, "&craft=1")
    js("window.sent=[];{const send=poeCommand;window.poeCommand=m=>{sent.push(JSON.parse(m).op);send(m)}};orb('연금술의 오브').click()")
    assert "가진 오브가 0개" in js("q('#g2-craft-message').textContent")
    assert js("sent.length===0 && q('#g2-craft-use').disabled")


def test_an_untouched_bag_item_stays_selected_after_its_first_orb(preview_page):
    js, wait = open_gear(preview_page, "&craft=1")
    js("tile('좁은 철퇴').click();orb('진화의 오브').click()")
    wait("!q('#g2-craft-use').disabled")
    js("q('#g2-craft-use').click()")
    wait("all('.g2-opt.is-new').length===1")
    assert js("itemName()") == "좁은 철퇴"
    assert js("all('.g2-tile.is-selected').length===1 && q('.g2-tile.is-selected').classList.contains('r-magic')")


def test_updates_keep_the_pressed_button_focus_and_page(preview_page):
    js, _ = open_gear(preview_page, "&full=1")
    js("q('#g2-bag-pages [data-focus=\"page:1\"]').click()")
    page = js("q('#g2-bag-pages span').textContent")
    assert page.startswith("2 / ")
    js("window.kept=all('.g2-tile')[3];kept.focus();window.keptOrb=orb('카오스 오브')")
    time.sleep(0.8)
    assert js("kept.isConnected && document.activeElement===kept && keptOrb.isConnected")
    assert js("q('#g2-bag-pages span').textContent") == page
    # 자료가 바뀌어 다시 그려도 초점은 같은 장비에 남는다.
    js("kept.click()")
    assert js("document.activeElement.dataset.focus===kept.dataset.focus && document.activeElement.classList.contains('is-selected')")
    # 휠로도 쪽을 넘긴다.
    js("q('#g2-bag').dispatchEvent(new WheelEvent('wheel',{deltaY:-100,cancelable:true}))")
    assert js("q('#g2-bag-pages span').textContent").startswith("1 / ")


def test_an_empty_slot_shows_what_fits_and_the_ring_goes_in(preview_page):
    js, wait = open_gear(preview_page, "&slots=1")
    js("slot('ring2').click()")
    assert js("itemName()") == "빈 반지 2 칸"
    assert js("all('.g2-tile:not(.is-off)').map(b=>b.getAttribute('aria-label').split(' · ')[0])") == ["금 반지"]
    js("tile('금 반지').click()")
    press = "q('.g2-hero-act button')"
    assert js(press + ".textContent") == "반지 2에 장착"
    js(press + ".click()")
    wait("!slot('ring2').classList.contains('is-empty')")
    # 낀 반지는 인형으로 옮겨 가고 가방에서는 빠지며, 선택도 따라간다.
    assert js("!tile('금 반지') && slot('ring2').classList.contains('is-selected')")
    wait("!q('.g2-hero-act button').disabled")
    assert js(press + ".textContent") == "해제"
    js(press + ".click()")
    wait("slot('ring2').classList.contains('is-empty') && !!tile('금 반지')")
    assert not preview_page[-1]


@pytest.mark.parametrize(("size", "scale"), [((1920, 1080), 1), ((1280, 720), 1)])
def test_a_two_handed_weapon_does_not_leave_a_shield_in_the_off_hand(preview_page, size, scale):
    js, _ = open_gear(preview_page, "&slots=1", size, scale)
    js("""{const g=JSON.parse(JSON.stringify(model)), gear=g.gen1Gear;
gear.equippedSlots=gear.equippedSlots.filter(s=>s.slotIndex!==1);
gear.equippedSlots.find(s=>s.slotIndex===0).art='bow';
const draw=poeUpdatePanel; window.poeUpdatePanel=()=>{}; draw(JSON.stringify(g));}0""")
    assert js("!slot('off').querySelector('img') && slot('off').querySelector('.g2-slot-name').textContent") == "양손 무기 사용 중"
    assert js("(n=>n.scrollWidth<=n.clientWidth)(slot('off').querySelector('.g2-slot-name'))")
    assert not preview_page[-1]


def test_a_filled_charm_slot_can_be_swapped(preview_page):
    js, wait = open_gear(preview_page, "&slots=1")
    assert js("all('.g2-charm').every(b=>b.textContent.includes('잠긴 칸'))")
    js("tile('묵직한 허리띠').click();q('.g2-hero-act button').click()")
    wait("all('.g2-charm').filter(b=>b.textContent.includes('빈 호신부 칸')).length===2")
    js("all('.g2-charm')[0].click();q('.g2-charm-row button').click()")
    wait("itemName()==='해동 호신부'")
    assert js("all('.g2-charm-row').every(r=>r.querySelector('button').textContent==='바꾸기')")
    # 같은 종류로 바꿔도 충전을 잃으므로 누르기 전에 알린다.
    assert "충전 0" in js("q('.g2-charm-bag-head').textContent")
    wait("!q('.g2-charm-row button').disabled")
    js("all('.g2-charm-row').find(r=>r.textContent.includes('루비')).querySelector('button').click()")
    wait("itemName()==='루비 호신부'")
    assert js("all('.g2-charm-row').some(r=>r.textContent.includes('해동'))")


@pytest.mark.parametrize(("size", "scale"), SIZES)
def test_every_charm_can_be_reached_without_scrolling(preview_page, size, scale):
    js, wait = open_gear(preview_page, "&full=1&charms=all", size, scale)
    js("all('.g2-charm')[0].click()")
    assert faults(js, 1) == []
    seen = []
    for _ in range(12):
        assert js("(b=>all('.g2-charm-row').every(r=>{const a=r.getBoundingClientRect();return a.bottom<=b.bottom+1&&a.top>=b.top-1}))(q('.g2-charm-bag').getBoundingClientRect())")
        seen += js("all('.g2-charm-row b').map(n=>n.textContent)")
        if not js("(b=>b&&!b.disabled&&(b.click(),true))(q('.g2-charm-bag-head [data-focus=\"page:1\"]'))"):
            break
    assert len(seen) == len(set(seen)) == 12
    # 기본 창 크기에서는 한 쪽에 다 보인다.
    assert size[0] < 1920 or js("!q('.g2-charm-bag-head [data-focus=\"page:1\"]')")


@pytest.mark.parametrize(("size", "scale"), SIZES)
def test_ten_changed_lines_all_show_the_old_value(preview_page, size, scale):
    js, wait = open_gear(preview_page, "&full=1&lines=10", size, scale)
    js("slot('body').click();orb('신성한 오브').click()")
    wait("!q('#g2-craft-use').disabled")
    js("q('#g2-craft-use').click()")
    wait("all('.g2-opt.is-new').length>0")
    assert faults(js, scale, "full") == []
    lines = js("all('.g2-opt.is-new').flatMap(n=>[...n.children].map(c=>c.textContent))")
    assert len(lines) == 10 and all(" → " in line for line in lines), lines


def test_armour_shows_the_material_and_temper_behind_its_defence(preview_page):
    facts = "all('.g2-facts span').map(n=>n.textContent)"
    js, _ = open_gear(preview_page, "&full=1")
    js("slot('body').click();0")
    assert js(facts) == ["재질 배율×1.30", "담금질 품질+20%"]
    js("slot('main').click();0")
    assert not any("재질" in fact for fact in js(facts))
    # 담금질하지 않은 갑옷은 재질만 적고, 옵션이 없으면 수치가 어디서 왔는지 함께 말한다.
    js, _ = open_gear(preview_page, "&craft=1")
    js("slot('body').click();0")
    assert js(facts) == ["재질 배율×1.01"]
    assert "재질과 레벨 34에 맞춘 기본 수치" in js("q('.g2-item').textContent")


def test_the_first_orb_warns_about_the_requirements_it_adds(preview_page):
    need = "q('#g2-craft-need')"
    lines = "all('.g2-hero .g2-reqs').map(n=>n.textContent)"
    js, wait = open_gear(preview_page, "&craft=1")
    js("slot('body').click();0")
    assert js(lines) == ["오브를 쓰면 기본 요구치민첩54 (지금 24)"]
    assert js("all('.g2-hero .is-unmet').length") == 1
    assert js(f"{need}.textContent") == "민첩이 모자랍니다. 쓰면 요구치를 채울 때까지 수치와 옵션이 모두 꺼집니다."
    # 알린 요구치가 오브를 쓴 뒤에 그대로 생기고, 그때부터는 장비 쪽의 안내가 대신한다.
    js("orb('진화의 오브').click()")
    wait("!q('#g2-craft-use').disabled")
    danger = "getComputedStyle(q('#g2-craft-use')).color===getComputedStyle(q('#g2-craft-need')).color"
    assert js(danger)
    js("q('#g2-craft-use').click()")
    wait("all('#g2-result-lines p:not(.is-none)').length>0")
    assert not js(danger)
    assert js(lines) == ["요구치레벨28민첩54 (지금 24)"]
    assert "PoE 수치가 적용되지 않고 있습니다" in js("q('.g2-hero').textContent")
    assert js(f"{need}.classList.contains('hidden')")
    # 능력치가 충분하면 요구치만 조용히 적고, 이미 PoE 장비면 적지 않는다.
    js("tile('좁은 철퇴').click();0")
    assert js(lines) == ["오브를 쓰면 기본 요구치힘25"]
    assert js("all('.g2-hero .is-unmet').length") == 0 and js(f"{need}.classList.contains('hidden')")
    js("tile('녹슨 대형 투구').click();0")
    assert js(lines) == ["요구치레벨11힘21"] and js(f"{need}.classList.contains('hidden')")
    # 오브 제작이 닫혀 있으면 오브 이야기를 하지 않는다.
    js, _ = open_gear(preview_page, "")
    js("slot('body').click();0")
    assert js(lines) == []


@pytest.mark.parametrize(("size", "scale"), SIZES)
def test_the_requirement_warning_fits_and_does_not_move_the_buttons(preview_page, size, scale):
    js, wait = open_gear(preview_page, "&craft=1", size, scale)
    place = "all('.g2-use-act button').map(n=>{const r=n.getBoundingClientRect();return [r.left,r.top,r.width,r.height].map(Math.round)})"
    js("tile('좁은 철퇴').click();0")
    before = js(place)
    # 미리보기가 0.25초마다 자료를 다시 보내므로, 보낼 때마다 요구치를 바꾼다.
    js("""{const push=poeUpdatePanel;window.poeUpdatePanel=s=>{const next=JSON.parse(s);
next.gen1Gear.bagItems.find(e=>e.item.name==='좁은 철퇴').item.craftRequirements={str:163,dex:0,int:163};push(JSON.stringify(next));};
poeUpdatePanel(JSON.stringify(model));}0""")
    assert js("q('#g2-craft-need').textContent").startswith("힘·지능이 모자랍니다.")
    assert faults(js, scale, "craft") == []
    js("orb('진화의 오브').click()")
    wait("!q('#g2-craft-use').disabled")
    assert js(place) == before
    assert faults(js, scale, "craft") == []
    assert js("(n=>n.getBoundingClientRect().bottom<=n.closest('.g2-craft').getBoundingClientRect().bottom+1)(q('#g2-craft-need'))")


def test_pressing_the_selected_slot_again_keeps_the_orb_and_the_result(preview_page):
    js, wait = open_gear(preview_page, "&craft=1")
    js("orb('카오스 오브').click()")
    wait("!q('#g2-craft-use').disabled")
    # 응답을 기다리는 동안 눌러도 요청을 버리지 않는다.
    js("q('#g2-craft-use').click();slot('main').click()")
    wait("all('.g2-opt.is-new').length===1 && !q('#g2-craft-use').disabled")
    js("slot('main').click()")
    assert js("orb('카오스 오브').classList.contains('is-selected') && all('.g2-opt.is-new').length===1 && !q('#g2-craft-use').disabled")


def test_the_bag_page_turned_while_an_orb_works_stays(preview_page):
    js, wait = open_gear(preview_page, "&full=1")
    js("all('.g2-tile:not(.is-selected)').find(b=>b.classList.contains('r-rare')).click();orb('신성한 오브').click()")
    wait("!q('#g2-craft-use').disabled")
    js("q('#g2-craft-use').click();q('#g2-bag-pages [data-focus=\"page:1\"]').click()")
    wait("all('.g2-opt.is-new').length>0")
    assert js("q('#g2-bag-pages span').textContent").startswith("2 / ")


def test_reopening_does_not_bring_back_the_old_selection(preview_page):
    js, _ = open_gear(preview_page, "&craft=1")
    # 반지만 낀 채 닫고, 그사이 반지를 벗고 무기를 든 뒤 다시 연다.
    js("""{const all=JSON.stringify(model),only=index=>{const g=JSON.parse(all);g.gen1Gear.equippedSlots=g.gen1Gear.equippedSlots.filter(s=>s.slotIndex===index);return JSON.stringify(g)};
window.poeCommand=()=>{};const draw=poeUpdatePanel;window.poeUpdatePanel=()=>{};
draw(only(7));poeOnPanelClose();poeOnPanelOpen(JSON.stringify({tab:'gear'}));draw(only(0));}0""")
    assert js("all('.g2-slot.is-selected').map(b=>b.dataset.slot)") == ["main"]
    assert js("itemName()") == "전쟁 곡괭이"


@pytest.mark.parametrize(("size", "scale", "text"), [(*SIZES[1], "1032 / 1210"), (*SIZES[6], "1210")])
def test_the_strip_shows_how_much_energy_shield_is_left(preview_page, size, scale, text):
    js, _ = open_gear(preview_page, "&full=1", size, scale)
    assert js("all('#g2-strip > span').find(n=>n.textContent.startsWith('에너지 보호막')).querySelector('b').innerText") == text


def test_the_game_hears_which_items_are_on_screen(preview_page):
    js, _ = open_gear(preview_page, "&full=1")
    js("window.heard=[];{const send=poeCommand;window.poeCommand=m=>{const c=JSON.parse(m);if(c.op==='gearShown')heard.push(c.forms);send(m)}};0")
    js("q('#g2-bag-pages [data-focus=\"page:1\"]').click()")
    shown = js("[...new Set(all('.g2-tile img,.g2-slot:not(.is-empty) img').map(i=>Number(i.dataset.form)))]")
    assert shown and set(shown) <= set(js("heard.at(-1)"))
    time.sleep(0.6)
    assert js("heard.length") == 1  # 같은 화면이면 다시 알리지 않는다


def test_a_refused_token_explains_itself_on_its_row(preview_page):
    js, wait = open_gear(preview_page, "&craft=1")
    js("window.row=()=>all('.g2-token').find(r=>r.textContent.includes('양손'));row().querySelector('button').click()")
    assert js("all('.g2-token button').every(b=>b.disabled)")
    wait("!!q('.g2-token-error')")
    assert "후보가 없습니다" in js("row().textContent")
    js("all('.g2-token').find(r=>r.textContent.includes('갑옷')).querySelector('button').click()")
    wait("itemName()==='가죽 조끼'")
    assert js("q('.g2-tile.is-selected').getAttribute('aria-label')").startswith("가죽 조끼")


def test_pictures_taken_by_the_game_replace_the_drawn_ones(preview_page):
    js, _ = open_gear(preview_page, "&craft=1&pics=loading")
    assert js("slot('main').querySelector('img').classList.contains('is-loading')")
    js, _ = open_gear(preview_page, "&craft=1&pics=ready")
    assert js("[slot('main'),q('.g2-pic'),all('.g2-tile')[0]].every(n=>n.querySelector('img').src.endsWith('#shot'))")
    assert js("!q('img.is-loading')")


def test_charms_and_jewels_use_game_pictures_too(preview_page):
    js, _ = open_gear(preview_page, "&slots=1&jewels=1&full=1&pics=ready")
    shown = "[...all('.g2-charm:not(.is-empty)'),...all('.g2-token').filter(r=>r.textContent.includes('주얼'))]"
    assert js(f"{shown}.length>0&&{shown}.every(n=>n.querySelector('img').src.endsWith('#shot'))")


@pytest.mark.parametrize(("size", "scale"), SIZES[:4])
def test_using_an_orb_does_not_move_the_item(preview_page, size, scale):
    js, wait = open_gear(preview_page, "&full=1", size, scale)
    place = "[...all('.g2-hero .g2-pic,.g2-figures,.g2-opt')].map(n=>{const r=n.getBoundingClientRect();return [r.left,r.top,r.width].map(Math.round)})"
    js("orb('신성한 오브').click()")
    wait("!q('#g2-craft-use').disabled")
    before = js(place)
    js("q('#g2-craft-use').click()")
    wait("all('#g2-result-lines p:not(.is-none)').length>0")
    assert js(place) == before
    # 바뀐 줄이 모두 이전 값과 함께 오른쪽에 나온다. 떠 있는 알림이 아래 능력치를 가리지 않는다.
    lines = js("all('#g2-result-lines p').map(p=>p.textContent)")
    assert len(lines) == 7 and all(" → " in line for line in lines), lines
    assert js("q('#panel-toast').classList.contains('hidden')")


@pytest.mark.parametrize(("size", "scale"), SIZES[4:])
def test_short_window_shows_what_an_orb_changed_in_the_options(preview_page, size, scale):
    js, wait = open_gear(preview_page, "&full=1", size, scale)
    seen = "(()=>{const b=q('.g2-item').getBoundingClientRect(),r=q('.g2-opt').getBoundingClientRect();return r.top>=b.top&&r.bottom<=b.bottom+1})()"
    assert js(seen)
    js("orb('신성한 오브').click()")
    wait("!q('#g2-craft-use').disabled")
    js("q('#g2-craft-use').click()")
    wait("all('.g2-opt.is-new').length>0")
    assert js(seen)
    assert js("all('.g2-opt.is-new').every(n=>n.textContent.includes(' → '))")


def test_redraw_keeps_the_scroll_and_pointing_shows_the_full_name(preview_page):
    js, wait = open_gear(preview_page, "&full=1", *SIZES[6])
    assert js("q('.g2-item').textContent.split('치명타 피해 보너스').length-1") == 1
    js("q('.g2-item').scrollTop=40")
    js("orb('신성한 오브').click()")
    wait("!q('#g2-craft-use').disabled")
    js("q('#g2-craft-use').click()")
    wait("all('.g2-opt.is-new').length>0")
    assert js("q('.g2-item').scrollTop") == 40
    js("slot('belt').onmouseenter()")
    assert js("q('#g2-bag-note').textContent") == js("slot('belt').getAttribute('aria-label')").split(": ", 1)[1]
    js("slot('belt').onmouseleave()")
    js("all('.g2-charm')[0].click()")
    assert js("q('.g2-item').scrollTop") == 0
    assert js("q('#g2-craft-name').textContent") == "오브를 쓸 대상이 없습니다"
    assert "호신부에는 오브를 쓸 수 없습니다" in js("q('#g2-craft-message').textContent")
