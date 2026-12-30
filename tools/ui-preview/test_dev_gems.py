"""Developer-only gem cards and runtime payloads in the existing panel preview."""

import json


NEW_GEMS = (
    "gem.FreezingMark",
    "gem.Snipe",
    "gem.Engage",
    "gem.Eviscerate",
    "gem.Sandblast",
    "gem.FrostBomb",
    "gem.ElementalWeakness",
    "gem.WindDancer",
    "gem.GhostDance",
    "gem.InfernalCry",
    "gem.WhispersOfTheDamned",
    "sup.MagnifiedArea2",
    "sup.ProlongedDuration2",
    "sup.CooldownRecovery2",
    "sup.RapidAttacks2",
    "sup.ElementalArmament2",
    "sup.CloseCombat2",
)


def test_development_skill_cards(preview_page):
    origin, c, js, wait, shot, errors = preview_page
    c("Emulation.setDeviceMetricsOverride", width=1280, height=720, deviceScaleFactor=1, mobile=False)
    c("Page.navigate", url=origin + "/?game=poe2&panel=skills&compare=1")
    wait("!!document.querySelector('[data-focus=\"view:detail\"]')")
    js("""window.fullGemPanel = poeUpdatePanel;
        window.poeUpdatePanel = raw => { window.gemTemplate = JSON.parse(raw); };
        poeCommand(JSON.stringify({op:"refresh"}))""")
    wait("!!window.gemTemplate?.slots[0]?.nativeAttack")
    js("""window.gemCard = (id, name, kind, buff=null, attack=null, stats={}, help="") => {
            const model = structuredClone(gemTemplate);
            const slot = model.slots[0], gem = slot.gem;
            Object.assign(gem, {gemId:"gem." + id, name, kind, level:20, help,
                runtimeKey:"9007199254740993", firesBolts:false, tags:[], socketedGems:[]});
            const native = slot.nativeAttack;
            delete native.comparison;
            delete native.lastShot;
            model.exileLevel = 91;
            Object.assign(model.stats, {str:160, dex:170, intel:120});
            if (id === "Snipe") {
                // 은신 전환에는 서서 쏘는 활 스킬이 하나 더 있다.
                model.slots[5] = {slotIndex:5, occupied:true,
                    gem:{gemId:"gem.LightningArrow",name:"번개 화살",kind:"attack_bow",level:20,
                        tags:[],socketCount:2,socketedGems:[]},
                    nativeAttack:{...native,assigned:true,resolved:false,resolvedSlot:0,candidates:2,
                        magickaCost:12,additionalProjectiles:0}};
            }
            const attackSkill = id === "Snipe" || !!attack?.sword;
            const attackHit = attackSkill || buff?.kind === "infernalCry"; // 실제 타격은 함성의 사망 폭발.
            const supports = [
                ["MagnifiedArea2","범위 확대 II","효과 범위 45% 증가",true],
                ["ProlongedDuration2","지속시간 연장 II","효과 지속시간 35% 증폭",!attackSkill],
                ["CooldownRecovery2","재사용 대기시간 회복 II","재사용 대기시간 회복 속도 40% 증가",!attackSkill],
                ["RapidAttacks2","빠른 공격 II","공격 속도 20% 증가",attackSkill],
                ["ElementalArmament2","원소 병기 II","공격의 원소 피해 25% 증폭",attackHit],
                ["CloseCombat2","근접 전투 II","거리가 가까울수록 공격 피해 최대 30% 증폭",attackHit],
            ];
            if (id === "Snipe" || buff?.kind === "whispers" || buff?.kind === "infernalCry") {
                model.inventory = supports.map(([key,label,effect,ok],i) => ({
                    gemId:"sup."+key,name:label,kind:"support",help:effect,effect,level:1,
                    uniqueId:620+i,tracked:false,count:1,socketCount:0,socketedCount:0,
                    slotChecks:[{slot:0,ok,reason:!ok && (attackHit ? "이 스킬에는 적용되지 않습니다." : "공격에만 붙습니다.")}]
                }));
            }
            delete slot.meta;
            delete slot.nativeAttack;
            delete slot.buff;
            if (attack) slot.nativeAttack = {...(attack.sword ? {} : native), assigned:true, resolved:true,
                resolvedSlot:0, weaponMismatch:false, hooksMissing:false, resourceKnown:true, ...attack};
            if (buff) slot.buff = {active:true, ...buff};
            Object.assign(slot, {reservable:kind === "aura", powerSlot:kind === "power",
                computed:{manaCost:12, avgDamage:144, critPct:5, requirementMet:true, ...stats}});
            fullGemPanel(JSON.stringify(model));
            gemView("detail");
        };
        window.gemView = view => document.querySelector('[data-focus="view:' + view + '"]').click();
        window.gemFigures = () => Object.fromEntries(Array.from(document.querySelector("[data-sk2-table]").children,
            row => [row.children[0].textContent, row.children[1].textContent]));
        window.gemStatus = () => { gemView("sockets");
            const text = document.querySelector("[data-sk2-status]").textContent; gemView("detail"); return text; };
        window.sendGem = update => poeUpdateSkillRuntime(JSON.stringify({slots:[{slotIndex:0,...update}]}));
        window.gemCheck = () => !/undefined|NaN|\\[object Object\\]/.test(document.querySelector("#tab-panel-skills2").textContent);
    """)
    js("window.newGems = " + json.dumps(NEW_GEMS))
    assert js("newGems.every(id => poeGemArt.has(id))")
    assert js("new Set(newGems.map(gemId => poeGemArt.draw({gemId}, 'spell').outerHTML)).size") == 17
    js("""gemCard("Snipe","저격","attack_bow",null,
        {input:"bowRelease",snipe:true,sneakSnipe:true,assigned:false,candidates:2,additionalProjectiles:0,magickaCost:18,minDrawSec:0.3,perfectSec:0.3}, {},
        "활을 완전히 당긴 직후 화살을 놓으면 명중 지점에서 폭발합니다.")""")
    assert "은신 중 저격" in js("gemStatus()")
    data = js("gemFigures()")
    assert data["최소 당김"] == "0.3초" and data["초당 매지카"] == "18"
    assert "0.3초" in data["정시 발사"] and "발사당 매지카" not in data and "탄약" not in data
    assert js("gemCheck()")
    assert "은신할 때는 이 칸의 저격" in js("document.querySelector('.sk2-detail').textContent")
    assert "번개 화살" in js("document.querySelector('#tab-panel-skills2').textContent")
    shot("dev-snipe.png")
    js("""sendGem({bow:{snipe:true, resolved:false}})""")
    assert "은신하고" in js("gemStatus()")
    js("""sendGem({bow:{snipe:true, resolved:true, insufficientMagicka:true}})""")
    assert "부족" in js("gemStatus()")
    for gem, name, action in (("Engage", "교전", "normalAttack"), ("Eviscerate", "내장 적출", "powerAttack")):
        js(f'gemCard("{gem}","{name}","attack_melee",null,{{input:"{action}",sword:true,weaponMismatch:true}})')
        assert "한손검 또는 양손검" in js("gemStatus()")
        assert js("gemFigures()")["피해"] == "144" and js("gemCheck()")
    js('gemCard("GhostDance","혼의 춤","aura",{kind:"ghostDance",stages:2,maxStages:3,nextRecoverySec:0.8},null,{spiritCost:30})')
    assert js("gemFigures()")["유령 연막"] == "2 / 3"
    js("""sendGem({gemId:"gem.WindDancer", buff:{kind:"windDancer",active:true,stages:3,maxStages:3}});
        sendGem({gemId:"gem.GhostDance",runtimeKey:"9007199254740992",
            buff:{kind:"ghostDance",active:true,stages:0,maxStages:3}})""")
    assert js("gemFigures()")["유령 연막"] == "2 / 3"
    js("""sendGem({gemId:"gem.GhostDance",runtimeKey:"9007199254740993",
        buff:{kind:"ghostDance",active:true,stages:3,maxStages:3,recoveries:2}})""")
    data = js("gemFigures()")
    assert data["유령 연막"] == "3 / 3" and "다음 충전" not in data and data["연막 소모"] == "2번"
    js('gemCard("WindDancer","바람의 무희","aura",{kind:"windDancer",stages:1,maxStages:3,bursts:2},null,{spiritCost:30})')
    assert js("gemFigures()")["반격"] == "2번"
    js('gemCard("FreezingMark","동결의 징표","power",{kind:"mark",count:1,seconds:8})')
    assert js("gemFigures()")["징표"] == "1명 · 8초"
    js('sendGem({buff:{kind:"mark",coldSeconds:4,coldGainPct:20,count:0}})')
    assert js("gemFigures()")["추가 냉기 피해"] == "+20% · 4초"
    js('gemCard("Sandblast","모래돌풍","power",{kind:"sandblast",seconds:1.7},null,{glory:80,gloryCost:100,gloryCapacity:100})')
    assert js("gemFigures()")["모래 원반"] == "1.7초"
    js('sendGem({glory:{glory:100},buff:{active:true,kind:"sandblast",seconds:0}})')
    data = js("gemFigures()")
    assert data["영광"] == "100/100" and "모래 원반" not in data
    for label, gem, name, key in (("폭발 표식", "InfernalCry", "지옥불 함성", "infernalCry"),
                                  ("연결된 적", "WhispersOfTheDamned", "저주받은 자의 속삭임", "whispers")):
        cooldown = 8 if key == "infernalCry" else 6
        help_ko = ("다음 근접 공격에 화염 피해를 더합니다. 표식이 있는 적이 죽으면 폭발합니다."
                   if key == "infernalCry" else "다음 공격에 카오스 피해를 더합니다. 연결된 적들은 받은 카오스 피해 일부를 공유합니다.")
        js(f'gemCard("{gem}","{name}","power",{{kind:"{key}",count:3,seconds:4,remaining:2}},null,'
           f'{{manaCost:85,cooldownSec:{cooldown}}},"{help_ko}")')
        assert "함성 · 파워" in js("document.querySelector('.sk2-board-title small').textContent")
        data = js("gemFigures()")
        assert data["강화 공격"] == "2회" and data[label] == "3명 · 최대 4초" and data["재사용 대기"] == f"{cooldown}초"
        assert js("gemCheck()")
        assert data["마나"] == "85"
        note = "이 스킬에는 적용되지 않습니다." if key == "infernalCry" else "공격에만 붙습니다."
        assert note in js("document.querySelector('#tab-panel-skills2').textContent")
    shot("dev-whispers.png")
    js('gemCard("FrostBomb","서리 폭탄","spell",null,null,{areaMult:1.2})')
    assert js("gemFigures()")["반경"] == "×1.2" and js("gemFigures()")["피해"] == "144"
    assert "이전 폭탄이 사라집니다" in js("document.querySelector('.sk2-detail').textContent")
    js('gemCard("ElementalWeakness","원소 약화","spell",null,null,{areaMult:1.1})')
    data = js("gemFigures()")
    assert data["반경"] == "×1.1" and "피해" not in data and "치명타" not in data
    assert js("gemCheck()") and not errors
