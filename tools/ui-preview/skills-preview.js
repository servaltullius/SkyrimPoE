// 세대 1 스킬 탭(결정 308) 미리보기: ?panel=skills 일 때만 켠다.
// 예시 칸·가방·원본 주문·미가공 젬과 장착 명령을 흉내 내서, 게임 없이 화면 흐름을 확인한다.
(() => {
  "use strict";

  const options = new URLSearchParams(location.search);
  if (options.get("panel") !== "skills") return;

  document.addEventListener("DOMContentLoaded", () => {
    const SLOT_COUNT = 9;
    // &gen=0이면 세대 0 화면(기존 칸 카드)을 같은 데이터로 그린다.
    const GENERATION = options.get("gen") === "0" ? 0 : 1;
    const SPIRIT_MAX = 100;
    let nextUnique = 100;

    // 이름과 ID는 팩과 같다(문양이 ID로 정해짐). 피해·비용 배율은 보조를 끼웠을 때 수치가 바뀌는 것을 보려는 예시다.
    const GEMS = {
      iceNova: { gemId: "gem.IceNova", name: "얼음 폭발", kind: "spell", help: "반경 3.2m에 냉기 파동을 터뜨립니다. 적을 잘 얼리고, 가까운 적일수록 멀리 밀칩니다.", socketCount: 2, avgDamage: 131.4, manaCost: 15 },
      spark: { gemId: "gem.Spark", name: "전기불꽃", kind: "spell", help: "땅을 따라 불규칙하게 퍼지는 전기 불꽃 6발을 뿌립니다.", socketCount: 2, avgDamage: 96, manaCost: 12, projectiles: 6 },
      // 날아가 맞는 피해와 폭발 피해(areaDamage)가 따로인 스킬. 범위 피해 보조는 폭발에만 걸린다.
      fireball: { gemId: "gem.Fireball", name: "화염구", kind: "spell", help: "화염구를 쏩니다. 적이나 벽에 맞으면 터지며 주변에 화염 피해를 줍니다.", socketCount: 2, avgDamage: 11, areaDamage: 120, manaCost: 10 },
      castOnCrit: { gemId: "gem.CastOnCriticalStrike", name: "치명타 시 시전", kind: "trigger", help: "켜 두면 주문과 회오리바람의 치명타로 에너지를 모으고, 가득 차면 담아 둔 주문을 저절로 시전합니다.", socketCount: 3 },
      arcticArmour: { gemId: "gem.ArcticArmour", name: "한기의 방어구", kind: "aura", help: "켜 두면 얼음 방벽이 최대 10단계까지 쌓입니다. 근접 공격을 맞으면 한 단계를 써서 때린 적에게 냉기 피해를 줍니다.", socketCount: 1, spirit: 25 },
      ironWard: { gemId: "gem.IronWard", name: "철의 수호", kind: "guard", help: "켜 두면 방어도가 줄여 준 물리 피해를 저장합니다(방패나 무기로 막은 타격은 제외). 포효 키를 누르면 저장한 피해를 주변에 터뜨립니다.", socketCount: 1, spirit: 30, power: true },
      timeOfNeed: { gemId: "gem.TimeOfNeed", name: "긴요한 시기", kind: "aura", help: "켜 두면 5초마다 생명력을 회복하고 원소 상태 이상을 없앱니다.", socketCount: 1, spirit: 30 },
      heraldIce: { gemId: "gem.HeraldOfIce", name: "얼음의 전령", kind: "herald", help: "켜 둔 동안 얼어붙은 적을 무기로 처치하면, 반경 1.6m에 그 타격 피해의 102%를 냉기로 줍니다. 냉기 마법이 부여된 무기로 계속 때리면 적이 얼어붙습니다.", socketCount: 1, spirit: 30 },
      cyclone: { gemId: "gem.Cyclone", name: "회오리바람", kind: "attack_melee", help: "강공격을 누르고 있는 동안 돌면서 주변 적을 계속 벱니다. 근접 무기가 필요합니다.", socketCount: 2, avgDamage: 231, manaCost: 9 },
      echo: { gemId: "sup.SpellEcho", name: "주문 메아리", kind: "support", help: "주문이 한 번 더 터지고, 그때 범위가 40% 넓습니다. 시전 속도가 느려집니다. 비용 ×1.5.", effect: "한 번 더 터짐, 시전 속도 -30%", costMult: 1.5, repeats: 1 },
      conc: { gemId: "sup.ConcentratedArea", name: "범위 집중", kind: "support", help: "범위 피해가 40% 커집니다. 대신 범위가 50% 좁아집니다. 비용 ×1.2.", effect: "범위 피해 +40%, 범위 -50%", costMult: 1.2, areaDamageMult: 1.4, areaMult: 0.71 },
      pierce: { gemId: "sup.Pierce1", name: "관통 I", kind: "support", gemFamily: "Pierce", help: "투사체가 적 하나를 꿰뚫습니다. 꿰뚫은 뒤에는 피해가 20% 줄어듭니다.", effect: "적 하나 관통, 관통 뒤 피해 -20%", piercedMult: 0.8 },
      aftershock: { gemId: "sup.Aftershock1", name: "여진 I", kind: "support", gemFamily: "Aftershock", help: "강공격이 맞으면 25% 확률로 잠시 뒤 그 자리가 한 번 더 터집니다. 비용 ×1.2.", effect: "25% 확률로 여진", costMult: 1.2 },
      brutality: { gemId: "sup.Brutality1", name: "포악함 I", kind: "support", help: "물리 피해가 25% 커집니다. 젬 스킬의 원소·카오스 피해와 화살의 중독이 막힙니다. 무기의 마법부여는 그대로 발동합니다. 비용 ×1.2.", effect: "물리 피해 +25%, 원소·카오스 피해 없음", costMult: 1.2, damageMult: 1.25 },
    };
    const gemById = (id) => Object.values(GEMS).find(g => g.gemId === id);
    const packGems = window.POE_SKILL_GEMS;
    const bowGems = packGems.filter(gem => gem.kind === "attack_bow" && !gem.decision408);
    for (const gem of packGems) GEMS[gem.gemId] = gem;
    // 소켓을 채운 장면(&full=1)의 수치가 젬 글과 어긋나지 않게 한다.
    Object.assign(GEMS["sup.ControlledDestruction"], { damageMult: 1.25, noCrit: true });
    Object.assign(GEMS["sup.MagnifiedArea1"], { areaMult: 1.16 });

    const nativeSpells = [
      { bindingId: "native:firebolt", name: "화염 화살", school: "파괴", tags: ["화염", "투사체"], isProjectile: true },
      { bindingId: "native:icespike", name: "얼음 가시", school: "파괴", tags: ["냉기", "투사체"], isProjectile: true },
      { bindingId: "native:fireball", name: "화염구", school: "파괴", tags: ["화염", "투사체", "범위"], isProjectile: true, isArea: true },
      { bindingId: "native:sparks", name: "불꽃", school: "파괴", tags: ["번개", "집중"], channel: true },
      { bindingId: "native:healing", name: "치유", school: "회복", tags: ["회복"], nonDamage: true },
      { bindingId: "native:icestorm", name: "얼음 폭풍", school: "파괴", tags: ["냉기", "범위"], isArea: true },
    ];

    // 스킬 칸에 연결하는 스카이림 원본 공격(P4b-4). &weapon=staff면 지금 든 무기가 맞지 않는 상태를 보인다.
    const nativeAttacks = [
      { bindingId: "attack:MeleeStrike", name: "일반 공격", input: "normalAttack",
        description: "스카이림 일반 공격(일격)에 보조 젬을 얹습니다. 원래 모션을 그대로 씁니다. 무기에 붙은 옵션은 연결하지 않아도 들어갑니다." },
      { bindingId: "attack:MeleeSlam", name: "강공격", input: "powerAttack",
        description: "스카이림 강공격(내려찍기)에 보조 젬을 얹습니다. 원래 모션을 그대로 씁니다. 무기에 붙은 옵션은 연결하지 않아도 들어갑니다." },
      { bindingId: "attack:Bow", name: "활 발사", input: "bowRelease",
        description: "활을 놓아 쏘는 화살에 보조 젬을 적용합니다. 매지카 비용이 없습니다. 활에 붙은 옵션은 연결하지 않아도 들어갑니다." },
    ];
    const bowScene = GENERATION === 1 && options.get("bow") === "1";
    const comparisonScene = GENERATION === 1 && options.get("compare") === "1";
    const starterScene = GENERATION === 1 && options.get("starter") === "1";
    // &full=1은 소켓 5개짜리 스킬과 보조 젬이 가득 찬 가방, &sockets=N은 첫 칸의 소켓 수, &empty=1은 빈 칸과 빈 가방이다.
    const fullScene = GENERATION === 1 && options.get("full") === "1";
    let starterLevel = Number(options.get("level")) >= 2 ? 2 : 1;
    const rewards = [];
    const quickIds = ["sup.Multishot1", "sup.Pierce1"];
    const gems2Scene = GENERATION === 1 && options.get("gems2") === "1";
    // 개발용 세 장면은 정식 0.5 팩과 섞지 않는다. 결정 106대로 스킬을 빼도 안에 든 젬은 보존한다.
    const heldScene = GENERATION === 1 && options.get("held") === "1";
    const weapon = options.get("weapon") || (bowScene || comparisonScene || gems2Scene || starterScene || heldScene ? "bow" : "sword");
    const magicka = Number(options.get("magicka") ?? 40);
    const health = Number(options.get("health") ?? 100);
    const bloodMagic = options.get("bloodMagic") === "1";
    const inputAssignments = { normalAttack: -1, powerAttack: -1, bowRelease: -1 };

    function inputFor(gem) {
      return gem.kind === "attack_bow" ? "bowRelease" : nativeAttacks.find(a => a.bindingId === gem.gemId)?.input;
    }

    function nativeAttackView(g, i) {
      const input = inputFor(g);
      const candidates = slots.map((s, k) => (s && inputFor(s.gem) === input ? k : -1)).filter((k) => k >= 0);
      const assigned = inputAssignments[input];
      const resolvedSlot = candidates.includes(assigned) ? assigned : candidates[0];
      const slam = {};
      if (input === "powerAttack") {
        if (g.socketedGems.some(c => c.gemId === "sup.Aftershock1")) {
          slam.aftershockChancePct = 25;
          slam.aftershockCount = starterScene ? 0 : 2;
        }
        if (g.socketedGems.some(c => c.gemId === "sup.FistOfWar1")) {
          slam.ancestralIntervalSec = 6;
          slam.ancestralDamageMult = 1.3;
        }
      }
      const bow = input === "bowRelease";
      const supportDefs = g.socketedGems.map(c => gemById(c.gemId)).filter(Boolean);
      const mult = supportDefs.reduce((damage, support) => damage * (support.damageMult || 1), 1);
      const costMult = supportDefs.reduce((cost, support) => cost * (support.costMult || 1), 1);
      const bowDamage = bow ? supportDefs.reduce((damage, support) =>
        damage * (support.projectileDamageMult || 1) * (support.skillSpeedMult || 1), 1) : 1;
      const hooksMissing = options.get("hooks") === "0";
      const cost = hooksMissing ? 0 : Math.floor((GEMS[g.gemId]?.magickaCost || 0) * costMult);
      const magickaCost = bloodMagic ? 0 : cost;
      const healthCost = bloodMagic ? cost : 0;
      const passiveDamageMult = 1.35;  // 결정 410: 연결한 원본 공격이 받는 노드·장비 배율
      const weaponMatch = weapon === (bow ? g.firesBolts ? "crossbow" : "bow" : "sword");
      const weaponDamageMult = weaponMatch ? 1.45 : 1;  // 결정 554: 든 무기의 옵션
      return { ...slam, passiveDamageMult, weaponDamageMult,
        hitDamageMult: Math.round((GEMS[g.gemId]?.hitDamageMult || 1) * mult * bowDamage * passiveDamageMult * weaponDamageMult * 100) / 100,
        costMult, input, resolved: resolvedSlot === i, assigned: assigned === i, resolvedSlot, candidates: candidates.length,
        weaponMismatch: !weaponMatch && (bow || resolvedSlot === i),
        resourceKnown: hooksMissing || options.get("loading") !== "1", hooksMissing,
        magickaCost, healthCost, insufficientMagicka: magicka + 1e-6 < magickaCost, insufficientHealth: healthCost > 0 && health - healthCost < 1,
        pierceCount: g.socketedGems.some(c => c.gemFamily === "Pierce") ? 1 : 0 };
    }

    function gemNode(base, level, extra) {
      return {
        gemId: base.gemId, name: base.name, kind: base.kind, help: base.help, level,
        socketCount: base.socketCount || 0, socketedGems: [], ...extra,
      };
    }

    let nextInstance = 1;
    function supportChild(base, level) {
      return { gemId: base.gemId, name: base.name, kind: "support", gemFamily: base.gemFamily,
        help: base.help, effect: base.effect, level, uniqueId: base.uniqueId ?? nextUnique++, instanceId: nextInstance++ };
    }

    function nativeChild(sp) {
      return { gemId: sp.bindingId, name: sp.name, kind: "nativeSpell", tags: sp.tags, instanceId: nextInstance++ };
    }

    // 칸 상태: 장착 젬과 켜기 상태만 들고, 화면용 수치는 build()에서 만든다.
    const slots = Array.from({ length: SLOT_COUNT }, () => null);
    slots[0] = { gem: gemNode(GEMS.iceNova, 12), auraRequested: false };
    slots[0].gem.socketedGems.push(supportChild(GEMS.conc, 9));
    slots[1] = { gem: gemNode(GEMS.castOnCrit, 10), auraRequested: true };
    slots[1].gem.socketedGems.push(nativeChild(nativeSpells[0]), supportChild(GEMS.echo, 7));
    slots[2] = { gem: gemNode(GEMS.arcticArmour, 9), auraRequested: true };
    slots[3] = { gem: gemNode(GEMS.ironWard, 8), auraRequested: false };
    slots[4] = { gem: gemNode(GEMS.cyclone, 11), auraRequested: false };
    slots[4].gem.socketedGems.push(supportChild(GEMS.brutality, 6));
    slots[6] = { gem: gemNode(GEMS.timeOfNeed, 6), auraRequested: false };
    // &weapon=none이면 무기를 벗은 상태: 켜 둔 전령이 무기 미달로 꺼져 있다(P4b-4 R5).
    const unarmed = options.get("weapon") === "none";
    if (unarmed) slots[5] = { gem: gemNode(GEMS.heraldIce, 5), auraRequested: true };
    if (bowScene) {
      const bow = nativeAttacks.find(a => a.input === "bowRelease");
      slots[0] = { gem: { gemId: bow.bindingId, kind: "nativeAttack", name: bow.name, help: bow.description,
        socketCount: 2, socketedGems: [supportChild(GEMS.pierce, 1)] }, auraRequested: false };
      bowGems.forEach((gem, idx) => { slots[idx + 1] = { gem: gemNode(gem, 1), auraRequested: false }; });
      slots[4] = null;
      inputAssignments.bowRelease = 1;
    }
    if (gems2Scene) {
      slots[0] = { gem: gemNode(GEMS["gem.StormcallerArrow"], 1), auraRequested: false };
      slots[0].gem.socketedGems.push(supportChild(GEMS["sup.Multishot2"], 1));
      slots[1] = { gem: gemNode(GEMS["gem.HeraldOfPlague"], 1), auraRequested: true };
      slots[1].gem.socketedGems.push(supportChild(GEMS["sup.DeadlyHerald"], 1));
      inputAssignments.bowRelease = 0;
    }
    const weaponUnmet = (gem) => {
      if (gem.gemId !== "gem.ProjectedMirage") return unarmed && gem.kind === "herald";
      const child = gem.socketedGems.find(g => g.kind !== "support");
      return !!child && weapon !== (child.firesBolts ? "crossbow" : "bow");
    };

    const bag = [
      { ...GEMS.spark, level: 7, tracked: true, uniqueId: nextUnique++ },
      { ...GEMS.fireball, level: 1, tracked: false, uniqueId: 0 },
      { ...GEMS.echo, level: 1, tracked: true, uniqueId: nextUnique++ },
      { ...GEMS.heraldIce, level: 5, tracked: true, uniqueId: nextUnique++ },
      { ...GEMS.pierce, level: 1, tracked: true, uniqueId: nextUnique++ },
      { ...GEMS.conc, level: 1, tracked: true, uniqueId: nextUnique++ },
      { ...GEMS.brutality, level: 1, tracked: true, uniqueId: nextUnique++ },
      { ...GEMS.aftershock, level: 1, tracked: true, uniqueId: nextUnique++ },
    ];
    if (comparisonScene) {
      const bow = nativeAttacks.find(a => a.input === "bowRelease");
      slots[0] = { gem: { gemId: bow.bindingId, kind: "nativeAttack", name: bow.name, help: bow.description,
        socketCount: 2, socketedGems: [] }, auraRequested: false };
      inputAssignments.bowRelease = 0;
      for (const id of quickIds) bag.push({ ...GEMS[id], level: 1, tracked: true, uniqueId: nextUnique++ });
    }
    if (GENERATION === 1) {
      for (const gem of bowGems) bag.push({ ...gem, level: 1, tracked: true, uniqueId: nextUnique++ });
    }
    if (gems2Scene) {
      for (const gem of packGems.filter(g => g.decision408)) {
        bag.push({ ...gem, level: 1, tracked: false, uniqueId: nextUnique++ });
      }
    }

    if (fullScene) {
      slots[0].gem.socketCount = 5;
      for (const id of ["sup.SpellEcho", "sup.ControlledDestruction", "sup.MagnifiedArea1"]) slots[0].gem.socketedGems.push(supportChild(gemById(id), 1));
      for (const gem of packGems.filter(g => g.kind === "support")) {
        for (let n = 0; n < (gem.gemId === "sup.Brutality1" ? 3 : 1); ++n) bag.push({ ...gem, level: 1, tracked: n === 0, uniqueId: nextUnique++ });
      }
    }
    if (heldScene) {
      slots.fill(null);
      bag.length = 0;
      const add = (id, name, kind, help, extra) => {
        const gemId = "gem." + id;
        return GEMS[gemId] = { gemId, name, kind, help, socketCount: 2, ...extra };
      };
      const parents = [
        add("Blasphemy", "신성 모독", "trigger", "담은 저주를 주위의 적에게 겁니다. 저주 하나에 정신력 60을 점유합니다."),
        add("ProjectedMirage", "투사된 신기루", "trigger", "무기를 들고 질주를 시작하면 신기루가 담은 활·석궁 공격을 사용합니다.", { spirit: 60 }),
        add("Pounce", "급습", "power", "도약해 가장 희귀한 적에게 징표를 겁니다. 징표를 담지 않으면 포식자의 징표를 겁니다."),
        GEMS.castOnCrit,
      ];
      parents.forEach((base, i) => { slots[i] = { gem: gemNode(base, 12), auraRequested: false }; });
      const carry = (base, level = 1, socketedGems = []) => bag.push({ ...base, level, tracked: true,
        uniqueId: nextUnique++, instanceId: nextInstance++, socketedGems });
      GEMS["sup.ProlongedDuration2"] = { gemId: "sup.ProlongedDuration2", name: "지속시간 연장 II",
        help: "효과 지속시간 35% 증폭", kind: "support", gemFamily: "Prolonged Duration" };
      const despair = add("Despair", "절망", "spell", "적의 카오스 저항을 낮춥니다.");
      const gas = add("GasArrow", "가스 화살", "attack_bow", "가스가 적을 중독시킵니다. 점화하면 폭발합니다.");
      const freezing = add("FreezingMark", "동결의 징표", "power", "징표가 찍힌 적이 얼면 냉기 피해를 얻습니다.");
      for (const base of [despair, gas, freezing]) carry(base, 12, [supportChild(GEMS["sup.ProlongedDuration2"], 1)]);
      carry(add("ElementalWeakness", "원소 약화", "spell", "적의 모든 원소 저항을 낮춥니다."));
      carry(add("IncendiaryShot", "소이 사격", "attack_bow", "날아가면서 갈라지는 화염 볼트를 장전합니다.", { firesBolts: true }));
      carry(add("SnipersMark", "저격수의 징표", "power", "징표를 소모하면 치명타 피해가 증가합니다."));
      // 동일한 젬도 안에 보조가 든 개체와 빈 개체를 서로 구분한다.
      for (const base of [despair, gas, freezing, GEMS.spark, GEMS["sup.MagnifiedArea1"], GEMS.pierce]) carry(base);
    }
    if (options.get("sockets")) slots[0].gem.socketCount = Number(options.get("sockets"));
    if (options.get("empty") === "1") {
      slots.fill(null);
      bag.length = 0;
    }

    if (starterScene) {
      slots.fill(null);
      bag.length = 0;
      if (options.get("spells") === "0") nativeSpells.length = 0;
      if (options.get("legacy") === "1") bag.push({ ...GEMS["sup.Pierce1"], level: 1, tracked: true, uniqueId: nextUnique++ });
    }

    function starterModel() {
      if (!starterScene || options.get("legacy") === "1" || options.get("disabled") === "1") return null;
      const next = rewards.length < starterLevel ? rewards.length + 1 : 0;
      const received = rewards.map(g => ({ id: g.gemId, name: g.name, inBag: bag.some(b => b.uniqueId === g.uniqueId) }));
      const model = { next, received, options: [], links: [] };
      const add = (id, binding, target) => {
        const reward = rewards.find(g => g.gemId === id);
        const existing = slots.findIndex(s => s?.gem.gemId === binding);
        const slot = existing >= 0 ? existing : slots.indexOf(null);
        if (slot < 0 || (id === "gem.Spark" && existing >= 0)) return;
        const root = slots[slot]?.gem;
        if (root && (root.socketedGems.length >= root.socketCount || !supportCheck(GEMS[id], slots[slot])?.ok)) return;
        const entry = { id, name: GEMS[id].name, help: GEMS[id].help, binding, target, slot, newSlot: !root,
          revision: JSON.stringify([next, id, binding, slot, reward?.uniqueId, root?.socketedGems.length]) };
        if (reward && bag.some(b => b.uniqueId === reward.uniqueId)) {
          model.links.push({ ...entry, ownerFormId: 20, uniqueId: reward.uniqueId });
        } else if (next && !reward) model.options.push(entry);
      };
      if (weapon === "bow") quickIds.forEach(id => add(id, "attack:Bow", "활 발사"));
      if (weapon === "sword") ["sup.Aftershock1", "sup.FistOfWar1"].forEach(id => add(id, "attack:MeleeSlam", "강공격"));
      const casters = nativeSpells.filter(s => s.isProjectile && !s.channel && !s.nonDamage);
      if (slots.some(s => s?.gem.gemId === "gem.Spark")) casters.push({ bindingId: "gem.Spark", name: "전기불꽃" });
      for (const spell of casters) {
        for (const id of ["sup.RapidCasting1", "sup.Multishot1"]) add(id, spell.bindingId, spell.name);
      }
      if (!casters.length && !["bow", "sword"].includes(weapon) && (!rewards.length || rewards[0].gemId === "gem.Spark"))
        add("gem.Spark", "gem.Spark", "전기불꽃");
      return model;
    }

    const runtime = {
      meta: { energy: 42, maxEnergy: 100, triggers: 3 },
      arctic: { stages: 2, maxStages: 10, bursts: 1 },
      ward: { stored: 0, maxStored: 340, releases: 0 },
      need: { nextRecoverySec: 4, recoveries: 0 },
    };

    function missingHeld(gem) {
      const matches = heldFamilies[gem.gemId];
      return !!matches && reservable(gem) && gem.socketedGems.filter(child => matches(child) && !child.reason).length !== 1;
    }

    function spiritCostOf(gem) {
      if (missingHeld(gem)) return 0;
      if (gem.gemId === "gem.Blasphemy" || gem.gemId === "gem.ProjectedMirage") return 60;
      if (gem.kind === "trigger") return 20;
      const base = gemById(gem.gemId);
      if (!base || !base.spirit) return 0;
      return base.spirit + gem.socketedGems.reduce((cost, support) => cost + (GEMS[support.gemId]?.spirit || 0), 0);
    }

    function reservable(gem) {
      return gem.kind === "aura" || gem.kind === "herald" || gem.kind === "guard" || gem.kind === "trigger";
    }

    // StatEngine removes reservations from the end until the prefix fits.
    // Inserting a gem can restore an earlier request and displace later slots.
    function resolveSpirit() {
      let used = 0;
      const active = new Set();
      for (const [i, s] of slots.entries()) {
        if (!s || !s.auraRequested || !reservable(s.gem) || weaponUnmet(s.gem) || missingHeld(s.gem)) continue;
        const cost = spiritCostOf(s.gem);
        if (used + cost > SPIRIT_MAX) break;
        used += cost;
        active.add(i);
      }
      return { used, active };
    }

    // 게임의 PreviewSpiritToggle처럼, 맞지 않는 무기로 꺼진 젬의 몫까지 더해 켤 수 있는지 본다.
    function spiritIfOn(slot, spirit) {
      const requested = slots.reduce((sum, s) => sum + (s && reservable(s.gem) && (s.auraRequested || s === slot) ? spiritCostOf(s.gem) : 0), 0);
      const missingLinkedSkill = missingHeld(slot.gem);
      const blocked = missingLinkedSkill ? (slot.gem.gemId === "gem.Blasphemy"
        ? "요구치를 충족한 저주 스킬 젬을 하나 끼우세요." : "요구치를 충족한 원거리 공격 젬을 하나 끼우세요.")
        : weaponUnmet(slot.gem) ? "맞는 무기를 들어야 켤 수 있습니다." : "";
      return { requested, reserved: spirit.used + (blocked ? 0 : spiritCostOf(slot.gem)),
        blocked, missingLinkedSkill, weaponBlocked: weaponUnmet(slot.gem) };
    }

    const heldFamilies = {
      "gem.Blasphemy": item => ["gem.Despair", "gem.ElementalWeakness"].includes(item.gemId),
      "gem.Pounce": item => ["gem.FreezingMark", "gem.SnipersMark"].includes(item.gemId),
      "gem.ProjectedMirage": item => item.kind === "attack_bow",
    };
    function heldCheck(item, slot) {
      const g = slots[slot]?.gem;
      if (!g || !heldFamilies[g.gemId]?.(item)) return null;
      const reason = item.socketedGems?.length ? "담을 스킬 젬의 보조를 먼저 빼세요."
        : g.socketedGems.some(c => c.kind !== "support") ? "담긴 스킬 젬을 먼저 빼세요." : "";
      return { slot, heldSkill: true, ok: !reason, reason };
    }

    function supportCheck(item, slot) {
      if (item.kind !== "support" || !slot) return null;
      const g = slot.gem;
      if (item.gemId === "sup.Brutality1" && !g.kind.startsWith("attack") && g.kind !== "nativeAttack") return { ok: false, reason: "공격 스킬에만 붙습니다." };
      if (item.gemId === "sup.SpellEcho" && g.kind !== "spell" && g.kind !== "trigger") return { ok: false, reason: "주문에만 붙습니다." };
      if (g.socketedGems.some((c) => c.gemId === item.gemId)) return { ok: false, reason: "같은 보조 젬이 이미 붙어 있습니다." };
      if (item.gemFamily && g.socketedGems.some(c => c.gemFamily === item.gemFamily)) {
        return { ok: false, reason: "같은 계열 보조가 이미 붙어 있습니다." };
      }
      if (item.gemId === "sup.DeadlyHerald") return g.kind === "herald" ? { ok: true } : { ok: false, reason: "전령에만 붙습니다." };
      // 범위 확대는 저주를 넣기 전에도 신성 모독의 오라 자체에 붙는다.
      if (g.gemId === "gem.Blasphemy" && item.gemId === "sup.MagnifiedArea1") return { ok: true };
      // 포식자의 징표와 신기루가 가진 지속시간은 담은 젬과 독립적이다.
      if (["gem.Pounce", "gem.ProjectedMirage"].includes(g.gemId) &&
          ["sup.ProlongedDuration2", "sup.CooldownRecovery2"].includes(item.gemId)) return { ok: true };
      if (g.gemId === "gem.Blasphemy" &&
          ["sup.ProlongedDuration2", "sup.RapidCasting1", "sup.RapidCasting2", "sup.Efficiency2"].includes(item.gemId))
        return { ok: false, reason: "오라로 거는 저주에는 적용되지 않습니다." };
      if (g.kind === "trigger" && heldFamilies[g.gemId]) {
        const child = g.socketedGems.find(c => c.kind !== "support");
        if (!child) return { ok: false, reason: "보조 젬을 장착할 수 없습니다(적용 대상 없음)." };
        return supportCheck(item, { gem: child });
      }
      if (["gem.GasArrow", "gem.OilGrenade"].includes(g.gemId) &&
          ["sup.Pierce1", "sup.Pierce2", "sup.Fork", "sup.Chain1"].includes(item.gemId))
        return { ok: false, reason: "착탄 지점에 효과가 남는 공격입니다." };
      const boundSpell = nativeSpells.find(sp => sp.bindingId === g.gemId);
      const projectile = inputFor(g) === "bowRelease" || g.gemId === "gem.Spark" || boundSpell?.isProjectile;
      if ((["Pierce", "Additional Projectiles"].includes(item.gemFamily) || ["sup.Chain1", "sup.Fork"].includes(item.gemId)) && !projectile) {
        return { ok: false, reason: "투사체가 없는 스킬입니다." };
      }
      if (["sup.HeavySwing", "sup.EnduringImpact1", "sup.EnduringImpact2"].includes(item.gemId) &&
          g.kind !== "attack_melee" && !["normalAttack", "powerAttack"].includes(inputFor(g))) {
        return { ok: false, reason: "근접 공격에만 붙습니다." };
      }
      if ((item.gemFamily === "Aftershock" || item.gemId === "sup.FistOfWar1") && inputFor(g) !== "powerAttack") {
        return { ok: false, reason: "강공격에만 붙습니다." };
      }
      if (item.gemFamily === "Rapid Casting" && g.kind !== "spell" && !boundSpell) {
        return { ok: false, reason: "주문에만 붙습니다." };
      }
      if (reservable(g) && g.kind !== "trigger") return { ok: false, reason: "예약 버프에는 이 보조가 효과가 없습니다." };
      return { ok: true };
    }

    function nativeMetaCheck(sp, slotIndex) {
      const s = slots[slotIndex];
      if (!s || s.gem.kind !== "trigger" || heldFamilies[s.gem.gemId]) return { slot: slotIndex, ok: false, reason: "메타 칸이 아닙니다." };
      if (sp.nonDamage) return { slot: slotIndex, ok: false, reason: "피해가 없는 주문은 담을 수 없습니다." };
      if (sp.channel) return { slot: slotIndex, ok: false, reason: "집중형 주문은 발동할 수 없습니다." };
      return { slot: slotIndex, ok: true };
    }

    function bowMenu(g) {
      const children = g.socketedGems;
      const current = quickIds.reduce((mask,id,i) =>
        children.some(c => c.gemId === id) ? mask | (1 << i) : mask, 0);
      const revision = JSON.stringify([slots.findIndex(s => s?.gem === g), g.socketCount,
        children.map(c => c.uniqueId), bag.filter(c => quickIds.includes(c.gemId)).map(c => c.uniqueId)]);
      const options = [0, 1, 2, 3].map(mask => {
        const keep = children.filter(c => !quickIds.includes(c.gemId));
        let reason = "";
        for (const [i, id] of quickIds.entries()) {
          if (!(mask & (1 << i))) continue;
          if (!children.concat(bag).some(c => c.gemId === id)) reason = "가방에 필요한 보조 젬이 없습니다.";
          if (keep.some(c => c.gemFamily === GEMS[id].gemFamily)) reason = "같은 계열의 보조 젬이 이미 있습니다.";
          keep.push(GEMS[id]);
        }
        if (keep.length > g.socketCount) reason = "남은 보조 소켓이 없습니다.";
        const defs = keep.map(c => GEMS[c.gemId]).filter(Boolean);
        const arrows = defs.reduce((n,c) => n + (c.extraArrows || 0), 1);
        const pierces = defs.some(c => c.gemFamily === "Pierce") ? 1 : 0;
        const first = defs.reduce((n,c) => n * (c.projectileDamageMult || 1) * (c.skillSpeedMult || 1), 1);
        const afterPierce = defs.reduce((n,c) => n * (c.piercedMult || 1), first);
        return { reason, arrows, pierces, first, afterPierce };
      });
      return { current, revision, options };
    }

    // 포효 키 조합에 둔 칸(결정 595)
    const comboSlots = { comboLeft: -1, comboRight: -1 };
    const canCombo = (view) => view.powerSlot || view.gem.kind === "nativeAttack" || view.gem.kind === "attack_bow";

    function slotView(s, i, spirit) {
      if (!s) return { slotIndex: i, occupied: false };
      const g = s.gem;
      const view = {
        // 세대 0에는 원본 주문 연결이 없고 메타 젬이 주문 젬(제 소켓을 가진)을 담으므로,
        // 그 화면에서는 원본 주문과 메타 젬의 담긴 젬을 빼고 보낸다.
        slotIndex: i, occupied: true,
        gem: GENERATION === 0
          ? { ...g, socketedGems: g.kind === "trigger" ? [] : g.socketedGems.filter((c) => c.kind !== "nativeSpell") }
          : g,
        reservable: reservable(g),
        powerSlot: g.gemId === "gem.IronWard" || g.kind === "power",
        auraRequested: s.auraRequested,
        auraActive: spirit.active.has(i),
        auraWeaponUnmet: s.auraRequested && weaponUnmet(g),
        computed: { spiritCost: spiritCostOf(g), requirementMet: true },
      };
      // The linked-skill scene uses a level 12 Pounce, with the level's 5.5 s recharge.
      if (g.gemId === "gem.Pounce" && g.level === 12) {
        const isMark = heldFamilies[g.gemId];
        const hasMark = g.socketedGems.some(isMark);
        const longer = g.socketedGems.some(c => c.gemId === "sup.ProlongedDuration2");
        Object.assign(view.computed, { manaCost: !hasMark && longer ? 62 : 52, lifeCost: 0, cooldownSec: 5.5 });
        view.gem = { ...g, socketedGems: g.socketedGems.map(c => {
          if (isMark(c)) {
            const manaCost = Math.floor((c.level === 12 ? 49 : 18) * (longer ? 1.2 : 1));
            return { ...c, computed: { manaCost, lifeCost: 0 } };
          }
          return c;
        }) };
      }
      if (view.reservable && !s.auraRequested) view.ifOn = spiritIfOn(s, spirit);
      if (GENERATION !== 0 && canCombo(view)) view.combo = Object.keys(comboSlots).find(input => comboSlots[input] === i) || "";
      const effects = g.socketedGems.map(c => gemById(c.gemId)).filter(Boolean);
      if (g.kind === "nativeAttack" || g.kind === "attack_bow") {
        view.nativeAttack = nativeAttackView(g, i);
        if ((comparisonScene || starterScene) && g.gemId === "attack:Bow") {
          const menu = bowMenu(g);
          view.nativeAttack.comparison = menu;
          view.nativeAttack.additionalProjectiles = menu.options[menu.current].arrows - 1;
          // 직전 발사는 현재 선택과 구분되는 고정 예시다. 패널 조작으로 발사를 흉내 내지 않는다.
          if (comparisonScene) view.nativeAttack.lastShot = { primary: 1, extra: 1, plannedExtra: 2, hits: 2,
            pierces: 1, pending: false, multishot: true, pierce: true };
        }
        delete view.computed;
        return view;
      }
      if (g.kind === "nativeSpell") {
        view.nativeComputed = {
          damageMult: effects.reduce((v, e) => v * (e.projectileDamageMult || 1) * (e.damageMult || 1), 1),
          manaCostMult: effects.reduce((v, e) => v * (e.costMult || 1), 1),
          areaDamageMult: effects.reduce((v, e) => v * (e.areaDamageMult || 1), 1),
          castSpeedMult: effects.reduce((v, e) => v * (e.gemId === "sup.RapidCasting1" ? 1.15 : e.skillSpeedMult || 1), 1),
          additionalProjectiles: effects.reduce((v, e) => v + (e.extraArrows || 0), 0),
          critPct: 5,
        };
        delete view.computed;
        return view;
      }
      if (g.kind === "herald") view.triggerCount = 3;
      const base = gemById(g.gemId);
      if (g.kind === "spell" || g.kind.startsWith("attack")) {
        const times = (key, from) => Math.round(effects.reduce((v, e) => v * (e[key] || 1), from) * 10) / 10;
        const hit = (from, area) => Math.round(effects.reduce((v, e) => v * (e.damageMult || 1) * (area && e.areaDamageMult || 1), from) * 10) / 10;
        if (base.areaDamage) view.computed.areaDamage = hit(base.areaDamage, true);
        Object.assign(view.computed, { avgDamage: hit(base.avgDamage || 120, !base.areaDamage), critPct: effects.some(e => e.noCrit) ? 0 : g.kind === "spell" ? 11.5 : 6,
          manaCost: times("costMult", base.manaCost || 14), lifeCost: 0, areaMult: Math.round(effects.reduce((v, e) => v * (e.areaMult || 1), 1) * 100) / 100,
          projectileCount: (base.projectiles || 1) + effects.reduce((v, e) => v + (base.projectiles && e.extraArrows || 0), 0),
          pierceCount: effects.some(e => e.gemFamily === "Pierce") ? 1 : 0,
          spellRepeatCount: effects.reduce((v, e) => v + (e.repeats || 0), 0) });
      }
      if (g.kind === "trigger" && !heldFamilies[g.gemId]) {
        view.meta = {
          ...runtime.meta, active: view.auraActive, valuesLoaded: true, pending: false,
          children: g.socketedGems.map((c, idx) => c.kind === "nativeSpell"
            ? { socketIndex: idx, bindingId: c.gemId, valid: true, damageScale: 1.35, manaCostMult: 0, chargeSeconds: 0.5 }
            : null).filter(Boolean),
        };
      } else if (g.gemId === "gem.ArcticArmour") {
        view.buff = { kind: "arcticArmour", active: view.auraActive, ...runtime.arctic };
      } else if (g.gemId === "gem.IronWard") {
        view.buff = { kind: "ironWard", active: view.auraActive, ...runtime.ward };
      } else if (g.gemId === "gem.TimeOfNeed") {
        view.buff = { kind: "timeOfNeed", active: view.auraActive, ...runtime.need };
      }
      return view;
    }

    // 게임의 SocketPreviewJson처럼, 끼울 수 있는 보조마다 끼운 뒤 달라지는 값만 보낸다.
    function slotCheck(item, s, i, spirit) {
      const check = { slot: i, ...supportCheck(item, s) };
      if (!check.ok || s.gem.socketedGems.length >= s.gem.socketCount) return check;
      const now = slotView(s, i, spirit);
      const gem = { ...s.gem, socketedGems: [...s.gem.socketedGems, supportChild(item, item.level)] };
      const after = slotView({ ...s, gem }, i, spirit);
      const next = {};
      for (const part of ["computed", "nativeComputed", "nativeAttack"]) {
        for (const [key, value] of Object.entries(after[part] || {})) {
          if (typeof value !== "object" && value !== now[part]?.[key]) next[key] = value;
        }
      }
      if (s.gem.kind === "nativeSpell" && gemById(item.gemId)?.areaMult) {
        // 원본 주문의 폭발 크기는 바꿀 수 없다(결정 297).
        check[Object.keys(next).some((key) => key !== "manaCostMult") ? "partNote" : "note"] = "범위 크기는 원본 주문에 적용되지 않습니다.";
      }
      if (Object.keys(next).length) check.next = next;
      else if (s.gem.kind === "nativeSpell") check.note = "이 주문에는 더할 효과가 없습니다.";
      return check;
    }

    let currentTab = "skills";
    // &grants=N: 전직 스킬 예시 N개
    const grantedSkills = [["불타는 피", "persistent", true], ["시간 정지", "manual", true], ["영혼의 결속", "persistent", false], ["얼음 장막", "manual", false]]
      .map(([name, activation, ready], i) => ({ id: `grant.${i}`, name, activation, ready, level: 10, sockets: 0, cooldownMs: 0, storedUses: 0,
        description: "전직 노드가 주는 스킬입니다.", reservation: 0, costs: [], sources: [{ nodeId: 100 + i, effectId: 100 + i }],
        enabled: i === 0, reason: ready ? "" : "동작을 아직 만들지 않았습니다." }));
    // 안전 제거 정리 확인 창을 보려고 지도 자료 일부만 흉내 낸다(&uninstall=remaining·travel로 상태를 바꿔 본다).
    const uninstallMode = options.get("uninstall") || "";
    const mapsState = {
      usesRevives: GENERATION === 1,
      active: { active: false }, travelInProgress: uninstallMode === "travel", inPackCell: false,
      unauthorizedInPackCell: false, uninstallCleanupArmed: false,
      uninstallCleanupRemaining: uninstallMode === "remaining" ? { gems: 2, jewels: 0, charms: 1 } : undefined,
      atlas: {}, bagMaps: [],
    };

    function build() {
      const spirit = resolveSpirit();
      const metaSlots = slots.map((s, i) => (s && s.gem.kind === "trigger" && !heldFamilies[s.gem.gemId] ? i : -1)).filter((i) => i >= 0);
      return {
        grantedSkills: grantedSkills.slice(0, Number(options.get("grants")) || 0),
        activeTab: currentTab, gemGeneration: GENERATION, exileLevel: starterScene ? starterLevel : 34,
        exileXp: starterScene ? 0 : 1200, exileReqXp: 4000, starter: starterModel(),
        // 세대 1 예시는 장비 기능(제작·감정·장비 수치)을 모두 끈 패키지로 둬 잠긴 장비 탭 안내를 본다.
        // 감정이 켜진 장비 탭은 ?panel=gear(gear-preview.js)에서 본다.
        maps: mapsState,
        contentFeatures: {
          crafting: GENERATION === 0, mapEntry: true, jewelSocketing: GENERATION === 0,
          charms: GENERATION === 0, itemDrops: GENERATION === 0,
          identification: GENERATION === 0, equipmentStats: GENERATION === 0,
        },
        className: "마녀", unallocatedPoints: 0, enforceGemRequirements: true,
        ...window.poePreviewHud.panel(),
        slots: slots.map((s, i) => slotView(s, i, spirit)),
        inventory: bag.map((item) => ({
          gemId: item.gemId, name: item.name, kind: item.kind, help: item.help, effect: item.effect, level: item.level, tracked: item.tracked,
          uniqueId: item.uniqueId, ownerFormId: 0, count: 1,
          socketCount: item.socketCount || 0, socketedCount: item.socketedGems?.length || 0, firesBolts: item.firesBolts,
          metaBlock: item.kind === "support" && item.gemId === "sup.Brutality1" ? "메타 젬에는 공격 보조를 담을 수 없습니다." : undefined,
          slotChecks: item.kind === "support"
            ? slots.map((s, i) => (s ? slotCheck(item, s, i, spirit) : null)).filter(Boolean)
            : heldScene ? slots.map((_, i) => heldCheck(item, i)).filter(Boolean) : undefined,
        })),
        nativeAttacks: GENERATION === 1 ? nativeAttacks.map(({ input, ...a }) => ({
          ...a, boundSlots: slots.map((s, i) => (s && s.gem.gemId === a.bindingId ? i : -1)).filter((i) => i >= 0),
        })) : undefined,
        nativeSpells: nativeSpells.map((sp) => ({
          ...sp,
          boundSlot: slots.findIndex((s) => s && s.gem.kind === "nativeSpell" && s.gem.gemId === sp.bindingId),
          metaSlots: metaSlots.filter((i) => slots[i].gem.socketedGems.some((c) => c.gemId === sp.bindingId)),
          metaChecks: metaSlots.map((i) => nativeMetaCheck(sp, i)),
        })),
        uncutGems: [
          { contentId: "uncut_skill_8", name: "미가공 스킬 젬 (레벨 8)", kind: "skill", level: 8, count: 2,
            engrave: [{ gemId: "gem.Spark", name: "전기불꽃", help: GEMS.spark.help, tier: 1, ok: true }, { gemId: "gem.Fireball", name: "화염구", help: "화염구를 쏩니다. 적이나 벽에 닿으면 반경 1.4m로 폭발합니다.", tier: 3, ok: false, reason: "등급 3 젬은 레벨 9 이상 미가공 젬이 필요합니다." }],
            levelUp: [{ where: "칸 1", name: "얼음 폭발", level: 7, ok: false, reason: "이미 더 높은 레벨입니다.", target: { slot: 0 } }] },
          { contentId: "uncut_support", name: "미가공 보조 젬", kind: "support", level: 1, count: 1,
            engrave: [{ gemId: "sup.Pierce1", name: "관통 I", help: GEMS.pierce.help, tier: 1, ok: true }] },
        ],
        stats: {
          str: 22, dex: 31, intel: 88, poeMaxLife: 612, poeMaxMana: bloodMagic ? 0 : 340, bloodMagic,
          spiritReserved: spirit.used, spiritMax: SPIRIT_MAX, charges: [2, 1, 0], maxCharges: [3, 5, 3], attackLeech: [6.5, 0], lifePerHit: 2,
          esCurrent: 180, esMax: 180, armour: 120, evasion: 340, physDR: 4, elemDR: 0,
          fireResist: 30, coldResist: 42, lightningResist: 18, chaosResist: 0,
        },
      };
    }

    function push() {
      window.poeUpdatePanel(JSON.stringify(build()));
    }

    function findBag(cmd) {
      return bag.findIndex((item) => item.gemId === cmd.gemId && item.uniqueId === cmd.uniqueId);
    }

    const done = (message) => ({ ok: true, message });
    const fail = (message) => ({ ok: false, message });

    function apply(cmd) {
      const s = Number.isInteger(cmd.slot) ? slots[cmd.slot] : null;
      switch (cmd.op) {
        case "claimStarter":
        case "linkStarter": {
          const link = cmd.op === "linkStarter";
          const model = starterModel();
          const opt = model?.[link ? "links" : "options"].find(o => o.revision === cmd.revision);
          if (!opt || !cmd.reqId) return fail("선택 조건이 바뀌었습니다.");
          if (!link) {
            const gem = { ...GEMS[opt.id], level: 1, tracked: true, uniqueId: nextUnique++ };
            rewards.push(gem);
            bag.push(gem);
            return done("가방에 받았습니다.");
          }
          const at = findBag({ gemId: opt.id, uniqueId: cmd.uniqueId });
          if (cmd.ownerFormId !== 20 || cmd.uniqueId !== opt.uniqueId || at < 0) return fail("가방에서 젬을 찾지 못했습니다.");
          if (opt.id === "gem.Spark") return apply({ op: "equip", slot: opt.slot, gemId: opt.id, uniqueId: cmd.uniqueId });
          if (opt.newSlot) {
            const result = apply({ op: opt.binding.startsWith("attack:") ? "bindNativeAttack" : "bindNativeSpell",
              bindingId: opt.binding, slot: opt.slot });
            if (!result.ok) return result;
          }
          slots[opt.slot].gem.socketedGems.push(supportChild(bag.splice(at, 1)[0], 1));
          return done("연결했습니다.");
        }
        case "equip": {
          if (s) return fail("이미 젬이 있는 칸입니다.");
          const at = findBag(cmd);
          if (at < 0) return fail("가방에서 그 젬을 찾지 못했습니다.");
          if (bag[at].kind === "support") return fail("스킬 젬을 고르세요.");
          const [item] = bag.splice(at, 1);
          slots[cmd.slot] = { gem: heldScene ? item : gemNode(gemById(item.gemId), item.level), auraRequested: false };
          return done(`칸 ${cmd.slot + 1}에 ${item.name}을(를) 넣었습니다.`);
        }
        case "bindNativeSpell": {
          if (s) return fail("이미 젬이 있는 칸입니다.");
          const sp = nativeSpells.find((x) => x.bindingId === cmd.bindingId);
          if (!sp) return fail("그 주문을 찾지 못했습니다.");
          if (slots.some((x) => x?.gem.gemId === sp.bindingId)) return fail("이미 다른 스킬 칸에 연결된 주문입니다.");
          slots[cmd.slot] = { gem: { gemId: sp.bindingId, name: sp.name, kind: "nativeSpell", tags: sp.tags, socketCount: 2, socketedGems: [] }, auraRequested: false };
          return done(`칸 ${cmd.slot + 1}에 ${sp.name}을(를) 연결했습니다.`);
        }
        case "bindNativeAttack": {
          if (s) return fail("이미 젬이 있는 칸입니다.");
          const at = nativeAttacks.find((x) => x.bindingId === cmd.bindingId);
          if (!at) return fail("올바르지 않은 스카이림 공격 바인딩 키입니다.");
          slots[cmd.slot] = { gem: { gemId: at.bindingId, name: at.name, help: at.description, kind: "nativeAttack", socketCount: 2, socketedGems: [] }, auraRequested: false };
          return done("스카이림 공격을 스킬 칸에 연결했습니다.");
        }
        case "assignInput":
          if (cmd.input in comboSlots) {
            if (!s) return fail("빈 칸입니다.");
            for (const input in comboSlots) if (comboSlots[input] === cmd.slot) comboSlots[input] = -1;
            comboSlots[cmd.input] = cmd.slot;
            return done(`${cmd.input === "comboLeft" ? "포효 키 + 왼손 공격" : "포효 키 + 오른손 공격"}: ${s.gem.name}`);
          }
          if (!s || !cmd.input || inputFor(s.gem) !== cmd.input) return fail("이 칸에는 해당 입력을 배정할 수 없습니다.");
          inputAssignments[cmd.input] = cmd.slot;
          return done(`${nativeAttacks.find(a => a.input === cmd.input).name} 입력을 칸 ${cmd.slot + 1}에 배정했습니다.`);
        case "clearInput":
          if (cmd.input in comboSlots) {
            comboSlots[cmd.input] = -1;
            return done("조합을 비웠습니다.");
          }
          inputAssignments[cmd.input] = -1;
          return done(`${nativeAttacks.find(a => a.input === cmd.input).name} 배정을 자동으로 돌렸습니다.`);
        case "bindNativeSpellInMeta": {
          const sp = nativeSpells.find((x) => x.bindingId === cmd.bindingId);
          if (!s || !sp) return fail("대상을 찾지 못했습니다.");
          const check = nativeMetaCheck(sp, cmd.slot);
          if (!check.ok) return fail(check.reason);
          if (s.gem.socketedGems.length >= s.gem.socketCount) return fail("빈 소켓이 없습니다.");
          s.gem.socketedGems.push(nativeChild(sp));
          return done(`${s.gem.name}에 ${sp.name}을(를) 담았습니다.`);
        }
        case "setBowSupports": {
          if ((!comparisonScene && !starterScene) || s?.gem.gemId !== "attack:Bow") return fail("활을 다시 선택하세요.");
          const menu = bowMenu(s.gem);
          const choice = menu.options[cmd.selection];
          if (!choice || menu.revision !== cmd.revision || menu.current === cmd.selection || choice.reason)
            return fail("선택을 다시 확인하세요.");
          const children = s.gem.socketedGems;
          for (const [i, id] of quickIds.entries()) {
            const at = children.findIndex(c => c.gemId === id);
            if (at !== -1 && !(cmd.selection & (1 << i))) {
              const [child] = children.splice(at, 1);
              bag.push({ ...GEMS[id], level: 1, tracked: true, uniqueId: child.uniqueId });
            } else if (at === -1 && (cmd.selection & (1 << i))) {
              const [item] = bag.splice(bag.findIndex(c => c.gemId === id), 1);
              children.push(supportChild(item, 1));
            }
          }
          return done("활 보조를 변경했습니다.");
        }
        case "socket": {
          const at = findBag(cmd);
          if (!s || at < 0) return fail("대상을 찾지 못했습니다.");
          const check = supportCheck(bag[at], s) || heldCheck(bag[at], cmd.slot);
          if (!check) return fail("이 스킬 젬은 담을 수 없습니다.");
          if (!check.ok) return fail(check.reason);
          if (s.gem.socketedGems.length >= s.gem.socketCount) return fail("빈 소켓이 없습니다.");
          const [item] = bag.splice(at, 1);
          s.gem.socketedGems.push(check.heldSkill ? item : supportChild(item, item.level));
          return done(`${s.gem.name}에 ${item.name}을(를) 붙였습니다.`);
        }
        case "unsocket": {
          const at = s ? cmd.gemInstanceId ? s.gem.socketedGems.findIndex((c) => c.instanceId === cmd.gemInstanceId) : cmd.socketIdx : -1;
          if (!s?.gem.socketedGems[at]) return fail(cmd.gemInstanceId ? "이미 뺀 젬입니다." : "빈 소켓입니다.");
          const [child] = s.gem.socketedGems.splice(at, 1);
          if (heldFamilies[s.gem.gemId]?.(child)) {
            bag.push(child);
            return done(`${child.name}을(를) 가방으로 돌려보냈습니다.`);
          }
          if (child.kind === "support") {
            const base = gemById(child.gemId);
            bag.push({ ...base, level: child.level, tracked: true, uniqueId: child.uniqueId });
            return done(`${child.name}을(를) 가방으로 돌려보냈습니다.`);
          }
          return done(`${child.name} 연결을 풀었습니다.`);
        }
        case "unequip": {
          if (!s) return fail("빈 칸입니다.");
          const keepSockets = heldScene && !["nativeSpell", "nativeAttack"].includes(s.gem.kind);
          for (const child of s.gem.socketedGems) {
            if (keepSockets || child.kind !== "support") continue;
            const base = gemById(child.gemId);
            bag.push({ ...base, level: child.level, tracked: true, uniqueId: child.uniqueId });
          }
          for (const key of Object.keys(inputAssignments)) if (inputAssignments[key] === cmd.slot) inputAssignments[key] = -1;
          if (keepSockets) {
            bag.push({ ...s.gem, tracked: true, uniqueId: s.gem.uniqueId ?? nextUnique++ });
          } else if (s.gem.kind !== "nativeSpell" && s.gem.kind !== "nativeAttack") {
            const base = gemById(s.gem.gemId);
            bag.push({ ...base, level: s.gem.level, tracked: true, uniqueId: nextUnique++ });
          }
          slots[cmd.slot] = null;
          return done(`칸 ${cmd.slot + 1}을(를) 비웠습니다.`);
        }
        case "toggleAura": {
          if (!s || !reservable(s.gem)) return fail("켤 수 없는 칸입니다.");
          if (!s.auraRequested) {
            const { requested, blocked } = spiritIfOn(s, resolveSpirit());
            if (blocked || requested > SPIRIT_MAX) return fail(blocked || `정신력이 부족합니다 (예약 필요 ${requested} / 최대 ${SPIRIT_MAX}).`);
          }
          s.auraRequested = !s.auraRequested;
          return done(s.auraRequested ? `${s.gem.name}을(를) 켰습니다.` : `${s.gem.name}을(를) 껐습니다.`);
        }
        case "uncutEngrave":
        case "uncutLevelUp":
          return fail("미리보기에서는 새기기·레벨 올리기를 흉내 내지 않습니다.");
        case "mapSafeUninstall":
          if (mapsState.uninstallCleanupArmed) return fail("안전 제거 정리가 진행 중이거나 이미 완료되었습니다.");
          mapsState.uninstallCleanupArmed = true;
          mapsState.uninstallCleanupRemaining = undefined;
          return done("안전 제거 정리를 마쳤습니다(미리보기). 저장하고 게임을 끈 뒤 모드를 지우세요.");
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
      const result = apply(cmd);
      if (result === null) return;
      push();
      window.poeToast(JSON.stringify({ ...result, op: cmd.op, reqId: cmd.reqId }));
    };

    // 메타 에너지와 북극 갑옷 단계가 0.25초마다 바뀌는 것을 흉내 낸다.
    setInterval(() => {
      runtime.meta.energy = (runtime.meta.energy + 3) % 101;
      if (runtime.meta.energy === 0) runtime.meta.triggers += 1;
      if (Math.random() < 0.08) runtime.arctic.stages = Math.min(runtime.arctic.maxStages, runtime.arctic.stages + 1);
      const view = build();
      window.poeUpdateSkillRuntime(JSON.stringify({
        slots: view.slots.filter((s) => s.meta || s.buff).map((s) => ({ slotIndex: s.slotIndex, meta: s.meta, buff: s.buff })),
      }));
    }, 250);

    if (starterScene && starterLevel === 1) {
      const level = document.createElement("button");
      level.id = "starter-level-preview";
      level.className = "btn-close";
      level.style.cssText = "position:fixed;z-index:9;left:8px;top:2px"; // 창 밖에 두어 머리줄을 밀지 않는다
      level.textContent = "2레벨 체험";
      level.onclick = () => { starterLevel = 2; level.remove(); push(); };
      document.body.appendChild(level);
    }
    window.poeOnPanelOpen(JSON.stringify({ tab: "skills" }));
    push();
  });
})();
