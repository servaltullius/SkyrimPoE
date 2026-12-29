(() => {
  "use strict";

  document.addEventListener("DOMContentLoaded", () => {
    const options = new URLSearchParams(location.search);
    // ?panel=skills는 skills-preview.js, ?panel=gear는 gear-preview.js가 맡는다.
    if (["skills", "gear", "maps"].includes(options.get("panel"))) return;
    const preview10 = options.get("game") === "poe2-preview";
    if (preview10) {
      document.title = "SkyrimPoE · PoE2 1.0 트리 비교본";
      document.querySelector("#tab-btn-tree .tab-label").textContent = "트리 1.0 비교본";
    }
    const rules = window.poeTreeModule.rules;
    const jewelName = rules.generation >= 1 ? "루비 주얼" : "진홍색 주얼";
    const jewel = {
      isJewel: true, baseFormId: 1, uniqueId: 1, jewelColor: "crimson", rarity: "magic",
      title: jewelName, card: { title: jewelName, rarityBadge: "[마법]", affixLines: [{ textKo: "힘 +5" }] },
    };
    const level = Number(options.get("level") ?? 100);
    const exileLevel = Number.isInteger(level) && level >= 1 && level <= 100 ? level : 100;
    const settings = {
      earlyRefund: rules.generation === 1 && exileLevel <= 10,
      freeRefund: options.get("freeRefund") === "1", ascendancyRefundCost: 5, regretOrbCount: 100,
    };
    const tree = {
      loaded: true, generation: rules.generation, classSelected: false,
      classId: 0, classContentId: "", ascendancyId: "", allocatedNodes: [],
      attributeSelections: {}, masterySelections: {}, choiceSelections: {}, socketedJewels: {},
      earnedAscendancyPoints: 8, ascendancyMilestonesBitmask: 15,
      bossKillCount: 30, dragonKillCount: 6, atlasTierPoints: 16,
    };
    const pointSettings = {
      exileLevel, atlasCompletedTierMask: 0xffff, bonusPassivePoints: 0, bonusAscendancyPoints: 0,
    };
    let activeTab = "tree";

    // 비교본의 선택과 레벨 표만 사용한다. 스킬 발동·점유·소켓 장착은 모의 실행하지 않는다.
    function grantedSkills() {
      const data = window.POE_TREE.choiceSkillData;
      if (!data?.levelRequirements || !data.socketCounts || !data.costDivisors) return [];
      const level = data.levelRequirements.filter((required) => exileLevel >= required).length;
      const skills = new Map();
      for (const nodeId of tree.allocatedNodes) {
        const node = rules.nodeById.get(nodeId);
        if (!node || node.asc !== tree.ascendancyId) continue;
        const selected = node.grantSkill ? { grantSkill: node.grantSkill, effectId: nodeId } :
          node.choiceEffects ? rules.selectedEffect(node, tree) : null;
        const grant = selected?.grantSkill;
        if (!grant) continue;
        const effect = data.effects[grant.id];
        const row = effect?.levels.find((entry) => entry.level === level);
        if (!row) continue;
        if (!skills.has(grant.id)) {
          const costs = effect.costTypes.map((key, index) => ({
            resource: key.replace(/PerMinute$/, "").replace(/Percent$/, ""),
            amount: row.costAmounts[index] / data.costDivisors[key],
            perSecond: key.endsWith("PerMinute"), percent: key.includes("Percent"),
          })).filter((cost) => cost.amount > 0);
          // GrantedSkills.cpp와 같이 선택한 스킬의 점유·룬 수호 효율, 혼합물의 충전 비용을 반영한다.
          if (nodeId === 15622) {
            for (const cost of costs) if (cost.resource === "Ward") cost.amount = Math.round(cost.amount / 2);
          }
          if (nodeId === 57141) {
            const amount = data.statSets[grant.statSets[0]].constants.flask_throw_base_charges_used;
            costs.push({ resource: "ManaFlask", amount, percent: false, perSecond: false });
          }
          skills.set(grant.id, {
            id: grant.id, name: grant.nameKo || grant.name, description: grant.descriptionKo || grant.description,
            activation: grant.activation, sources: [], level, sockets: data.socketCounts[level - 1],
            cooldownMs: row.cooldown, storedUses: row.storedUses, reservation: nodeId === 15622 ? 0 : row.reservation,
            costs,
            ready: false, enabled: false,
            reason: [selected.deferredReason, "비교본에서는 스킬이 발동하지 않습니다."].filter(Boolean).join(" "),
          });
        }
        skills.get(grant.id).sources.push({ nodeId, effectId: selected.effectId });
      }
      return [...skills.values()];
    }

    function updatePanel() {
      Object.assign(tree, rules.pointTotals(tree, pointSettings));
      tree.regretOrbCount = settings.regretOrbCount;
      tree.refundAscCost = rules.refundAllCost(tree, true, settings);
      tree.refundAllCost = rules.refundAllCost(tree, false, settings);
      const refundable = [...tree.allocatedNodes, ...Object.keys(tree.masterySelections).map(Number)];
      tree.refundNodeCosts = Object.fromEntries(refundable.map((id) => {
        const blockedBy = rules.refundDependents(tree, id);
        return [id, blockedBy.length ? { blockedBy } : rules.refundNodeCost(tree, id, settings)];
      }));
      tree.masterySwapCosts = Object.fromEntries(Object.keys(tree.masterySelections)
        .map((id) => [id, settings.freeRefund ? 0 : 1]));
      const cls = tree.classSelected ? rules.classById.get(tree.classId) : null;
      window.poeUpdatePanel(JSON.stringify({
        ...window.poePreviewHud.panel(), activeTab, exileLevel, exileXp: 0, exileReqXp: 0,
        ...(preview10 ? { gemGeneration: 1, grantedSkills: grantedSkills(),
          slots: Array.from({ length: 9 }, (_, slotIndex) => ({ slotIndex, occupied: false })) } : {}),
        className: cls ? cls.nameKo || cls.name : "미선택",
        unallocatedPoints: tree.availableNormalPoints, freePassiveRefund: settings.freeRefund, earlyPassiveRefund: settings.earlyRefund, tree,
        ...(rules.generation === 1 ? { gen1Gear: { equippedSlots: [], tokens: [], bagItems:
          Object.keys(tree.socketedJewels).length ? [] : [{ ...jewel,
            item: { name: jewelName, rarity: jewel.rarity, affixes: jewel.card.affixLines } }] } } : {}),
        gear: { loaded: true, bagItems: Object.keys(tree.socketedJewels).length ? [] : [jewel] },
        stats: {
          str: (cls?.baseStr ?? 0) + Object.keys(tree.socketedJewels).reduce(
            (sum, id) => sum + 5 * rules.jewelEffectMultiplier(tree, Number(id)), 0),
          dex: cls?.baseDex ?? 0, intel: cls?.baseInt ?? 0, movementSpeedApplied: rules.generation === 1,
          poeMaxLife: 1000, poeMaxMana: 300, esCurrent: 0, esMax: 0, armour: 0, evasion: 0,
          fireResist: 0, coldResist: 0, lightningResist: 0, chaosResist: 0, physDR: 0, elemDR: 0,
        },
      }));
    }

    function selectClass(cmd) {
      if (tree.allocatedNodes.length || Object.keys(tree.masterySelections).length) return null;
      const cls = typeof cmd.classContentId === "string"
        ? [...rules.classById.values()].find((entry) => (entry.contentId || `cls.${entry.name}`) === cmd.classContentId)
        : rules.classById.get(cmd.classId);
      return cls ? {
        classSelected: true, classId: cls.id, classContentId: cls.contentId || `cls.${cls.name}`,
        ascendancyId: "", attributeSelections: {}, choiceSelections: {},
      } : null;
    }

    function selectAscendancy(id) {
      if (!rules.canUseTree(tree) || typeof id !== "string") return null;
      if (id) {
        const asc = rules.ascById.get(id);
        if (!asc || asc.classId !== tree.classId || tree.earnedAscendancyPoints < 2) return null;
      }
      if (tree.ascendancyId !== id && tree.allocatedNodes.some((nodeId) =>
        rules.ascendancyOf(rules.nodeById.get(nodeId), tree))) return null;
      return tree.ascendancyId === id ? {} : { ascendancyId: id, choiceSelections: {} };
    }

    function selectMastery(nodeId, effectId) {
      const node = rules.nodeById.get(nodeId);
      if (!rules.isMasteryUnlocked(node, tree, new Set(tree.allocatedNodes)) || !node.effects?.includes(effectId)) return null;
      const current = tree.masterySelections[nodeId];
      if (current === effectId) return {};
      if (Object.values(tree.masterySelections).includes(effectId) ||
          (current === undefined && tree.availableNormalPoints < 1)) return null;
      const cost = current !== undefined && !settings.freeRefund ? 1 : 0;
      if (settings.regretOrbCount < cost) return null;
      return { masterySelections: { ...tree.masterySelections, [nodeId]: effectId }, cost };
    }

    function command(cmd) {
      switch (cmd.op) {
        case "treeSelectClass": return selectClass(cmd);
        case "treeSelectAscendancy": return selectAscendancy(cmd.ascendancyId);
        case "treeClearAscendancy": return selectAscendancy("");
        case "treeAllocatePath": {
          if (!Array.isArray(cmd.nodes) ||
              (cmd.attributeChoices !== undefined && !Array.isArray(cmd.attributeChoices)) ||
              (cmd.choices !== undefined && !Array.isArray(cmd.choices))) return null;
          const attributes = new Map();
          for (const item of cmd.attributeChoices || []) {
            if (!Number.isSafeInteger(item?.nodeId) || !Number.isSafeInteger(item.optionId) ||
                (preview10 && attributes.has(item.nodeId))) return null;
            attributes.set(item.nodeId, item.optionId);
          }
          return rules.planAllocation(tree, cmd.nodes, attributes, cmd.choices ?? []);
        }
        case "treeSetAttribute": {
          const result = rules.planAttributeChange(tree, cmd.nodeId, cmd.optionId, settings);
          return result && cmd.expectedRegretCost === result.cost ? result : null;
        }
        case "treeRefundNode": {
          const result = rules.planRefund(tree, cmd.nodeId, settings);
          return result && cmd.expectedRegretCost === result.cost ? result : null;
        }
        case "treeRefundAll": {
          if (typeof cmd.ascendancyOnly !== "boolean") return null;
          const result = rules.planRefundAll(tree, cmd.ascendancyOnly, settings);
          return result && cmd.expectedRegretCost === result.cost ? result : null;
        }
        case "treeSelectMastery": return selectMastery(cmd.masteryNodeId, cmd.effectId);
        case "treeSocketJewel":
          if (!rules.isAllocatedJewelSocket(tree, cmd.nodeId) || Object.keys(tree.socketedJewels).length ||
              cmd.baseFormId !== jewel.baseFormId || cmd.uniqueId !== jewel.uniqueId) return null;
          return { socketedJewels: { [cmd.nodeId]: jewel } };
        case "treeUnsocketJewel":
          return tree.socketedJewels[cmd.nodeId] ? { socketedJewels: {} } : null;
        default: return null;
      }
    }

    window.poeCommand = (message) => {
      const cmd = JSON.parse(message);
      if (window.poePreviewHud.command(cmd)) return updatePanel();
      if (cmd.op === "close") {
        window.poeOnPanelClose();
        return;
      }
      if (cmd.op === "treeSearchFocus") return;
      if (cmd.op === "refresh" || cmd.op === "switchTab") {
        if (cmd.op === "switchTab") activeTab = cmd.tab;
        updatePanel();
        return;
      }
      const result = command(cmd);
      if (result) {
        const { cost = 0, ...changes } = result;
        Object.assign(tree, changes);
        settings.regretOrbCount -= cost;
        for (const id of Object.keys(tree.socketedJewels)) {
          if (!rules.isAllocatedJewelSocket(tree, Number(id))) delete tree.socketedJewels[id];
        }
      }
      window.poeToast(JSON.stringify({
        ok: Boolean(result), op: cmd.op, reqId: cmd.reqId,
        message: result ? "패시브 트리를 갱신했습니다." : "할당 조건·연결·가용 포인트 또는 후회의 오브를 확인하세요.",
      }));
      updatePanel();
    };

    const canvas = document.getElementById("tree-canvas");
    const raf = window.requestAnimationFrame.bind(window);
    const nextFrame = () => new Promise((resolve) => raf(resolve));
    let measuring = false;

    function summary(samples) {
      const slowest = [...samples].sort((a, b) => b - a).slice(0, Math.ceil(samples.length * 0.01));
      const mean = (xs) => xs.reduce((sum, x) => sum + x, 0) / xs.length;
      return { frames: samples.length, meanMs: mean(samples), slowest1PctMs: mean(slowest) };
    }

    async function measure() {
      if (measuring) throw new Error("프레임 측정 중입니다.");
      if (activeTab !== "tree" || !tree.classSelected || !canvas.clientWidth) {
        throw new Error("클래스를 선택한 뒤 패시브 트리에서 측정하세요.");
      }
      measuring = true;
      const originalRaf = window.requestAnimationFrame;
      const drawTimes = [];
      let phase = "warmup";
      let idleRedraws = 0;
      window.requestAnimationFrame = (callback) => raf((time) => {
        const start = performance.now();
        callback(time);
        if (phase === "moving") drawTimes.push(performance.now() - start);
        if (phase === "idle") idleRedraws++;
      });
      const rect = canvas.getBoundingClientRect();
      const x = rect.left + rect.width / 2;
      const y = rect.top + rect.height / 2;
      const mouse = (target, type, dx = 0, dy = 0) => target.dispatchEvent(new MouseEvent(type, {
        bubbles: true, clientX: x + dx, clientY: y + dy, button: 0,
      }));
      async function sample(count, step = () => {}) {
        const intervals = [];
        let previous = await nextFrame();
        for (let frame = 0; frame < count; frame++) {
          step(frame);
          const now = await nextFrame();
          intervals.push(now - previous);
          previous = now;
        }
        return summary(intervals);
      }

      try {
        document.getElementById("btn-tree-center").click();
        await sample(30);
        phase = "idle";
        const idle = await sample(240);
        phase = "moving";
        mouse(canvas, "mousedown");
        const pan = await sample(120, (i) => {
          const angle = i / 120 * 2 * Math.PI;
          mouse(window, "mousemove", rect.width * 0.32 * Math.sin(angle), rect.height * 0.33 * (1 - Math.cos(angle)));
        });
        mouse(window, "mouseup");
        const zoom = await sample(120, (i) => {
          if (i % 2 === 0) canvas.dispatchEvent(new WheelEvent("wheel", {
            bubbles: true, cancelable: true, clientX: x, clientY: y,
            deltaY: i < 30 || i >= 90 ? 100 : -100,
          }));
        });
        const extra = (row) => ({
          meanMs: row.meanMs - idle.meanMs, slowest1PctMs: row.slowest1PctMs - idle.slowest1PctMs,
        });
        const result = {
          canvas: { width: canvas.width, height: canvas.height }, idle, idleRedraws, pan, zoom,
          panExtra: extra(pan), zoomExtra: extra(zoom), drawCallbacks: summary(drawTimes),
        };
        console.log("SkyrimPoE frame timings (ms)", result);
        return result;
      } finally {
        window.requestAnimationFrame = originalRaf;
        measuring = false;
      }
    }

    window.poePreview = { measure };
    window.poeOnPanelOpen(JSON.stringify({ tab: activeTab }));
    if (options.get("benchmark") === "1") {
      window.poeSendCommand({ op: "treeSelectClass", classContentId: "cls.Ranger" });
      measure().catch(console.error);
    }
  });
})();
