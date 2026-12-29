// 장비 탭(장착 장비 수치·봉인 토큰 감정·화폐 제작·반지 2·허리띠·호신부) 미리보기: ?panel=gear 일 때만 켠다.
// 게임의 gen1Gear 모양과 장비 명령 응답을 흉내 내, 게임 없이 화면 흐름을 확인한다.
// 아이템 이름·수치는 예시이며 실제 팩 값과 같지 않다.
(() => {
  "use strict";

  const options = new URLSearchParams(location.search);
  if (options.get("panel") !== "gear") return;

  document.addEventListener("DOMContentLoaded", () => {
    // &gear=empty: 장비·토큰이 하나도 없는 상태, &gear=missing: 장비 자료(gen1Gear)가 아직 오지 않은 상태.
    const gearMode = options.get("gear") || "";
    // &craft=1: 세대 1 화폐 제작이 켜진 화면(P5-3). 화폐·쥬얼러 규칙은 예시이며 게임 판정과 같지 않다.
    const craftMode = options.get("craft") === "1";
    // &slots=1: 반지 2·허리띠·호신부 칸이 켜진 화면(P5-4, 화폐 제작도 함께 켠다). 호신부 수치는 예시다.
    const slotsMode = options.get("slots") === "1";
    const jewelMode = options.get("jewels") === "1";
    const craftOn = craftMode || slotsMode || jewelMode;
    let nextUnique = 300;
    let currentTab = "gear";
    let rollCount = 0;
    const RESPONSE_DELAY_MS = 700;

    const local = (values) => ({
      armour: 0, evasion: 0, energyShield: 0, blockChance: 0,
      weaponPhysMin: 0, weaponPhysMax: 0, weaponCritChance: 0, weaponAttackRate: 0,
      localFlatFireMin: 0, localFlatFireMax: 0, localFlatColdMin: 0, localFlatColdMax: 0,
      localFlatLightningMin: 0, localFlatLightningMax: 0, critDamageBonusPct: 0,
      ...values,
    });
    const req = (level, str, dex, int) => ({ level, str, dex, int });
    // 게임은 한국어 문장(textKo)이 있으면 함께 보낸다(결정 214).
    const line = (text, textKo, scope, rollable, extra) => ({ text, textKo, scope, rollable, ...extra });
    const affix = (affixId, type, text, textKo, scope = "local", rollable = true) => line(text, textKo, scope, rollable, { affixId, type });

    // 감정한 희귀 메이스(로컬 어픽스 포함).
    const rareMace = {
      baseId: "base.Warpick", name: "전쟁 곡괭이", rarity: "rare", itemLevel: 24,
      implicit: [line("+7% to Critical Damage Bonus", "치명타 피해 보너스 +7%", "local", true)],
      affixes: [
        affix("affix.LocalIncreasedPhysicalDamagePercent2", "prefix", "48% increased Physical Damage", "물리 피해 48% 증가"),
        affix("affix.LocalAddedPhysicalDamage2", "prefix", "Adds 2 to 4 Physical Damage", "물리 피해 2~4 추가"),
        affix("affix.LocalIncreasedAttackSpeed1", "suffix", "5% increased Attack Speed", "공격 속도 5% 증가"),
        affix("affix.LifeLeechLocal2", "suffix", "Leeches 6.5% of Physical Damage as Life", "물리 공격 피해의 6.5%를 생명력으로 흡수"),
        { affixId: "affix.Legacy", type: "suffix", text: null, scope: null, rollable: false },
      ],
      requirements: req(18, 41, 0, 0),
      local: local({ weaponPhysMin: 18, weaponPhysMax: 34, weaponCritChance: 6.25, weaponAttackRate: 1.52, critDamageBonusPct: 7, weaponDamageMult: 1.45 }),
    };
    // 미추적 갑옷(레벨 곡선 기본 수치, 요구치 0).
    const curveBody = {
      baseId: "base.Leather_Vest", name: "가죽 조끼", rarity: "normal", itemLevel: 34,
      implicit: [], affixes: [], requirements: req(0, 0, 0, 0),
      local: local({ evasion: 96 }),
    };
    // 요구치를 못 채운 감정 방패(힘 요구치가 높다).
    const heavyShield = {
      baseId: "base.Splintered_Tower_Shield", name: "쪼개진 탑 방패", rarity: "magic", itemLevel: 40,
      implicit: [line("Grants Skill: Raise Shield", "스킬 부여: 방패 올리기", "global", false)],
      affixes: [
        affix("affix.LocalIncreasedPhysicalDamageReductionRating3", "prefix", "+38 to Armour", "방어도 +38"),
        affix("affix.FireResist2", "suffix", "+14% to Fire Resistance", "화염 저항 +14%", "global"),
      ],
      requirements: req(38, 86, 0, 0),
      local: local({ armour: 122, blockChance: 26 }),
    };
    // 가방의 감정한 매직 투구(착용하지 않음).
    const magicHelm = {
      baseId: "base.Rusted_Greathelm", name: "녹슨 대형 투구", rarity: "magic", itemLevel: 18,
      implicit: [],
      affixes: [affix("affix.IncreasedLife2", "prefix", "+22 to maximum Life", "생명력 최대치 +22", "global")],
      requirements: req(11, 21, 0, 0),
      local: local({ armour: 41 }),
    };

    const equipped = [
      { slotIndex: 0, slotLabel: "주무기", baseFormId: 0x13982, uniqueId: 11, displayName: "강철 메이스",
        tracked: true, requirementMet: true, weaponAttackRate: 1.52, item: rareMace },
      { slotIndex: 1, slotLabel: "보조장비", baseFormId: 0x12eb6, uniqueId: 12, displayName: "철 방패",
        tracked: true, requirementMet: false, weaponAttackRate: 0, item: heavyShield },
      { slotIndex: 3, slotLabel: "갑옷", baseFormId: 0x3619e, uniqueId: 0, displayName: "가죽 갑옷",
        tracked: false, requirementMet: true, weaponAttackRate: 0, item: curveBody },
      { slotIndex: 7, slotLabel: "반지 1", baseFormId: 0x1cf2a, uniqueId: 0, displayName: "은 반지",
        tracked: false, requirementMet: true, weaponAttackRate: 0, item: null },
    ];
    const bag = [
      { baseFormId: 0x13982, uniqueId: 11, displayName: "강철 메이스", equipped: true, item: rareMace },
      { baseFormId: 0x12eb6, uniqueId: 12, displayName: "철 방패", equipped: true, item: heavyShield },
      { baseFormId: 0x12e4d, uniqueId: 13, displayName: "철 투구", equipped: false, item: magicHelm },
    ];
    if (craftOn) {
      // 기록 없는 가방 장비(처음 화폐를 쓰면 기록이 생김).
      bag.push({ baseFormId: 0x13790, uniqueId: 0, displayName: "철 전투 도끼", equipped: false, tracked: false, count: 2,
        item: { ...rareMace, name: "좁은 철퇴", baseId: "base.Slim_Mace", rarity: "normal", affixes: [], implicit: [],
          requirements: req(0, 0, 0, 0), local: local({ weaponPhysMin: 11, weaponPhysMax: 17, weaponCritChance: 5, weaponAttackRate: 1.55, weaponDamageMult: 1 }) } });
    }
    const sockets = new Map();
    const unidentified = new Map();
    const incompatible = "이 팩과 맞지 않는 주얼(효과 없음)";
    let tree;
    let className = "전사";
    if (jewelMode) {
      const rules = window.poeTreeModule.rules;
      const cls = rules.classById.values().next().value;
      className = cls.nameKo || cls.name;
      tree = { loaded: true, generation: rules.generation, classSelected: true, classId: cls.id,
        classContentId: cls.contentId, allocatedNodes: [], attributeSelections: {}, masterySelections: {},
        ascendancyId: "", earnedAscendancyPoints: 0, ascendancyMilestonesBitmask: 0, socketedJewels: {} };
      const paths = [...rules.nodeById.values()].filter((node) => rules.isJewelSocket(node) && !node.asc)
        .map((node) => rules.computeShortestPath(tree, node.id)).filter((path) => path.length);
      paths.sort((a, b) => a.length - b.length);
      tree.allocatedNodes = paths[0] || [];
      if (options.get("incompatible") === "1") {
        tree.socketedJewels[tree.allocatedNodes.at(-1)] = { title: incompatible, incompatible: true };
      }
      for (const [index, base] of window.POE_PREVIEW_JEWELS.entries()) {
        const rarity = index === 1 ? "rare" : "magic";
        unidentified.set(base.formId, 2);
        bag.push(makeJewel(base, index, rarity));
        if (craftMode && index === 0) bag.push(makeJewel(base, index, "normal"));
      }
    }

    function makeJewel(base, index, rarity) {
      const affixes = [];
      const count = { rare: 3, magic: 1, normal: 0 }[rarity];
      for (let i = 0; i < count; ++i) affixes.push(nextJewelAffix(base, affixes, rarity));
      return { isJewel: true, jewelColor: index, baseFormId: base.formId, uniqueId: ++nextUnique,
        displayName: base.name, equipped: false, item: { baseId: base.baseId, name: base.name, rarity,
          itemLevel: base.level, implicit: [], requirements: req(0, 0, 0, 0), local: local({}), affixes } };
    }

    function nextJewelAffix(base, previous, rarity) {
      const limit = rarity === "magic" ? 1 : 2;
      const mod = base.pool.find((candidate) =>
        previous.filter((a) => a.type === candidate.type).length < limit &&
        !previous.some((a) => a.group === candidate.group));
      if (!mod) return null;
      return { ...mod, scope: "global", rollable: true, textKo: mod.templateKo.replace("{0}", mod.low) };
    }

    const currencies = [
      { id: "currency.Transmutation", name: "진화의 오브", action: "transmute", dropLevel: 1, count: 4 },
      { id: "currency.Augmentation", name: "확장의 오브", action: "augment", dropLevel: 1, count: 2 },
      { id: "currency.Regal", name: "제왕의 오브", action: "regal", dropLevel: 5, count: 1 },
      { id: "currency.Alchemy", name: "연금술의 오브", action: "alchemy", dropLevel: 5, count: 0 },
      { id: "currency.Exalted", name: "엑잘티드 오브", action: "exalt", dropLevel: 5, count: 1 },
      { id: "currency.Chaos", name: "카오스 오브", action: "chaos", dropLevel: 12, count: 3 },
      { id: "currency.Chance", name: "기회의 오브", action: "chance", dropLevel: 12, count: 1 },
      { id: "currency.Annulment", name: "소멸의 오브", action: "annul", dropLevel: 35, count: 1 },
      { id: "currency.Divine", name: "신성한 오브", action: "divine", dropLevel: 35, count: jewelMode && craftMode ? 1 : 0 },
    ];
    const jewellers = [
      { id: "currency.LesserJeweller", name: "하위 쥬얼러 오브", targetSockets: 3, dropLevel: 25, count: 2 },
      { id: "currency.GreaterJeweller", name: "상위 쥬얼러 오브", targetSockets: 4, dropLevel: 45, count: 1 },
      { id: "currency.PerfectJeweller", name: "완벽한 쥬얼러 오브", targetSockets: 5, dropLevel: 65, count: 0 },
    ];
    const gemTargets = [
      { kind: "slot", slotIndex: 0, bagUniqueId: 0, gemId: "gem.Fireball", name: "화염구", level: 5, socketCount: 2 },
      { kind: "slot", slotIndex: 2, bagUniqueId: 0, gemId: "gem.CastOnCriticalStrike", name: "치명타 시 시전", level: 3, socketCount: 3 },
      { kind: "slot", slotIndex: 4, bagUniqueId: 0, gemId: "gem.Fork", name: "분기", level: 1, socketCount: 0, support: true },
      { kind: "bag", slotIndex: -1, bagUniqueId: 41, gemId: "gem.IceNova", name: "얼음 회오리", level: 2, socketCount: 2 },
    ];
    // 카오스를 연달아 쓰면 같은 ID의 값 변경과 어픽스 교체를 차례로 볼 수 있다.
    const chaosRolls = [
      affix("affix.LocalIncreasedPhysicalDamagePercent2", "prefix", "53% increased Physical Damage", "물리 피해 53% 증가"),
      affix("affix.LocalAddedFireDamage2", "prefix", "Adds 4 to 7 Fire Damage", "화염 피해 4~7 추가"),
      affix("affix.LocalAddedColdDamage2", "prefix", "Adds 3 to 8 Cold Damage", "냉기 피해 3~8 추가"),
    ];
    // canIdentify가 참인데 게임이 거절하는 토큰(석궁 후보 없음)도 하나 둔다. 행 옆 오류를 본다.
    const tokens = [
      { tier: 2, rarity: "rare", rarityCode: 2, slotGroup: 0, slotLabel: "한손 무기", isUniqueToken: false,
        count: 2, displayName: "봉인된 희귀 한손 무기", serverFail: null },
      { tier: 1, rarity: "magic", rarityCode: 1, slotGroup: 4, slotLabel: "갑옷", isUniqueToken: false,
        count: 1, displayName: "봉인된 매직 갑옷", serverFail: null },
      { tier: 5, rarity: "rare", rarityCode: 2, slotGroup: 1, slotLabel: "양손·원거리", isUniqueToken: false,
        count: 1, displayName: "봉인된 희귀 양손·원거리 무기",
        serverFail: "감정할 베이스 장비 또는 어픽스 후보가 없습니다." },
      { tier: 3, rarity: "rare", rarityCode: 2, slotGroup: 8, slotLabel: "벨트", isUniqueToken: false,
        count: 1, displayName: "봉인된 희귀 벨트", serverFail: null, blocked: "벨트 토큰 감정은 아직 열리지 않았습니다." },
      { tier: 1, rarity: "unique", rarityCode: 3, slotGroup: 0, slotLabel: "고유", isUniqueToken: true,
        count: 1, displayName: "봉인된 고유 토큰", serverFail: null, blocked: "고유 토큰 감정은 아직 열리지 않았습니다." },
    ];
    let wisdomCount = 3;

    // 반지 2·허리띠 후보(감정한 가방 장비)와 호신부. 허리띠의 charmSlots는 미리보기 전용 값이다(게임은 베이스에서 읽음).
    const goldRing = {
      baseId: "base.Gold_Ring", name: "금 반지", rarity: "magic", itemLevel: 20,
      implicit: [line("+8% to Item Rarity", "아이템 희귀도 +8%", "global", true)],
      affixes: [affix("affix.ColdResist1", "suffix", "+12% to Cold Resistance", "냉기 저항 +12%", "global")],
      requirements: req(16, 0, 0, 0), local: local({}),
    };
    const heavyBelt = {
      baseId: "base.Heavy_Belt", name: "묵직한 허리띠", rarity: "rare", itemLevel: 30,
      implicit: [line("+12 to Strength", "힘 +12", "global", true)],
      affixes: [affix("affix.IncreasedLife3", "prefix", "+34 to maximum Life", "생명력 최대치 +34", "global")],
      requirements: req(24, 0, 0, 0), local: local({}),
    };
    const ringItems = [{ baseFormId: 0x1cf2b, uniqueId: 21, displayName: "금 반지", item: goldRing }];
    const beltItems = [
      { baseFormId: 0x80a929, uniqueId: 22, displayName: "묵직한 허리띠", item: heavyBelt, charmSlots: 2 },
      { baseFormId: 0x80a92a, uniqueId: 23, displayName: "끈 허리띠", charmSlots: 1,
        item: { ...heavyBelt, baseId: "base.Rawhide_Belt", name: "끈 허리띠", rarity: "normal",
          implicit: [line("+14 to maximum Life", "생명력 최대치 +14", "global", true)], affixes: [], requirements: req(0, 0, 0, 0) } },
    ];
    const virtualState = { ring2: null, belt: null };
    const charmDefs = {
      "charm.Thawing": { name: "해동 호신부", triggerText: "빙결될 때", effectText: "빙결 면역", durationSec: 3, chargesUsed: 20, chargesMax: 40 },
      "charm.Ruby": { name: "루비 호신부", triggerText: "화염 피해를 받을 때", effectText: "화염 저항 +25%", durationSec: 4, chargesUsed: 20, chargesMax: 40 },
      "charm.Golden": { name: "황금 호신부", triggerText: "희귀·고유 적을 처치할 때", effectText: "아이템 희귀도 15% 증가", durationSec: 1, chargesUsed: 80, chargesMax: 80 },
    };
    const charmBag = { "charm.Thawing": 1, "charm.Ruby": 2, "charm.Golden": 1 };
    const charmSlots = [null, null, null]; // { charmId, charges, remainingSec }

    function unlockedCharmSlots() {
      return virtualState.belt ? virtualState.belt.charmSlots : 0;
    }

    function returnCharm(i) {
      const slot = charmSlots[i];
      if (!slot) return;
      charmBag[slot.charmId] = (charmBag[slot.charmId] || 0) + 1;
      charmSlots[i] = null;
    }

    function charmsView() {
      const slots = charmSlots.map((s, i) => {
        const def = s ? charmDefs[s.charmId] : null;
        return {
          slotIndex: i, charmId: s ? s.charmId : "", name: def ? def.name : "",
          charges: s ? s.charges : 0, chargesMax: def ? def.chargesMax : 0, chargesUsed: def ? def.chargesUsed : 0,
          remainingSec: s ? s.remainingSec : 0, durationSec: def ? def.durationSec : 0,
          effectText: def ? def.effectText : "", triggerText: def ? def.triggerText : "",
        };
      });
      const bagRows = Object.entries(charmBag).filter(([, n]) => n > 0).map(([charmId, count]) => ({
        charmId, count, name: charmDefs[charmId].name, dropLevel: 1,
        triggerText: charmDefs[charmId].triggerText, effectText: charmDefs[charmId].effectText,
      }));
      return { unlockedSlots: unlockedCharmSlots(), slots, bag: bagRows };
    }

    function virtualView() {
      const slotOf = (v) => v ? { occupied: true, baseFormId: v.baseFormId, uniqueId: v.uniqueId, item: v.item }
        : { occupied: false, baseFormId: 0, uniqueId: 0, item: null };
      const rows = (list) => list.map(({ charmSlots: _c, ...r }) => ({ ...r, equipped: false }));
      return {
        ring2: slotOf(virtualState.ring2), belt: slotOf(virtualState.belt),
        ring2Candidates: rows(ringItems), beltCandidates: rows(beltItems),
      };
    }

    function tokenView(tk) {
      const reason = tk.blocked || (wisdomCount <= 0 ? "감정 주문서가 부족합니다." : "");
      return {
        tier: tk.tier, rarity: tk.rarity, rarityCode: tk.rarityCode, slotGroup: tk.slotGroup, slotLabel: tk.slotLabel,
        isUniqueToken: tk.isUniqueToken, count: tk.count, displayName: tk.displayName,
        canIdentify: !reason, disabledReason: reason,
      };
    }

    function gen1Gear() {
      if (gearMode === "missing") return undefined;
      if (gearMode === "empty") return { equippedSlots: [], bagItems: [], tokens: [], wisdomCount: 0 };
      return {
        equippedSlots: equipped,
        bagItems: bag,
        tokens: (window.POE_PREVIEW_JEWELS || [])
          .filter((base) => unidentified.get(base.formId) > 0)
          .map((base) => ({ jewelFormId: base.formId, displayName: `미감정 ${base.name} 주얼`,
            count: unidentified.get(base.formId), canIdentify: wisdomCount > 0,
            disabledReason: wisdomCount > 0 ? "" : "감정 주문서가 부족합니다." }))
          .concat(tokens.filter((token) => token.count > 0).map(tokenView)),
        wisdomCount,
        crafting: craftOn,
        currencies: craftOn ? currencies : [],
        jewellers: craftOn ? jewellers : [],
        gemTargets: craftOn ? gemTargets.map(({ support, ...t }) => t) : [],
        maxGemSockets: 5,
        ...(slotsMode ? { charms: charmsView(), virtual: virtualView() } : {}),
      };
    }

    const mapsState = {
      usesRevives: true,
      active: { active: false }, travelInProgress: false, inPackCell: false, unauthorizedInPackCell: false,
      uninstallCleanupArmed: false, atlas: {}, bagMaps: [],
    };

    function build() {
      // 스킬 탭 렌더러가 장비 탭보다 먼저 돌므로, 스킬 탭이 읽는 최상위 자료도 함께 보낸다.
      return {
        activeTab: currentTab, gemGeneration: 1, contentGeneration: 1, exileLevel: 34, exileXp: 1200, exileReqXp: 4000,
        maps: mapsState, tree,
        contentFeatures: {
          crafting: craftOn, mapEntry: true, jewelSocketing: jewelMode, charms: slotsMode,
          itemDrops: true, identification: true, equipmentStats: true, virtualSlots: slotsMode, contentGeneration: 1,
        },
        className, unallocatedPoints: 0, enforceGemRequirements: true,
        ...window.poePreviewHud.panel(),
        slots: Array.from({ length: 9 }, (_, i) => ({ slotIndex: i, occupied: false })),
        inventory: [], nativeSpells: [], uncutGems: [],
        stats: {
          str: 58, dex: 24, intel: 20, poeMaxLife: 486, poeMaxMana: 92,
          spiritReserved: 0, spiritMax: 100, esCurrent: 0, esMax: 0, armour: 163, evasion: 96,
          physDR: 3, elemDR: 0, attackBlock: 0, fireResist: 14, coldResist: 0, lightningResist: 0, chaosResist: 0,
        },
        gear: { loaded: false },
        gen1Gear: gen1Gear(),
      };
    }

    function push() {
      window.poeUpdatePanel(JSON.stringify(build()));
    }

    const done = (message) => ({ ok: true, message });
    const fail = (message) => ({ ok: false, message });

    // 감정 결과 예시: 토큰 부위에 맞춰 돌아가며 만든다.
    function rollItem(tk) {
      rollCount += 1;
      const rarity = tk.rarityCode === 2 ? "rare" : "magic";
      if (tk.slotGroup === 4) {
        return {
          displayName: "가죽 갑옷",
          item: {
            baseId: "base.Leather_Vest", name: "가죽 조끼", rarity, itemLevel: 14, implicit: [],
            affixes: [affix("affix.LocalIncreasedEvasionRating1", "prefix", "+18 to Evasion Rating", "회피 +18")],
            requirements: req(9, 0, 17, 0), local: local({ evasion: 52 }),
          },
        };
      }
      return {
        displayName: rollCount % 2 ? "철 검" : "강철 도끼",
        item: {
          baseId: "base.Shortsword", name: rollCount % 2 ? "짧은 검" : "손도끼", rarity, itemLevel: 22,
          implicit: [],
          affixes: [
            affix("affix.LocalAddedFireDamage1", "prefix", "Adds 3 to 5 Fire Damage", "화염 피해 3~5 추가"),
            affix("affix.LocalIncreasedAttackSpeed1", "suffix", "7% increased Attack Speed", "공격 속도 7% 증가"),
          ],
          requirements: req(16, 0, 32, 0),
          local: local({ weaponPhysMin: 7, weaponPhysMax: 14, weaponCritChance: 5, weaponAttackRate: 1.6, weaponDamageMult: 1.36,
            localFlatFireMin: 3, localFlatFireMax: 5 }),
        },
      };
    }

    function apply(cmd) {
      switch (cmd.op) {
        case "treeSocketJewel":
        case "treeUnsocketJewel": {
          if (!tree || !window.poeTreeModule.rules.isAllocatedJewelSocket(tree, cmd.nodeId)) return fail("할당된 소켓이 필요합니다.");
          if (tree.socketedJewels[cmd.nodeId]?.incompatible) return fail(incompatible);
          const old = sockets.get(cmd.nodeId);
          if (cmd.op === "treeSocketJewel") {
            const i = bag.findIndex((b) => b.isJewel && b.baseFormId === cmd.baseFormId && b.uniqueId === cmd.uniqueId);
            if (i < 0) return fail("가방에서 주얼을 찾지 못했습니다.");
            const [row] = bag.splice(i, 1);
            sockets.set(cmd.nodeId, row);
            tree.socketedJewels[cmd.nodeId] = { title: row.item.name, rarity: row.item.rarity,
              jewelColor: row.jewelColor, card: { affixLines: row.item.affixes } };
          } else {
            if (!old) return fail("빈 소켓입니다.");
            sockets.delete(cmd.nodeId);
            delete tree.socketedJewels[cmd.nodeId];
          }
          if (old) bag.push({ ...old, uniqueId: ++nextUnique });
          return done(cmd.op === "treeSocketJewel" ? "주얼을 장착했습니다." : "주얼을 회수했습니다.");
        }
        case "gearIdentifyJewel": {
          const count = unidentified.get(cmd.baseFormId);
          if (!count) return fail("해당 미감정 주얼이 없습니다.");
          if (!wisdomCount) return fail("감정 주문서가 부족합니다.");
          const bases = window.POE_PREVIEW_JEWELS;
          const index = bases.findIndex((base) => base.formId === cmd.baseFormId);
          const row = makeJewel(bases[index], index, count % 2 ? "rare" : "magic");
          --wisdomCount;
          unidentified.set(cmd.baseFormId, count - 1);
          bag.unshift(row);
          return { ...done("주얼을 감정했습니다."), createdBaseFormId: row.baseFormId, createdUniqueId: row.uniqueId };
        }
        case "gearIdentifyToken": {
          const tk = tokens.find((t) => t.tier === cmd.tier && t.rarityCode === cmd.rarityCode &&
            t.slotGroup === cmd.slotGroup && !t.isUniqueToken);
          if (!tk || tk.count <= 0) return fail("감정에 사용할 수 있는 봉인 토큰이 없습니다.");
          if (tk.blocked) return fail(tk.blocked);
          if (wisdomCount <= 0) return fail("감정 주문서가 부족합니다.");
          if (tk.serverFail) return fail(tk.serverFail);
          tk.count -= 1;
          wisdomCount -= 1;
          const rolled = rollItem(tk);
          const created = { baseFormId: 0x20000 + nextUnique, uniqueId: nextUnique++ };
          // 목록 맨 앞에 넣어, 첫 새 항목을 추측해 고르는 방식이면 틀리게 보이도록 한다.
          bag.unshift({ ...created, equipped: false, ...rolled });
          return { ...done(`${rolled.item.name}을(를) 감정했습니다.`),
            createdBaseFormId: created.baseFormId, createdUniqueId: created.uniqueId };
        }
        case "gearApplyGen1Currency": {
          const cur = currencies.find((c) => c.id === cmd.currencyId);
          if (!cur || cur.count <= 0) return fail("화폐가 부족합니다.");
          const entry = cmd.preferEquipped
            ? equipped.find((s) => s.baseFormId === cmd.baseFormId)
            : bag.find((b) => b.baseFormId === cmd.baseFormId && b.uniqueId === cmd.uniqueId);
          if (!entry && unidentified.has(cmd.baseFormId)) return fail(!cmd.uniqueId && unidentified.get(cmd.baseFormId)
            ? "먼저 감정하세요." : "가방에서 해당 주얼을 찾지 못했습니다. 트리에 장착했다면 먼저 빼야 합니다.");
          if (!entry || !entry.item) return fail("대상 장비를 찾을 수 없습니다.");
          const rarity = entry.tracked === false ? "normal" : entry.item.rarity;
          const allowed = { transmute: ["normal"], augment: ["magic"], regal: ["magic"], alchemy: ["normal", "magic"],
            exalt: ["rare"], chaos: ["rare"], chance: ["normal"], annul: ["magic", "rare"], divine: ["magic", "rare", "unique"] };
          if (!(allowed[cur.action] || []).includes(rarity)) return fail("이 희귀도의 장비에는 쓸 수 없습니다.");
          if (cur.action === "chance") return fail("이 부위·유형의 고유 장비가 없습니다.");
          if (entry.isJewel) {
            const base = window.POE_PREVIEW_JEWELS.find((b) => b.formId === entry.baseFormId);
            const next = { transmute: "magic", regal: "rare", alchemy: "rare" }[cur.action] || rarity;
            const affixes = cur.action === "alchemy" ? [] : [...entry.item.affixes];
            if (cur.action === "annul" || cur.action === "chaos") {
              if (!affixes.length) return fail("제거할 어픽스가 없습니다.");
              affixes.shift();
            }
            if (cur.action === "divine") {
              if (!affixes.some((mod) => mod.low < mod.high)) return fail("다시 굴릴 수 있는 수치가 없습니다.");
              for (let i = 0; i < affixes.length; ++i) {
                const mod = affixes[i];
                affixes[i] = { ...mod, textKo: mod.templateKo.replace("{0}", mod.high) };
              }
            } else if (cur.action !== "annul") {
              const draws = cur.action === "alchemy" ? 4 : 1;
              for (let i = 0; i < draws; ++i) {
                const added = nextJewelAffix(base, affixes, next);
                if (!added) return fail("추가할 수 있는 어픽스 자리가 없습니다.");
                affixes.push(added);
              }
            }
            if (!cmd.preview) {
              --cur.count;
              entry.item = { ...entry.item, rarity: next, affixes };
            }
            return done(cmd.preview ? `${cur.name}을(를) 쓸 수 있습니다.` : `${cur.name} 사용: ${entry.item.name}`);
          }
          if (cur.action === "chaos" && !entry.item.affixes.length) return fail("제거할 어픽스가 없습니다.");
          if (cmd.preview) return done(`${cur.name}을(를) 쓸 수 있습니다.`);
          cur.count -= 1;
          const next = { transmute: "magic", augment: "magic", regal: "rare", alchemy: "rare" }[cur.action] || rarity;
          if (entry.tracked === false && !cmd.preferEquipped) {
            const created = { baseFormId: entry.baseFormId, uniqueId: nextUnique++ };
            entry.count -= 1;
            if (entry.count <= 0) bag.splice(bag.indexOf(entry), 1);
            bag.unshift({ ...created, displayName: entry.displayName, equipped: false,
              item: { ...entry.item, rarity: next, affixes: [affix("affix.LocalIncreasedAttackSpeed1", "suffix", "7% increased Attack Speed", "공격 속도 7% 증가")] } });
            return { ...done(`${cur.name} 사용: ${entry.item.name}`), createdBaseFormId: created.baseFormId, createdUniqueId: created.uniqueId };
          }
          const affixes = cur.action === "chaos"
            ? [chaosRolls[chaosRolls.length - 1 - cur.count], ...entry.item.affixes.slice(1)]
            : entry.item.affixes;
          entry.item = { ...entry.item, rarity: next, affixes };
          const otherList = cmd.preferEquipped ? bag : equipped;
          const mirror = entry.uniqueId && otherList.find((b) => b.baseFormId === entry.baseFormId && b.uniqueId === entry.uniqueId);
          if (mirror) mirror.item = entry.item;
          return done(`${cur.name} 사용: ${entry.item.name}`);
        }
        case "gearApplyGen1Jeweller": {
          const cur = jewellers.find((c) => c.id === cmd.currencyId);
          if (!cur || cur.count <= 0) return fail("쥬얼러 오브가 부족합니다.");
          const gem = gemTargets.find((t) => (cmd.bagUniqueId > 0 ? t.bagUniqueId === cmd.bagUniqueId : t.slotIndex === cmd.slotIndex));
          if (!gem) return fail("대상 젬을 찾지 못했습니다.");
          if (gem.support) return fail("보조 젬에는 쥬얼러 오브를 쓸 수 없습니다.");
          if (gem.socketCount >= cur.targetSockets) return fail("이미 이 오브가 만드는 소켓 수 이상인 젬입니다.");
          if (cmd.preview) return done(`${cur.name}을(를) 쓸 수 있습니다(보조 소켓 ${cur.targetSockets}칸).`);
          cur.count -= 1;
          gem.socketCount = cur.targetSockets;
          return done(`${cur.name} 사용: 보조 소켓 ${cur.targetSockets}칸.`);
        }
        case "gearEquipRing2": {
          const it = ringItems.find((r) => r.baseFormId === cmd.baseFormId && r.uniqueId === cmd.uniqueId);
          if (!it) return fail("반지2로 낄 반지를 찾지 못했습니다.");
          virtualState.ring2 = it;
          return done(`${it.item.name}을(를) 반지 2 칸에 꼈습니다.`);
        }
        case "gearUnequipRing2":
          if (!virtualState.ring2) return fail("반지 2 칸이 비어 있습니다.");
          virtualState.ring2 = null;
          return done("반지 2 칸을 비웠습니다.");
        case "gearEquipBelt": {
          const it = beltItems.find((r) => r.baseFormId === cmd.baseFormId && r.uniqueId === cmd.uniqueId);
          if (!it) return fail("찰 허리띠를 찾지 못했습니다.");
          virtualState.belt = it;
          // 칸이 줄면 넘치는 호신부는 가방으로 돌아간다.
          for (let i = it.charmSlots; i < charmSlots.length; ++i) returnCharm(i);
          return done(`${it.item.name}을(를) 찼습니다.`);
        }
        case "gearUnequipBelt":
          if (!virtualState.belt) return fail("허리띠 칸이 비어 있습니다.");
          virtualState.belt = null;
          for (let i = 0; i < charmSlots.length; ++i) returnCharm(i);
          return done("허리띠를 풀었습니다. 호신부는 가방으로 돌아갔습니다.");
        case "gearEquipGen1Charm": {
          const i = cmd.slotIndex;
          if (!(i >= 0 && i < unlockedCharmSlots())) return fail("열리지 않은 호신부 칸입니다.");
          if (charmSlots[i]) return fail("이미 호신부가 있는 칸입니다.");
          if (!(charmBag[cmd.charmId] > 0)) return fail("가방에 그 호신부가 없습니다.");
          charmBag[cmd.charmId] -= 1;
          // 해동 호신부는 발동 중인 모습(충전·남은 시간)을 보이도록 예시 값을 준다. 게임은 충전 0에서 시작한다.
          charmSlots[i] = cmd.charmId === "charm.Thawing"
            ? { charmId: cmd.charmId, charges: 12, remainingSec: 2.4 }
            : { charmId: cmd.charmId, charges: 0, remainingSec: 0 };
          return done(`${charmDefs[cmd.charmId].name}을(를) 칸 ${i + 1}에 넣었습니다.`);
        }
        case "gearUnequipGen1Charm":
          if (!charmSlots[cmd.slotIndex]) return fail("빈 호신부 칸입니다.");
          returnCharm(cmd.slotIndex);
          return done("호신부를 가방으로 돌렸습니다.");
        default:
          return null;
      }
    }

    window.poeCommand = (message) => {
      const cmd = JSON.parse(message);
      if (window.poePreviewHud.command(cmd)) return push();
      if (cmd.op === "close") {
        window.poeOnPanelClose();
        return;
      }
      if (cmd.op === "switchTab") currentTab = cmd.tab;
      if (cmd.op === "refresh" || cmd.op === "switchTab") {
        push();
        return;
      }
      // 게임처럼 알림에 op·reqId를 싣고, 실제 사용이면 알림 다음에 갱신된 자료를 보낸다.
      // 명령 대기열을 흉내 내 조금 늦게 처리해 중복 클릭과 뒤늦은 미리 보기 응답을 확인할 수 있다.
      const reply = () => {
        const result = apply(cmd);
        if (result === null) return;
        window.poeToast(JSON.stringify({ ...result, op: cmd.op, reqId: cmd.reqId, preview: cmd.preview }));
        if (!cmd.preview) push();
      };
      if (cmd.op.startsWith("gearIdentify") || cmd.op.startsWith("gearApplyGen1") || cmd.op.startsWith("gearEquip") ||
        cmd.op.startsWith("gearUnequip")) setTimeout(reply, RESPONSE_DELAY_MS);
      else reply();
    };

    // 다른 명령의 서버 오류(감정과 상관없는 응답)를 흉내 낸다. 토큰 행에 붙지 않고 전역 알림으로 떠야 한다.
    window.poePreviewGear = {
      unrelatedError() {
        window.poeToast(JSON.stringify({ ok: false, message: "다른 명령의 오류입니다(미리보기).", op: "switchTab" }));
      },
    };

    // 0.25초마다 같은 패널 자료를 다시 보내, 갱신 중에도 선택·스크롤·버튼 누름이 유지되는지 본다(U10).
    setInterval(push, 250);

    window.poeOnPanelOpen(JSON.stringify({ tab: "gear" }));
    push();
  });
})();
