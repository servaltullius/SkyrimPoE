"""개발판 토템 선택과 오라·토템이 같이 쓰는 정신력. 실제 브리지는 호출하지 않는다."""
import pytest

from test_skill_layout import FAULTS, open_skills


@pytest.mark.parametrize(("size", "scale"), [((1920, 1080), 1), ((1280, 720), 1), ((1280, 720), 1.5)])
def test_totem_choice_and_spirit_budget(preview_page, size, scale):
    js = open_skills(preview_page, size=size, scale=scale)
    assert js("!q('[data-focus=\"open:totem\"]')")
    js("""window.paint=()=>poeUpdatePanel(JSON.stringify(model));
        window.bar=q('#sk2-spirit-bar');window.budget=q('#sk2-spirit-text');
        model.totem={selection:0,bond:true,manual:true,embankments:true,range:9.6,duration:10};
        Object.assign(model.stats,{spiritMax:150,totemReservedSpirit:75,spiritReserved:120});
        model.slots[3].ifOn={requested:150,reserved:150,blocked:""};
        paint();0""")
    assert js("budget.textContent") == "120 예약 · 30 남음"
    assert js("bar.firstChild.style.width") == "50%"
    assert js("bar.title.startsWith('예약: 토템 75 · ')")
    js("""window.hover=()=>q('[data-focus="switch:3"]').dispatchEvent(new MouseEvent('mouseenter'));hover()""")
    assert js("budget.textContent") == "켜면 150 예약 · 0 남음"
    assert js("bar.lastChild.style.width") == "20%"
    preview_page[4]("budget.png")
    assert js("bar.scrollWidth===bar.clientWidth && budget.scrollWidth<=budget.clientWidth+1"), js(
        "[bar.scrollWidth,bar.clientWidth,budget.scrollWidth,budget.clientWidth]")
    js("model.stats.spiritMax=149;paint();hover()")
    assert js("budget.textContent") == "켜려면 1 부족"
    assert js("bar.lastChild.classList.contains('is-over')")
    js("""for(const s of model.slots) s.auraActive=s.auraRequested=false;
        Object.assign(model.stats,{spiritMax:150,totemReservedSpirit:150,spiritReserved:150});
        paint();q('[data-focus="open:totem"]').click();0""")
    assert js("bar.title") == "예약: 토템 150"
    assert js("bar.children.length===1 && bar.firstChild.style.width==='100%'")
    assert js("all('.mode-totem .sk2-totem-row').length") == 8
    assert js("q('.mode-totem [aria-pressed=true]').dataset.focus") == "totem:0"
    assert js("""['9.6m','10초','직접 활','정신력 75','자체 마나'].every(s=>q('.mode-totem').textContent.includes(s))""")
    assert js(FAULTS) == []
    assert js("q('.mode-totem .sk2-side-scroll').scrollWidth<=q('.mode-totem .sk2-side-scroll').clientWidth+1")
    assert js("""all('.sk2-totem-row').every(b=>b.scrollWidth<=b.clientWidth+1 &&
        b.getBoundingClientRect().bottom<=q('.sk2-totem-detail').getBoundingClientRect().bottom)""")
    assert js("""(()=>{const area=q('.sk2-totem-detail'),first=area.querySelector('.sk2-grant-description');
        return first.textContent.includes('마법 목록에서 ‘토템 설치’') &&
            first.textContent.includes('빈 땅') && first.textContent.includes('즐겨찾기') &&
            first.getBoundingClientRect().bottom<=area.getBoundingClientRect().bottom &&
            all('.sk2-totem-row[aria-pressed=false]').every(b=>{
                const s=getComputedStyle(b);return parseFloat(s.borderLeftWidth)>0 &&
                    s.borderLeftColor===s.borderRightColor && s.borderLeftColor!=='rgba(0, 0, 0, 0)';
            });
        })()""")
    assert js("q('.mode-totem').textContent.includes('같은 종류는 한 번만')")
    preview_page[4]("totem.png")
    js("""window.sent=[];window.poeCommand=m=>sent.push(JSON.parse(m));window.now=Date.now();Date.now=()=>now;
        window.spell=q('[data-focus="totem:7"]');spell.click();spell.click();0""")
    assert js("sent.map(s=>[s.op,s.selection,s.expected])") == [["selectTotem", 7, 0]]
    js("now+=1100;spell.click();0")
    assert js("sent.length===2 && sent[0].reqId>0 && sent[1].reqId>sent[0].reqId")
    js("model.totem={selection:7,bond:false};model.stats.totemReservedSpirit=model.stats.spiritReserved=0;paint();spell.click();0")
    assert js("q('.mode-totem [aria-pressed=true]').dataset.focus") == "totem:7"
    assert js("""['매지카 10','권능','단발 공격 주문'].every(s=>q('.mode-totem').textContent.includes(s))
        && !bar.title.includes('토템') && !q('.mode-totem').textContent.includes('오라')""")
    js("""q('[data-focus="totem:7"]').click();delete model.totem;paint();0""")
    assert js("""sent.length===2 && !q('.mode-totem') && !q('[data-focus="open:totem"]') && !bar.classList.contains('with-totem')""")
    assert not preview_page[-1]
