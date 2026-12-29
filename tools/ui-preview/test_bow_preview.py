"""세대 1 활 비교는 실제 앱을, 명령 응답과 발사 기록은 브라우저용 예시를 사용한다."""


def open_bow(page, view):
    """활 칸을 열고 가운데를 소켓에서 view(compare, record, detail)로 바꾼다."""
    origin, c, js, wait, _, _ = page
    c("Emulation.setDeviceMetricsOverride", width=1280, height=720, deviceScaleFactor=1, mobile=False)
    c("Page.navigate", url=origin + "/?game=poe2&panel=skills&compare=1")
    wait("!!document.querySelector('[data-focus=\"view:compare\"]')")
    js("""window.q=s=>document.querySelector(s);
        window.show=view=>q('[data-focus="view:'+view+'"]').click()""")
    assert js("q('.sk2-ring').offsetHeight>0 && !q('.bow-compare')")
    js(f"show('{view}')")


def test_bow_compare_and_change(preview_page):
    _, _, js, _, shot, errors = preview_page
    open_bow(preview_page, "record")
    last = js("q('.bow-last').textContent")
    assert "추가 1/2발" in last
    js("""show('compare');
        window.pick=i=>q('[data-option="'+i+'"]').click();
        window.apply=()=>q('.bow-apply').click();
        window.values=()=>Array.from(document.querySelectorAll('.bow-next'),n=>n.textContent)""")
    assert js("""q('.bow-apply').disabled &&
        q('.bow-content').scrollHeight <= q('.bow-content').clientHeight + 1 &&
        q('.bow-diff').getBoundingClientRect().bottom <= q('.bow-apply').getBoundingClientRect().top""")
    assert js("values()") == ["1발", "×1", "없음", "—"]
    assert js("pick(1); values()") == ["3발", "×0.52", "없음", "—"]
    assert js("Array.from(document.querySelectorAll('.bow-next[data-change]'),n=>n.dataset.change)") == ["up", "down"]
    # Hold a request, click twice, then deliver a failure for a different command first.
    js("""window.requests=[];window.send=poeCommand;
        window.poeCommand=s=>requests.push(JSON.parse(s));apply();apply()""")
    assert js("requests.length===1 && requests[0].selection===1 && requests[0].slot===0")
    js("poeToast(JSON.stringify({...requests[0], reqId:0, ok:false, message:'다른 응답'}))")
    assert js("q('.bow-apply').disabled")
    js("poeToast(JSON.stringify({...requests[0], ok:false, message:'가방 변경'}))")
    assert "가방 변경" in js("q('.sk2-row-error').textContent")
    js("window.poeCommand=send;pick(1);apply()")
    assert "현재 · 다중 사격 I" in js("q('.bow-compare-head').textContent")
    assert js("pick(2); values()") == ["1발", "×1", "1회", "×0.8"]
    js("apply()")
    assert "현재 · 관통 I" in js("q('.bow-compare-head').textContent")
    assert js("pick(3); values()") == ["3발", "×0.52", "1회", "×0.416"]
    shot("bow-compare.png")
    js("apply()")
    assert "현재 · 두 젬 모두" in js("q('.bow-compare-head').textContent")
    js("pick(0);apply()")
    assert "현재 · 둘 다 없음" in js("q('.bow-compare-head').textContent")
    js("show('record')")
    assert js("q('.bow-last').textContent") == last
    js("show('compare')")
    js("poeUpdateSkillRuntime(JSON.stringify({slots:[{slotIndex:0,bow:{weaponMismatch:true}}]}))")
    assert js("q('.bow-state.warn').textContent") == "활 필요"
    assert not errors, errors


def test_bow_keyboard_large_type_and_context(preview_page):
    _, c, js, _, _, errors = preview_page
    open_bow(preview_page, "sockets")
    js("""const push=poeUpdatePanel;
        window.poeUpdatePanel=s=>{
          window.model=JSON.parse(s); model.uiScale={multiplier:1.25}; push(JSON.stringify(model))
        };
        poeCommand(JSON.stringify({op:'refresh'}));
        q('[data-focus="view:compare"]').focus()""")

    def key(name, code):
        # Chromium dispatches native button activation from the Enter character.
        params = dict(key=name, code=name, windowsVirtualKeyCode=code)
        if name == "Enter":
            c("Input.dispatchKeyEvent", type="keyDown", text="\r", **params)
        else:
            c("Input.dispatchKeyEvent", type="rawKeyDown", **params)
        c("Input.dispatchKeyEvent", type="keyUp", **params)

    key("Enter", 13)
    assert js("document.activeElement.dataset.focus") == "view:compare"
    js("q('[data-option=\"0\"]').focus()")
    key("ArrowRight", 39)
    assert js("document.activeElement.dataset.option") == "1"
    assert js("model.slots[0].nativeAttack.comparison.current") == 0
    assert js("""q('.bow-apply').getBoundingClientRect().bottom <= innerHeight &&
              q('.bow-diff').getBoundingClientRect().bottom <= q('.bow-apply').getBoundingClientRect().top""")
    key("Tab", 9)
    assert js("document.activeElement.matches('.bow-apply')")
    key("Enter", 13)
    assert js("document.activeElement.dataset.option") == "1"
    assert js("model.slots[0].nativeAttack.comparison.current") == 1
    js("""q('[data-option="3"]').click(); show('record');
        q('.sk2-entry-btn').click(); q('.sk2-close').click()""")
    assert js("q('.bow-last').offsetHeight>0 && !q('.bow-apply')")
    js("show('compare')")
    assert js("q('.bow-choices [aria-pressed=true]').dataset.option") == "3"
    js("""const a=model.slots[0].nativeAttack; a.lastShot=null;
        a.comparison.options[3].reason='남은 보조 소켓이 없습니다.';
        model.slots[0].gem.name='아주 긴 이름으로 시험하는 바람과 번개의 원본 활 발사';
        push(JSON.stringify(model))""")
    assert js("q('.bow-apply').disabled && !q('.bow-readings')")
    assert "소켓" in js("q('.bow-hint.warn').textContent")
    assert js("""['.sk2-rows','.sk2-row','.bow-content','.bow-apply'].every(
        s=>q(s).scrollWidth<=q(s).clientWidth+1)""")
    assert not errors, errors


def test_after_chain_is_not_a_first_hit_penalty(preview_page):
    _, _, js, wait, _, errors = preview_page
    open_bow(preview_page, "detail")
    js("""window.pushChain=poeUpdatePanel;
        window.poeUpdatePanel=s=>{
            window.model=JSON.parse(s);
            const bow=model.slots[0].nativeAttack;
            Object.assign(bow, {chainCount: 1, afterChainDamageMult: 0.7, hitDamageMult: 1});
            pushChain(JSON.stringify(model));
        };
        poeCommand(JSON.stringify({op:'refresh'}))""")
    wait("document.querySelector('[data-sk2-table]').textContent.includes('연쇄 후 명중 피해')")
    assert js("document.querySelector('[data-sk2-table]').textContent.includes('연쇄 후 명중 피해×0.7')")
    js("model.slots[0].nativeAttack.afterChainDamageMult=1; pushChain(JSON.stringify(model))")
    assert not js("document.querySelector('[data-sk2-table]').textContent.includes('연쇄 후 명중 피해')")
    assert not errors
