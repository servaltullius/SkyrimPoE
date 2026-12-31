"""Developer-only gem cards and runtime payloads in the existing panel preview."""

import json
from pathlib import Path
from runpy import run_path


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
    js("""window.gemCard = (id, name, kind, buff=null, attack=null, stats={}, help="", extra={}) => {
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
            const dagger = id === "ShadowAssault";
            if (kind === "nativeAttack") gem.gemId = "attack:" + id;
            if (extra.echoSupport) gem.socketedGems = [{
                gemId:"sup.AncestralCall2",name:"선대의 부름 II",kind:"support",level:1,uniqueId:921,
                help:"3초마다 타격 스킬을 선대의 힘으로 강화합니다.",effect:"3초마다 타격 강화"
            }];
            const attackSkill = id === "Snipe" || dagger || !!attack?.sword;
            const attackHit = attackSkill || buff?.kind === "infernalCry"; // 실제 타격은 함성의 사망 폭발.
            const supports = [
                ["MagnifiedArea2","범위 확대 II","효과 범위 45% 증가",true],
                ["ProlongedDuration2","지속시간 연장 II","효과 지속시간 35% 증폭",!attackSkill],
                ["CooldownRecovery2","재사용 대기시간 회복 II","재사용 대기시간 회복 속도 40% 증가",!attackSkill],
                ["RapidAttacks2","빠른 공격 II","공격 속도 20% 증가",attackSkill],
                ["ElementalArmament2","원소 병기 II","공격의 원소 피해 25% 증폭",attackHit],
                ["CloseCombat2","근접 전투 II","거리가 가까울수록 공격 피해 최대 30% 증폭",attackHit],
            ];
            if (dagger || id === "Shroud" || id === "Snipe" || buff?.kind === "whispers" || buff?.kind === "infernalCry") {
                // Match the three verified area/duration/cooldown supports for Shroud.
                const offered = id === "Shroud" ? supports.slice(0,3) : dagger ? [
                    ["Rage3","격노 III","근접 명중 시 격노 5 획득",true],
                    ...supports.slice(3),
                ] : supports;
                model.inventory = offered.map(([key,label,effect,ok],i) => ({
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
                computed:{manaCost:12, avgDamage:144, critPct:5, requirementMet:true, ...stats}, ...extra});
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
    js('gemCard("Despair","절망","spell",null,null,{manaCost:60})')
    data = js("gemFigures()")
    assert "피해" not in data and "치명타" not in data and data["마나"] == "60"
    for source, label in (("mana", "마나"), ("life", "생명력")):
        js(f'gemCard("ManaTempest","마나 폭풍","spell",null,null,{{manaCost:0,{source}PctPerSecond:0.6}})')
        data = js("gemFigures()")
        assert data[f"초당 최대 {label}"] == "0.6%" and "마나" not in data and "피해" not in data

    js('gemCard("Shroud","연막","power",null,null,{manaCost:81,cooldownSec:9})')
    js("""sendGem({skillState:{hidden:true,shades:2,darkness:3,detection:76,shadeTime:3.8}})""")
    data = js("gemFigures()")
    assert data["은신"] == "유지 중" and data["음영"] == "2개" and data["발각 진행도"] == "76%" and data["어둠"] == "3"
    assert data["마지막 음영 소멸"] == "3.8초 후"
    assert data["마나"] == "81"
    assert "관통 I" not in js("document.querySelector('#tab-panel-skills2').innerText")
    shot("dev-shroud.png")
    js("""sendGem({skillState:{hidden:true,shades:2,darkness:3,detection:76,shadeTime:1,shadePaused:true,eclipse:false}})""")
    assert js("gemFigures()")["마지막 음영 소멸"] == "일식 종료 1초 후"
    js("""sendGem({runtimeKey:"9007199254740992",skillState:{hidden:false,shades:0}})""")
    assert js("gemFigures()")["은신"] == "유지 중"
    js("""sendGem({runtimeKey:"9007199254740993",skillState:{hidden:false,shades:0,darkness:0}})""")
    assert "발각 진행도" not in js("gemFigures()") and js("gemFigures()")["은신"] == "해제"
    # A strike can have its own timer and a support timer on the same slot.
    js("""gemCard("ShadowAssault","그림자 공격","power",null,null,{manaCost:37.2},"",{echoSupport:true});
        window.daggerState = {hidden:true,shades:2,darkness:3,detection:76,shadeTime:3.8};
        sendGem({runtimeKey:"9007199254740993",skillState:{...daggerState,strikeWait:1.2,strikeInterval:3}})""")
    data = js("gemFigures()")
    assert data["은신"] == "유지 중" and data["발각 진행도"] == "76%" and data["음영"] == "2개"
    assert data["선대 메아리"] == "1.2초 대기" and data["타격"] == "3초마다 2회 · 각 50%"
    assert js("gemCheck()")
    js("""window.echoLine = () => {
        const note = document.querySelector('[data-sk2-note="0"]');
        return [note.textContent, note.scrollWidth <= note.clientWidth];
    }""")
    assert js("echoLine()") == ["은신 · 음영 2 · 선대 1.2초", True]
    assert js("document.querySelector('.sk2-row .sk2-dots').title") == "소켓 1 / 2"
    shot("dev-dagger-echo.png")
    js("""sendGem({runtimeKey:"9007199254740992",skillState:{...daggerState,strikeWait:0,strikeInterval:3}})""")
    assert js("gemFigures()")["선대 메아리"] == "1.2초 대기"
    js("""sendGem({runtimeKey:"9007199254740993",skillState:{...daggerState,strikeWait:0,strikeInterval:3}})""")
    assert js("gemFigures()")["선대 메아리"] == "준비됨"
    assert js("echoLine()") == ["은신 · 음영 2 · 선대 준비", True]
    js("""sendGem({skillState:{...daggerState,hidden:false,shades:0,strikeWait:0,strikeInterval:3}})""")
    assert js("echoLine()") == ["선대 준비", True]
    js("""gemCard("ShadowAssault","그림자 공격","power",null,null,{manaCost:31});
        sendGem({skillState:daggerState})""")
    assert js("document.querySelector('.sk2-row .sk2-dots').title") == "소켓 0 / 2"
    data = js("gemFigures()")
    assert data["음영"] == "2개" and "선대 메아리" not in data and "타격" not in data
    js("""sendGem({runtimeKey:"9007199254740993",skillState:{...daggerState,strikeWait:0,strikeInterval:3}})""")
    assert "선대 메아리" not in js("gemFigures()")
    assert "선대" not in js("echoLine()")[0]
    js("""gemCard("ArmourBreaker","방어구 파괴자","power",null,null,{},"",{echoSupport:true});
        sendGem({skillState:{strikeWait:0,strikeInterval:3}})""")
    data = js("gemFigures()")
    assert data["선대 메아리"] == "준비됨" and "음영" not in data
    js("""window.baseStrike = active => gemCard("MeleeStrike","일반 공격","nativeAttack",null,
        {input:"normalAttack",hitDamageMult:1,ancestralStrikeIntervalSec:active?3:0},{},"",
        {echoSupport:active,skillState:active?{strikeWait:2.8,strikeInterval:3}:null});
        baseStrike(true)""")
    data = js("gemFigures()")
    assert data["선대 메아리"] == "2.8초 대기" and data["타격"] == "3초마다 2회 · 각 50%"
    assert js("""document.querySelector('[data-sk2-table]').innerText.split("선대 메아리").length""") == 2
    js("""sendGem({gemId:"attack:MeleeStrike",skillState:{strikeWait:0,strikeInterval:3}})""")
    assert js("gemFigures()")["선대 메아리"] == "준비됨"
    js("""baseStrike(false); sendGem({gemId:"attack:MeleeStrike",skillState:{strikeWait:1,strikeInterval:3}})""")
    assert "선대 메아리" not in js("gemFigures()")
    assert js("gemCheck()")
    for key, name in [("Eclipse", "일식"), ("WhirlingBlades", "칼날 선회")]:
        js(f'gemCard("{key}","{name}","power")')
        js("""sendGem({skillState:{hidden:false,shades:1,darkness:8,shadeTime:1,shadePaused:true,eclipse:true,drainIn:2}})""")
        assert js("gemFigures()")["마지막 음영 소멸"] == "일식 종료 1초 후"
        js("""sendGem({skillState:{hidden:false,shades:1,darkness:0,shadeTime:0.8,shadePaused:false,eclipse:false}})""")
        assert js("gemFigures()")["마지막 음영 소멸"] == "0.8초 후"
    js("""gemCard("ScavengedPlating","주운 판금","aura",null,null,{spiritCost:30},"",
        {auraActive:true, auraRequested:true, skillState:{plating:5,maximum:10,defence:1.2,thorns:267.5}})""")
    data = js("gemFigures()")
    assert data["방어구 조각"] == "5 / 10" and data["방어도"] == "×1.2" and data["추가 물리 가시 평균"] == "267.5"
    js("""window.showDrops = (blood, on) => {
        gemTemplate.stats.bloodMagic = blood;
        gemCard("ManaRemnants","마나 잔류물","aura",null,null,{spiritCost:30},"마나가 281 회복됩니다.",
            {auraActive:on,auraRequested:on,skillState:{drops:2,overflow:44}});
    }; showDrops(true,false)""")
    assert js("gemFigures()")["피의 마법"] == "습득만 가능 · 마나 회복 없음"
    assert "습득 효과" in js("document.querySelector('.sk2-detail').textContent")
    assert "281" not in js("document.querySelector('.sk2-detail').textContent")
    js("showDrops(true,true)")
    data = js("gemFigures()")
    assert data["잔류물"] == "2개" and "초과 매지카" not in data
    js("gemView('sockets')")
    assert "습득 효과" in js("document.querySelector('.sk2-board-help').textContent")
    js("showDrops(false,true)")
    data = js("gemFigures()")
    assert data["잔류물"] == "2개" and data["초과 매지카"] == "44" and "피의 마법" not in data
    assert "마나가 281 회복" in js("document.querySelector('.sk2-detail').textContent")
    js("""gemCard("Convalescence","요양","aura",null,null,{spiritCost:30,manaCost:20,cooldownSec:30},"",
        {powerSlot:true,auraActive:true,skillState:{recovering:true,cooldown:0}})""")
    data = js("gemFigures()")
    assert data["보호막"] == "재충전 중" and data["명령 마나"] == "20" and data["재사용 대기"] == "30초"
    js("""sendGem({skillState:{recovering:false,cooldown:29.9}})""")
    assert js("gemFigures()")["보호막"] == "29.9초 대기"
    for key, name, field in (("OilGrenade", "기름 유탄", "남은 유탄"), ("IncendiaryShot", "소이 사격", "장전한 볼트")):
        js(f"""gemCard("{key}","{name}","attack_bow",null,{{input:"bowRelease",insufficientHealth:false,
             insufficientMagicka:false}},{{}},"",{{skillState:{{known:true,loaded:0,capacity:3,remaining:2.3}}}})""")
        assert "평범한 볼트" in js("gemStatus()") and js("gemFigures()")[field] == "0 / 3"
        js("sendGem({skillState:{known:true,loaded:1,capacity:3,remaining:0}})")
        assert "평범한 볼트" not in js("gemStatus()") and js("gemFigures()")[field] == "1 / 3"
    for continuous in ("true", "false"):
        js(f"""gemCard("Fire","화염","nativeSpell",null,null,{{}},"",
            {{nativeComputed:{{damageMult:1,critPct:5,manaCostMult:1,manaCostFloor:true,continuousCost:{continuous}}}}})""")
        figures = js("gemFigures()")
        assert figures["마나 비용"] == "×1"
        assert figures["비용 제한"] == ("원래 초당 비용 유지" if continuous == "true" else "기본 비용까지 감소")
    assert js("gemCheck()") and not errors


def test_popular_gem_art_and_labels(preview_page):
    """Check the 64 additions against the catalogue, including the 75 previously playable identities."""
    origin, c, js, wait, _, errors = preview_page
    root = Path(__file__).resolve().parents[2]
    catalog = run_path(str(root / "tools/compiler/popular_catalog_game10.py"))["CATALOG"]
    release = json.loads((root / "data/packs/gen1/gems.json").read_bytes())["gems"]
    previous = [item["contentId"] for item in release.values() if item["ready"]]
    previous.extend(("gem.HailstormRounds", "gem.RainOfArrows", "gem.SiphonElements", "gem.Snap",
                     "gem.WarBanner", "gem.SnipersMark", "gem.SoulOffering", "gem.FragmentationRounds"))
    previous.extend(NEW_GEMS)
    assert len(previous) == 75 and len(catalog) == 64
    assert len(set(previous) | set(catalog)) == 139
    kinds = {"S3": "spell", "S7": "attack_bow", "S8": "aura", "S9": "herald",
             "S10": "trigger", "S11": "support", "S13": "power"}
    cards = [{"gemId": key, "name": entry.korean, "nameEn": entry.name, "kind": kinds[entry.shape]}
             for key, entry in catalog.items()]
    c("Page.navigate", url=origin + "/?game=poe2&panel=skills&held=1")
    wait("!!document.querySelector('[data-focus=\"source:linked\"]')")
    js("window.gemCards = " + json.dumps(cards))
    js("window.previousSkills = " + json.dumps(previous))
    js("""window.allSkills = [...previousSkills, ...gemCards.map(g => g.gemId)];
        window.artOf = (gem, tone='spell') => poeGemArt.draw(gem, tone).outerHTML;""")
    assert js("allSkills.every(id => poeGemArt.has(id))")
    # 1.0 merges the three historical elemental penetration IDs. No other pair shares art.
    assert js("""(() => {
        const groups = new Map();
        for (const gemId of allSkills) {
            const art = artOf({gemId});
            if (!groups.has(art)) groups.set(art, []);
            groups.get(art).push(gemId);
        }
        return [...groups.values()].filter(ids => ids.length > 1).map(ids => ids.sort());
    })()""") == [["sup.ColdPenetration", "sup.FirePenetration1", "sup.LightningPenetration"]]
    assert js("""gemCards.every(({gemId,name,nameEn}) => [ {contentId:gemId}, {nameKo:name},
        {name}, {nameEn}, {name:nameEn} ].every(gem => artOf(gem) === artOf({gemId})))""")
    assert js("""[['Fire','화염'],['Cold','냉기'],['Lightning','번개']].every(([tag,ko]) => {
        const native = tags => artOf({name:'급습',tags},'native');
        return native([ko]) === native(tag) && native(tag.toLowerCase()) === native([ko]) && native(tag) !== native([]);
    })""")
    # Inject only the fixture data, leaving the actual list / socket / label renderers in place.
    js("""window.renderGemPanel = poeUpdatePanel;
        window.poeUpdatePanel = raw => { window.gemFixture = JSON.parse(raw); };
        poeCommand(JSON.stringify({op:'refresh'}));""")
    assert js(r"""gemCards.filter(card => {
        const model = structuredClone(gemFixture);
        const child = card.kind === 'support';
        const slot = model.slots[0];
        // The fixture starts on a reservation slot. Supply the calculated attack fields
        // the game includes for damaging spells instead of carrying over only spiritCost.
        Object.assign(slot.computed, {avgDamage:144, critPct:5, manaCost:12, lifeCost:0});
        const gem = {...card, socketedGems:[], socketCount:child ? 0 : 2, level:1,
            firesBolts:['gem.OilGrenade','gem.IncendiaryShot'].includes(card.gemId)};
        if (child) slot.gem.socketedGems.push(gem);
        else slot.gem = gem;
        slot.powerSlot = card.kind === 'power';
        slot.reservable = ['herald','trigger','aura'].includes(slot.gem.kind);
        renderGemPanel(JSON.stringify(model));
        const node = document.querySelector(child ? '.sk2-node-name' : '.sk2-board-title');
        const content = document.querySelector('#tab-panel-skills2').textContent;
        return !node?.textContent.includes(card.name) || /undefined|NaN|\[object Object\]/.test(content) ||
            (card.kind === 'power' && !node?.textContent.includes("파워"));
    }).map(card => card.gemId)""") == []
    assert not errors


def test_held_skill_inventory(preview_page):
    """Drive the actual picker, socket and inventory transitions, including a denied direct command."""
    origin, c, js, wait, shot, errors = preview_page
    c("Emulation.setDeviceMetricsOverride", width=1280, height=720, deviceScaleFactor=1, mobile=False)
    c("Page.navigate", url=origin + "/?game=poe2&panel=skills&held=1")
    wait("!!document.querySelector('[data-focus=\"source:linked\"]')")
    js("""window.showHeld = poeUpdatePanel;
        window.poeUpdatePanel = raw => { window.held = JSON.parse(raw); showHeld(raw); };
        window.realToast = poeToast;
        window.poeToast = raw => { window.lastHeld = JSON.parse(raw); realToast(raw); };
        window.control = key => document.querySelector('[data-focus="' + key + '"]');
        window.pickSource = () => document.querySelector('.sk2-tab[aria-pressed=true]')?.dataset.focus;
        window.choices = () => [...document.querySelectorAll('.sk2-pick')];
        window.choice = (name, nested=false) => choices().find(row =>
            row.querySelector('strong').textContent === name &&
            Boolean(row.querySelector('.sk2-pick-tag')?.textContent.includes('소켓 1/2')) === nested);
        window.openChoice = (name, nested=false) => {
            const row = choice(name,nested);
            for (const step of [-1,1]) {
                const btn = control('page:' + step);
                for (let left=choices().length; left && row.classList.contains('hidden') && !btn.disabled; left--) btn.click();
            }
            if (!row.offsetHeight) throw Error('Invisible gem ' + name);
            row.click();
        };
        window.contents = slot => held.slots[slot].gem.socketedGems.map(c => c.gemId);
        window.trySocket = (slot,item) => {
            poeCommand(JSON.stringify({op:'socket',slot,gemId:item.gemId,uniqueId:item.uniqueId,spellIdx:-1}));
            return lastHeld.ok;
        };
        poeCommand(JSON.stringify({op:"refresh"}));""")
    assert js("control('row:2').innerText.includes('마나 52')")
    assert not js("/undefined|NaN/.test(document.querySelector('#tab-panel-skills2').textContent)")
    js("""window.setHeld = i => {
        poeCommand(JSON.stringify({op:'toggleAura',slot:i}));
        return lastHeld.ok;
    }""")
    for i, (label, blocked, alternate, key) in enumerate((
        ("저주", "절망", "원소 약화", "gem.Despair"),
        ("공격", "가스 화살", "소이 사격", "gem.GasArrow"),
        ("징표", "동결의 징표", "저격수의 징표", "gem.FreezingMark"),
    )):
        js(f"control('row:{i}').click()")
        assert js("pickSource()") == "source:linked"
        if i == 2:
            js("control('source:gems').click()")
            assert js("choice('지속시간 연장 II').getAttribute('aria-disabled')") != "true"
            js("control('source:linked').click()")
        assert js("control('source:linked').textContent") == "담을 " + label + "3"
        assert js("!control('source:nativeSpells') && !control('filter')")
        assert sorted(js("choices().map(r => r.querySelector('strong').textContent)")) == sorted((blocked, blocked, alternate))
        assert "보조를 먼저 빼세요" in js(f"choice('{blocked}',true).textContent")
        assert js(f"choice('{blocked}',true).getAttribute('aria-disabled')") == "true"
        js(f"openChoice('{blocked}',true)")
        assert js(f"contents({i})") == []
        js(f"window.nestedGem = held.inventory.find(x => x.gemId === '{key}' && x.socketedCount === 1)")
        assert js(f"trySocket({i},nestedGem)") is False
        assert "보조를 먼저 빼세요" in js("lastHeld.message")
        assert js(f"trySocket({i},held.inventory.find(x => x.gemId === 'gem.Spark'))") is False
        js(f"""poeCommand(JSON.stringify({{op:'bindNativeSpellInMeta',slot:{i},
            bindingId:held.nativeSpells[0].bindingId}}))""")
        assert js("lastHeld.ok") is False and js(f"contents({i})") == []
        if i < 2:
            assert js(f"held.slots[{i}].ifOn.missingLinkedSkill")
            assert js(f"control('switch:{i}').textContent") == label + " 필요"
            assert js("control('toggle').textContent") == label + " 필요"
            assert "정신력 0" not in js("control('toggle').getAttribute('aria-label')")
            assert "젬 연결 후 계산" in js("document.querySelector('#tab-panel-skills2').innerText")
            assert not js(f"setHeld({i})")
            assert "요구치를 충족한" in js("lastHeld.message")
            assert js(f"!held.slots[{i}].auraActive && held.stats.spiritReserved === 0")
        if i == 0:
            shot("dev-held-curse.png")
        # Restore the same inventory item to a free row, take its support out, then reselect it.
        js(f"""control('row:4').click(); openChoice('{blocked}',true)""")
        assert js("contents(4)") == ["sup.ProlongedDuration2"]
        js("control('socket:0').click(); control('unequip').click()")
        assert js("held.inventory.some(g => g.uniqueId === nestedGem.uniqueId && g.level === 12 && !g.socketedCount)")
        js(f"control('row:{i}').click()")
        js(f"""window.corrected = choices().find(r => r.querySelector('strong').textContent === '{blocked}'
            && r.dataset.focus.startsWith('pick:{key}|12|')); corrected.click()""")
        assert js(f"contents({i})") == [key]
        if i < 2:
            assert js("control('toggle').textContent") == "켜기 · 정신력 60"
            assert "젬 연결 후 계산" not in js("document.querySelector('.sk2-ring').innerText")
        assert js(f"held.slots[{i}].gem.socketedGems[0].uniqueId === nestedGem.uniqueId")
        assert js("pickSource()") == "source:gems"
        js("control('source:linked').click()")
        assert js("choices().every(r => r.getAttribute('aria-disabled') === 'true' && r.textContent.includes('먼저 빼세요'))")
        assert js(f"trySocket({i},held.inventory.find(x => x.name === '{alternate}'))") is False
        js("control('source:gems').click()")
        if i == 0:
            assert js("choice('지속시간 연장 II').getAttribute('aria-disabled')") == "true"
            assert js("choice('범위 확대 I').getAttribute('aria-disabled')") != "true"
        if i == 1:
            assert js("choice('관통 I').getAttribute('aria-disabled')") == "true"
            js("openChoice('관통 I')")
            assert js("contents(1)") == [key]
            js("openChoice('범위 확대 I')")
            assert js("contents(1)") == [key, "sup.MagnifiedArea1"]
            shot("dev-held-mirage.png")
            js("control('socket:1').click()")
        if i == 2:
            assert "파워" in js("document.querySelector('.sk2-board-title small').textContent")
            assert "마나 비용 49" in js("document.querySelector('.sk2-ring').textContent")
            js("openChoice('지속시간 연장 II')")
            assert js("contents(2)") == [key, "sup.ProlongedDuration2"]
            assert "마나 비용 58" in js("document.querySelector('.sk2-ring').textContent")
            assert js("control('row:2').innerText.includes('마나 52')")
            shot("dev-held-pounce.png")
            js("control('socket:0').click()")
            assert "적용 대상 없음" not in js("document.querySelector('.sk2-ring').textContent")
            assert js("control('row:2').innerText.includes('마나 62')")
            js("openChoice('저격수의 징표')")
            assert "마나 비용 21" in js("document.querySelector('.sk2-ring').textContent")
            assert "적용 대상 없음" not in js("document.querySelector('.sk2-ring').textContent")
            js("control('socket:0').click()")
            assert "마나 비용 18" in js("document.querySelector('.sk2-ring').textContent")
            # Reselect the skill after the previous action's confirmation.
            js("control('row:3').click(); control('row:2').click()")
            js("""const snapshot = structuredClone(held);
                const linked = snapshot.slots[2].gem.socketedGems[0];
                delete linked.computed;
                linked.reason = "징표 요구치 미달";
                showHeld(JSON.stringify(snapshot));""")
            assert "징표 요구치 미달" in js("document.querySelector('.sk2-ring').textContent")
            assert "급습만 사용하고 징표는 걸지 않습니다" in js("document.querySelector('#tab-panel-skills2').textContent")
            js("poeCommand(JSON.stringify({op:'refresh'}))")
        js("control('socket:0').click()")
        assert js("pickSource()") == "source:linked"
        js(f"openChoice('{alternate}')")
        assert js(f"held.slots[{i}].gem.socketedGems[0].name") == alternate
        js("control('socket:0').click()")
        assert js("pickSource()") == "source:linked"
        if i < 2:
            js(f"openChoice('{alternate}')")
    assert js("held.slots[1].ifOn.weaponBlocked && !setHeld(1)")
    assert "석궁 필요" in js("control('switch:1').textContent")
    assert "소이 사격" in js("control('switch:1').title")
    js("control('row:1').click(); control('socket:0').click(); openChoice('가스 화살')")
    # Two filled parents require 120, the scene has 100. Pulling the held child frees the
    # effective reservation immediately. Retain the request so re-inserting it can reactivate.
    assert js("setHeld(1) && held.slots[1].auraActive && held.stats.spiritReserved === 60")
    # Native quotes use Skyrim resources, including the minimum channel for an automated Snipe.
    js("""window.showShotCost = (magicka, health, active=true) => {
        const snapshot = structuredClone(held);
        snapshot.slots[1].auraActive = active;
        snapshot.slots[1].gem.socketedGems[0].shotCost = {magicka, health};
        showHeld(JSON.stringify(snapshot));
        return document.querySelector('.sk2-ring').textContent;
    }""")
    assert "발사당 매지카 1.58" in js("showShotCost(1.58,0)")
    shot("dev-held-cost.png")
    assert "발사당 생명력 7" in js("showShotCost(0,7)")
    assert "발사당 매지카 2 · 생명력 1.34" in js("showShotCost(2,1.342)")
    assert "발사 비용 없음" in js("showShotCost(0,0)")
    assert "발사당" not in js("showShotCost(0,7,false)")
    assert "발사당" not in js("showShotCost(null,null)")
    js("poeCommand(JSON.stringify({op:'refresh'}))")
    assert not js("setHeld(0)")
    assert "정신력이 부족" in js("lastHeld.message")
    assert js("!held.slots[0].auraRequested && held.slots[1].auraActive")
    js("control('row:1').click(); control('socket:0').click()")
    assert js("held.slots[1].auraRequested && !held.slots[1].auraActive && held.stats.spiritReserved === 0")
    assert js("control('switch:1').title.includes('취소')")
    assert js("control('switch:1').textContent") == "켜기 취소"
    assert js("control('toggle').textContent") == "켜기 취소"
    assert "자동으로 켜집니다" in js("document.querySelector('#tab-panel-skills2').innerText")
    assert "가스 화살을 뺐습니다" in js("document.querySelector('[data-sk2-status]').innerText")
    js("control('row:2').click(); control('row:1').click()")
    assert "공격을 담고 무기와 정신력 조건을 맞추면 자동으로 켜집니다" in js("document.querySelector('[data-sk2-status]').innerText")
    assert js("""(() => {
        const label = control('row:1').querySelector('.sk2-sub');
        return label.innerText === "자동 켜기 대기" && label.scrollWidth <= label.clientWidth + 1;
    })()""")
    shot("dev-held-resume.png")
    js("control('row:1').click(); control('source:linked').click(); openChoice('가스 화살')")
    assert js("held.slots[1].auraActive && held.stats.spiritReserved === 60")
    # Cancel a pending request using the actual centre switch; inserting the attack now leaves the aura off.
    js("control('row:1').click(); control('socket:0').click(); control('toggle').click()")
    assert js("!held.slots[1].auraRequested && held.stats.spiritReserved === 0")
    assert js("control('switch:1').textContent") == "공격 필요"
    js("control('row:1').click(); control('source:linked').click(); openChoice('가스 화살')")
    assert js("!held.slots[1].auraActive && held.stats.spiritReserved === 0")
    assert js("setHeld(1) && setHeld(1) && setHeld(0) && held.stats.spiritReserved === 60")
    assert js("held.slots[0].auraActive && !held.slots[1].auraActive")
    # Refill the earlier curse while two later requests are active. The affordable
    # last slot cannot skip a displaced earlier slot (60 + 60 + 20, budget 100).
    js("control('row:0').click(); control('socket:0').click()")
    assert js("held.slots[0].auraRequested && held.stats.spiritReserved === 0")
    assert js("setHeld(1) && setHeld(3) && held.stats.spiritReserved === 80")
    js("control('row:0').click(); control('source:linked').click(); openChoice('원소 약화')")
    assert js("held.slots[0].auraActive && held.stats.spiritReserved === 60")
    assert js("[1,3].every(i => held.slots[i].auraRequested && !held.slots[i].auraActive)")
    assert js("setHeld(1) && held.slots[3].auraActive && held.stats.spiritReserved === 80")
    assert not js("/undefined|NaN/.test(document.querySelector('#tab-panel-skills2').textContent)")
    js("control('row:3').click()")
    assert js("pickSource()") == "source:nativeSpells"
    assert js("!!control('filter') && !control('source:linked')")
    assert not errors
