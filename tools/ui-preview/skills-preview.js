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

    const GEMS = {
      iceNova: { gemId: "ice_nova", name: "얼음 노바", kind: "spell", help: "반경 3.2m에 냉기 파동을 터뜨립니다. 적을 잘 얼리고, 가까운 적일수록 멀리 밀칩니다.", socketCount: 2 },
      spark: { gemId: "spark", name: "전기불꽃", kind: "spell", help: "땅을 따라 불규칙하게 퍼지는 전기 불꽃 6발을 뿌립니다.", socketCount: 2 },
      castOnCrit: { gemId: "cast_on_crit", name: "치명타 시 시전", kind: "trigger", help: "켜 두면 치명타로 에너지를 모으고, 가득 차면 담아 둔 주문을 저절로 시전합니다.", socketCount: 3 },
      arcticArmour: { gemId: "arctic_armour", name: "북극 갑옷", kind: "aura", socketCount: 1, spirit: 25 },
      ironWard: { gemId: "iron_ward", name: "철의 수호", kind: "guard", help: "켜 두면 막아 낸 물리 피해를 저장합니다. 포효 키를 누르면 저장한 피해를 주변에 터뜨립니다.", socketCount: 1, spirit: 30, power: true },
      timeOfNeed: { gemId: "time_of_need", name: "필요의 순간", kind: "aura", socketCount: 1, spirit: 30 },
      heraldIce: { gemId: "herald_of_ice", name: "얼음의 전령", kind: "herald", help: "켜 둔 동안 얼어붙은 적을 무기로 처치하면, 반경 1.6m에 그 타격 피해의 102%를 냉기로 줍니다. 냉기 마법이 부여된 무기로 계속 때리면 적이 얼어붙습니다.", socketCount: 1, spirit: 30 },
      bash: { gemId: "boneshatter", name: "뼈 부수기", kind: "attack_melee", socketCount: 2 },
      echo: { gemId: "spell_echo", name: "주문 메아리", kind: "support", help: "주문이 한 번 더 터지고, 그때 범위가 40% 넓습니다. 시전 속도가 느려집니다. 비용 ×1.5." },
      conc: { gemId: "concentrated_effect", name: "집중 효과", kind: "support", help: "범위 피해가 40% 커집니다. 대신 범위가 50% 좁아집니다. 비용 ×1.2." },
      pierce: { gemId: "pierce", name: "관통", kind: "support", gemFamily: "Pierce", help: "투사체가 적 하나를 꿰뚫습니다. 꿰뚫은 뒤에는 피해가 20% 줄어듭니다." },
      aftershock: { gemId: "aftershock", name: "여진 I", kind: "support", gemFamily: "Aftershock", help: "강공격이 맞으면 25% 확률로 잠시 뒤 그 자리가 한 번 더 터집니다. 비용 ×1.2." },
      melee: { gemId: "brutality", name: "포악함 I", kind: "support", help: "물리 피해가 25% 커집니다. 젬 스킬의 원소·카오스 피해와 화살의 중독이 막힙니다. 무기의 마법부여는 그대로 발동합니다. 비용 ×1.2." },
    };
    const packGems = window.POE_SKILL_GEMS;
    const bowGems = packGems.filter(gem => gem.kind === "attack_bow" && !gem.decision408);
    for (const gem of packGems) GEMS[gem.gemId] = gem;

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
    let starterLevel = Number(options.get("level")) >= 2 ? 2 : 1;
    const rewards = [];
    const quickIds = ["sup.Multishot1", "sup.Pierce1"];
    const gems2Scene = GENERATION === 1 && options.get("gems2") === "1";
    const weapon = options.get("weapon") || (bowScene || comparisonScene || gems2Scene || starterScene ? "bow" : "sword");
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
      const mult = g.socketedGems.some((c) => c.gemId === "brutality") ? 1.25 : 1;
      const slam = {};
      if (input === "powerAttack") {
        if (g.socketedGems.some(c => ["aftershock", "sup.Aftershock1"].includes(c.gemId))) {
          slam.aftershockChancePct = 25;
          slam.aftershockCount = starterScene ? 0 : 2;
        }
        if (g.socketedGems.some(c => c.gemId === "sup.FistOfWar1")) {
          slam.ancestralIntervalSec = 6;
          slam.ancestralDamageMult = 1.3;
        }
      }
      const bow = input === "bowRelease";
      const supportDefs = g.socketedGems.map(c => GEMS[c.gemId]).filter(Boolean);
      const costMult = supportDefs.reduce((cost, support) => cost * (support.costMult || 1), mult > 1 ? 1.2 : 1);
      const bowDamage = bow ? supportDefs.reduce((damage, support) =>
        damage * (support.projectileDamageMult || 1) * (support.skillSpeedMult || 1), 1) : 1;
      const hooksMissing = options.get("hooks") === "0";
      const cost = hooksMissing ? 0 : Math.floor((GEMS[g.gemId]?.magickaCost || 0) * costMult);
      const magickaCost = bloodMagic ? 0 : cost;
      const healthCost = bloodMagic ? cost : 0;
      const passiveDamageMult = 1.35;  // 결정 410: 연결한 원본 공격이 받는 노드·장비 배율
      const weaponDamageMult = bow ? weapon === "bow" ? 1.45 : 1 : weapon === "sword" ? 1.45 : 1;  // 결정 554: 든 무기의 옵션
      return { ...slam, passiveDamageMult, weaponDamageMult,
        hitDamageMult: Math.round((GEMS[g.gemId]?.hitDamageMult || 1) * mult * bowDamage * passiveDamageMult * weaponDamageMult * 100) / 100,
        costMult, input, resolved: resolvedSlot === i, assigned: assigned === i, resolvedSlot, candidates: candidates.length,
        weaponMismatch: bow ? weapon !== "bow" : weapon !== "sword" && resolvedSlot === i,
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

    function supportChild(base, level) {
      return { gemId: base.gemId, name: base.name, kind: "support", gemFamily: base.gemFamily,
        help: base.help, level, uniqueId: base.uniqueId ?? nextUnique++ };
    }

    function nativeChild(sp) {
      return { gemId: sp.bindingId, name: sp.name, kind: "nativeSpell", tags: sp.tags };
    }

    // 칸 상태: 장착 젬과 켜기 상태만 들고, 화면용 수치는 build()에서 만든다.
    const slots = Array.from({ length: SLOT_COUNT }, () => null);
    slots[0] = { gem: gemNode(GEMS.iceNova, 12), auraRequested: false };
    slots[0].gem.socketedGems.push(supportChild(GEMS.conc, 9));
    slots[1] = { gem: gemNode(GEMS.castOnCrit, 10), auraRequested: true };
    slots[1].gem.socketedGems.push(nativeChild(nativeSpells[0]), supportChild(GEMS.echo, 7));
    slots[2] = { gem: gemNode(GEMS.arcticArmour, 9), auraRequested: true };
    slots[3] = { gem: gemNode(GEMS.ironWard, 8), auraRequested: false };
    slots[4] = { gem: gemNode(GEMS.bash, 11), auraRequested: false };
    slots[4].gem.socketedGems.push(supportChild(GEMS.melee, 6));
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
    const weaponUnmet = (gem) => unarmed && gem.kind === "herald";

    const bag = [
      { ...GEMS.spark, level: 7, tracked: true, uniqueId: nextUnique++ },
      { ...GEMS.heraldIce, level: 5, tracked: true, uniqueId: nextUnique++ },
      { ...GEMS.pierce, level: 4, tracked: true, uniqueId: nextUnique++ },
      { ...GEMS.conc, level: 3, tracked: true, uniqueId: nextUnique++ },
      { ...GEMS.melee, level: 2, tracked: true, uniqueId: nextUnique++ },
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

    function spiritCostOf(gem) {
      if (gem.kind === "trigger") return 20;
      const base = Object.values(GEMS).find((g) => g.gemId === gem.gemId);
      if (!base || !base.spirit) return 0;
      return base.spirit + gem.socketedGems.reduce((cost, support) => cost + (GEMS[support.gemId]?.spirit || 0), 0);
    }

    function reservable(gem) {
      return gem.kind === "aura" || gem.kind === "herald" || gem.kind === "guard" || gem.kind === "trigger";
    }

    // 켜진 칸을 칸 순서대로 정신력에 넣는다. 넘치면 그 칸은 '켜 두었지만 적용 안 됨'이 된다.
    function resolveSpirit() {
      let used = 0;
      const active = new Set();
      slots.forEach((s, i) => {
        if (!s || !s.auraRequested || !reservable(s.gem) || weaponUnmet(s.gem)) return;
        const cost = spiritCostOf(s.gem);
        if (used + cost <= SPIRIT_MAX) {
          used += cost;
          active.add(i);
        }
      });
      return { used, active };
    }

    function supportCheck(item, slot) {
      if (item.kind !== "support" || !slot) return null;
      const g = slot.gem;
      if (item.gemId === "brutality" && !g.kind.startsWith("attack") && g.kind !== "nativeAttack") return { ok: false, reason: "공격 스킬에만 붙습니다." };
      if (item.gemId === "spell_echo" && g.kind !== "spell" && g.kind !== "trigger") return { ok: false, reason: "주문에만 붙습니다." };
      if (item.gemId === "pierce" && g.gemId === "ice_nova") return { ok: false, reason: "투사체가 없는 스킬입니다." };
      if (inputFor(g) === "bowRelease" && ["aftershock", "spell_echo"].includes(item.gemId)) return { ok: false, reason: "활 발사와 호환되지 않는 보조 젬입니다." };
      if (g.socketedGems.some((c) => c.gemId === item.gemId)) return { ok: false, reason: "같은 보조 젬이 이미 붙어 있습니다." };
      if (item.gemFamily && g.socketedGems.some(c => c.gemFamily === item.gemFamily)) {
        return { ok: false, reason: "같은 계열 보조가 이미 붙어 있습니다." };
      }
      if (item.gemId === "sup.DeadlyHerald") return g.kind === "herald" ? { ok: true } : { ok: false, reason: "전령에만 붙습니다." };
      if (item.decision408) {
        const boundSpell = nativeSpells.find(sp => sp.bindingId === g.gemId);
        const projectile = inputFor(g) === "bowRelease" || ["spark", "gem.Spark"].includes(g.gemId) || boundSpell?.isProjectile;
        if (["Pierce", "Additional Projectiles"].includes(item.gemFamily) && !projectile) {
          return { ok: false, reason: "투사체가 없는 스킬입니다." };
        }
        if (item.gemFamily === "Aftershock" && inputFor(g) !== "powerAttack") {
          return { ok: false, reason: "강공격에만 붙습니다." };
        }
        if (item.gemFamily === "Rapid Casting" && g.kind !== "spell" && !boundSpell) {
          return { ok: false, reason: "주문에만 붙습니다." };
        }
      }
      if (reservable(g) && g.kind !== "trigger") return { ok: false, reason: "예약 버프에는 이 보조가 효과가 없습니다." };
      return { ok: true };
    }

    function nativeMetaCheck(sp, slotIndex) {
      const s = slots[slotIndex];
      if (!s || s.gem.kind !== "trigger") return { slot: slotIndex, ok: false, reason: "메타 칸이 아닙니다." };
      if (sp.nonDamage) return { slot: slotIndex, ok: false, reason: "피해가 없는 주문은 담을 수 없습니다." };
      if (sp.channel) return { slot: slotIndex, ok: false, reason: "집중형 주문은 발동할 수 없습니다." };
      if (s.gem.socketedGems.some((c) => c.gemId === sp.bindingId)) return { slot: slotIndex, ok: false, reason: "이미 담긴 주문입니다." };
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
        powerSlot: g.gemId === "iron_ward",
        auraRequested: s.auraRequested,
        auraActive: spirit.active.has(i),
        auraWeaponUnmet: s.auraRequested && weaponUnmet(g),
        computed: { spiritCost: spiritCostOf(g), requirementMet: true },
      };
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
        const effects = g.socketedGems.map(c => GEMS[c.gemId]).filter(Boolean);
        view.nativeComputed = {
          damageMult: effects.reduce((v, e) => v * (e.projectileDamageMult || 1), 1),
          manaCostMult: effects.reduce((v, e) => v * (e.costMult || 1), 1),
          castSpeedMult: effects.reduce((v, e) => v * (e.gemId === "sup.RapidCasting1" ? 1.15 : e.skillSpeedMult || 1), 1),
          additionalProjectiles: effects.reduce((v, e) => v + (e.extraArrows || 0), 0),
          critPct: 5,
        };
        delete view.computed;
        return view;
      }
      if (g.kind === "herald") view.triggerCount = 3;
      if (g.kind === "spell") {
        Object.assign(view.computed, { avgDamage: g.gemId === "ice_nova" ? 184 : 96, critPct: 11.5, manaCost: 18, lifeCost: 0, areaMult: 1.2 });
      } else if (g.kind.startsWith("attack")) {
        Object.assign(view.computed, { avgDamage: 231, critPct: 6.0, manaCost: 9, lifeCost: 0, areaMult: 1.0 });
      }
      if (g.kind === "trigger") {
        view.meta = {
          ...runtime.meta, active: view.auraActive, valuesLoaded: true, pending: false,
          children: g.socketedGems.map((c, idx) => c.kind === "nativeSpell"
            ? { socketIndex: idx, bindingId: c.gemId, valid: true, damageScale: 1.35, manaCostMult: 0, chargeSeconds: 0.5 }
            : null).filter(Boolean),
        };
      } else if (g.gemId === "arctic_armour") {
        view.buff = { kind: "arcticArmour", active: view.auraActive, ...runtime.arctic };
      } else if (g.gemId === "iron_ward") {
        view.buff = { kind: "ironWard", active: view.auraActive, ...runtime.ward };
      } else if (g.gemId === "time_of_need") {
        view.buff = { kind: "timeOfNeed", active: view.auraActive, ...runtime.need };
      }
      return view;
    }

    let currentTab = "skills";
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
      const metaSlots = slots.map((s, i) => (s && s.gem.kind === "trigger" ? i : -1)).filter((i) => i >= 0);
      return {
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
          gemId: item.gemId, name: item.name, kind: item.kind, help: item.help, level: item.level, tracked: true,
          uniqueId: item.uniqueId, ownerFormId: 0, count: 1,
          socketCount: item.socketCount || 0, socketedCount: 0,
          metaBlock: item.kind === "support" && item.gemId === "brutality" ? "메타 젬에는 공격 보조를 담을 수 없습니다." : undefined,
          slotChecks: item.kind === "support"
            ? slots.map((s, i) => (s ? { slot: i, ...supportCheck(item, s) } : null)).filter(Boolean)
            : undefined,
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
            engrave: [{ gemId: "spark", name: "전기불꽃", help: GEMS.spark.help, tier: 1, ok: true }, { gemId: "fireball", name: "화염구", help: "화염구를 쏩니다. 적이나 벽에 닿으면 반경 1.4m로 폭발합니다.", tier: 3, ok: false, reason: "등급 3 젬은 레벨 9 이상 미가공 젬이 필요합니다." }],
            levelUp: [{ where: "칸 1", name: "얼음 노바", level: 7, ok: false, reason: "이미 더 높은 레벨입니다.", target: { slot: 0 } }] },
          { contentId: "uncut_support", name: "미가공 보조 젬", kind: "support", level: 1, count: 1,
            engrave: [{ gemId: "pierce", name: "관통", help: GEMS.pierce.help, tier: 1, ok: true }] },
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
          const [item] = bag.splice(at, 1);
          const base = Object.values(GEMS).find((g) => g.gemId === item.gemId);
          slots[cmd.slot] = { gem: gemNode(base, item.level), auraRequested: false };
          return done(`칸 ${cmd.slot + 1}에 ${item.name}을(를) 넣었습니다.`);
        }
        case "bindNativeSpell": {
          if (s) return fail("이미 젬이 있는 칸입니다.");
          const sp = nativeSpells.find((x) => x.bindingId === cmd.bindingId);
          if (!sp) return fail("그 주문을 찾지 못했습니다.");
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
          if (!s || !cmd.input || inputFor(s.gem) !== cmd.input) return fail("이 칸에는 해당 입력을 배정할 수 없습니다.");
          inputAssignments[cmd.input] = cmd.slot;
          return done(`${nativeAttacks.find(a => a.input === cmd.input).name} 입력을 칸 ${cmd.slot + 1}에 배정했습니다.`);
        case "clearInput":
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
          const check = supportCheck(bag[at], s);
          if (check && !check.ok) return fail(check.reason);
          if (s.gem.socketedGems.length >= s.gem.socketCount) return fail("빈 소켓이 없습니다.");
          const [item] = bag.splice(at, 1);
          s.gem.socketedGems.push(supportChild(item, item.level));
          return done(`${s.gem.name}에 ${item.name}을(를) 붙였습니다.`);
        }
        case "unsocket": {
          if (!s || !s.gem.socketedGems[cmd.socketIdx]) return fail("빈 소켓입니다.");
          const [child] = s.gem.socketedGems.splice(cmd.socketIdx, 1);
          if (child.kind === "support") {
            const base = Object.values(GEMS).find((g) => g.gemId === child.gemId);
            bag.push({ ...base, level: child.level, tracked: true, uniqueId: child.uniqueId });
            return done(`${child.name}을(를) 가방으로 돌려보냈습니다.`);
          }
          return done(`${child.name} 연결을 풀었습니다.`);
        }
        case "unequip": {
          if (!s) return fail("빈 칸입니다.");
          for (const child of s.gem.socketedGems) {
            if (child.kind !== "support") continue;
            const base = Object.values(GEMS).find((g) => g.gemId === child.gemId);
            bag.push({ ...base, level: child.level, tracked: true, uniqueId: child.uniqueId });
          }
          for (const key of Object.keys(inputAssignments)) if (inputAssignments[key] === cmd.slot) inputAssignments[key] = -1;
          if (s.gem.kind !== "nativeSpell" && s.gem.kind !== "nativeAttack") {
            const base = Object.values(GEMS).find((g) => g.gemId === s.gem.gemId);
            bag.push({ ...base, level: s.gem.level, tracked: true, uniqueId: nextUnique++ });
          }
          slots[cmd.slot] = null;
          return done(`칸 ${cmd.slot + 1}을(를) 비웠습니다.`);
        }
        case "toggleAura": {
          if (!s || !reservable(s.gem)) return fail("켤 수 없는 칸입니다.");
          s.auraRequested = !s.auraRequested;
          // 게임처럼 켜기 요청은 남기고, 정신력이 모자라면 '켜 두었지만 적용 안 됨'으로 보인다.
          if (s.auraRequested && !resolveSpirit().active.has(cmd.slot)) {
            return fail(`정신력이 부족해 ${s.gem.name}이(가) 적용되지 않았습니다. 정신력 ${spiritCostOf(s.gem)}이 필요합니다.`);
          }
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
      level.textContent = "2레벨 체험";
      level.onclick = () => { starterLevel = 2; level.remove(); push(); };
      document.querySelector(".panel-header-right").prepend(level);
    }
    window.poeOnPanelOpen(JSON.stringify({ tab: "skills" }));
    push();
  });
})();
