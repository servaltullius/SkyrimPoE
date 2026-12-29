"""회오리바람의 초당 비용과 일반 스킬의 1회 비용 표시를 구분한다."""


def test_channel_resource_cost(preview_page):
    origin, c, js, wait, _, errors = preview_page
    c("Emulation.setDeviceMetricsOverride", width=1280, height=720, deviceScaleFactor=1, mobile=False)
    c("Page.navigate", url=origin + "/?game=poe2&panel=skills")
    wait("typeof window.poeUpdatePanel==='function' && !!document.querySelector('.sk2-rows').children.length")
    js("""window.pushCost=poeUpdatePanel;
        window.poeUpdatePanel=s=>{
            window.model=JSON.parse(s);
            model.slots[0]=structuredClone(model.slots[4]);
            model.slots[0].slotIndex=0;
            model.slots[0].gem.socketedGems=[];
            Object.assign(model.slots[0].gem, {name:'회오리바람', gemId:'gem.Cyclone', level:1});
            window.pay=(manaCost,lifeCost,costPerSecond=true)=>{
                Object.assign(model.slots[0].computed,{manaCost,lifeCost,costPerSecond});
                pushCost(JSON.stringify(model));
            };
            pay(7.3,0);
        };
        poeCommand(JSON.stringify({op:'refresh'}))""")
    wait("document.querySelector('.sk2-row').textContent.includes('초당 마나 7.3')")
    js("""document.querySelector('.sk2-name').click();
        window.figures=()=>Object.fromEntries(Array.from(document.querySelectorAll('.sk2-figure'),
            f=>[f.children[0].textContent,f.children[1].textContent]))""")
    for mana, life, costs in [(7.3, 0, {"초당 마나": "7.3"}), (0, 7.3, {"초당 생명력": "7.3"}),
                              (4, 3.3, {"초당 마나": "4", "초당 생명력": "3.3"})]:
        js(f"pay({mana},{life})")
        shown = js("figures()")
        assert {k: v for k, v in shown.items() if "마나" in k or "생명" in k} == costs
    js("pay(9,0,false)")
    assert js("figures()['마나']") == "9"
    assert "초당" not in js("document.querySelector('#tab-panel-skills2').textContent")
    assert not errors
