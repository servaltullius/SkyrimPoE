"""The equipped Hailstorm Rounds card reads both native panel payloads."""


def test_hailstorm_equipped_panel_and_runtime_updates(preview_page):
    origin, c, js, wait, _, errors = preview_page
    c("Emulation.setDeviceMetricsOverride", width=1280, height=720, deviceScaleFactor=1, mobile=False)
    c("Page.navigate", url=origin + "/?game=poe2&panel=skills&compare=1")
    wait("!!document.querySelector('[data-bow-details]')")
    js("""window.fullHailPanel = poeUpdatePanel;
        window.hailRuntime = bow => poeUpdateSkillRuntime(JSON.stringify({slots:[{slotIndex:0,bow}]}));
        window.hailPairs = () => {
            const nodes = [...document.querySelector('[data-bow-details="0"]').children];
            return Object.fromEntries(nodes.filter((_, i) => i % 2 === 0)
                .map((key, i) => [key.textContent, nodes[i * 2 + 1].textContent]));
        };
        window.poeUpdatePanel = raw => {
            window.ordinaryBow = JSON.parse(raw);
            const model = structuredClone(ordinaryBow);
            const {gem, nativeAttack} = model.slots[0];
            Object.assign(gem, {gemId:"gem.HailstormRounds",firesBolts:true,name:"우박폭풍 탄환",kind:"attack_bow",level:20,
                help:"얼음 볼트를 최대 50발까지 비축합니다. 장전한 볼트를 한꺼번에 발사하여 대상 지역에 비처럼 쏟아붓습니다."});
            delete nativeAttack.comparison;
            Object.assign(nativeAttack, {hail:true, loadedBolts:7, capacity:50, reloadMs:320, extraRain:1,
                resolved:true, resolvedSlot:0, weaponMismatch:false, hooksMissing:false, resourceKnown:true,
                magickaCost:24, additionalProjectiles:2, pierceCount:1, chainCount:1, forkEnabled:true});
            fullHailPanel(JSON.stringify(model));
        };
        poeCommand(JSON.stringify({op:"refresh"}))""")
    wait("document.querySelector('.sk2-name')?.textContent.includes('우박폭풍 탄환')")
    wait("""document.querySelector('[data-bow-details="0"]').textContent.includes('7/50발')""")
    assert js("""document.querySelector('[data-bow-status="0"]').textContent""") == "석궁 발사에 적용 중"
    assert "undefined" not in js("document.querySelector('#sk2-side').textContent")
    assert js("document.querySelector('.sk2-row .sk2-sub').textContent.includes('석궁 공격')")
    assert js("document.querySelector('#sk2-side .sk2-sub').textContent.includes('석궁 공격')")
    assert js("""document.querySelector('[data-bow-metrics="0"]').textContent.includes('7/50발')""")
    details = js("hailPairs()")
    assert details["필요 무기"] == "석궁 · 장착 중"
    assert details["탄약"] == "7/50발"
    assert details["볼트 생성"] == "0.32초마다 1발"
    assert details["일제사격"] == "장전한 볼트 전부 발사"
    assert details["추가 비 투사체"] == "+1발"
    assert details["발사당 매지카"] == "24"
    assert {"추가 화살", "관통", "갈래", "화살 연쇄"}.isdisjoint(details)

    js("""window.hailNameNode=document.querySelector('.sk2-name');
        hailRuntime({hail:true, loadedBolts:0, capacity:51, reloadMs:600, extraRain:0});""")
    assert js("hailPairs()['탄약']") == "0/51발"
    assert js("""document.querySelector('[data-bow-status="0"]').textContent""") == "탄약 비축 중 · 평범한 볼트"
    js("hailRuntime({hail:true, resolved:false, resolvedSlot:1, loadedBolts:1})")
    assert "탄약" not in js("hailPairs()")
    js("hailRuntime({hail:true, resolved:true, resolvedSlot:0, loadedBolts:1})")
    assert js("hailPairs()['탄약']") == "1/51발"
    assert js("hailPairs()['볼트 생성']") == "0.6초마다 1발"
    assert "추가 비 투사체" not in js("hailPairs()")
    assert js("hailNameNode === document.querySelector('.sk2-name')")

    js("hailRuntime({hail:true, resolved:false, resolvedSlot:1, weaponMismatch:true, extraRain:1})")
    assert js("""document.querySelector('[data-bow-status="0"]').textContent""") == "석궁 필요"
    assert js("hailPairs()['필요 무기']") == "석궁 · 장착 필요"
    assert {"탄약", "볼트 생성", "추가 비 투사체"}.isdisjoint(js("hailPairs()"))

    js("""fullHailPanel(JSON.stringify(ordinaryBow));
        hailRuntime({hail:true, weaponMismatch:true, loadedBolts:8, capacity:51});""")
    details = js("hailPairs()")
    assert details["필요 무기"] == "활 · 장착 중"
    assert {"탄약", "볼트 생성", "일제사격", "추가 비 투사체"}.isdisjoint(details)
    js("hailRuntime({weaponMismatch:true})")
    assert js("""document.querySelector('[data-bow-status="0"]').textContent""") == "활 필요"
    assert not errors, errors
